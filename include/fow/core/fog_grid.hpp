// Сетка тумана войны: std::array<std::bitset<W*H>, K> — размеры известны
// на этапе компиляции. Для каждой из K команд хранятся два слоя:
//   visible  — что видно в текущем кадре;
//   explored — что когда-либо было увидено («исследованная» местность).
#pragma once

#include <array>
#include <bitset>
#include <cstddef>

#include "fow/core/concepts.hpp"
#include "fow/types.hpp"

namespace fow {

template <std::size_t W, std::size_t H, std::size_t K>
class FogGrid {
  static_assert(K >= 1, "нужна хотя бы одна команда");

 public:
  static constexpr std::size_t kWidth = W;
  static constexpr std::size_t kHeight = H;
  static constexpr std::size_t kLayers = K;
  static constexpr std::size_t kCells = W * H;
  using Layer = std::bitset<kCells>;
  using Layers = std::array<Layer, K>;

  [[nodiscard]] static constexpr bool in_bounds(int x, int y) noexcept {
    return x >= 0 && y >= 0 && x < static_cast<int>(W) && y < static_cast<int>(H);
  }
  [[nodiscard]] static constexpr std::size_t index(int x, int y) noexcept {
    return static_cast<std::size_t>(y) * W + static_cast<std::size_t>(x);
  }

  [[nodiscard]] Layer& visible(std::size_t team) noexcept { return visible_[team]; }
  [[nodiscard]] const Layer& visible(std::size_t team) const noexcept { return visible_[team]; }
  [[nodiscard]] Layer& explored(std::size_t team) noexcept { return explored_[team]; }
  [[nodiscard]] const Layer& explored(std::size_t team) const noexcept { return explored_[team]; }

  void set_visible(std::size_t team, int x, int y) noexcept { visible_[team].set(index(x, y)); }

  [[nodiscard]] bool is_visible(std::size_t team, int x, int y) const noexcept {
    return visible_[team][index(x, y)];
  }
  [[nodiscard]] bool is_explored(std::size_t team, int x, int y) const noexcept {
    return explored_[team][index(x, y)];
  }

  [[nodiscard]] CellState state(std::size_t team, int x, int y) const noexcept {
    const std::size_t i = index(x, y);
    if (visible_[team][i]) {
      return CellState::Visible;
    }
    return explored_[team][i] ? CellState::Explored : CellState::Unexplored;
  }

  // Перенести текущую видимость в «исследованное».
  void commit_explored() noexcept {
    for (std::size_t k = 0; k < K; ++k) {
      explored_[k] |= visible_[k];
    }
  }

  void clear_visible() noexcept {
    for (Layer& layer : visible_) {
      layer.reset();
    }
  }

  void reset() noexcept {
    clear_visible();
    for (Layer& layer : explored_) {
      layer.reset();
    }
  }

 private:
  Layers visible_{};
  Layers explored_{};
};

static_assert(BitLayer<FogGrid<8, 8, 1>::Layer>);
static_assert(sizeof(FogGrid<256, 256, 4>) == 2 * 4 * 256 * 256 / 8,
              "сетка должна быть плотно упакована: 1 бит на клетку");

}  // namespace fow
