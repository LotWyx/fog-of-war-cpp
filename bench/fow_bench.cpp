// Бенчмарки курсового проекта:
//   1. обновления тумана на карте 256x256 (цель ТЗ — >= 1000 обновлений/с),
//      масштабирование по потокам и влияние кэша статических объектов;
//   2. constexpr-маски против построения масок во время выполнения;
//   3. собственные контейнеры против std::vector / std::unordered_map;
//   4. пул и арена против std::allocator в игровом цикле (1000+ объектов),
//      с подсчётом вызовов operator new;
//   5. ускорение многопоточной обработки изображения.
//
// Запуск: fow_bench [--quick] [--csv results.csv]
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <fstream>
#include <iostream>
#include <list>
#include <memory_resource>
#include <numeric>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../tests/support/alloc_counter.hpp"
#include "fow/concurrency/task_pool.hpp"
#include "fow/containers/my_hash_map.hpp"
#include "fow/containers/my_vector.hpp"
#include "fow/core/fog_engine.hpp"
#include "fow/core/masks.hpp"
#include "fow/core/reference.hpp"
#include "fow/image/image.hpp"
#include "fow/image/image_processor.hpp"
#include "fow/memory/arena_allocator.hpp"
#include "fow/memory/my_shared_ptr.hpp"
#include "fow/memory/pool_allocator.hpp"

