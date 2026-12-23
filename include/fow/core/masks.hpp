// Предвычисленные во время компиляции маски видимости:
//   * круг радиуса R (дискретный диск x^2 + y^2 <= R^2 + R, т.е. радиус R+0.5);
//   * сектор 90° в одном из 8 направлений.
// Вся библиотека масок (R = 0..kMaxVisionRadius) строится consteval-функцией
// и попадает в секцию .rodata — во время выполнения ничего не вычисляется.
#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

#include "fow/core/concepts.hpp"
#include "fow/core/config.hpp"
#include "fow/core/constexpr_math.hpp"

namespace fow {

class Mask {
 public:
  using Row = std::uint64_t;

  constexpr Mask() noexcept = default;
  constexpr explicit Mask(int radius) noexcept : radius_(radius) {}

  [[nodiscard]] constexpr int radius() const noexcept { return radius_; }

  [[nodiscard]] constexpr bool test(int dx, int dy) const noexcept {
    if (cmath::abs(dx) > radius_ || cmath::abs(dy) > radius_) {
      return false;
    }
    return ((rows_[row_index(dy)] >> bit_index(dx)) & Row{1}) != 0;
  }

  constexpr void set(int dx, int dy) noexcept { rows_[row_index(dy)] |= Row{1} << bit_index(dx); }

  // Установить отрезок [dx0, dx1] строки dy одной операцией.
  constexpr void set_span(int dy, int dx0, int dx1) noexcept {
    const auto width = static_cast<unsigned>(dx1 - dx0 + 1);
    const Row bits = width >= 64 ? ~Row{0} : ((Row{1} << width) - 1);
    rows_[row_index(dy)] |= bits << bit_index(dx0);
  }

  [[nodiscard]] constexpr Row row(int dy) const noexcept { return rows_[row_index(dy)]; }

  [[nodiscard]] constexpr std::size_t count() const noexcept {
    std::size_t total = 0;
    for (const Row r : rows_) {
      total += static_cast<std::size_t>(std::popcount(r));
    }
    return total;
  }

  friend constexpr bool operator==(const Mask&, const Mask&) = default;

 private:
  static constexpr std::size_t row_index(int dy) noexcept {
    return static_cast<std::size_t>(dy + kMaxVisionRadius);
  }
  static constexpr unsigned bit_index(int dx) noexcept {
    return static_cast<unsigned>(dx + kMaxVisionRadius);
  }

