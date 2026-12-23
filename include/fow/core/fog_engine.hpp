// Движок тумана войны для карты W x H и K команд (параметры времени компиляции).
//
// Схема данных:
//   * статические источники (здания, вышки) — каждый хранит кэш своей
//     видимости (битовый слой из пула памяти); объединение кэшей по командам
//     пересчитывается только при изменениях (добавление/удаление здания или
//     смена местности рядом с ним);
//   * динамические источники (юниты) — пересчитываются каждый кадр,
//     при большом числе — параллельно через TaskPool;
//   * два кадра (front/back): логика пишет в back без блокировки читателей,
//     затем под эксклюзивной блокировкой std::shared_mutex меняет указатели.
//     Рендер-потоки читают front под std::shared_lock.
//
// Потокобезопасность: все методы можно вызывать из любых потоков.
// «Писатели» (команды, update) сериализуются world_mutex_, «читатели» кадра
// (read, cell_state, ...) берут разделяемую блокировку frame_mutex_.
// Порядок захвата всегда world_mutex_ -> frame_mutex_.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory_resource>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

#include "fow/concurrency/task_pool.hpp"
#include "fow/containers/my_hash_map.hpp"
#include "fow/containers/my_vector.hpp"
#include "fow/containers/ring_buffer.hpp"
#include "fow/core/config.hpp"
#include "fow/core/fog_grid.hpp"
#include "fow/core/terrain.hpp"
#include "fow/core/visibility.hpp"
#include "fow/error.hpp"
#include "fow/memory/arena_allocator.hpp"
#include "fow/memory/my_shared_ptr.hpp"
#include "fow/memory/my_unique_ptr.hpp"
#include "fow/memory/pool_allocator.hpp"
#include "fow/types.hpp"

namespace fow {

// Представление источника обзора для рендера и внешних систем.
struct SourceView {
  EntityId id = kInvalidEntity;
  TeamId team = 0;
  Point pos{};
  int radius = 0;
  VisionShape shape = VisionShape::Circle;
  Facing facing = Facing::East;
  bool is_static = false;
};

template <std::size_t W, std::size_t H, std::size_t K = kMaxTeams>
class FogEngine {
 public:
  using Grid = FogGrid<W, H, K>;
  using Layer = typename Grid::Layer;
  using Terrain = TerrainMap<W, H>;

  static constexpr int kWidth = static_cast<int>(W);
  static constexpr int kHeight = static_cast<int>(H);
  static constexpr std::size_t kTeams = K;

  struct Options {
    std::size_t teams = K;                // сколько команд реально используется (<= K)
    bool use_static_cache = true;         // false — пересчитывать здания каждый кадр
    std::size_t parallel_threshold = 48;  // минимум юнитов для параллельного расчёта
  };

  struct Frame {
    Grid grid;
    MyVector<SourceView> sources;
    std::uint64_t number = 0;
  };

  explicit FogEngine(Options options = Options{}, my_shared_ptr<TaskPool> pool = {})
      : options_(options),
        pool_(std::move(pool)),
        layer_alloc_(),
        front_(make_my_unique<Frame>()),
        back_(make_my_unique<Frame>()) {
    FOW_ASSERT(options_.teams >= 1 && options_.teams <= K);
    terrain_.fill(TerrainType::Grass);
  }

  FogEngine(const FogEngine&) = delete;
  FogEngine& operator=(const FogEngine&) = delete;
  FogEngine(FogEngine&&) = delete;
  FogEngine& operator=(FogEngine&&) = delete;
  ~FogEngine() = default;

  [[nodiscard]] std::size_t teams() const noexcept { return options_.teams; }
  [[nodiscard]] static constexpr bool in_bounds(Point p) noexcept {
    return Grid::in_bounds(p.x, p.y);
  }

  // =========================================================== логика (писатель)
  Result<EntityId> spawn_unit(const UnitDesc& desc) {
    std::scoped_lock lock(world_mutex_);
    if (auto ok = validate(desc.team, desc.pos, desc.radius); !ok) {
      return std::unexpected(ok.error());
    }
    const EntityId id = next_id_++;
    unit_index_.try_emplace(id, static_cast<std::uint32_t>(units_.size()));
    units_.push_back(Unit{id, desc});
    return id;
  }

