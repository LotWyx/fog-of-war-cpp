#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "fow/concurrency/task_pool.hpp"
#include "fow/image/image.hpp"
#include "fow/image/image_processor.hpp"

namespace {

std::filesystem::path temp_file(const std::string& name) {
  return std::filesystem::temp_directory_path() / ("fow_test_" + name);
}

fow::Image gradient(std::size_t w, std::size_t h) {
  fow::Image img(w, h);
  for (std::size_t y = 0; y < h; ++y) {
    for (std::size_t x = 0; x < w; ++x) {
      img.at(x, y) = {static_cast<std::uint8_t>(x * 7), static_cast<std::uint8_t>(y * 5),
                      static_cast<std::uint8_t>((x + y) * 3), 255};
    }
  }
  return img;
}

}  // namespace

TEST(Bmp, SaveLoadRoundTripWithPadding) {
  const auto img = gradient(13, 7);  // 13*3 = 39 байт — строки с выравниванием
  const auto path = temp_file("roundtrip.bmp");
  ASSERT_TRUE(img.save_bmp(path).has_value());
  EXPECT_EQ(std::filesystem::file_size(path), fow::kBmpHeaderSize + 40U * 7U);
  const auto loaded = fow::Image::load_bmp(path);
  ASSERT_TRUE(loaded.has_value());
  EXPECT_EQ(*loaded, img);
  std::filesystem::remove(path);

  fow::Image canvas(5, 5);  // fill_rect обрезает прямоугольник по границам
  canvas.fill_rect(-2, -2, 4, 4, {9, 9, 9, 255});
  EXPECT_EQ(canvas.at(1, 1).r, 9);
  EXPECT_EQ(canvas.at(2, 2).r, 0);
}

TEST(Bmp, LoadErrors) {
  EXPECT_EQ(fow::Image::load_bmp(temp_file("missing.bmp")).error().code, fow::ErrorCode::IoError);
  const auto path = temp_file("garbage.bmp");
  {
    std::ofstream out(path, std::ios::binary);
    out << "this is not a bitmap file at all, definitely not one, no no no";
  }
  EXPECT_EQ(fow::Image::load_bmp(path).error().code, fow::ErrorCode::CorruptData);
  {
    // Корректный заголовок, но обрезанные данные.
    const auto header = fow::make_bmp_header(10, 10);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(header.data()), 54);  // NOLINT
    out << "short";
  }
  EXPECT_EQ(fow::Image::load_bmp(path).error().code, fow::ErrorCode::CorruptData);
  std::filesystem::remove(path);
  EXPECT_EQ(fow::Image().save_bmp(path).error().code, fow::ErrorCode::InvalidArgument);
}

TEST(ImageOps, BrightnessAndTint) {
  fow::TaskPool pool(2);
  fow::Image img(4, 4, {250, 10, 128, 255});
  fow::imaging::adjust_brightness(img, 20, pool);  // насыщение сверху
  EXPECT_EQ(img.at(0, 0), (fow::Rgba{255, 30, 148, 255}));
  fow::imaging::adjust_brightness(img, -100, pool);  // и снизу
  EXPECT_EQ(img.at(3, 3), (fow::Rgba{155, 0, 48, 255}));

  fow::Image black(2, 2, {0, 0, 0, 255});
  ASSERT_TRUE(fow::imaging::tint(black, {200, 100, 50, 255}, 0.5F, pool).has_value());
  EXPECT_EQ(black.at(1, 1), (fow::Rgba{100, 50, 25, 255}));
  EXPECT_FALSE(fow::imaging::tint(black, {}, 1.5F, pool).has_value());
}

TEST(ImageOps, OverlayBlendsAndClips) {
  fow::TaskPool pool(2);
  fow::Image dst(4, 4, {0, 0, 0, 255});
  fow::Image src(3, 3, {200, 200, 200, 255});
  src.at(0, 0).a = 0;  // полностью прозрачный пиксель слоя
  ASSERT_TRUE(fow::imaging::overlay(dst, src, 2, 2, 0.5F, pool).has_value());
  EXPECT_EQ(dst.at(1, 1), (fow::Rgba{0, 0, 0, 255}));        // вне слоя
  EXPECT_EQ(dst.at(2, 2), (fow::Rgba{0, 0, 0, 255}));        // прозрачный пиксель
  EXPECT_EQ(dst.at(3, 3), (fow::Rgba{100, 100, 100, 255}));  // 50% смешивание
  ASSERT_TRUE(fow::imaging::overlay(dst, src, 10, 10, 1.0F, pool).has_value());  // мимо — no-op
  ASSERT_TRUE(fow::imaging::overlay(dst, src, -2, -2, 1.0F, pool).has_value());
  EXPECT_EQ(dst.at(0, 0), (fow::Rgba{200, 200, 200, 255}));
  EXPECT_FALSE(fow::imaging::overlay(dst, src, 0, 0, -0.1F, pool).has_value());
}

TEST(ImageOps, ParallelEqualsSerial) {
  fow::TaskPool one(1);
  fow::TaskPool many(8);
  auto serial = gradient(257, 131);
  auto parallel = serial;
  fow::imaging::adjust_brightness(serial, 17, one);
  fow::imaging::adjust_brightness(parallel, 17, many);
  ASSERT_TRUE(fow::imaging::tint(serial, {10, 200, 30, 255}, 0.3F, one).has_value());
  ASSERT_TRUE(fow::imaging::tint(parallel, {10, 200, 30, 255}, 0.3F, many).has_value());
  EXPECT_EQ(serial, parallel);
}