  std::array<Row, kMaskSide> rows_{};
  int radius_ = 0;
};

static_assert(VisibilityMask<Mask>);

// ------------------------------------------------------------- геометрия
[[nodiscard]] constexpr bool in_circle(int dx, int dy, int r) noexcept {
  return dx * dx + dy * dy <= r * r + r;
}

[[nodiscard]] constexpr Point facing_vector(Facing f) noexcept {
  constexpr std::array<Point, kFacingCount> kVectors{
      {{1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}, {0, 1}, {1, 1}}};
  return kVectors[static_cast<std::size_t>(f)];
}

// Угол между (dx, dy) и направлением взгляда не больше 45° — без тригонометрии:
// dot >= 0 и 2*dot^2 >= |d|^2 * |v|^2.
[[nodiscard]] constexpr bool in_sector90(int dx, int dy, Facing f) noexcept {
  if (dx == 0 && dy == 0) {
    return true;
  }
  const Point v = facing_vector(f);
  const long long dot = static_cast<long long>(dx) * v.x + static_cast<long long>(dy) * v.y;
  if (dot < 0) {
    return false;
  }
  const long long len_d = static_cast<long long>(dx) * dx + static_cast<long long>(dy) * dy;
  const long long len_v = static_cast<long long>(v.x) * v.x + static_cast<long long>(v.y) * v.y;
  return 2 * dot * dot >= len_d * len_v;
}

// Полуширина строки dy дискретного диска радиуса r (через целочисленный корень).
[[nodiscard]] constexpr int circle_half_width(int r, int dy) noexcept {
  return static_cast<int>(cmath::isqrt(static_cast<std::uint64_t>(r * r + r - dy * dy)));
}

[[nodiscard]] constexpr Mask make_circle_mask(int r) noexcept {
  Mask m(r);
  for (int dy = -r; dy <= r; ++dy) {
    const int half = circle_half_width(r, dy);
    m.set_span(dy, -half, half);
  }
  return m;
}

struct RowSpan {
  int lo;
  int hi;  // пустой отрезок, если lo > hi
};

// Конус 90° выпуклый, диск выпуклый — их пересечение в каждой строке является
// непрерывным отрезком. Границы конуса по строке dy выводятся из условия
// in_sector90 аналитически, поэтому маска строится за O(R) операций вместо O(R^2).
[[nodiscard]] constexpr RowSpan sector_row_span(int dy, Facing f) noexcept {
  constexpr int kInf = kMaxVisionRadius + 1;
  constexpr RowSpan kEmpty{1, 0};
  const int ady = cmath::abs(dy);
  switch (f) {
    case Facing::East: return {ady, kInf};
    case Facing::West: return {-kInf, -ady};
    case Facing::North: return dy <= 0 ? RowSpan{dy, -dy} : kEmpty;
    case Facing::South: return dy >= 0 ? RowSpan{-dy, dy} : kEmpty;
    case Facing::NorthEast: return dy <= 0 ? RowSpan{0, kInf} : kEmpty;
    case Facing::NorthWest: return dy <= 0 ? RowSpan{-kInf, 0} : kEmpty;
    case Facing::SouthWest: return dy >= 0 ? RowSpan{-kInf, 0} : kEmpty;
    case Facing::SouthEast: return dy >= 0 ? RowSpan{0, kInf} : kEmpty;
  }
  return kEmpty;
}

[[nodiscard]] constexpr Mask make_sector_mask(int r, Facing f) noexcept {
  Mask m(r);
  for (int dy = -r; dy <= r; ++dy) {
    const int half = circle_half_width(r, dy);
    const RowSpan cone = sector_row_span(dy, f);
    const int lo = cone.lo > -half ? cone.lo : -half;
    const int hi = cone.hi < half ? cone.hi : half;
    if (lo <= hi) {
      m.set_span(dy, lo, hi);
    }
  }
  return m;
}

struct MaskLibrary {
  std::array<Mask, kMaxVisionRadius + 1> circle{};
  std::array<std::array<Mask, kFacingCount>, kMaxVisionRadius + 1> sector{};
};

consteval MaskLibrary build_mask_library() noexcept {
  MaskLibrary lib{};
  for (int r = 0; r <= kMaxVisionRadius; ++r) {
    const auto ri = static_cast<std::size_t>(r);
    lib.circle[ri] = make_circle_mask(r);
    for (int f = 0; f < kFacingCount; ++f) {
      lib.sector[ri][static_cast<std::size_t>(f)] = make_sector_mask(r, static_cast<Facing>(f));
    }
  }
  return lib;
}

// Вся библиотека масок — константа времени компиляции.
inline constexpr MaskLibrary kMaskLibrary = build_mask_library();

// Маска для радиуса, известного при компиляции.
template <int R>
  requires(R >= 0 && R <= kMaxVisionRadius)
inline constexpr Mask kCircleMask = make_circle_mask(R);

template <int R, Facing F>
  requires(R >= 0 && R <= kMaxVisionRadius)
inline constexpr Mask kSectorMask = make_sector_mask(R, F);  // NOLINT(modernize-avoid-c-style-cast)

[[nodiscard]] constexpr const Mask& mask_for(VisionShape shape, int radius,
                                             Facing facing) noexcept {
  const auto r = static_cast<std::size_t>(radius);
  return shape == VisionShape::Circle ? kMaskLibrary.circle[r]
                                      : kMaskLibrary.sector[r][static_cast<std::size_t>(facing)];
}

// ---- проверки инвариантов на этапе компиляции
consteval bool circle_spans_match_predicate() noexcept {
  for (int r = 0; r <= kMaxVisionRadius; ++r) {
    const Mask& m = kMaskLibrary.circle[static_cast<std::size_t>(r)];
    for (int dy = -r; dy <= r; ++dy) {
      for (int dx = -r; dx <= r; ++dx) {
        if (m.test(dx, dy) != in_circle(dx, dy, r)) {
          return false;
        }
      }
    }
  }
  return true;
}

static_assert(kMaskLibrary.circle[0].count() == 1);
static_assert(kMaskLibrary.circle[1].count() == 9);
static_assert(kMaskLibrary.circle[2].count() == 21);
static_assert(kCircleMask<8> == kMaskLibrary.circle[8]);
static_assert(kSectorMask<1, Facing::East>.count() == 4);
static_assert(kSectorMask<5, Facing::North>.test(0, -5) &&
              !kSectorMask<5, Facing::North>.test(0, 5));
// Аналитические отрезки секторов сверяются с исходным предикатом (для R = 9).
consteval bool sector_spans_match_predicate() noexcept {
  constexpr int r = 9;
  for (int f = 0; f < kFacingCount; ++f) {
    const Mask& m = kMaskLibrary.sector[r][static_cast<std::size_t>(f)];
    for (int dy = -r; dy <= r; ++dy) {
      for (int dx = -r; dx <= r; ++dx) {
        const bool expected = in_circle(dx, dy, r) && in_sector90(dx, dy, static_cast<Facing>(f));
        if (m.test(dx, dy) != expected) {
          return false;
        }
      }
    }
  }
  return true;
}

static_assert(circle_spans_match_predicate(), "isqrt-разметка должна совпадать с формулой круга");
static_assert(sector_spans_match_predicate(), "отрезки секторов должны совпадать с предикатом");

}  // namespace fow