namespace {

using Clock = std::chrono::steady_clock;

struct Result {
  std::string section;
  std::string name;
  double value;
  std::string unit;
};

std::vector<Result> g_results;

void report(std::string_view section, std::string name, double value, std::string unit) {
  std::cout << std::format("  {:<52} {:>14.2f} {}\n", name, value, unit);
  g_results.push_back({std::string(section), std::move(name), value, std::move(unit)});
}

template <typename F>
double measure_ms(F&& fn) {
  const auto t0 = Clock::now();
  fn();
  return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

// Не даём оптимизатору выбросить результат.
template <typename T>
void keep(const T& value) {
  static volatile std::size_t sink = 0;
  sink = sink + static_cast<std::size_t>(value);
}

// ------------------------------------------------------------------ 1. туман
using Engine256 = fow::FogEngine<256, 256, 4>;

double fog_updates_per_second(unsigned threads, int units, int statics, bool cache, int updates) {
  Engine256::Options opt;
  opt.teams = 2;
  opt.use_static_cache = cache;
  auto pool = fow::make_my_shared<fow::TaskPool>(threads);
  auto engine = std::make_unique<Engine256>(opt, pool);
  engine->generate_terrain(42);
  fow::SplitMix64 rng(7);
  std::vector<fow::EntityId> ids;
  for (int i = 0; i < statics; ++i) {
    static_cast<void>(engine->place_static(
        {static_cast<fow::TeamId>(i % 2), {rng.uniform(0, 255), rng.uniform(0, 255)}, 12}));
  }
  for (int i = 0; i < units; ++i) {
    const bool scout = i % 3 == 0;
    auto id = engine->spawn_unit({static_cast<fow::TeamId>(i % 2),
                                  {rng.uniform(0, 255), rng.uniform(0, 255)},
                                  scout ? 12 : 8,
                                  scout ? fow::VisionShape::Sector90 : fow::VisionShape::Circle,
                                  static_cast<fow::Facing>(i % 8)});
    ids.push_back(*id);
  }
  for (int i = 0; i < 10; ++i) {
    engine->update();
  }
  const double ms = measure_ms([&] {
    for (int u = 0; u < updates; ++u) {
      // Каждый кадр часть юнитов сдвигается — как в реальной игре.
      for (std::size_t k = static_cast<std::size_t>(u) % 4; k < ids.size(); k += 4) {
        static_cast<void>(engine->move_unit(ids[k], {rng.uniform(0, 255), rng.uniform(0, 255)}));
      }
      engine->update();
    }
  });
  return updates / (ms / 1000.0);
}

void bench_fog(bool quick) {
  std::cout << "\n[1] Fog of War updates, map 256x256, 2 teams\n";
  const int updates = quick ? 200 : 1000;
  const unsigned hw = fow::TaskPool::hardware_threads();
  std::vector<unsigned> thread_counts{1, 2, 4, 8};
  if (hw > 8) {
    thread_counts.push_back(hw);
  }
  for (const int units : {64, 256, 1024}) {
    for (const unsigned t : thread_counts) {
      if (quick && units == 1024 && t > 2) {
        continue;
      }
      report("fog", std::format("{} units, 16 buildings, {} thread(s)", units, t),
             fog_updates_per_second(t, units, 16, true, updates), "updates/s");
    }
  }
  std::cout << "  -- static cache (64 units, 96 buildings, 1 thread)\n";
  report("fog-cache", "cache ON  (only dynamic sources recomputed)",
         fog_updates_per_second(1, 64, 96, true, updates), "updates/s");
  report("fog-cache", "cache OFF (everything recomputed every frame)",
         fog_updates_per_second(1, 64, 96, false, updates), "updates/s");
}

// ------------------------------------------------------------------ 2. маски
void bench_masks(bool quick) {
  std::cout << "\n[2] Visibility masks: constexpr table vs runtime generation\n";
  const int reps = quick ? 2000 : 20000;
  volatile int radius_source = 12;  // радиус неизвестен компилятору
  std::size_t acc = 0;
  const double lookup_ms = measure_ms([&] {
    for (int i = 0; i < reps; ++i) {
      const int r = (radius_source + i) % (fow::kMaxVisionRadius + 1);
      acc += fow::mask_for(fow::VisionShape::Sector90, r, fow::Facing::North).count();
    }
  });
  const double runtime_ms = measure_ms([&] {
    for (int i = 0; i < reps; ++i) {
      const int r = (radius_source + i) % (fow::kMaxVisionRadius + 1);
      acc += fow::make_sector_mask(r, fow::Facing::North).count();
    }
  });
  const double bfs_ms = measure_ms([&] {
    for (int i = 0; i < reps / 20; ++i) {
      const int r = (radius_source + i) % (fow::kMaxVisionRadius + 1);
      const auto m = fow::reference::bfs_mask(r, fow::VisionShape::Sector90, fow::Facing::North);
      acc += static_cast<std::size_t>(std::count(m.begin(), m.end(), true));
    }
  });
  keep(acc);
  report("masks", "constexpr library lookup", lookup_ms * 1e6 / reps, "ns/mask");
  report("masks", "runtime integer generation", runtime_ms * 1e6 / reps, "ns/mask");
  report("masks", "reference BFS (double, atan2)", bfs_ms * 1e6 / (reps / 20.0), "ns/mask");
}

// ------------------------------------------------------------------ 3. контейнеры
void bench_containers(bool quick) {
  std::cout << "\n[3] Containers: fow vs std\n";
  const int n = quick ? 200'000 : 2'000'000;

  const double my_push = measure_ms([&] {
    fow::MyVector<int> v;
    for (int i = 0; i < n; ++i) {
      v.push_back(i);
    }
    keep(std::accumulate(v.begin(), v.end(), 0LL));
  });
  const double std_push = measure_ms([&] {
    std::vector<int> v;
    for (int i = 0; i < n; ++i) {
      v.push_back(i);
    }
    keep(std::accumulate(v.begin(), v.end(), 0LL));
  });
  report("containers", std::format("MyVector push_back+sum x{}", n), my_push, "ms");
  report("containers", std::format("std::vector push_back+sum x{}", n), std_push, "ms");

  const int m = n / 4;
  const double my_map = measure_ms([&] {
    fow::MyHashMap<std::uint32_t, std::uint32_t> map;
    for (int i = 0; i < m; ++i) {
      map.try_emplace(static_cast<std::uint32_t>(i * 7), static_cast<std::uint32_t>(i));
    }
    std::uint64_t sum = 0;
    for (int i = 0; i < m; ++i) {
      sum += map.find(static_cast<std::uint32_t>(i * 7))->second;
    }
    keep(sum);
  });
  const double std_map = measure_ms([&] {
    std::unordered_map<std::uint32_t, std::uint32_t> map;
    for (int i = 0; i < m; ++i) {
      map.try_emplace(static_cast<std::uint32_t>(i * 7), static_cast<std::uint32_t>(i));
    }
    std::uint64_t sum = 0;
    for (int i = 0; i < m; ++i) {
      sum += map.find(static_cast<std::uint32_t>(i * 7))->second;
    }
    keep(sum);
  });
  const double pool_map = measure_ms([&] {
    fow::MyHashMap<std::uint32_t, std::uint32_t, fow::DefaultHash<std::uint32_t>, std::equal_to<>,
                   fow::PoolAllocator<std::pair<const std::uint32_t, std::uint32_t>>>
        map;
    for (int i = 0; i < m; ++i) {
      map.try_emplace(static_cast<std::uint32_t>(i * 7), static_cast<std::uint32_t>(i));
    }
    std::uint64_t sum = 0;
    for (int i = 0; i < m; ++i) {
      sum += map.find(static_cast<std::uint32_t>(i * 7))->second;
    }
    keep(sum);
  });
  report("containers", std::format("MyHashMap insert+find x{}", m), my_map, "ms");
  report("containers", std::format("MyHashMap<PoolAllocator> insert+find x{}", m), pool_map, "ms");
  report("containers", std::format("std::unordered_map insert+find x{}", m), std_map, "ms");
}

// ------------------------------------------------------------------ 4. аллокаторы
struct Projectile {
  float x, y, vx, vy;
  std::uint32_t owner;
  std::uint32_t ttl;
};

template <typename Alloc>
std::pair<double, double> projectile_loop(int frames, int per_frame, Alloc alloc) {
  // Узловой контейнер: каждый снаряд — отдельная аллокация.
  std::list<Projectile, Alloc> live(alloc);
  const fow::testing::AllocScope scope;
  const double ms = measure_ms([&] {
    for (int f = 0; f < frames; ++f) {
      for (int i = 0; i < per_frame; ++i) {
        live.push_back({0.F, 0.F, 1.F, 0.5F, static_cast<std::uint32_t>(i), 3});
      }
      // Снаряды живут 3 кадра.
      for (auto it = live.begin(); it != live.end();) {
        it = --it->ttl == 0 ? live.erase(it) : std::next(it);
      }
    }
    live.clear();
  });
  return {ms, static_cast<double>(scope.news()) / frames};
}

void bench_allocators(bool quick) {
  std::cout << "\n[4] Allocators in a game loop (1500 projectiles spawned per frame)\n";
  const int frames = quick ? 200 : 2000;
  const int per_frame = 1500;

  const auto [std_ms, std_news] = projectile_loop(frames, per_frame, std::allocator<Projectile>());
  const auto [pool_ms, pool_news] =
      projectile_loop(frames, per_frame, fow::PoolAllocator<Projectile>());
  report("allocators", "std::allocator: time", std_ms, "ms");
  report("allocators", "std::allocator: operator new calls", std_news, "per frame");
  report("allocators", "PoolAllocator: time", pool_ms, "ms");
  report("allocators", "PoolAllocator: operator new calls", pool_news, "per frame");

  // Временные данные кадра: std::vector против std::pmr::vector на арене.
  const fow::testing::AllocScope s1;
  const double vec_ms = measure_ms([&] {
    for (int f = 0; f < frames; ++f) {
      std::vector<std::uint32_t> visible;
      for (std::uint32_t i = 0; i < 2000; ++i) {
        visible.push_back(i);
      }
      keep(visible.size());
    }
  });
  const double vec_news = static_cast<double>(s1.news()) / frames;
  fow::Arena arena(64 * 1024);
  const fow::testing::AllocScope s2;
  const double arena_ms = measure_ms([&] {
    for (int f = 0; f < frames; ++f) {
      arena.reset();
      std::pmr::vector<std::uint32_t> visible(&arena);
      for (std::uint32_t i = 0; i < 2000; ++i) {
        visible.push_back(i);
      }
      keep(visible.size());
    }
  });
  const double arena_news = static_cast<double>(s2.news()) / frames;
  report("allocators", "per-frame std::vector: time", vec_ms, "ms");
  report("allocators", "per-frame std::vector: operator new calls", vec_news, "per frame");
  report("allocators", "per-frame pmr::vector on Arena: time", arena_ms, "ms");
  report("allocators", "per-frame pmr::vector on Arena: operator new calls", arena_news,
         "per frame");
}

// ------------------------------------------------------------------ 5. изображения
void bench_images(bool quick) {
  const std::size_t side = quick ? 1024 : 4096;
  std::cout << std::format("\n[5] Image processing {}x{} (brightness + tint)\n", side, side);
  fow::Image img(side, side, fow::Rgba{100, 120, 140, 255});
  double base = 0.0;
  for (const unsigned t : {1U, 2U, 4U, 8U}) {
    fow::TaskPool pool(t);
    const double ms = measure_ms([&] {
      fow::imaging::adjust_brightness(img, 1, pool);
      static_cast<void>(fow::imaging::tint(img, {255, 0, 0, 255}, 0.1F, pool));
    });
    if (t == 1) {
      base = ms;
    }
    report("images", std::format("{} thread(s): time", t), ms, "ms");
    report("images", std::format("{} thread(s): speed-up", t), base / ms, "x");
  }
}

}  // namespace

int main(int argc, char** argv) {
  bool quick = false;
  std::string csv;
  for (int i = 1; i < argc; ++i) {
    const std::string_view a = argv[i];  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    if (a == "--quick") {
      quick = true;
    } else if (a == "--csv" && i + 1 < argc) {
      csv = argv[++i];  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    }
  }
  std::cout << std::format("fow benchmarks ({} mode, {} hardware threads)\n",
                           quick ? "quick" : "full", fow::TaskPool::hardware_threads());
  bench_fog(quick);
  bench_masks(quick);
  bench_containers(quick);
  bench_allocators(quick);
  bench_images(quick);

  if (!csv.empty()) {
    std::ofstream out(csv);
    out << "section,name,value,unit\n";
    for (const auto& r : g_results) {
      out << std::format("{},\"{}\",{:.4f},{}\n", r.section, r.name, r.value, r.unit);
    }
    std::cout << "\nresults written to " << csv << '\n';
  }
  return 0;
}
