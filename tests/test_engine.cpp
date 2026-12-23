// Движок: команды, кэш статических объектов, параллельный расчёт.
#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "fow/core/fog_engine.hpp"
#include "fow/core/reference.hpp"

namespace {

using Engine = fow::FogEngine<64, 64, 4>;

std::unique_ptr<Engine> make_engine(std::size_t teams = 2, bool cache = true,
                                    fow::my_shared_ptr<fow::TaskPool> pool = {}) {
  Engine::Options opt;
  opt.teams = teams;
  opt.use_static_cache = cache;
  opt.parallel_threshold = 4;
  return std::make_unique<Engine>(opt, std::move(pool));
}

fow::CellState state(const Engine& e, fow::TeamId team, int x, int y) {
  return e.cell_state(team, {x, y}).value();
}

Engine::Layer explored(const Engine& e, fow::TeamId team) {
  return e.read([team](const Engine::Frame& f) { return f.grid.explored(team); });
}

}  // namespace

TEST(Engine, SpawnUpdateAndQuery) {
  auto e = make_engine();
  auto id = e->spawn_unit({0, {10, 10}, 4});
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(state(*e, 0, 12, 10), fow::CellState::Unexplored);  // до update ничего не видно
  const auto st = e->update();
  EXPECT_EQ(st.frame, 1U);
  EXPECT_EQ(st.dynamic_sources, 1U);
  EXPECT_EQ(state(*e, 0, 12, 10), fow::CellState::Visible);
  EXPECT_EQ(state(*e, 1, 12, 10), fow::CellState::Unexplored);  // чужая команда не видит
  EXPECT_EQ(e->visible_count(0), fow::kMaskLibrary.circle[4].count());

  // Кадр содержит снимок источников для рендера.
  static_cast<void>(e->place_static({1, {9, 9}, 2}));
  e->update();
  const auto summary = e->read([](const Engine::Frame& f) {
    std::size_t statics = 0;
    for (const auto& s : f.sources) {
      statics += s.is_static ? 1 : 0;
    }
    return std::pair{f.sources.size(), statics};
  });
  EXPECT_EQ(summary.first, 2U);
  EXPECT_EQ(summary.second, 1U);
  EXPECT_EQ(e->frame_number(), 2U);
  EXPECT_EQ(e->terrain_at({0, 0}), fow::TerrainType::Grass);
}

TEST(Engine, MovingLeavesExploredTrail) {
  auto e = make_engine();
  const auto id = *e->spawn_unit({0, {10, 10}, 3});
  e->update();
  ASSERT_TRUE(e->move_unit(id, {40, 40}, fow::Facing::West).has_value());
  e->update();
  EXPECT_EQ(state(*e, 0, 10, 10), fow::CellState::Explored);
  EXPECT_EQ(state(*e, 0, 40, 40), fow::CellState::Visible);
  EXPECT_EQ(e->explored_count(0), 2 * fow::kMaskLibrary.circle[3].count());
  const auto src = e->find_source(id);
  ASSERT_TRUE(src.has_value());
  EXPECT_EQ(src->pos, (fow::Point{40, 40}));
  EXPECT_EQ(src->facing, fow::Facing::West);
}

TEST(Engine, ValidationErrors) {
  auto e = make_engine(2);
  EXPECT_EQ(e->spawn_unit({2, {1, 1}, 3}).error().code, fow::ErrorCode::InvalidTeam);
  EXPECT_EQ(e->spawn_unit({0, {64, 1}, 3}).error().code, fow::ErrorCode::OutOfBounds);
  EXPECT_EQ(e->spawn_unit({0, {1, 1}, 17}).error().code, fow::ErrorCode::InvalidRadius);
  EXPECT_EQ(e->spawn_unit({0, {1, 1}, -1}).error().code, fow::ErrorCode::InvalidRadius);
  EXPECT_EQ(e->place_static({5, {1, 1}, 3}).error().code, fow::ErrorCode::InvalidTeam);
  EXPECT_EQ(e->move_unit(999, {1, 1}).error().code, fow::ErrorCode::UnknownEntity);
  EXPECT_EQ(e->remove(999).error().code, fow::ErrorCode::UnknownEntity);
  EXPECT_EQ(e->set_terrain({-1, 0}, fow::TerrainType::Wall).error().code,
            fow::ErrorCode::OutOfBounds);
  EXPECT_EQ(e->cell_state(3, {0, 0}).error().code, fow::ErrorCode::InvalidTeam);
  EXPECT_EQ(e->cell_state(0, {0, 99}).error().code, fow::ErrorCode::OutOfBounds);
  const auto id = *e->spawn_unit({0, {5, 5}, 3});
  EXPECT_EQ(e->move_unit(id, {-3, 0}).error().code, fow::ErrorCode::OutOfBounds);
}

TEST(Engine, RemoveKeepsOtherUnitsConsistent) {
  auto e = make_engine();
  std::vector<fow::EntityId> ids;
  for (int i = 0; i < 10; ++i) {
    ids.push_back(*e->spawn_unit({0, {i * 6, 5}, 1}));
  }
  // Удаление из середины: последний юнит переезжает на освободившееся место.
  ASSERT_TRUE(e->remove(ids[3]).has_value());
  ASSERT_TRUE(e->remove(ids[0]).has_value());
  EXPECT_FALSE(e->find_source(ids[3]).has_value());
  for (const std::size_t i : {1U, 2U, 4U, 9U}) {
    ASSERT_TRUE(e->move_unit(ids[i], {static_cast<int>(i), 50}).has_value()) << i;
    EXPECT_EQ(e->find_source(ids[i])->pos, (fow::Point{static_cast<int>(i), 50}));
  }
  EXPECT_EQ(e->update().dynamic_sources, 8U);
}

