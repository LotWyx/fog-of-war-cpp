// Нетривиальные constexpr/consteval-функции, используемые в библиотеке:
// целочисленный корень, округляющее деление, чтение и запись
// little-endian чисел (заголовок BMP). Корректность проверяется static_assert'ами.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace fow::cmath {

[[nodiscard]] constexpr int abs(int v) noexcept { return v < 0 ? -v : v; }

[[nodiscard]] constexpr int chebyshev(int dx, int dy) noexcept {
  const int ax = abs(dx);
  const int ay = abs(dy);
  return ax > ay ? ax : ay;
}

// Деление с округлением «половина — от нуля» (как std::lround). den > 0.
[[nodiscard]] constexpr int round_div(int num, int den) noexcept {
  return num >= 0 ? (2 * num + den) / (2 * den) : -((-2 * num + den) / (2 * den));
}

// Целочисленный квадратный корень (метод Ньютона): floor(sqrt(n)).
[[nodiscard]] constexpr std::uint32_t isqrt(std::uint64_t n) noexcept {
  if (n < 2) {
    return static_cast<std::uint32_t>(n);
  }
  std::uint64_t x = n;
  std::uint64_t y = (x + 1) / 2;
  while (y < x) {
    x = y;
    y = (x + n / x) / 2;
  }
  return static_cast<std::uint32_t>(x);
}

static_assert(round_div(5, 2) == 3 && round_div(-5, 2) == -3 && round_div(4, 3) == 1);
static_assert(isqrt(0) == 0 && isqrt(15) == 3 && isqrt(16) == 4);
static_assert(isqrt(65535ULL * 65535ULL) == 65535);
static_assert(isqrt(65536ULL * 65536ULL - 1) == 65535);

// ---------------------------------------------- little-endian сериализация
[[nodiscard]] constexpr std::uint16_t read_le16(std::span<const std::uint8_t> b,
                                                std::size_t off) noexcept {
  return static_cast<std::uint16_t>(static_cast<unsigned>(b[off]) |
                                    (static_cast<unsigned>(b[off + 1]) << 8U));
}

[[nodiscard]] constexpr std::uint32_t read_le32(std::span<const std::uint8_t> b,
                                                std::size_t off) noexcept {
  return static_cast<std::uint32_t>(b[off]) | (static_cast<std::uint32_t>(b[off + 1]) << 8U) |
         (static_cast<std::uint32_t>(b[off + 2]) << 16U) |
         (static_cast<std::uint32_t>(b[off + 3]) << 24U);
}

constexpr void write_le16(std::span<std::uint8_t> b, std::size_t off, std::uint16_t v) noexcept {
  b[off] = static_cast<std::uint8_t>(v & 0xFFU);
  b[off + 1] = static_cast<std::uint8_t>(v >> 8U);
}

constexpr void write_le32(std::span<std::uint8_t> b, std::size_t off, std::uint32_t v) noexcept {
  for (std::size_t i = 0; i < 4; ++i) {
    b[off + i] = static_cast<std::uint8_t>((v >> (8U * i)) & 0xFFU);
  }
}

}  // namespace fow::cmath
