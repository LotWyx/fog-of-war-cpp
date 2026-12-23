#include "fow/image/image_processor.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace fow::imaging {

namespace {

std::uint8_t clamp_channel(int v) noexcept {
  return static_cast<std::uint8_t>(std::clamp(v, 0, 255));
}

std::uint8_t lerp_channel(std::uint8_t a, std::uint8_t b, float t) noexcept {
  const float v = static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t;
  return clamp_channel(static_cast<int>(std::lround(v)));
}

// Обработать строки [0, rows) полосами в пуле потоков.
template <typename RowFn>
void for_each_row(TaskPool& pool, std::size_t rows, const RowFn& fn) {
  pool.parallel_for(rows, [&fn](std::size_t begin, std::size_t end, unsigned /*part*/) {
    for (std::size_t y = begin; y < end; ++y) {
      fn(y);
    }
  });
}

}  // namespace

void adjust_brightness(Image& img, int delta, TaskPool& pool) {
  for_each_row(pool, img.height(), [&](std::size_t y) {
    for (Rgba& p : img.row(y)) {
      p.r = clamp_channel(p.r + delta);
      p.g = clamp_channel(p.g + delta);
      p.b = clamp_channel(p.b + delta);
    }
  });
}

Result<void> tint(Image& img, Rgba color, float strength, TaskPool& pool) {
  // Форма !(a && b) намеренная: отбрасывает и NaN.
  // NOLINTNEXTLINE(readability-simplify-boolean-expr)
  if (!(strength >= 0.0F && strength <= 1.0F)) {
    return make_error(ErrorCode::InvalidArgument, "tint strength must be in [0, 1]");
  }
  for_each_row(pool, img.height(), [&](std::size_t y) {
    for (Rgba& p : img.row(y)) {
      p.r = lerp_channel(p.r, color.r, strength);
      p.g = lerp_channel(p.g, color.g, strength);
      p.b = lerp_channel(p.b, color.b, strength);
    }
  });
  return {};
}

Result<void> overlay(Image& dst, const Image& src, long x, long y, float opacity, TaskPool& pool) {
  // NOLINTNEXTLINE(readability-simplify-boolean-expr) — отбрасывает и NaN
  if (!(opacity >= 0.0F && opacity <= 1.0F)) {
    return make_error(ErrorCode::InvalidArgument, "opacity must be in [0, 1]");
  }
  // Пересечение прямоугольников dst и src.
  const long x0 = std::max(0L, x);
  const long y0 = std::max(0L, y);
  const long x1 = std::min(static_cast<long>(dst.width()), x + static_cast<long>(src.width()));
  const long y1 = std::min(static_cast<long>(dst.height()), y + static_cast<long>(src.height()));
  if (x0 >= x1 || y0 >= y1) {
    return {};  // слой целиком за пределами — ничего не делаем
  }
  const auto rows = static_cast<std::size_t>(y1 - y0);
  for_each_row(pool, rows, [&](std::size_t r) {
    const long dy = y0 + static_cast<long>(r);
    auto out = dst.row(static_cast<std::size_t>(dy));
    const auto in = src.row(static_cast<std::size_t>(dy - y));
    for (long dx = x0; dx < x1; ++dx) {
      const Rgba& s = in[static_cast<std::size_t>(dx - x)];
      Rgba& d = out[static_cast<std::size_t>(dx)];
      const float a = static_cast<float>(s.a) / 255.0F * opacity;
      d.r = lerp_channel(d.r, s.r, a);
      d.g = lerp_channel(d.g, s.g, a);
      d.b = lerp_channel(d.b, s.b, a);
    }
  });
  return {};
}

}  // namespace fow::imaging
