// Эталонные (медленные, независимые) реализации для unit-тестов и бенчмарков:
//   * маски — обход в ширину (BFS) по 8-связной сетке с геометрией в double
//     (std::hypot / std::atan2), без использования constexpr-кода;
//   * линия видимости — пошаговое построение луча для каждой клетки отдельно.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <queue>
#include <vector>

#include "fow/core/concepts.hpp"
#include "fow/core/config.hpp"
#include "fow/types.hpp"

namespace fow::reference {

[[nodiscard]] inline bool in_shape(int dx, int dy, int radius, VisionShape shape, Facing facing) {
  if (dx == 0 && dy == 0) {
    return true;
  }
  if (std::hypot(static_cast<double>(dx), static_cast<double>(dy)) >= radius + 0.5) {
    return false;
  }
  if (shape == VisionShape::Circle) {
    return true;
  }
  const double dir = static_cast<double>(static_cast<int>(facing)) * (std::numbers::pi / 4.0);
  // Ось Y вниз: угол направления «вверх» = +90°, поэтому берём -dy.
  double diff = std::atan2(static_cast<double>(-dy), static_cast<double>(dx)) - dir;
  while (diff > std::numbers::pi) {
    diff -= 2.0 * std::numbers::pi;
  }
  while (diff < -std::numbers::pi) {
    diff += 2.0 * std::numbers::pi;
  }
  return std::abs(diff) <= std::numbers::pi / 4.0 + 1e-9;
}

// Маска как вектор (2R+1)^2 флагов, построенная BFS-заливкой от центра.
[[nodiscard]] inline std::vector<bool> bfs_mask(int radius, VisionShape shape, Facing facing) {
  const int side = 2 * radius + 1;
  std::vector<bool> mask(static_cast<std::size_t>(side * side), false);
  const auto at = [&](int dx, int dy) {
    return static_cast<std::size_t>((dy + radius) * side + (dx + radius));
  };
  std::queue<Point> frontier;
  frontier.push({0, 0});
  mask[at(0, 0)] = true;
  while (!frontier.empty()) {
    const Point p = frontier.front();
    frontier.pop();
    for (int ny = -1; ny <= 1; ++ny) {
      for (int nx = -1; nx <= 1; ++nx) {
        const int dx = p.x + nx;
        const int dy = p.y + ny;
        if ((nx == 0 && ny == 0) || std::abs(dx) > radius || std::abs(dy) > radius) {
          continue;
        }
        if (!mask[at(dx, dy)] && in_shape(dx, dy, radius, shape, facing)) {
          mask[at(dx, dy)] = true;
          frontier.push({dx, dy});
        }
      }
    }
  }
  return mask;
}

// Наивная проверка: строим луч к цели шаг за шагом (double + std::lround).
template <Occluder O>
[[nodiscard]] bool line_of_sight(const O& occluder, Point origin, Point target) {
  int dx = target.x - origin.x;
  int dy = target.y - origin.y;
  while (true) {
    const int d = std::max(std::abs(dx), std::abs(dy));
    if (d <= 1) {
      return true;
    }
    const double k = static_cast<double>(d - 1) / static_cast<double>(d);
    dx = static_cast<int>(std::lround(dx * k));
    dy = static_cast<int>(std::lround(dy * k));
    if (occluder.is_opaque(origin.x + dx, origin.y + dy)) {
      return false;
    }
  }
}

template <Occluder O, BitLayer L>
std::size_t cast_vision(const O& occluder, Point origin, int radius, VisionShape shape,
                        Facing facing, L& out) {
  std::size_t marked = 0;
  for (int dy = -radius; dy <= radius; ++dy) {
    for (int dx = -radius; dx <= radius; ++dx) {
      const int x = origin.x + dx;
      const int y = origin.y + dy;
      if (x < 0 || y < 0 || x >= occluder.width() || y >= occluder.height()) {
        continue;
      }
      if (in_shape(dx, dy, radius, shape, facing) && line_of_sight(occluder, origin, {x, y})) {
        out.set(static_cast<std::size_t>(y) * static_cast<std::size_t>(occluder.width()) +
                static_cast<std::size_t>(x));
        ++marked;
      }
    }
  }
  return marked;
}

}  // namespace fow::reference
