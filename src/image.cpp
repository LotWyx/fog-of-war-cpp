#include "fow/image/image.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <string>
#include <vector>

namespace fow {

namespace {

// Байтовый буфер -> char* для потоков ввода-вывода (единственное место с reinterpret_cast).
const char* as_chars(const std::uint8_t* p) noexcept {
  return reinterpret_cast<const char*>(p);  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}
char* as_chars(std::uint8_t* p) noexcept {
  return reinterpret_cast<char*>(p);  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

}  // namespace

Image::Image(std::size_t width, std::size_t height, Rgba fill)
    : width_(width), height_(height), pixels_(width * height, fill) {}

void Image::fill_rect(long x, long y, long w, long h, Rgba color) noexcept {
  const long x0 = std::max(0L, x);
  const long y0 = std::max(0L, y);
  const long x1 = std::min(static_cast<long>(width_), x + w);
  const long y1 = std::min(static_cast<long>(height_), y + h);
  for (long yy = y0; yy < y1; ++yy) {
    for (long xx = x0; xx < x1; ++xx) {
      at(static_cast<std::size_t>(xx), static_cast<std::size_t>(yy)) = color;
    }
  }
}

Result<void> Image::save_bmp(const std::filesystem::path& path) const {
  if (empty()) {
    return make_error(ErrorCode::InvalidArgument, "cannot save an empty image");
  }
  std::ofstream out(path, std::ios::binary);
  if (!out) {
    return make_error(ErrorCode::IoError, "cannot open '" + path.string() + "' for writing");
  }
  const auto header =
      make_bmp_header(static_cast<std::uint32_t>(width_), static_cast<std::uint32_t>(height_));
  out.write(as_chars(header.data()), static_cast<std::streamsize>(header.size()));

  const std::size_t row_bytes = (width_ * 3 + 3) & ~std::size_t{3};
  std::vector<std::uint8_t> line(row_bytes, 0);
  for (std::size_t y = height_; y-- > 0;) {  // BMP хранит строки снизу вверх
    const auto src = row(y);
    for (std::size_t x = 0; x < width_; ++x) {
      line[x * 3 + 0] = src[x].b;
      line[x * 3 + 1] = src[x].g;
      line[x * 3 + 2] = src[x].r;
    }
    out.write(as_chars(line.data()), static_cast<std::streamsize>(row_bytes));
  }
  if (!out) {
    return make_error(ErrorCode::IoError, "write to '" + path.string() + "' failed");
  }
  return {};
}

Result<Image> Image::load_bmp(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return make_error(ErrorCode::IoError, "cannot open '" + path.string() + "'");
  }
  std::array<std::uint8_t, kBmpHeaderSize> header{};
  in.read(as_chars(header.data()), static_cast<std::streamsize>(header.size()));
  if (in.gcount() != static_cast<std::streamsize>(header.size())) {
    return make_error(ErrorCode::CorruptData, "file is too short for a BMP header");
  }
  const auto info = parse_bmp_header(header);
  if (!info) {
    return make_error(info.error(), "unsupported or corrupt BMP header");
  }

  const auto width = static_cast<std::size_t>(info->width);
  const bool top_down = info->height < 0;
  const auto height =
      static_cast<std::size_t>(top_down ? -static_cast<long long>(info->height) : info->height);
  if (width > 32768 || height > 32768) {
    return make_error(ErrorCode::CorruptData, "image dimensions are unreasonably large");
  }
  const std::size_t bpp = info->bits_per_pixel / 8U;
  const std::size_t row_bytes = (width * bpp + 3) & ~std::size_t{3};

  in.seekg(static_cast<std::streamoff>(info->data_offset));
  Image img(width, height);
  std::vector<std::uint8_t> line(row_bytes);
  for (std::size_t i = 0; i < height; ++i) {
    in.read(as_chars(line.data()), static_cast<std::streamsize>(row_bytes));
    if (in.gcount() != static_cast<std::streamsize>(row_bytes)) {
      return make_error(ErrorCode::CorruptData, "pixel data is truncated");
    }
    const std::size_t y = top_down ? i : height - 1 - i;
    auto dst = img.row(y);
    for (std::size_t x = 0; x < width; ++x) {
      const std::uint8_t* p = line.data() + x * bpp;
      dst[x] = Rgba{p[2], p[1], p[0], bpp == 4 ? p[3] : std::uint8_t{255}};
    }
  }
  return img;
}

}  // namespace fow
