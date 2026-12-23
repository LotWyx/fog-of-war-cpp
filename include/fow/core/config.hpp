// Константы времени компиляции и метаданные типов местности (std::tuple +
// std::apply). Все «магические» числа проекта собраны здесь.
#pragma once

#include <array>
#include <cstddef>
#include <string_view>
#include <tuple>

#include "fow/types.hpp"

namespace fow {

inline constexpr int kMaxVisionRadius = 16;
inline constexpr int kMaskSide = 2 * kMaxVisionRadius + 1;
inline constexpr std::size_t kMaxTeams = 4;
inline constexpr int kFacingCount = 8;
inline constexpr std::size_t kStatsHistory = 128;

static_assert(kMaskSide <= 64, "строка маски должна помещаться в std::uint64_t");
static_assert(kMaxTeams >= 1 && kMaxTeams <= 255);

struct TerrainSpec {
  TerrainType type;
  std::string_view name;
  bool opaque;    // блокирует линию видимости
  bool walkable;  // проходима для юнитов
  Color color;    // цвет при визуализации
};

inline constexpr auto kTerrainTable =
    std::make_tuple(TerrainSpec{TerrainType::Grass, "grass", false, true, {96, 152, 70}},
                    TerrainSpec{TerrainType::Road, "road", false, true, {176, 154, 112}},
                    TerrainSpec{TerrainType::Water, "water", false, false, {58, 104, 176}},
                    TerrainSpec{TerrainType::Forest, "forest", true, true, {30, 90, 44}},
                    TerrainSpec{TerrainType::Rock, "rock", true, false, {128, 124, 120}},
                    TerrainSpec{TerrainType::Wall, "wall", true, false, {72, 60, 54}});

inline constexpr std::size_t kTerrainCount = std::tuple_size_v<decltype(kTerrainTable)>;

[[nodiscard]] constexpr TerrainSpec terrain_spec(TerrainType type) noexcept {
  TerrainSpec found = std::get<0>(kTerrainTable);
  std::apply(
      [&](const auto&... spec) {
        static_cast<void>(((spec.type == type ? (found = spec, true) : false) || ...));
      },
      kTerrainTable);
  return found;
}

// Таблица должна быть упорядочена по значению перечисления.
[[nodiscard]] consteval bool terrain_table_is_ordered() noexcept {
  return std::apply(
      [](const auto&... spec) {
        std::size_t expected = 0;
        return ((static_cast<std::size_t>(spec.type) == expected++) && ...);
      },
      kTerrainTable);
}

// Быстрая таблица прозрачности для горячего цикла.
[[nodiscard]] consteval std::array<bool, kTerrainCount> make_opaque_lut() noexcept {
  std::array<bool, kTerrainCount> lut{};
  std::apply(
      [&](const auto&... spec) { ((lut[static_cast<std::size_t>(spec.type)] = spec.opaque), ...); },
      kTerrainTable);
  return lut;
}

inline constexpr std::array<bool, kTerrainCount> kOpaqueLut = make_opaque_lut();

[[nodiscard]] constexpr bool is_opaque(TerrainType type) noexcept {
  return kOpaqueLut[static_cast<std::size_t>(type)];
}

[[nodiscard]] constexpr bool is_walkable(TerrainType type) noexcept {
  return terrain_spec(type).walkable;
}

static_assert(terrain_table_is_ordered(), "kTerrainTable должна идти в порядке TerrainType");
static_assert(kTerrainCount == static_cast<std::size_t>(TerrainType::Wall) + 1);
static_assert(is_opaque(TerrainType::Forest) && is_opaque(TerrainType::Wall));
static_assert(!is_opaque(TerrainType::Water) && !is_opaque(TerrainType::Grass));
static_assert(terrain_spec(TerrainType::Road).name == "road");

inline constexpr std::array<Color, kMaxTeams> kTeamColors{{
    {230, 60, 50},   // красные
    {60, 120, 235},  // синие
    {240, 200, 40},  // жёлтые
    {200, 80, 220},  // фиолетовые
}};

}  // namespace fow