  Result<void> move_unit(EntityId id, Point to, std::optional<Facing> facing = std::nullopt) {
    std::scoped_lock lock(world_mutex_);
    auto it = unit_index_.find(id);
    if (it == unit_index_.end()) {
      return make_error(ErrorCode::UnknownEntity, "no unit with id " + std::to_string(id));
    }
    if (!in_bounds(to)) {
      return make_error(ErrorCode::OutOfBounds, "destination is outside the map");
    }
    Unit& unit = units_[it->second];
    unit.desc.pos = to;
    if (facing) {
      unit.desc.facing = *facing;
    }
    return {};
  }

  Result<void> remove(EntityId id) {
    std::scoped_lock lock(world_mutex_);
    if (auto it = unit_index_.find(id); it != unit_index_.end()) {
      const std::uint32_t index = it->second;
      unit_index_.erase(id);
      if (index + 1U != units_.size()) {
        // swap-remove: последний юнит занимает освободившийся слот.
        unit_index_[units_.back().id] = index;
      }
      units_.swap_remove(index);
      return {};
    }
    if (statics_.erase(id) != 0) {
      union_dirty_ = true;
      return {};
    }
    return make_error(ErrorCode::UnknownEntity, "no entity with id " + std::to_string(id));
  }

  Result<EntityId> place_static(const StaticDesc& desc) {
    std::scoped_lock lock(world_mutex_);
    if (auto ok = validate(desc.team, desc.pos, desc.radius); !ok) {
      return std::unexpected(ok.error());
    }
    const EntityId id = next_id_++;
    statics_.try_emplace(id, StaticSource{desc, allocate_layer(), true});
    union_dirty_ = true;
    return id;
  }

  // Смена местности инвалидирует кэш только тех зданий, чей обзор её задевает.
  Result<void> set_terrain(Point at, TerrainType type) {
    std::scoped_lock lock(world_mutex_);
    if (!in_bounds(at)) {
      return make_error(ErrorCode::OutOfBounds, "terrain cell is outside the map");
    }
    if (terrain_.at(at.x, at.y) == type) {
      return {};
    }
    const bool opacity_changed = terrain_.is_opaque(at.x, at.y) != is_opaque(type);
    terrain_.set(at.x, at.y, type);
    if (opacity_changed) {
      for (auto& [id, src] : statics_) {
        if (cmath::chebyshev(src.desc.pos.x - at.x, src.desc.pos.y - at.y) <= src.desc.radius) {
          src.dirty = true;
          union_dirty_ = true;
        }
      }
    }
    return {};
  }

  void generate_terrain(std::uint64_t seed) {
    std::scoped_lock lock(world_mutex_);
    terrain_.generate(seed);
    invalidate_all_statics();
  }

  // Пересчитать видимость и опубликовать новый кадр.
  UpdateStats update() {
    std::scoped_lock lock(world_mutex_);
    const auto t0 = std::chrono::steady_clock::now();
    frame_arena_.reset();

    const std::size_t recomputed = refresh_static_cache();

    Frame& back = *back_;
    for (std::size_t t = 0; t < options_.teams; ++t) {
      back.grid.visible(t) = static_union_[t];
    }
    const unsigned threads_used = cast_dynamic(back.grid);

    for (std::size_t t = 0; t < options_.teams; ++t) {
      // Чтение front без блокировки безопасно: изменяет его только писатель,
      // а писатель сейчас — мы (world_mutex_).
      back.grid.explored(t) = front_->grid.explored(t) | back.grid.visible(t);
    }
    snapshot_sources(back);

    {
      std::unique_lock frame_lock(frame_mutex_);
      std::swap(front_, back_);
      front_->number = frame_counter_.fetch_add(1, std::memory_order_acq_rel) + 1;
    }

    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    history_.push(ms);
    last_ = UpdateStats{frame_counter_.load(std::memory_order_acquire),
                        ms,
                        average_ms(),
                        units_.size(),
                        statics_.size(),
                        recomputed,
                        threads_used};
    return last_;
  }

  // =========================================================== чтение (рендер)
  template <std::invocable<const Frame&> F>
  decltype(auto) read(F&& fn) const {
    std::shared_lock lock(frame_mutex_);
    return std::invoke(std::forward<F>(fn), std::as_const(*front_));
  }

  [[nodiscard]] Result<CellState> cell_state(TeamId team, Point p) const {
    if (auto ok = validate_query(team, p); !ok) {
      return std::unexpected(ok.error());
    }
    std::shared_lock lock(frame_mutex_);
    return front_->grid.state(team, p.x, p.y);
  }

