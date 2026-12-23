// Публичный API системы тумана войны (идиома PIMPL).
//
// Заголовок не тянет за собой реализацию: ни <bitset>, ни шаблонов движка,
// ни потоков — только стандартные «словарные» типы. Внутри — FogEngine<256, 256, K>:
// размеры карты являются константами времени компиляции.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>

#include "fow/error.hpp"
#include "fow/types.hpp"

namespace fow {

class FogOfWar {
 public:
  struct Config {
    int teams = 2;                   // 1..4
    unsigned threads = 0;            // 0 — по числу ядер; 1 — без фоновых потоков
    std::uint64_t terrain_seed = 0;  // 0 — пустая карта (трава), иначе генерация
    bool use_static_cache = true;
  };

  [[nodiscard]] static Result<FogOfWar> create(const Config& config);
  [[nodiscard]] static Result<FogOfWar> create() { return create(Config{}); }

  ~FogOfWar();
  FogOfWar(FogOfWar&&) noexcept;
  FogOfWar& operator=(FogOfWar&&) noexcept;
  FogOfWar(const FogOfWar&) = delete;
  FogOfWar& operator=(const FogOfWar&) = delete;

  [[nodiscard]] int width() const noexcept;
  [[nodiscard]] int height() const noexcept;
  [[nodiscard]] int teams() const noexcept;

  // ----- игровая логика (все операции потокобезопасны)
  Result<EntityId> spawn_unit(const UnitDesc& desc);
  Result<void> move_unit(EntityId id, Point to, std::optional<Facing> facing = std::nullopt);
  Result<void> remove(EntityId id);
  Result<EntityId> place_static(const StaticDesc& desc);
  Result<void> set_terrain(Point at, TerrainType type);
  [[nodiscard]] Result<TerrainType> terrain(Point at) const;

  // Выполнить команду; для команд создания возвращает id новой сущности.
  Result<std::optional<EntityId>> apply(const Command& command);

  // Пересчитать видимость и опубликовать кадр.
  UpdateStats update();

  // ----- запросы (можно вызывать из потоков рендера параллельно с update)
  [[nodiscard]] Result<CellState> cell_state(TeamId team, Point at) const;
  [[nodiscard]] Result<bool> is_visible(TeamId team, Point at) const;
  [[nodiscard]] std::size_t visible_count(TeamId team) const;
  [[nodiscard]] std::size_t explored_count(TeamId team) const;
  [[nodiscard]] std::optional<Point> position_of(EntityId id) const;
  [[nodiscard]] UpdateStats stats() const;
  [[nodiscard]] std::uint64_t frame() const noexcept;

  // ----- визуализация
  [[nodiscard]] Result<void> render_bmp(const std::filesystem::path& path, TeamId team,
                                        const RenderOptions& options = {}) const;

  [[nodiscard]] static std::string_view version() noexcept;
  [[nodiscard]] static bool boost_enabled() noexcept;

 private:
  struct Impl;
  explicit FogOfWar(std::unique_ptr<Impl> impl) noexcept;

  std::unique_ptr<Impl> impl_;
};

}  // namespace fow
