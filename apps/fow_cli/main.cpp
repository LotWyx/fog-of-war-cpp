// fow_cli — консольная утилита: демонстрация тумана войны, бенчмарк и
// многопоточная обработка BMP-изображений.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "args.hpp"
#include "fow/concurrency/task_pool.hpp"
#include "fow/core/config.hpp"
#include "fow/core/terrain.hpp"
#include "fow/fog_of_war.hpp"
#include "fow/image/image.hpp"
#include "fow/image/image_processor.hpp"

namespace {

using fow::cli::Args;

constexpr std::string_view kUsage = R"(fow_cli — Fog of War demo and tools

Usage:
  fow_cli demo  [--teams N] [--units N] [--towers N] [--steps N] [--seed S]
                [--threads N] [--team T] [--scale S] [--out FILE.bmp] [--no-cache]
  fow_cli bench [--units N] [--towers N] [--updates N] [--threads N] [--no-cache]
  fow_cli brightness <in.bmp> <out.bmp> <delta>             [--threads N]
  fow_cli tint       <in.bmp> <out.bmp> <r> <g> <b> <0..1>  [--threads N]
  fow_cli overlay    <dst.bmp> <src.bmp> <out.bmp> <x> <y> <alpha 0..1> [--threads N]
  fow_cli version
)";

int fail(const fow::Error& e) {
  std::cerr << std::format("error [{}]: {}\n", fow::to_string(e.code), e.message);
  return 2;
}