TEST(Engine, StaticSourcesAreCachedAndInvalidatedLocally) {
  auto e = make_engine();
  const auto near = *e->place_static({0, {10, 10}, 6});
  static_cast<void>(*e->place_static({0, {50, 50}, 6}));
  static_cast<void>(*e->place_static({1, {30, 30}, 6}));

  EXPECT_EQ(e->update().static_recomputed, 3U);  // первый кадр — расчёт всех
  EXPECT_EQ(e->update().static_recomputed, 0U);  // дальше — только кэш
  EXPECT_EQ(e->update().static_sources, 3U);
  EXPECT_EQ(state(*e, 0, 12, 10), fow::CellState::Visible);

  // Стена рядом с первым зданием: пересчитывается только оно.
  ASSERT_TRUE(e->set_terrain({12, 10}, fow::TerrainType::Wall).has_value());
  EXPECT_EQ(e->update().static_recomputed, 1U);
  EXPECT_EQ(state(*e, 0, 12, 10), fow::CellState::Visible);   // стена видна
  EXPECT_EQ(state(*e, 0, 14, 10), fow::CellState::Explored);  // за ней — уже нет

  // Смена непрозрачного на непрозрачное не сбрасывает кэш.
  ASSERT_TRUE(e->set_terrain({12, 10}, fow::TerrainType::Rock).has_value());
  EXPECT_EQ(e->update().static_recomputed, 0U);

  // Удаление здания — перестройка объединения без пересчёта лучей.
  ASSERT_TRUE(e->remove(near).has_value());
  const auto st = e->update();
  EXPECT_EQ(st.static_recomputed, 0U);
  EXPECT_EQ(st.static_sources, 2U);
  EXPECT_EQ(state(*e, 0, 10, 10), fow::CellState::Explored);
}

TEST(Engine, CacheOnAndOffGiveIdenticalFog) {
  auto cached = make_engine(2, true);
  auto uncached = make_engine(2, false);
  for (auto* e : {cached.get(), uncached.get()}) {
    e->generate_terrain(77);
    fow::SplitMix64 rng(5);
    for (int i = 0; i < 12; ++i) {
      static_cast<void>(e->place_static(
          {static_cast<fow::TeamId>(i % 2), {rng.uniform(0, 63), rng.uniform(0, 63)}, 8}));
      static_cast<void>(e->spawn_unit(
          {static_cast<fow::TeamId>(i % 2), {rng.uniform(0, 63), rng.uniform(0, 63)}, 5}));
    }
  }
  for (int frame = 0; frame < 5; ++frame) {
    const auto a = cached->update();
    const auto b = uncached->update();
    EXPECT_EQ(b.static_recomputed, 12U);
    if (frame > 0) {
      EXPECT_EQ(a.static_recomputed, 0U);
    }
    for (fow::TeamId t = 0; t < 2; ++t) {
      EXPECT_EQ(explored(*cached, t), explored(*uncached, t));
      cached->read([&](const Engine::Frame& fa) {
        uncached->read(
            [&](const Engine::Frame& fb) { EXPECT_EQ(fa.grid.visible(t), fb.grid.visible(t)); });
      });
    }
  }
}

TEST(Engine, ParallelResultEqualsSerial) {
  auto pool = fow::make_my_shared<fow::TaskPool>(4U);
  auto serial = make_engine(4, true);
  auto parallel = make_engine(4, true, pool);
  fow::SplitMix64 rng(99);
  for (auto* e : {serial.get(), parallel.get()}) {
    e->generate_terrain(3);
  }
  for (int i = 0; i < 200; ++i) {
    const fow::UnitDesc d{static_cast<fow::TeamId>(i % 4),
                          {rng.uniform(0, 63), rng.uniform(0, 63)},
                          rng.uniform(1, 12),
                          i % 2 == 0 ? fow::VisionShape::Circle : fow::VisionShape::Sector90,
                          static_cast<fow::Facing>(i % 8)};
    static_cast<void>(serial->spawn_unit(d));
    static_cast<void>(parallel->spawn_unit(d));
  }
  const auto ss = serial->update();
  const auto ps = parallel->update();
  EXPECT_EQ(ss.threads_used, 1U);
  EXPECT_GT(ps.threads_used, 1U);
  for (fow::TeamId t = 0; t < 4; ++t) {
    EXPECT_EQ(serial->visible_count(t), parallel->visible_count(t));
    EXPECT_EQ(explored(*serial, t), explored(*parallel, t));
  }
}

TEST(Engine, MatchesReferenceUnionOfSources) {
  auto e = make_engine(1);
  e->generate_terrain(11);
  // Генерация детерминирована: независимая копия карты для эталона.
  auto terrain = std::make_unique<Engine::Terrain>();
  terrain->generate(11);
  e->with_terrain(
      [&](const Engine::Terrain& t) { EXPECT_EQ(t.opaque_layer(), terrain->opaque_layer()); });

  fow::SplitMix64 rng(2);
  Engine::Layer expected;
  for (int i = 0; i < 15; ++i) {
    const fow::Point p{rng.uniform(0, 63), rng.uniform(0, 63)};
    const int r = rng.uniform(2, 10);
    fow::reference::cast_vision(*terrain, p, r, fow::VisionShape::Circle, fow::Facing::East,
                                expected);
    static_cast<void>(e->spawn_unit({0, p, r}));
  }
  e->update();
  EXPECT_EQ(explored(*e, 0), expected);
}
