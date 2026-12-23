#include <gtest/gtest.h>

#include <memory>

#include "fow/core/fog_grid.hpp"

using Grid = fow::FogGrid<32, 16, 3>;

static_assert(Grid::kCells == 32 * 16);
static_assert(std::tuple_size_v<Grid::Layers> == 3);

TEST(FogGrid, VisibleThenExplored) {
  auto grid = std::make_unique<Grid>();
  EXPECT_EQ(grid->state(1, 10, 3), fow::CellState::Unexplored);
  grid->set_visible(1, 10, 3);
  EXPECT_TRUE(grid->is_visible(1, 10, 3));
  EXPECT_FALSE(grid->is_visible(0, 10, 3));  // слои команд независимы
  EXPECT_EQ(grid->state(1, 10, 3), fow::CellState::Visible);

  grid->commit_explored();
  grid->clear_visible();
  EXPECT_EQ(grid->state(1, 10, 3), fow::CellState::Explored);
  EXPECT_TRUE(grid->is_explored(1, 10, 3));

  grid->reset();
  EXPECT_EQ(grid->state(1, 10, 3), fow::CellState::Unexplored);
}

TEST(FogGrid, IndexingIsRowMajor) {
  EXPECT_EQ(Grid::index(0, 0), 0U);
  EXPECT_EQ(Grid::index(31, 0), 31U);
  EXPECT_EQ(Grid::index(0, 1), 32U);
  EXPECT_TRUE(Grid::in_bounds(31, 15));
  EXPECT_FALSE(Grid::in_bounds(32, 0));
  EXPECT_FALSE(Grid::in_bounds(0, -1));
}
