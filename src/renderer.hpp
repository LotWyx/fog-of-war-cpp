// Визуализация кадра в изображение: местность + юниты/здания + слой тумана.
// Внутренний заголовок библиотеки (не устанавливается).
#pragma once

#include <algorithm>
#include <cstddef>

#include "fow/concurrency/task_pool.hpp"
#include "fow/core/config.hpp"
#include "fow/core/fog_engine.hpp"
#include "fow/image/image.hpp"
#include "fow/image/image_processor.hpp"
#include "fow/types.hpp"

namespace fow::detail {

inline constexpr Rgba kFogUnexplored{6, 6, 10, 255};
inline constexpr Rgba kFogExplored{12, 14, 24, 150};
inline constexpr Rgba kTransparent{0, 0, 0, 0};

template <typename Engine>
Image render_frame(const Engine& engine, TeamId team, const RenderOptions& opt, TaskPool& pool) {
  constexpr int kW = Engine::kWidth;
  constexpr int kH = Engine::kHeight;
  const int s = std::max(1, opt.scale);
  Image img(static_cast<std::size_t>(kW * s), static_cast<std::size_t>(kH * s));

  // 1. Местность.
  engine.with_terrain([&](const auto& terrain) {
    for (int y = 0; y < kH; ++y) {
      for (int x = 0; x < kW; ++x) {
        Rgba c = to_rgba(terrain_spec(terrain.at(x, y)).color);
        if (((x + y) & 1) != 0) {  // лёгкая «шахматка» для фактуры
          c.r = static_cast<std::uint8_t>(c.r * 15 / 16);
          c.g = static_cast<std::uint8_t>(c.g * 15 / 16);
          c.b = static_cast<std::uint8_t>(c.b * 15 / 16);
        }
        img.fill_rect(static_cast<long>(x) * s, static_cast<long>(y) * s, s, s, c);
      }
    }
  });

  // 2. Объекты и туман — из одного согласованного кадра (shared_lock).
  engine.read([&](const auto& frame) {
    const auto& grid = frame.grid;
    if (opt.show_units) {
      for (const SourceView& src : frame.sources) {
        const bool own = src.team == team;
        const Rgba color = to_rgba(kTeamColors[src.team % kMaxTeams]);
        const long px = static_cast<long>(src.pos.x) * s;
        const long py = static_cast<long>(src.pos.y) * s;
        if (src.is_static) {
          if (own || grid.is_explored(team, src.pos.x, src.pos.y)) {
            img.fill_rect(px - s, py - s, 3L * s, 3L * s, Rgba{20, 20, 20, 255});
            img.fill_rect(px - s + 1, py - s + 1, 3L * s - 2, 3L * s - 2, color);
          }
        } else if (own || grid.is_visible(team, src.pos.x, src.pos.y)) {
          const long size = std::max(2, s + s / 2);
          img.fill_rect(px + s / 2 - size / 2, py + s / 2 - size / 2, size, size,
                        Rgba{0, 0, 0, 255});
          img.fill_rect(px + s / 2 - size / 2 + 1, py + s / 2 - size / 2 + 1, size - 2, size - 2,
                        color);
        }
      }
    }
    if (opt.show_fog) {
      Image fog(img.width(), img.height(), kTransparent);
      for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
          const CellState st = grid.state(team, x, y);
          if (st != CellState::Visible) {
            fog.fill_rect(static_cast<long>(x) * s, static_cast<long>(y) * s, s, s,
                          st == CellState::Explored ? kFogExplored : kFogUnexplored);
          }
        }
      }
      // Слой тумана накладывается на полноцветный кадр параллельно по строкам.
      static_cast<void>(imaging::overlay(img, fog, 0, 0, 1.0F, pool));
    }
  });

  return img;
}

}  // namespace fow::detail