  [[nodiscard]] std::size_t visible_count(TeamId team) const {
    std::shared_lock lock(frame_mutex_);
    return team < options_.teams ? front_->grid.visible(team).count() : 0;
  }

  [[nodiscard]] std::size_t explored_count(TeamId team) const {
    std::shared_lock lock(frame_mutex_);
    return team < options_.teams ? front_->grid.explored(team).count() : 0;
  }

  // Доступ к местности (под блокировкой логики).
  template <std::invocable<const Terrain&> F>
  decltype(auto) with_terrain(F&& fn) const {
    std::scoped_lock lock(world_mutex_);
    return std::invoke(std::forward<F>(fn), terrain_);
  }

  [[nodiscard]] TerrainType terrain_at(Point p) const {
    std::scoped_lock lock(world_mutex_);
    return terrain_.at(p.x, p.y);
  }

  [[nodiscard]] UpdateStats stats() const {
    std::scoped_lock lock(world_mutex_);
    return last_;
  }

  [[nodiscard]] std::uint64_t frame_number() const noexcept {
    return frame_counter_.load(std::memory_order_acquire);
  }

  [[nodiscard]] std::optional<SourceView> find_source(EntityId id) const {
    std::scoped_lock lock(world_mutex_);
    if (auto it = unit_index_.find(id); it != unit_index_.end()) {
      return units_[it->second].view();
    }
    if (auto it = statics_.find(id); it != statics_.end()) {
      return it->second.view(id);
    }
    return std::nullopt;
  }

 private:
  // ----------------------------------------------------------- источники
  struct Unit {
    EntityId id = kInvalidEntity;
    UnitDesc desc;

    [[nodiscard]] Point position() const noexcept { return desc.pos; }
    [[nodiscard]] int radius() const noexcept { return desc.radius; }
    [[nodiscard]] TeamId team() const noexcept { return desc.team; }
    [[nodiscard]] VisionShape shape() const noexcept { return desc.shape; }
    [[nodiscard]] Facing facing() const noexcept { return desc.facing; }
    [[nodiscard]] SourceView view() const noexcept {
      return {id, desc.team, desc.pos, desc.radius, desc.shape, desc.facing, false};
    }
  };
  static_assert(VisionSource<Unit>);

  using LayerPtr = my_unique_ptr<Layer, PoolDeleter<Layer>>;

  struct StaticSource {
    StaticDesc desc;
    LayerPtr cache;  // видимость этого здания, память — из пула
    bool dirty = true;

    [[nodiscard]] Point position() const noexcept { return desc.pos; }
    [[nodiscard]] int radius() const noexcept { return desc.radius; }
    [[nodiscard]] TeamId team() const noexcept { return desc.team; }
    [[nodiscard]] static VisionShape shape() noexcept { return VisionShape::Circle; }
    [[nodiscard]] static Facing facing() noexcept { return Facing::East; }
    [[nodiscard]] SourceView view(EntityId id) const noexcept {
      return {id, desc.team, desc.pos, desc.radius, VisionShape::Circle, Facing::East, true};
    }
  };
  static_assert(VisionSource<StaticSource>);

  using Partial = std::array<Layer, K>;

  // ----------------------------------------------------------- проверки
  [[nodiscard]] Result<void> validate(TeamId team, Point pos, int radius) const {
    if (team >= options_.teams) {
      return make_error(ErrorCode::InvalidTeam,
                        "team " + std::to_string(team) + " is not configured");
    }
    if (!in_bounds(pos)) {
      return make_error(ErrorCode::OutOfBounds, "position is outside the map");
    }
    if (radius < 0 || radius > kMaxVisionRadius) {
      return make_error(ErrorCode::InvalidRadius,
                        "radius must be in [0, " + std::to_string(kMaxVisionRadius) + "]");
    }
    return {};
  }

  [[nodiscard]] Result<void> validate_query(TeamId team, Point p) const {
    if (team >= options_.teams) {
      return make_error(ErrorCode::InvalidTeam);
    }
    if (!in_bounds(p)) {
      return make_error(ErrorCode::OutOfBounds);
    }
    return {};
  }

  // ----------------------------------------------------------- память
  [[nodiscard]] LayerPtr allocate_layer() {
    PoolAllocator<Layer> alloc = layer_alloc_;
    Layer* raw = alloc.allocate(1);
    ::new (static_cast<void*>(raw)) Layer();
    return LayerPtr(raw, PoolDeleter<Layer>(alloc));
  }

