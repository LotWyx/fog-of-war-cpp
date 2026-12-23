// Корректность constexpr-масок: сравнение с эталонной BFS-реализацией,
// работающей в double (std::hypot, std::atan2) — полностью независимой.
// Проверяются все радиусы 0..16 и все 8 направлений сектора.
#include <gtest/gtest.h>

#include <cstddef>

#include "fow/core/masks.hpp"
#include "fow/core/reference.hpp"

namespace {

void expect_matches_bfs(const fow::Mask& mask, int r, fow::VisionShape shape, fow::Facing facing) {
  const auto ref = fow::reference::bfs_mask(r, shape, facing);
  const int side = 2 * r + 1;
  for (int dy = -r; dy <= r; ++dy) {
    for (int dx = -r; dx <= r; ++dx) {
      const bool expected = ref[static_cast<std::size_t>((dy + r) * side + (dx + r))];
      ASSERT_EQ(mask.test(dx, dy), expected) << "at (" << dx << "," << dy << ")";
    }
  }
}

}  // namespace

TEST(Masks, CircleMatchesReferenceBfs) {
  for (int r = 0; r <= fow::kMaxVisionRadius; ++r) {
    SCOPED_TRACE(testing::Message() << "r=" << r);
    expect_matches_bfs(fow::mask_for(fow::VisionShape::Circle, r, fow::Facing::East), r,
                       fow::VisionShape::Circle, fow::Facing::East);
  }
}

TEST(Masks, SectorMatchesReferenceBfs) {
  for (int r = 0; r <= fow::kMaxVisionRadius; ++r) {
    for (int f = 0; f < fow::kFacingCount; ++f) {
      SCOPED_TRACE(testing::Message() << "r=" << r << " facing=" << f);
      const auto facing = static_cast<fow::Facing>(f);
      expect_matches_bfs(fow::mask_for(fow::VisionShape::Sector90, r, facing), r,
                         fow::VisionShape::Sector90, facing);
    }
  }
}

TEST(Masks, CircleIsSymmetricAndContainsSectors) {
  for (int r = 0; r <= fow::kMaxVisionRadius; ++r) {
    const auto& circle = fow::mask_for(fow::VisionShape::Circle, r, fow::Facing::East);
    for (int dy = -r; dy <= r; ++dy) {
      for (int dx = -r; dx <= r; ++dx) {
        EXPECT_EQ(circle.test(dx, dy), circle.test(-dx, dy));
        EXPECT_EQ(circle.test(dx, dy), circle.test(dy, dx));
        for (int f = 0; f < fow::kFacingCount; ++f) {
          if (fow::mask_for(fow::VisionShape::Sector90, r, static_cast<fow::Facing>(f))
                  .test(dx, dy)) {
            EXPECT_TRUE(circle.test(dx, dy)) << "sector must lie inside the circle";
          }
        }
      }
    }
  }
}

TEST(Masks, CompileTimeAndRuntimeAgree) {
  // Шаблонная константа и вызов функции во время выполнения дают одно и то же.
  volatile int r = 7;  // значение неизвестно компилятору
  EXPECT_EQ(fow::kCircleMask<7>, fow::make_circle_mask(r));
  EXPECT_EQ((fow::kSectorMask<7, fow::Facing::SouthWest>),
            fow::make_sector_mask(r, fow::Facing::SouthWest));
  EXPECT_FALSE(fow::kCircleMask<3>.test(4, 0));  // за пределами радиуса
  EXPECT_TRUE(fow::kCircleMask<3>.test(3, 0));
}
