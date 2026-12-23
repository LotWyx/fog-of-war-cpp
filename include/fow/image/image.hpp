// Растровое RGBA-изображение и загрузка/сохранение BMP (только <fstream>).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>

#include "fow/containers/my_vector.hpp"
#include "fow/core/constexpr_math.hpp"
#include "fow/error.hpp"
#include "fow/types.hpp"

namespace fow {

struct Rgba {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint8_t a = 255;

  friend constexpr bool operator==(const Rgba&, const Rgba&) = default;
};

[[nodiscard]] constexpr Rgba to_rgba(Color c, std::uint8_t alpha = 255) noexcept {
  return {c.r, c.g, c.b, alpha};
}

class Image {
 public:
  Image() = default;
  Image(std::size_t width, std::size_t height, Rgba fill = Rgba{});

  [[nodiscard]] std::size_t width() const noexcept { return width_; }
  [[nodiscard]] std::size_t height() const noexcept { return height_; }
  [[nodiscard]] bool empty() const noexcept { return pixels_.empty(); }

  [[nodiscard]] Rgba& at(std::size_t x, std::size_t y) noexcept { return pixels_[y * width_ + x]; }
  [[nodiscard]] const Rgba& at(std::size_t x, std::size_t y) const noexcept {
    return pixels_[y * width_ + x];
  }

  [[nodiscard]] std::span<Rgba> row(std::size_t y) noexcept {
    return {pixels_.data() + y * width_, width_};
  }
  [[nodiscard]] std::span<const Rgba> row(std::size_t y) const noexcept {
    return {pixels_.data() + y * width_, width_};
  }

  // Прямоугольник с обрезкой по границам изображения.
  void fill_rect(long x, long y, long w, long h, Rgba color) noexcept;

  // 24-битный BMP (BI_RGB, строки снизу вверх, выравнивание строк по 4 байта).
  [[nodiscard]] Result<void> save_bmp(const std::filesystem::path& path) const;
  // Поддерживаются несжатые 24- и 32-битные BMP.
  [[nodiscard]] static Result<Image> load_bmp(const std::filesystem::path& path);

  friend bool operator==(const Image& a, const Image& b) {
    return a.width_ == b.width_ && a.height_ == b.height_ && a.pixels_ == b.pixels_;
  }

 private:
  std::size_t width_ = 0;
  std::size_t height_ = 0;
  MyVector<Rgba> pixels_;
};

// Заголовок BMP: разбор вынесен в constexpr-функцию, чтобы его можно было
// проверить static_assert'ом на эталонном массиве байт.
struct BmpInfo {
  std::uint32_t file_size = 0;
  std::uint32_t data_offset = 0;
  std::int32_t width = 0;
  std::int32_t height = 0;  // < 0 — строки сверху вниз
  std::uint16_t bits_per_pixel = 0;
  std::uint32_t compression = 0;
};

inline constexpr std::size_t kBmpHeaderSize = 54;

[[nodiscard]] constexpr std::expected<BmpInfo, ErrorCode> parse_bmp_header(
    std::span<const std::uint8_t> bytes) noexcept {
  if (bytes.size() < kBmpHeaderSize || bytes[0] != 'B' || bytes[1] != 'M') {
    return std::unexpected(ErrorCode::CorruptData);
  }
  BmpInfo info;
  info.file_size = cmath::read_le32(bytes, 2);
  info.data_offset = cmath::read_le32(bytes, 10);
  const std::uint32_t dib_size = cmath::read_le32(bytes, 14);
  info.width = static_cast<std::int32_t>(cmath::read_le32(bytes, 18));
  info.height = static_cast<std::int32_t>(cmath::read_le32(bytes, 22));
  const std::uint16_t planes = cmath::read_le16(bytes, 26);
  info.bits_per_pixel = cmath::read_le16(bytes, 28);
  info.compression = cmath::read_le32(bytes, 30);
  if (dib_size < 40 || planes != 1 || info.width <= 0 || info.height == 0 ||
      info.data_offset < kBmpHeaderSize) {
    return std::unexpected(ErrorCode::CorruptData);
  }
  if ((info.bits_per_pixel != 24 && info.bits_per_pixel != 32) || info.compression != 0) {
    return std::unexpected(ErrorCode::InvalidArgument);  // поддерживаем только BI_RGB 24/32
  }
  return info;
}

// Сформировать 54-байтный заголовок 24-битного BMP.
[[nodiscard]] constexpr std::array<std::uint8_t, kBmpHeaderSize> make_bmp_header(
    std::uint32_t width, std::uint32_t height) noexcept {
  std::array<std::uint8_t, kBmpHeaderSize> h{};
  const std::uint32_t row_bytes = (width * 3 + 3) & ~3U;
  const std::uint32_t data_size = row_bytes * height;
  h[0] = 'B';
  h[1] = 'M';
  cmath::write_le32(h, 2, static_cast<std::uint32_t>(kBmpHeaderSize) + data_size);
  cmath::write_le32(h, 10, static_cast<std::uint32_t>(kBmpHeaderSize));
  cmath::write_le32(h, 14, 40);  // BITMAPINFOHEADER
  cmath::write_le32(h, 18, width);
  cmath::write_le32(h, 22, height);
  cmath::write_le16(h, 26, 1);
  cmath::write_le16(h, 28, 24);
  cmath::write_le32(h, 34, data_size);
  cmath::write_le32(h, 38, 2835);  // 72 DPI
  cmath::write_le32(h, 42, 2835);
  return h;
}

// Заголовок, сформированный при компиляции, разбирается при компиляции же.
static_assert(parse_bmp_header(make_bmp_header(3, 2)).has_value());
static_assert(parse_bmp_header(make_bmp_header(3, 2))->file_size == 54 + 12 * 2);
static_assert(parse_bmp_header(make_bmp_header(5, 5))->bits_per_pixel == 24);

}  // namespace fow
