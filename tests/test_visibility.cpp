// Алгоритм видимости с препятствиями: сравнение с наивной эталонной
// трассировкой лучей на случайных картах + ручные сценарии.
#include <gtest/gtest.h>

#include <bitset>
#include <memory>

#include "fow/core/reference.hpp"
#include "fow/core/terrain.hpp"
#include "fow/core/visibility.hpp"

namespace {

using Map = fow::TerrainMap<48, 48>;
using Layer = Map::Layer;

std::unique_ptr<Map> open_map() {
  auto map = std::make_unique<Map>();
  map->fill(fow::TerrainType::Grass);
  return map;
}

}  // namespace

TEST(Visibility, WallIsVisibleButBlocksCellsBehindIt) {
  auto map = open_map();
  for (int y = 10; y <= 30; ++y) {
    map->set(25, y, fow::TerrainType::Wall);
  }
  Layer layer;
  fow::cast_vision(*map, fow::Point{20, 20}, fow::mask_for(fow::VisionShape::Circle, 10, {}),
                   layer);
  EXPECT_TRUE(layer[Map::index(24, 20)]);   // перед стеной
  EXPECT_TRUE(layer[Map::index(25, 20)]);   // сама стена
  EXPECT_FALSE(layer[Map::index(26, 20)]);  // за стеной
  EXPECT_FALSE(layer[Map::index(29, 20)]);
  EXPECT_TRUE(layer[Map::index(15, 20)]);  // в противоположную сторону — свободно
}

TEST(Visibility, ForestBlocksButWaterDoesNot) {
  auto map = open_map();
  map->set(22, 20, fow::TerrainType::Water);
  map->set(20, 22, fow::TerrainType::Forest);
  Layer layer;
  fow::cast_vision(*map, fow::Point{20, 20}, fow::mask_for(fow::VisionShape::Circle, 6, {}), layer);
  EXPECT_TRUE(layer[Map::index(24, 20)]);   // через воду видно
  EXPECT_TRUE(layer[Map::index(20, 22)]);   // лес виден
  EXPECT_FALSE(layer[Map::index(20, 24)]);  // за лесом — нет
}

TEST(Visibility, ObserverInsideForestStillSees) {
  auto map = open_map();
  map->set(10, 10, fow::TerrainType::Forest);
  Layer layer;
  fow::cast_vision(*map, fow::Point{10, 10}, fow::mask_for(fow::VisionShape::Circle, 3, {}), layer);
  EXPECT_TRUE(layer[Map::index(13, 10)]);
}

TEST(Visibility, ClippedAtMapEdges) {
  auto map = open_map();
  Layer layer;
  const std::size_t marked = fow::cast_vision(
      *map, fow::Point{0, 0}, fow::mask_for(fow::VisionShape::Circle, 5, {}), layer);
  EXPECT_EQ(marked, layer.count());
  // Видна только четверть круга (включая оси).
  std::size_t quarter = 0;
  for (int dy = 0; dy <= 5; ++dy) {
    for (int dx = 0; dx <= 5; ++dx) {
      quarter += fow::in_circle(dx, dy, 5) ? 1 : 0;
    }
  }
  EXPECT_EQ(marked, quarter);
}

TEST(Visibility, RandomMapsMatchNaiveRaycasting) {
  auto map = std::make_unique<Map>();
  for (std::uint64_t seed = 1; seed <= 5; ++seed) {
    map->generate(seed);
    fow::SplitMix64 rng(seed * 31 + 1);
    for (int trial = 0; trial < 60; ++trial) {
      const fow::Point origin{rng.uniform(0, 47), rng.uniform(0, 47)};
      const int r = rng.uniform(0, fow::kMaxVisionRadius);
      const auto shape =
          rng.uniform(0, 1) == 0 ? fow::VisionShape::Circle : fow::VisionShape::Sector90;
      const auto facing = static_cast<fow::Facing>(rng.uniform(0, 7));

      Layer fast;
      Layer slow;
      const auto n_fast = fow::cast_vision(*map, origin, fow::mask_for(shape, r, facing), fast);
      const auto n_slow = fow::reference::cast_vision(*map, origin, r, shape, facing, slow);
      ASSERT_EQ(fast, slow) << "seed=" << seed << " origin=(" << origin.x << "," << origin.y
                            << ") r=" << r;
      EXPECT_EQ(n_fast, n_slow);
    }
  }
}
