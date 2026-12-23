// Карта местности фиксированного размера W x H (известен при компиляции).
#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>

#include "fow/core/concepts.hpp"
#include "fow/core/config.hpp"

namespace fow {

// Детерминированный ГПСЧ (SplitMix64) — одинаковые карты на всех платформах.
class SplitMix64 {
 public:
  constexpr explicit SplitMix64(std::uint64_t seed) noexcept : state_(seed) {}

  constexpr std::uint64_t next() noexcept {
    std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
  }

  // Равномерное число в [lo, hi].
  constexpr int uniform(int lo, int hi) noexcept {
    const auto span = static_cast<std::uint64_t>(hi - lo + 1);
    return lo + static_cast<int>(next() % span);
  }

 private:
  std::uint64_t state_;
};

template <std::size_t W, std::size_t H>
class TerrainMap {
  static_assert(W > 0 && H > 0, "карта не может быть пустой");
  static_assert(W <= 4096 && H <= 4096, "координаты должны помещаться в int");

 public:
  static constexpr std::size_t kCells = W * H;
  using Layer = std::bitset<kCells>;

  [[nodiscard]] constexpr int width() const noexcept { return static_cast<int>(W); }
  [[nodiscard]] constexpr int height() const noexcept { return static_cast<int>(H); }

  [[nodiscard]] static constexpr bool in_bounds(int x, int y) noexcept {
    return x >= 0 && y >= 0 && x < static_cast<int>(W) && y < static_cast<int>(H);
  }

  [[nodiscard]] static constexpr std::size_t index(int x, int y) noexcept {
    return static_cast<std::size_t>(y) * W + static_cast<std::size_t>(x);
  }

  // За пределами карты всё непрозрачно — луч обрывается на краю.
  [[nodiscard]] bool is_opaque(int x, int y) const noexcept {
    return !in_bounds(x, y) || opaque_[index(x, y)];
  }

  [[nodiscard]] TerrainType at(int x, int y) const noexcept { return cells_[index(x, y)]; }

  void set(int x, int y, TerrainType type) noexcept {
    const std::size_t i = index(x, y);
    cells_[i] = type;
    opaque_[i] = fow::is_opaque(type);
  }

  void fill(TerrainType type) noexcept {
    cells_.fill(type);
    if (fow::is_opaque(type)) {
      opaque_.set();
    } else {
      opaque_.reset();
    }
  }

  [[nodiscard]] const Layer& opaque_layer() const noexcept { return opaque_; }

  // Процедурная генерация: озёра, леса, скалы, стены и дороги.
  void generate(std::uint64_t seed) noexcept {
    fill(TerrainType::Grass);
    SplitMix64 rng(seed);
    const int area = static_cast<int>(W * H);
    const int blobs = area / 700 + 4;
    for (int i = 0; i < blobs; ++i) {
      const int roll = rng.uniform(0, 9);
      const TerrainType type = roll < 5   ? TerrainType::Forest
                               : roll < 7 ? TerrainType::Rock
                                          : TerrainType::Water;
      blob(rng, type, rng.uniform(2, 6));
    }
    const int walls = area / 4000 + 2;
    for (int i = 0; i < walls; ++i) {
      wall(rng);
    }
    road(rng, true);
    road(rng, false);
  }

 private:
  void blob(SplitMix64& rng, TerrainType type, int radius) noexcept {
    const int cx = rng.uniform(0, width() - 1);
    const int cy = rng.uniform(0, height() - 1);
    for (int dy = -radius; dy <= radius; ++dy) {
      for (int dx = -radius; dx <= radius; ++dx) {
        const int jitter = rng.uniform(0, radius);
        if (dx * dx + dy * dy <= radius * radius - jitter && in_bounds(cx + dx, cy + dy)) {
          set(cx + dx, cy + dy, type);
        }
      }
    }
  }

  void wall(SplitMix64& rng) noexcept {
    const int len = rng.uniform(6, 24);
    const bool horizontal = rng.uniform(0, 1) == 0;
    int x = rng.uniform(0, width() - 1);
    int y = rng.uniform(0, height() - 1);
    for (int i = 0; i < len && in_bounds(x, y); ++i) {
      // Оставляем проходы («двери») в стене.
      if (i % 9 != 4) {
        set(x, y, TerrainType::Wall);
      }
      (horizontal ? x : y) += 1;
    }
  }

  void road(SplitMix64& rng, bool horizontal) noexcept {
    int pos = rng.uniform(height() / 4, (3 * height()) / 4);
    const int limit = horizontal ? width() : height();
    for (int i = 0; i < limit; ++i) {
      const int x = horizontal ? i : pos;
      const int y = horizontal ? pos : i;
      if (in_bounds(x, y)) {
        set(x, y, TerrainType::Road);
      }
      if (rng.uniform(0, 7) == 0) {
        pos += rng.uniform(-1, 1);
      }
    }
  }

  std::array<TerrainType, kCells> cells_{};
  Layer opaque_{};
};

static_assert(Occluder<TerrainMap<16, 16>>);

}  // namespace fow
