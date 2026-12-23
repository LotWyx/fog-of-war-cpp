// Публичный API (PIMPL): std::expected, std::optional, команды std::variant.
#include <gtest/gtest.h>

#include <filesystem>
#include <type_traits>

#include "fow/fog_of_war.hpp"
#include "fow/image/image.hpp"

namespace {

fow::FogOfWar make_world(int teams = 2, std::uint64_t seed = 0) {
  fow::FogOfWar::Config cfg;
  cfg.teams = teams;
  cfg.threads = 2;
  cfg.terrain_seed = seed;
  auto world = fow::FogOfWar::create(cfg);
  EXPECT_TRUE(world.has_value());
  return std::move(*world);
}

}  // namespace

// PIMPL: объект — один указатель, перемещаем, но не копируем.
static_assert(sizeof(fow::FogOfWar) == sizeof(void*));
static_assert(std::is_nothrow_move_constructible_v<fow::FogOfWar>);
static_assert(!std::is_copy_constructible_v<fow::FogOfWar>);

TEST(Api, CreateValidatesConfig) {
  fow::FogOfWar::Config cfg;
  cfg.teams = 0;
  EXPECT_EQ(fow::FogOfWar::create(cfg).error().code, fow::ErrorCode::InvalidTeam);
  cfg.teams = 5;
  EXPECT_EQ(fow::FogOfWar::create(cfg).error().code, fow::ErrorCode::InvalidTeam);
  const auto world = fow::FogOfWar::create();
  ASSERT_TRUE(world.has_value());
  EXPECT_EQ(world->width(), 256);
  EXPECT_EQ(world->height(), 256);
  EXPECT_EQ(world->teams(), 2);
}

TEST(Api, CommandsViaVariant) {
  auto world = make_world();
  const auto spawned = world.apply(fow::SpawnUnit{{0, {10, 10}, 5}});
  ASSERT_TRUE(spawned.has_value());
  ASSERT_TRUE(spawned->has_value());
  const fow::EntityId id = **spawned;

  const auto tower = world.apply(fow::PlaceStatic{{1, {50, 50}, 6}});
  ASSERT_TRUE(tower && tower->has_value());

  const auto moved = world.apply(fow::MoveUnit{id, {20, 20}, fow::Facing::North});
  ASSERT_TRUE(moved.has_value());
  EXPECT_FALSE(moved->has_value());  // команда без создаваемого объекта
  EXPECT_EQ(world.position_of(id), (fow::Point{20, 20}));

  ASSERT_TRUE(world.apply(fow::SetTerrain{{21, 20}, fow::TerrainType::Wall}).has_value());
  EXPECT_EQ(world.terrain({21, 20}).value(), fow::TerrainType::Wall);

  ASSERT_TRUE(world.apply(fow::RemoveEntity{id}).has_value());
  EXPECT_FALSE(world.position_of(id).has_value());
  EXPECT_EQ(world.apply(fow::RemoveEntity{id}).error().code, fow::ErrorCode::UnknownEntity);
}

TEST(Api, QueriesAndErrors) {
  auto world = make_world();
  ASSERT_TRUE(world.spawn_unit({0, {10, 10}, 5}).has_value());
  ASSERT_TRUE(world.place_static({1, {50, 50}, 6}).has_value());
  EXPECT_EQ(world.cell_state(0, {12, 10}).value(), fow::CellState::Unexplored);  // до update
  world.update();
  EXPECT_TRUE(world.is_visible(0, {12, 10}).value());
  EXPECT_FALSE(world.is_visible(1, {12, 10}).value());  // чужая команда не видит
  EXPECT_EQ(world.cell_state(1, {50, 50}).value(), fow::CellState::Visible);
  EXPECT_EQ(world.visible_count(0), world.explored_count(0));
  EXPECT_EQ(world.frame(), 1U);
  EXPECT_EQ(world.stats().dynamic_sources, 1U);
  EXPECT_EQ(world.stats().static_sources, 1U);

  EXPECT_EQ(world.spawn_unit({7, {0, 0}, 1}).error().code, fow::ErrorCode::InvalidTeam);
  EXPECT_EQ(world.terrain({-1, 0}).error().code, fow::ErrorCode::OutOfBounds);
  EXPECT_EQ(world.cell_state(0, {999, 0}).error().code, fow::ErrorCode::OutOfBounds);
}

TEST(Api, RenderBmp) {
  auto world = make_world(2, 9);
  static_cast<void>(world.spawn_unit({0, {32, 32}, 10}));
  static_cast<void>(world.place_static({0, {10, 10}, 6}));
  static_cast<void>(world.spawn_unit({1, {33, 33}, 3}));  // виден команде 0
  world.update();

  const auto path = std::filesystem::temp_directory_path() / "fow_api_frame.bmp";
  fow::RenderOptions opt;
  opt.scale = 3;
  ASSERT_TRUE(world.render_bmp(path, 0, opt).has_value());
  const auto img = fow::Image::load_bmp(path);
  ASSERT_TRUE(img.has_value());
  EXPECT_EQ(img->width(), 256U * 3U);
  // Неисследованный угол почти чёрный, центр обзора — нет.
  EXPECT_LT(img->at(img->width() - 5, img->height() - 5).g, 20);
  EXPECT_GT(img->at(32 * 3 + 12, 32 * 3).g, 60);

  EXPECT_EQ(world.render_bmp(path, 3, opt).error().code, fow::ErrorCode::InvalidTeam);
  opt.scale = 0;
  EXPECT_EQ(world.render_bmp(path, 0, opt).error().code, fow::ErrorCode::InvalidArgument);
  EXPECT_EQ(world.render_bmp("/nonexistent-dir/x.bmp", 0, {}).error().code,
            fow::ErrorCode::IoError);
  std::filesystem::remove(path);
}

TEST(Api, MoveSemantics) {
  auto a = make_world();
  static_cast<void>(a.spawn_unit({0, {1, 1}, 1}));
  fow::FogOfWar b = std::move(a);
  EXPECT_EQ(b.update().dynamic_sources, 1U);
  auto c = make_world(1);
  c = std::move(b);
  EXPECT_EQ(c.teams(), 2);
}

TEST(Api, VersionInfo) {
  EXPECT_FALSE(fow::FogOfWar::version().empty());
  static_cast<void>(fow::FogOfWar::boost_enabled());
}
