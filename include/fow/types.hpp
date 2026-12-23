// Публичные типы предметной области. Заголовок лёгкий: только стандартные
// <cstdint>, <optional>, <variant> — никаких внутренних деталей реализации.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <variant>

namespace fow {

using EntityId = std::uint32_t;
using TeamId = std::uint8_t;

inline constexpr EntityId kInvalidEntity = 0;

struct Point {
  int x = 0;
  int y = 0;

  friend constexpr bool operator==(const Point&, const Point&) = default;
};

[[nodiscard]] constexpr std::size_t hash_combine(std::size_t seed, std::size_t value) noexcept {
  // Та же формула, что и в boost::hash_combine.
  return seed ^ (value + 0x9e3779b9U + (seed << 6U) + (seed >> 2U));
}

// Находится через ADL: boost::hash<Point> использует именно эту функцию.
[[nodiscard]] constexpr std::size_t hash_value(const Point& p) noexcept {
  return hash_combine(static_cast<std::size_t>(static_cast<std::uint32_t>(p.x)),
                      static_cast<std::size_t>(static_cast<std::uint32_t>(p.y)));
}

// Ось Y направлена вниз (экранные координаты): North = (0, -1).
enum class Facing : std::uint8_t {
  East,
  NorthEast,
  North,
  NorthWest,
  West,
  SouthWest,
  South,
  SouthEast,
};

enum class VisionShape : std::uint8_t { Circle, Sector90 };

enum class TerrainType : std::uint8_t { Grass, Road, Water, Forest, Rock, Wall };

enum class CellState : std::uint8_t { Unexplored, Explored, Visible };

struct Color {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;

  friend constexpr bool operator==(const Color&, const Color&) = default;
};

// Динамический источник обзора (юнит): пересчитывается каждый кадр.
struct UnitDesc {
  TeamId team = 0;
  Point pos{};
  int radius = 6;
  VisionShape shape = VisionShape::Circle;
  Facing facing = Facing::East;
};

// Статический источник обзора (здание, вышка): результат кэшируется.
struct StaticDesc {
  TeamId team = 0;
  Point pos{};
  int radius = 8;
};

// Команды игровой логики — разнородные значения в std::variant.
struct SpawnUnit {
  UnitDesc desc;
};
struct MoveUnit {
  EntityId id = kInvalidEntity;
  Point to{};
  std::optional<Facing> facing;
};
struct RemoveEntity {
  EntityId id = kInvalidEntity;
};
struct PlaceStatic {
  StaticDesc desc;
};
struct SetTerrain {
  Point at{};
  TerrainType type = TerrainType::Grass;
};

using Command = std::variant<SpawnUnit, MoveUnit, RemoveEntity, PlaceStatic, SetTerrain>;

struct UpdateStats {
  std::uint64_t frame = 0;
  double last_update_ms = 0.0;
  double avg_update_ms = 0.0;
  std::size_t dynamic_sources = 0;
  std::size_t static_sources = 0;
  std::size_t static_recomputed = 0;
  unsigned threads_used = 1;
};

struct RenderOptions {
  int scale = 2;           // пикселей на клетку
  bool show_units = true;  // рисовать видимые юниты и здания
  bool show_fog = true;    // накладывать слой тумана
};

}  // namespace fow

template <>
struct std::hash<fow::Point> {
  std::size_t operator()(const fow::Point& p) const noexcept { return fow::hash_value(p); }
};