// Вспомогательный макрос: распаковать Result или вернуть код ошибки.
#define FOW_TRY(var, expr)        \
  auto var##_r = (expr);          \
  if (!var##_r) {                 \
    return fail(var##_r.error()); \
  }                               \
  auto var = std::move(*var##_r)  // NOLINT(bugprone-macro-parentheses)

struct WorldOptions {
  fow::FogOfWar::Config config;
  int units = 24;
  int towers = 3;
};

fow::Result<WorldOptions> parse_world(const Args& args) {
  WorldOptions w;
  auto teams = args.get<int>("teams", 2);
  auto threads = args.get<unsigned>("threads", 0U);
  auto seed = args.get<std::uint64_t>("seed", 42ULL);
  auto units = args.get<int>("units", 24);
  auto towers = args.get<int>("towers", 3);
  for (const auto* r : {&teams, &units, &towers}) {
    if (!*r) {
      return std::unexpected(r->error());
    }
  }
  if (!threads) {
    return std::unexpected(threads.error());
  }
  if (!seed) {
    return std::unexpected(seed.error());
  }
  w.config.teams = *teams;
  w.config.threads = *threads;
  w.config.terrain_seed = *seed;
  w.config.use_static_cache = !args.has("no-cache");
  w.units = *units;
  w.towers = *towers;
  return w;
}

// Найти проходимую клетку рядом с (x, y).
fow::Point find_walkable(const fow::FogOfWar& world, fow::SplitMix64& rng, int x0, int y0,
                         int spread) {
  for (int attempt = 0; attempt < 200; ++attempt) {
    const fow::Point p{std::clamp(x0 + rng.uniform(-spread, spread), 0, world.width() - 1),
                       std::clamp(y0 + rng.uniform(-spread, spread), 0, world.height() - 1)};
    if (auto t = world.terrain(p); t && fow::is_walkable(*t)) {
      return p;
    }
  }
  return {x0, y0};
}

// Юнит демо-сценария: id в мире и текущее направление движения.
struct Walker {
  fow::EntityId id;
  fow::Facing facing;
};

struct Population {
  std::vector<Walker> units;
};

// Смещение на одну клетку для каждого направления (порядок как в fow::Facing, ось y вниз).
constexpr std::array<fow::Point, 8> kStep{
    {{1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}, {0, 1}, {1, 1}}};

fow::Facing random_facing(fow::SplitMix64& rng) {
  return static_cast<fow::Facing>(rng.uniform(0, 7));
}

fow::Result<Population> populate(fow::FogOfWar& world, const WorldOptions& w, std::uint64_t seed) {
  fow::SplitMix64 rng(seed ^ 0xABCDEFULL);
  Population pop;
  const int n = world.width();
  // Базы команд — в разных углах карты.
  const std::array<fow::Point, 4> bases{
      {{n / 6, n / 6}, {5 * n / 6, 5 * n / 6}, {5 * n / 6, n / 6}, {n / 6, 5 * n / 6}}};
  for (int team = 0; team < world.teams(); ++team) {
    const fow::Point base = bases[static_cast<std::size_t>(team)];
    for (int i = 0; i < w.towers; ++i) {
      const fow::Point p = find_walkable(world, rng, base.x, base.y, n / 8);
      auto id = world.place_static({static_cast<fow::TeamId>(team), p, 10});
      if (!id) {
        return std::unexpected(id.error());
      }
    }
    for (int i = 0; i < w.units; ++i) {
      const fow::Point p = find_walkable(world, rng, base.x, base.y, n / 10);
      const bool scout = i % 3 == 0;  // каждый третий — разведчик с узким сектором обзора
      fow::UnitDesc d{static_cast<fow::TeamId>(team), p, scout ? 12 : 6,
                      scout ? fow::VisionShape::Sector90 : fow::VisionShape::Circle,
                      random_facing(rng)};
      // Создание через команду (std::variant) — как это делала бы игровая логика.
      auto created = world.apply(fow::SpawnUnit{d});
      if (!created) {
        return std::unexpected(created.error());
      }
      if (const std::optional<fow::EntityId>& id = *created; id.has_value()) {
        pop.units.push_back({*id, d.facing});
      }
    }
  }
  return pop;
}

// Один шаг движения: юнит идёт по направлению взгляда и с вероятностью 1/8
// поворачивает в случайную сторону. Упёршись в непроходимую клетку или край
// карты, он остаётся на месте и разворачивается в случайном направлении.
void step_units(fow::FogOfWar& world, Population& pop, fow::SplitMix64& rng) {
  for (Walker& u : pop.units) {
    const auto pos = world.position_of(u.id);
    if (!pos) {
      continue;
    }
    if (rng.uniform(0, 7) == 0) {
      u.facing = random_facing(rng);
    }
    const fow::Point d = kStep[static_cast<std::size_t>(u.facing)];
    fow::Point next{pos->x + d.x, pos->y + d.y};
    if (auto t = world.terrain(next); !t || !fow::is_walkable(*t)) {
      next = *pos;  // путь закрыт: поворачиваемся на месте
      u.facing = random_facing(rng);
    }
    [[maybe_unused]] const auto moved = world.apply(fow::MoveUnit{u.id, next, u.facing});
  }
}

int run_demo(const Args& args) {
  FOW_TRY(w, parse_world(args));
  FOW_TRY(steps, args.get<int>("steps", 300));
  FOW_TRY(team, args.get<int>("team", 0));
  FOW_TRY(scale, args.get<int>("scale", 3));
  FOW_TRY(out, args.get<std::string>("out", "fog.bmp"));

  FOW_TRY(world, fow::FogOfWar::create(w.config));
  FOW_TRY(pop, populate(world, w, w.config.terrain_seed));

  // Поток «рендера»: параллельно с логикой читает кадры под shared_lock.
  std::atomic<std::uint64_t> reads{0};
  std::jthread render_thread([&](const std::stop_token& stop) {
    while (!stop.stop_requested()) {
      static_cast<void>(world.visible_count(static_cast<fow::TeamId>(team)));
      reads.fetch_add(1, std::memory_order_relaxed);
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
  });

  fow::SplitMix64 rng(w.config.terrain_seed + 7);
  fow::RenderOptions ropt;
  ropt.scale = scale;
  const auto t0 = std::chrono::steady_clock::now();
  fow::UpdateStats st{};
  for (int s = 0; s < steps; ++s) {
    step_units(world, pop, rng);
    st = world.update();
  }
  const double total_ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  render_thread.request_stop();
  render_thread.join();

  if (auto ok = world.render_bmp(out, static_cast<fow::TeamId>(team), ropt); !ok) {
    return fail(ok.error());
  }

  const double cells = static_cast<double>(world.width()) * world.height();
  std::cout << std::format("map {}x{}, teams {}, units {}, static {}, threads {}\n", world.width(),
                           world.height(), world.teams(), st.dynamic_sources, st.static_sources,
                           st.threads_used);
  std::cout << std::format("{} steps in {:.1f} ms; avg update {:.3f} ms ({:.0f} updates/s)\n",
                           steps, total_ms, st.avg_update_ms,
                           st.avg_update_ms > 0 ? 1000.0 / st.avg_update_ms : 0.0);
  for (int t = 0; t < world.teams(); ++t) {
    const auto tid = static_cast<fow::TeamId>(t);
    std::cout << std::format("team {}: visible {:5.1f}%, explored {:5.1f}%\n", t,
                             100.0 * static_cast<double>(world.visible_count(tid)) / cells,
                             100.0 * static_cast<double>(world.explored_count(tid)) / cells);
  }
  std::cout << std::format("render thread made {} concurrent reads\n", reads.load());
  std::cout << std::format("frame for team {} written to {}\n", team, out);
  return 0;
}

int run_bench(const Args& args) {
  FOW_TRY(w, parse_world(args));
  FOW_TRY(updates, args.get<int>("updates", 2000));
  FOW_TRY(world, fow::FogOfWar::create(w.config));
  FOW_TRY(pop, populate(world, w, w.config.terrain_seed));
  fow::SplitMix64 rng(1);
  for (int i = 0; i < 20; ++i) {  // прогрев
    world.update();
  }
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < updates; ++i) {
    if (i % 4 == 0) {
      step_units(world, pop, rng);
    }
    world.update();
  }
  const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  const auto st = world.stats();
  std::cout << std::format(
      "{}x{} map, {} units, {} static, threads {}: {} updates in {:.3f} s -> {:.0f} updates/s "
      "(target >= 1000)\n",
      world.width(), world.height(), st.dynamic_sources, st.static_sources, st.threads_used,
      updates, sec, updates / sec);
  return updates / sec >= 1000.0 ? 0 : 1;
}

int run_image(const Args& args, const std::string& cmd) {
  const auto& p = args.positional();
  FOW_TRY(threads, args.get<unsigned>("threads", 0U));
  const std::size_t need = cmd == "brightness" ? 4 : 7;
  if (p.size() != need) {
    std::cerr << kUsage;
    return 1;
  }
  const std::size_t out_index = cmd == "overlay" ? 3 : 2;
  FOW_TRY(img, fow::Image::load_bmp(p[1]));
  fow::TaskPool pool(threads);

  const auto t0 = std::chrono::steady_clock::now();
  if (cmd == "brightness") {
    FOW_TRY(delta, Args::parse<int>(p[3], "delta"));
    fow::imaging::adjust_brightness(img, delta, pool);
  } else if (cmd == "tint") {
    FOW_TRY(r, Args::parse<int>(p[3], "r"));
    FOW_TRY(g, Args::parse<int>(p[4], "g"));
    FOW_TRY(b, Args::parse<int>(p[5], "b"));
    FOW_TRY(strength, Args::parse<float>(p[6], "strength"));
    const fow::Rgba color{static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g),
                          static_cast<std::uint8_t>(b), 255};
    if (auto ok = fow::imaging::tint(img, color, strength, pool); !ok) {
      return fail(ok.error());
    }
  } else if (cmd == "overlay") {
    FOW_TRY(layer, fow::Image::load_bmp(p[2]));
    FOW_TRY(x, Args::parse<long>(p[4], "x"));
    FOW_TRY(y, Args::parse<long>(p[5], "y"));
    FOW_TRY(alpha, Args::parse<float>(p[6], "alpha"));
    if (auto ok = fow::imaging::overlay(img, layer, x, y, alpha, pool); !ok) {
      return fail(ok.error());
    }
  }
  const double ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

  if (auto ok = img.save_bmp(p[out_index]); !ok) {
    return fail(ok.error());
  }
  std::cout << std::format("{}: {}x{} processed in {:.2f} ms -> {}\n", cmd, img.width(),
                           img.height(), ms, p[out_index]);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const Args args(argc, argv);
  if (args.positional().empty() || args.has("help")) {
    std::cout << kUsage;
    return args.positional().empty() && !args.has("help") ? 1 : 0;
  }
  const std::string& cmd = args.positional().front();
  try {
    if (cmd == "demo") {
      return run_demo(args);
    }
    if (cmd == "bench") {
      return run_bench(args);
    }
    if (cmd == "brightness" || cmd == "tint" || cmd == "overlay") {
      return run_image(args, cmd);
    }
    if (cmd == "version") {
      std::cout << std::format("fow {} (boost::hash: {})\n", fow::FogOfWar::version(),
                               fow::FogOfWar::boost_enabled() ? "yes" : "no");
      return 0;
    }
  } catch (const std::exception& e) {
    std::cerr << "fatal: " << e.what() << '\n';
    return 3;
  }
  std::cerr << "unknown command '" << cmd << "'\n\n" << kUsage;
  return 1;
}
