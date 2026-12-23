#include <gtest/gtest.h>

#include <cstdint>
#include <list>
#include <memory>
#include <memory_resource>
#include <string>
#include <vector>

#include "fow/containers/hash.hpp"
#include "fow/containers/my_hash_map.hpp"
#include "fow/containers/my_vector.hpp"
#include "fow/memory/arena_allocator.hpp"
#include "fow/memory/my_unique_ptr.hpp"
#include "fow/memory/pool_allocator.hpp"
#include "support/alloc_counter.hpp"

using fow::testing::AllocScope;

TEST(PoolResource, ReusesSlotsAndBypassesLargeBlocks) {
  fow::PoolResource pool;
  void* a = pool.allocate(24, 8);
  void* b = pool.allocate(24, 8);
  EXPECT_NE(a, b);
  pool.deallocate(a, 24, 8);
  void* c = pool.allocate(20, 8);  // тот же класс размеров (32 байта) — тот же слот
  EXPECT_EQ(a, c);
  EXPECT_EQ(pool.stats().chunks, 1U);
  pool.deallocate(b, 24, 8);
  pool.deallocate(c, 20, 8);
  EXPECT_EQ(fow::PoolResource::slot_size(fow::PoolResource::class_index(100)), 128U);

  // Крупные и сверхвыровненные блоки идут мимо пула.
  void* big = pool.allocate(100'000, 8);
  void* aligned = pool.allocate(64, 256);
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(aligned) % 256, 0U);  // NOLINT
  EXPECT_EQ(pool.stats().large_allocations, 2U);
  pool.deallocate(big, 100'000, 8);
  pool.deallocate(aligned, 64, 256);
}

TEST(PoolResource, OneUpstreamCallForManySmallObjects) {
  fow::PoolResource pool;
  std::vector<void*> ptrs;
  ptrs.reserve(1000);
  const AllocScope scope;
  for (int i = 0; i < 1000; ++i) {
    ptrs.push_back(pool.allocate(32, 8));
  }
  // 1000 * 32 Б = 32 КБ — помещается в один блок 64 КБ (+ запись о блоке).
  EXPECT_LE(scope.news(), 3U);
  for (void* p : ptrs) {
    pool.deallocate(p, 32, 8);
  }
}

TEST(PoolAllocator, WorksWithStdAndOwnContainers) {
  using A = fow::PoolAllocator<int>;
  using Traits = std::allocator_traits<A>;
  A alloc;
  Traits::rebind_alloc<double> other(alloc);
  EXPECT_TRUE(other == alloc);  // общий ресурс после rebind
  EXPECT_FALSE(A() == alloc);   // разные пулы — разные аллокаторы

  std::list<int, A> list(alloc);
  fow::MyVector<int, A> vec(alloc);
  using MapAlloc = fow::PoolAllocator<std::pair<const int, int>>;
  fow::MyHashMap<int, int, fow::DefaultHash<int>, std::equal_to<>, MapAlloc> map{MapAlloc(alloc)};
  for (int i = 0; i < 300; ++i) {
    list.push_back(i);
    vec.push_back(i);
    map.try_emplace(i, i);
  }
  EXPECT_EQ(vec[299], 299);
  EXPECT_EQ(map.at(150), 150);
  EXPECT_GE(alloc.resource()->stats().allocations, 600U);  // узлы списка и таблицы

  // Тот же ресурс через std::pmr.
  std::pmr::vector<int> pmr_vec(alloc.resource());
  pmr_vec.assign(100, 7);
  EXPECT_EQ(pmr_vec.back(), 7);
}

TEST(PoolDeleter, ReturnsObjectToPool) {
  fow::PoolAllocator<std::string> alloc;
  std::string* raw = alloc.allocate(1);
  ::new (static_cast<void*>(raw)) std::string("pooled");
  {
    fow::my_unique_ptr<std::string, fow::PoolDeleter<std::string>> p(raw, fow::PoolDeleter(alloc));
    EXPECT_EQ(*p, "pooled");
  }
  EXPECT_EQ(alloc.resource()->stats().deallocations, 1U);
}

TEST(Arena, BumpAllocationResetAndNoHeapCalls) {
  fow::Arena arena(1024);
  auto* a = static_cast<char*>(arena.allocate(100, 1));
  auto* b = static_cast<char*>(arena.allocate(100, 1));
  EXPECT_EQ(b, a + 100);                       // линейное выделение
  static_cast<void>(arena.allocate(5000, 8));  // не помещается — новый блок
  EXPECT_EQ(arena.block_count(), 2U);
  arena.reset();
  EXPECT_EQ(arena.used(), 0U);
  EXPECT_EQ(arena.allocate(10, 1), a);  // память переиспользуется

  // После прогрева временные данные кадра не обращаются к куче.
  fow::Arena frame_arena(64 * 1024);
  for (int frame = 0; frame < 100; ++frame) {
    const AllocScope scope;
    frame_arena.reset();
    std::pmr::vector<int> v(&frame_arena);
    for (int i = 0; i < 1000; ++i) {
      v.push_back(i);
    }
    if (frame > 0) {
      EXPECT_EQ(scope.news(), 0U) << "frame " << frame;
    }
  }
}
