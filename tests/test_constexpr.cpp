// Вычисления на этапе компиляции: проверяем и static_assert'ами (ошибка
// компиляции), и обычными тестами (те же функции во время выполнения).
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>

#include "fow/core/config.hpp"
#include "fow/core/constexpr_math.hpp"
#include "fow/image/image.hpp"

namespace fc = fow::cmath;

// Те же значения гарантированно известны компилятору.
static_assert(fc::isqrt(1'000'000) == 1000);
static_assert(fow::terrain_spec(fow::TerrainType::Wall).name == "wall");
static_assert(fow::parse_bmp_header(fow::make_bmp_header(3, 2))->width == 3);

TEST(ConstexprMath, MatchesFloatingPoint) {
  for (std::uint64_t n = 0; n < 100'000; n += 7) {
    const auto expected = static_cast<std::uint32_t>(std::floor(std::sqrt(static_cast<double>(n))));
    EXPECT_EQ(fc::isqrt(n), expected) << "n = " << n;
  }
  for (int num = -200; num <= 200; ++num) {
    for (int den = 1; den <= 17; ++den) {
      const auto expected = static_cast<int>(std::lround(static_cast<double>(num) / den));
      EXPECT_EQ(fc::round_div(num, den), expected) << num << "/" << den;
    }
  }
}

TEST(ConstexprMath, BmpHeaderRoundTripAndErrors) {
  std::array<std::uint8_t, 8> buf{};
  fc::write_le32(buf, 0, 0x12345678U);
  fc::write_le16(buf, 4, 0xBEEF);
  EXPECT_EQ(buf[0], 0x78);
  EXPECT_EQ(fc::read_le32(buf, 0), 0x12345678U);
  EXPECT_EQ(fc::read_le16(buf, 4), 0xBEEF);

  const auto h = fow::make_bmp_header(10, 7);
  const auto info = fow::parse_bmp_header(h);
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(info->width, 10);
  EXPECT_EQ(info->height, 7);
  auto wrong = h;
  wrong[28] = 8;  // 8 бит на пиксель не поддерживаются
  EXPECT_EQ(fow::parse_bmp_header(wrong).error(), fow::ErrorCode::InvalidArgument);
  wrong = h;
  wrong[1] = 'X';  // испорченная сигнатура «BM»
  EXPECT_EQ(fow::parse_bmp_header(wrong).error(), fow::ErrorCode::CorruptData);
}

TEST(ConstexprMath, TerrainTableLookup) {
  EXPECT_TRUE(fow::is_opaque(fow::TerrainType::Rock));
  EXPECT_FALSE(fow::is_opaque(fow::TerrainType::Road));
  EXPECT_FALSE(fow::is_walkable(fow::TerrainType::Water));
  EXPECT_TRUE(fow::is_walkable(fow::TerrainType::Forest));
  EXPECT_EQ(fow::kTerrainCount, 6U);
  for (int c = 0; c <= static_cast<int>(fow::ErrorCode::CorruptData); ++c) {
    EXPECT_NE(fow::to_string(static_cast<fow::ErrorCode>(c)), "unknown");
  }
}