  // ----------------------------------------------------------- кэш зданий
  void invalidate_all_statics() {
    for (auto& [id, src] : statics_) {
      src.dirty = true;
    }
    union_dirty_ = true;
  }

  std::size_t refresh_static_cache() {
    std::size_t recomputed = 0;
    if (!options_.use_static_cache) {
      invalidate_all_statics();
    }
    if (!union_dirty_) {
      return 0;
    }
    // Список «грязных» зданий — временные данные кадра на арене (std::pmr).
    std::pmr::vector<StaticSource*> dirty(&frame_arena_);
    dirty.reserve(statics_.size());
    for (auto& [id, src] : statics_) {
      if (src.dirty) {
        dirty.push_back(&src);
      }
    }
    for (StaticSource* src : dirty) {
      src->cache->reset();
      cast_vision(terrain_, *src, *src->cache);
      src->dirty = false;
      ++recomputed;
    }
    for (std::size_t t = 0; t < options_.teams; ++t) {
      static_union_[t].reset();
    }
    for (const auto& [id, src] : statics_) {
      static_union_[src.desc.team] |= *src.cache;
    }
    union_dirty_ = false;
    return recomputed;
  }

  // ----------------------------------------------------------- юниты
  unsigned cast_dynamic(Grid& grid) {
    const std::size_t n = units_.size();
    const bool parallel = pool_ && pool_->size() > 1 && n >= options_.parallel_threshold;
    if (!parallel) {
      for (const Unit& u : units_) {
        cast_vision(terrain_, u, grid.visible(u.desc.team));
      }
      return 1;
    }

    // Каждый поток пишет в свой набор слоёв — без гонок и атомиков,
    // затем слои объединяются побитовым ИЛИ.
    const unsigned parts = pool_->size();
    while (partials_.size() < parts) {
      partials_.push_back(make_my_unique<Partial>());
    }
    const unsigned used = pool_->parallel_for(
        n,
        [this](std::size_t begin, std::size_t end, unsigned part) {
          Partial& local = *partials_[part];
          for (std::size_t t = 0; t < options_.teams; ++t) {
            local[t].reset();
          }
          for (std::size_t i = begin; i < end; ++i) {
            const Unit& u = units_[i];
            cast_vision(terrain_, u, local[u.desc.team]);
          }
        },
        parts);
    for (unsigned p = 0; p < used; ++p) {
      for (std::size_t t = 0; t < options_.teams; ++t) {
        grid.visible(t) |= (*partials_[p])[t];
      }
    }
    return used;
  }

  void snapshot_sources(Frame& frame) const {
    frame.sources.clear();
    frame.sources.reserve(units_.size() + statics_.size());
    for (const Unit& u : units_) {
      frame.sources.push_back(u.view());
    }
    for (const auto& [id, src] : statics_) {
      frame.sources.push_back(src.view(id));
    }
  }

  [[nodiscard]] double average_ms() const noexcept {
    double sum = 0.0;
    for (const double v : history_) {
      sum += v;
    }
    return history_.empty() ? 0.0 : sum / static_cast<double>(history_.size());
  }

  // ----------------------------------------------------------- данные
  Options options_;
  my_shared_ptr<TaskPool> pool_;
  PoolAllocator<Layer> layer_alloc_;

  mutable std::mutex world_mutex_;
  mutable std::shared_mutex frame_mutex_;
  std::atomic<std::uint64_t> frame_counter_{0};

  Terrain terrain_;
  MyVector<Unit> units_;
  MyHashMap<EntityId, std::uint32_t, DefaultHash<EntityId>, std::equal_to<>,
            PoolAllocator<std::pair<const EntityId, std::uint32_t>>>
      unit_index_;
  MyHashMap<EntityId, StaticSource, DefaultHash<EntityId>, std::equal_to<>,
            PoolAllocator<std::pair<const EntityId, StaticSource>>>
      statics_;
  std::array<Layer, K> static_union_{};
  bool union_dirty_ = false;
  EntityId next_id_ = 1;

  MyVector<my_unique_ptr<Partial>> partials_;
  Arena frame_arena_{std::size_t{16} * 1024};
  RingBuffer<double, kStatsHistory> history_;
  UpdateStats last_{};

  my_unique_ptr<Frame> front_;
  my_unique_ptr<Frame> back_;
};

}  // namespace fow
