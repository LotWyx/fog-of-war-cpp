// Предвычисленное «дерево лучей» для линии видимости (constexpr-матрица).
//
// Клетки квадрата (2R+1)x(2R+1) упорядочены по кольцам Чебышёва. Для каждой
// клетки c на расстоянии d хранится родитель — точка отрезка «центр -> c» на
// расстоянии d-1 (с округлением). Луч к клетке — цепочка родителей до центра.
// Тогда видимость считается за один линейный проход:
//     lit[c] = pass[parent(c)],   pass[c] = lit[c] && !opaque(c)
// т.е. O((2R+1)^2) операций на источник вместо O(R^3) у наивной трассировки.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "fow/core/config.hpp"
#include "fow/core/constexpr_math.hpp"

namespace fow {

struct RayNode {
  std::int8_t dx = 0;
  std::int8_t dy = 0;
  std::uint16_t parent = 0;
};

inline constexpr std::size_t kRayNodeCount =
    static_cast<std::size_t>(kMaskSide) * static_cast<std::size_t>(kMaskSide);

struct RayTable {
  std::array<RayNode, kRayNodeCount> nodes{};
  // Клетки с расстоянием Чебышёва <= d занимают диапазон [0, ring_end[d]).
  std::array<std::uint16_t, kMaxVisionRadius + 1> ring_end{};
  // (dy + R) * side + (dx + R) -> индекс узла.
  std::array<std::uint16_t, kRayNodeCount> index_of{};
};

[[nodiscard]] constexpr Point ray_parent(int dx, int dy) noexcept {
  const int d = cmath::chebyshev(dx, dy);
  if (d == 0) {
    return {0, 0};
  }
  return {cmath::round_div(dx * (d - 1), d), cmath::round_div(dy * (d - 1), d)};
}

[[nodiscard]] constexpr std::size_t ray_cell(int dx, int dy) noexcept {
  return static_cast<std::size_t>(dy + kMaxVisionRadius) * static_cast<std::size_t>(kMaskSide) +
         static_cast<std::size_t>(dx + kMaxVisionRadius);
}

consteval RayTable build_ray_table() noexcept {
  RayTable t{};
  std::size_t n = 0;
  for (int d = 0; d <= kMaxVisionRadius; ++d) {
    for (int dy = -d; dy <= d; ++dy) {
      for (int dx = -d; dx <= d; ++dx) {
        if (cmath::chebyshev(dx, dy) != d) {
          continue;
        }
        t.nodes[n] = RayNode{static_cast<std::int8_t>(dx), static_cast<std::int8_t>(dy), 0};
        t.index_of[ray_cell(dx, dy)] = static_cast<std::uint16_t>(n);
        ++n;
      }
    }
    t.ring_end[static_cast<std::size_t>(d)] = static_cast<std::uint16_t>(n);
  }
  for (std::size_t i = 1; i < n; ++i) {
    const Point p = ray_parent(t.nodes[i].dx, t.nodes[i].dy);
    t.nodes[i].parent = t.index_of[ray_cell(p.x, p.y)];
  }
  return t;
}

inline constexpr RayTable kRayTable = build_ray_table();

consteval bool ray_table_is_valid() noexcept {
  for (std::size_t d = 0; d <= static_cast<std::size_t>(kMaxVisionRadius); ++d) {
    if (kRayTable.ring_end[d] != (2 * d + 1) * (2 * d + 1)) {
      return false;
    }
  }
  for (std::size_t i = 1; i < kRayNodeCount; ++i) {
    const RayNode& node = kRayTable.nodes[i];
    const RayNode& parent = kRayTable.nodes[node.parent];
    // Родитель всегда ближе к центру ровно на одно кольцо и обработан раньше.
    if (node.parent >= i ||
        cmath::chebyshev(parent.dx, parent.dy) + 1 != cmath::chebyshev(node.dx, node.dy)) {
      return false;
    }
  }
  return true;
}

static_assert(ray_table_is_valid(), "некорректное дерево лучей");
static_assert(ray_parent(4, 2) == Point{3, 2} && ray_parent(-3, 0) == Point{-2, 0});

}  // namespace fow
