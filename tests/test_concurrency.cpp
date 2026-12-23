// Многопоточность: пул задач и одновременная работа логики и рендера.
// Эти тесты особенно полезны под ThreadSanitizer (пресет tsan).
#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

#include "fow/concurrency/task_pool.hpp"
#include "fow/core/fog_engine.hpp"

TEST(TaskPool, SplitsRangeIntoNonEmptyParts) {
  fow::TaskPool pool(4);
  EXPECT_EQ(pool.size(), 4U);
  for (const std::size_t n : {1UL, 3UL, 7UL, 1001UL}) {
    std::vector<std::atomic<int>> hits(n);
    const unsigned parts = pool.parallel_for(n, [&](std::size_t b, std::size_t e, unsigned part) {
      EXPECT_LT(b, e);  // пустых частей не бывает
      EXPECT_LT(part, 4U);
      for (std::size_t i = b; i < e; ++i) {
        hits[i].fetch_add(1);
      }
    });
    EXPECT_LE(parts, std::min<std::size_t>(4, n));
    for (std::size_t i = 0; i < n; ++i) {
      EXPECT_EQ(hits[i].load(), 1) << "n=" << n << " i=" << i;
    }
  }
  EXPECT_EQ(pool.parallel_for(0, [](std::size_t, std::size_t, unsigned) { FAIL(); }), 0U);

  // Пул из одного исполнителя работает в вызывающем потоке.
  fow::TaskPool inline_pool(1);
  const auto caller = std::this_thread::get_id();
  inline_pool.parallel_for(10, [&](std::size_t b, std::size_t e, unsigned) {
    EXPECT_EQ(std::this_thread::get_id(), caller);
    EXPECT_EQ(e - b, 10U);
  });
}

TEST(TaskPool, PropagatesExceptionsAndServesConcurrentCallers) {
  fow::TaskPool pool(4);
  EXPECT_THROW(pool.parallel_for(30,
                                 [](std::size_t b, std::size_t, unsigned) {
                                   if (b > 0) {
                                     throw std::runtime_error("boom");
                                   }
                                 }),
               std::runtime_error);
  // После исключения пул остаётся рабочим и обслуживает несколько вызывающих сразу.
  std::atomic<long> total{0};
  {
    std::vector<std::jthread> callers;
    for (int c = 0; c < 4; ++c) {
      callers.emplace_back([&] {
        for (int rep = 0; rep < 20; ++rep) {
          pool.parallel_for(100, [&](std::size_t b, std::size_t e, unsigned) {
            total.fetch_add(static_cast<long>(e - b));
          });
        }
      });
    }
  }
  EXPECT_EQ(total.load(), 4L * 20 * 100);
}

TEST(EngineConcurrency, RenderersReadWhileLogicUpdates) {
  using Engine = fow::FogEngine<64, 64, 2>;
  auto pool = fow::make_my_shared<fow::TaskPool>(3U);
  Engine::Options opt;
  opt.parallel_threshold = 8;
  auto engine = std::make_unique<Engine>(opt, pool);
  engine->generate_terrain(5);
  std::vector<fow::EntityId> ids;
  for (int i = 0; i < 40; ++i) {
    ids.push_back(*engine->spawn_unit({static_cast<fow::TeamId>(i % 2), {i, i}, 6}));
  }
  static_cast<void>(engine->place_static({0, {32, 32}, 10}));

  std::atomic<bool> inconsistent{false};
  std::atomic<long> reads{0};
  {
    std::vector<std::jthread> renderers;
    for (int r = 0; r < 3; ++r) {
      renderers.emplace_back([&](const std::stop_token& stop) {
        std::uint64_t last_frame = 0;
        while (!stop.stop_requested()) {
          engine->read([&](const Engine::Frame& f) {
            // Номер кадра монотонен, а видимое всегда входит в исследованное.
            if (f.number < last_frame) {
              inconsistent = true;
            }
            last_frame = f.number;
            for (std::size_t t = 0; t < 2; ++t) {
              if ((f.grid.visible(t) & ~f.grid.explored(t)).any()) {
                inconsistent = true;
              }
            }
          });
          static_cast<void>(engine->cell_state(1, {10, 10}));
          reads.fetch_add(1);
        }
      });
    }
    fow::SplitMix64 rng(1);
    for (int frame = 0; frame < 150; ++frame) {
      for (const auto id : ids) {
        static_cast<void>(engine->move_unit(id, {rng.uniform(0, 63), rng.uniform(0, 63)}));
      }
      if (frame % 10 == 0) {
        static_cast<void>(
            engine->set_terrain({rng.uniform(0, 63), rng.uniform(0, 63)}, fow::TerrainType::Wall));
      }
      engine->update();
    }
    // Даём читателям гарантированно поработать хотя бы немного.
    while (reads.load() < 10) {
      std::this_thread::yield();
    }
  }  // jthread: request_stop + join
  EXPECT_FALSE(inconsistent.load());
  EXPECT_EQ(engine->frame_number(), 150U);
  EXPECT_GT(reads.load(), 0);
}

TEST(EngineConcurrency, CommandsFromManyThreads) {
  using Engine = fow::FogEngine<64, 64, 4>;
  auto engine = std::make_unique<Engine>();
  {
    std::vector<std::jthread> producers;
    for (int t = 0; t < 4; ++t) {
      producers.emplace_back([&, t] {
        for (int i = 0; i < 50; ++i) {
          auto id = engine->spawn_unit({static_cast<fow::TeamId>(t), {i, t * 10}, 2});
          ASSERT_TRUE(id.has_value());
          if (i % 2 == 0) {
            ASSERT_TRUE(engine->remove(*id).has_value());
          }
        }
      });
    }
    producers.emplace_back([&] {
      for (int i = 0; i < 30; ++i) {
        engine->update();
      }
    });
  }
  EXPECT_EQ(engine->update().dynamic_sources, 4U * 25U);
}
