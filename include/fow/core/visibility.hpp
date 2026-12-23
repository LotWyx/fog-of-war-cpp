// Алгоритм обновления видимости: маска формы (constexpr) + линия видимости
// по предвычисленному дереву лучей (constexpr) + препятствия (runtime).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "fow/core/concepts.hpp"
#include "fow/core/masks.hpp"
#include "fow/core/ray_table.hpp"
#include "fow/detail/macros.hpp"

namespace fow {

// Отметить в out все клетки, видимые из origin с данной маской.
// Возвращает число отмеченных клеток (с учётом обрезки по краям карты).
template <Occluder O, BitLayer L, VisibilityMask M>
std::size_t cast_vision(const O& occluder, Point origin, const M& mask, L& out) {
  const int w = occluder.width();
  const int h = occluder.height();
  FOW_ASSERT(out.size() == static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  FOW_ASSERT(mask.radius() >= 0 && mask.radius() <= kMaxVisionRadius);
  if (origin.x < 0 || origin.y < 0 || origin.x >= w || origin.y >= h) {
    return 0;
  }

  // pass[i] — свет проходит через узел i дальше (узел освещён и прозрачен).
  std::array<std::uint8_t, kRayNodeCount> pass;  // NOLINT(cppcoreguidelines-pro-type-member-init)
  pass[0] = 1;                                   // клетка наблюдателя никогда не блокирует обзор
  out.set(static_cast<std::size_t>(origin.y) * static_cast<std::size_t>(w) +
          static_cast<std::size_t>(origin.x));
  std::size_t marked = 1;

  const std::size_t end = kRayTable.ring_end[static_cast<std::size_t>(mask.radius())];
  for (std::size_t i = 1; i < end; ++i) {
    const RayNode& node = kRayTable.nodes[i];
    if (pass[node.parent] == 0) {
      pass[i] = 0;
      continue;
    }
    const int x = origin.x + node.dx;
    const int y = origin.y + node.dy;
    pass[i] = occluder.is_opaque(x, y) ? 0 : 1;
    // Непрозрачная клетка сама видна (стену видно), но закрывает то, что за ней.
    if (mask.test(node.dx, node.dy) && x >= 0 && y >= 0 && x < w && y < h) {
      out.set(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
              static_cast<std::size_t>(x));
      ++marked;
    }
  }
  return marked;
}

template <Occluder O, BitLayer L, VisionSource S>
std::size_t cast_vision(const O& occluder, const S& source, L& out) {
  return cast_vision(occluder, source.position(),
                     mask_for(source.shape(), source.radius(), source.facing()), out);
}

}  // namespace fow
