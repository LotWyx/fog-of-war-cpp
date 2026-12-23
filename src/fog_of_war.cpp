#include "fow/fog_of_war.hpp"

#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include "fow/concurrency/task_pool.hpp"
#include "fow/containers/hash.hpp"
#include "fow/core/fog_engine.hpp"
#include "fow/memory/my_shared_ptr.hpp"
#include "renderer.hpp"

#ifndef FOW_VERSION_STRING
#define FOW_VERSION_STRING "dev"  // задаётся CMake из project(VERSION)
#endif

namespace fow {

namespace {

// Размер карты и максимальное число команд — константы времени компиляции.
using Engine = FogEngine<256, 256, kMaxTeams>;

Engine::Options engine_options(const FogOfWar::Config& cfg) {
  Engine::Options opt;
  opt.teams = static_cast<std::size_t>(cfg.teams);
  opt.use_static_cache = cfg.use_static_cache;
  return opt;
}

}  // namespace

// Вся реализация скрыта здесь: пользователь видит только указатель на Impl.
struct FogOfWar::Impl {
  Impl(const Config& cfg, my_shared_ptr<TaskPool> task_pool)
      : config(cfg), pool(std::move(task_pool)), engine(engine_options(cfg), pool) {
    if (cfg.terrain_seed != 0) {
      engine.generate_terrain(cfg.terrain_seed);
    }
  }

  Config config;
  my_shared_ptr<TaskPool> pool;
  Engine engine;
};

FogOfWar::FogOfWar(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}
FogOfWar::~FogOfWar() = default;
FogOfWar::FogOfWar(FogOfWar&&) noexcept = default;
FogOfWar& FogOfWar::operator=(FogOfWar&&) noexcept = default;

Result<FogOfWar> FogOfWar::create(const Config& config) {
  if (config.teams < 1 || config.teams > static_cast<int>(kMaxTeams)) {
    return make_error(ErrorCode::InvalidTeam,
                      "teams must be in [1, " + std::to_string(kMaxTeams) + "]");
  }
  return FogOfWar(std::make_unique<Impl>(config, make_my_shared<TaskPool>(config.threads)));
}

int FogOfWar::width() const noexcept { return Engine::kWidth; }
int FogOfWar::height() const noexcept { return Engine::kHeight; }
int FogOfWar::teams() const noexcept { return impl_->config.teams; }

Result<EntityId> FogOfWar::spawn_unit(const UnitDesc& desc) {
  return impl_->engine.spawn_unit(desc);
}

Result<void> FogOfWar::move_unit(EntityId id, Point to, std::optional<Facing> facing) {
  return impl_->engine.move_unit(id, to, facing);
}

Result<void> FogOfWar::remove(EntityId id) { return impl_->engine.remove(id); }

Result<EntityId> FogOfWar::place_static(const StaticDesc& desc) {
  return impl_->engine.place_static(desc);
}

Result<void> FogOfWar::set_terrain(Point at, TerrainType type) {
  return impl_->engine.set_terrain(at, type);
}

Result<TerrainType> FogOfWar::terrain(Point at) const {
  if (!Engine::in_bounds(at)) {
    return make_error(ErrorCode::OutOfBounds);
  }
  return impl_->engine.terrain_at(at);
}
Result<std::optional<EntityId>> FogOfWar::apply(const Command& command) {
  using Out = Result<std::optional<EntityId>>;
  // std::visit + перегруженный набор лямбд по альтернативам команды.
  return std::visit(
      [this](const auto& cmd) -> Out {
        using C = std::decay_t<decltype(cmd)>;
        if constexpr (std::is_same_v<C, SpawnUnit>) {
          return spawn_unit(cmd.desc).transform([](EntityId id) { return std::optional(id); });
        } else if constexpr (std::is_same_v<C, PlaceStatic>) {
          return place_static(cmd.desc).transform([](EntityId id) { return std::optional(id); });
        } else if constexpr (std::is_same_v<C, MoveUnit>) {
          return move_unit(cmd.id, cmd.to, cmd.facing).transform([] {
            return std::optional<EntityId>();
          });
        } else if constexpr (std::is_same_v<C, RemoveEntity>) {
          return remove(cmd.id).transform([] { return std::optional<EntityId>(); });
        } else {
          static_assert(std::is_same_v<C, SetTerrain>, "необработанный тип команды");
          return set_terrain(cmd.at, cmd.type).transform([] { return std::optional<EntityId>(); });
        }
      },
      command);
}

UpdateStats FogOfWar::update() { return impl_->engine.update(); }

Result<CellState> FogOfWar::cell_state(TeamId team, Point at) const {
  return impl_->engine.cell_state(team, at);
}

Result<bool> FogOfWar::is_visible(TeamId team, Point at) const {
  return cell_state(team, at).transform([](CellState s) { return s == CellState::Visible; });
}

std::size_t FogOfWar::visible_count(TeamId team) const { return impl_->engine.visible_count(team); }

std::size_t FogOfWar::explored_count(TeamId team) const {
  return impl_->engine.explored_count(team);
}

std::optional<Point> FogOfWar::position_of(EntityId id) const {
  return impl_->engine.find_source(id).transform([](const SourceView& v) { return v.pos; });
}

UpdateStats FogOfWar::stats() const { return impl_->engine.stats(); }

std::uint64_t FogOfWar::frame() const noexcept { return impl_->engine.frame_number(); }

Result<void> FogOfWar::render_bmp(const std::filesystem::path& path, TeamId team,
                                  const RenderOptions& options) const {
  if (team >= static_cast<TeamId>(impl_->config.teams)) {
    return make_error(ErrorCode::InvalidTeam);
  }
  if (options.scale < 1 || options.scale > 16) {
    return make_error(ErrorCode::InvalidArgument, "scale must be in [1, 16]");
  }
  return detail::render_frame(impl_->engine, team, options, *impl_->pool).save_bmp(path);
}

std::string_view FogOfWar::version() noexcept { return FOW_VERSION_STRING; }

bool FogOfWar::boost_enabled() noexcept { return kUsingBoostHash; }

}  // namespace fow
