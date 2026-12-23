#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <numeric>
#include <ranges>
#include <string>
#include <unordered_map>
#include <vector>

#include "fow/containers/hash.hpp"
#include "fow/containers/my_hash_map.hpp"
#include "fow/containers/my_vector.hpp"
#include "fow/containers/ring_buffer.hpp"
#include "fow/core/terrain.hpp"
#include "fow/memory/pool_allocator.hpp"

// Концепты проверяются при компиляции — «двойная защита» интерфейса.
static_assert(fow::Container<fow::MyVector<std::string>>);
static_assert(!fow::Container<int>);
static_assert(fow::AssociativeContainer<fow::MyHashMap<fow::Point, int>>);
static_assert(!fow::AssociativeContainer<fow::MyVector<int>>);
static_assert(std::ranges::random_access_range<fow::MyVector<int>>);
static_assert(std::ranges::forward_range<fow::MyHashMap<int, int>>);

// -------------------------------------------------------------- MyVector
TEST(MyVector, GrowEraseResize) {
  fow::MyVector<int> v;
  for (int i = 0; i < 1000; ++i) {
    v.push_back(i);
  }
  EXPECT_EQ(v.size(), 1000U);
  EXPECT_EQ(v.back(), 999);
  EXPECT_EQ(std::accumulate(v.begin(), v.end(), 0), 999 * 1000 / 2);

  v = fow::MyVector<int>{0, 1, 2, 3, 4, 5};
  EXPECT_EQ(*v.erase(v.begin() + 1), 2);
  v.swap_remove(0);  // последний элемент (5) переезжает на место 0 за O(1)
  EXPECT_EQ(v[0], 5);
  EXPECT_EQ(v.size(), 4U);
  v.resize(8, 42);
  EXPECT_EQ(v[7], 42);
  v.resize(2);
  v.shrink_to_fit();
  EXPECT_EQ(v.capacity(), 2U);
  EXPECT_THROW(static_cast<void>(v.at(5)), std::out_of_range);

  fow::MyVector<std::unique_ptr<int>> owners;  // элементы, которые можно только перемещать
  for (int i = 0; i < 20; ++i) {
    owners.emplace_back(std::make_unique<int>(i));
  }
  owners.swap_remove(0);
  EXPECT_EQ(*owners[0], 19);
}

TEST(MyVector, IteratorsWorkWithStdAlgorithmsAndRanges) {
  fow::MyVector<int> v{5, 3, 9, 1, 7};
  std::sort(v.begin(), v.end());  // требует random_access_iterator
  EXPECT_TRUE(std::is_sorted(v.begin(), v.end()));
  EXPECT_TRUE(std::binary_search(v.begin(), v.end(), 7));
  auto it = v.begin();
  it += 2;
  EXPECT_EQ(*it, 5);
  EXPECT_EQ(it[1], 7);
  EXPECT_EQ(v.end() - v.begin(), 5);
  fow::MyVector<int>::const_iterator cit = it;  // iterator -> const_iterator
  EXPECT_EQ(*cit, 5);
  auto big = v | std::views::filter([](int x) { return x > 4; });
  EXPECT_EQ(std::ranges::distance(big), 3);
}

TEST(MyVector, CopyAndMove) {
  fow::MyVector<std::string> a{"fog", "of", "war"};
  fow::MyVector<std::string> b = a;
  EXPECT_EQ(a, b);
  b[0] = "FOG";
  EXPECT_NE(a[0], b[0]);
  fow::MyVector<std::string> c = std::move(b);
  EXPECT_TRUE(b.empty());  // NOLINT(bugprone-use-after-move)
  a = c;
  EXPECT_EQ(a[0], "FOG");
  // Аргумент push_back ссылается на старый буфер, который освобождается при росте.
  fow::MyVector<std::string> d{"a", "b", "c", "d"};
  ASSERT_EQ(d.size(), d.capacity());
  d.push_back(d[0]);
  EXPECT_EQ(d.back(), "a");
}

// -------------------------------------------------------------- MyHashMap
TEST(MyHashMap, BasicOperationsAndPointKeys) {
  fow::MyHashMap<int, std::string> m;
  EXPECT_TRUE(m.try_emplace(1, "one").second);
  EXPECT_FALSE(m.try_emplace(1, "uno").second);  // ключ уже есть
  m[2] = "two";
  m.insert({3, "three"});
  EXPECT_EQ(m.size(), 3U);
  EXPECT_EQ(m.find(3)->second, "three");
  EXPECT_EQ(m.find(4), m.end());
  EXPECT_THROW(static_cast<void>(m.at(4)), std::out_of_range);
  m.insert_or_assign(1, std::string("ONE"));
  EXPECT_EQ(m.at(1), "ONE");
  EXPECT_EQ(m.erase(2), 1U);
  EXPECT_FALSE(m.contains(2));

  // hash_value(Point) находится через ADL — и boost::hash, и запасной вариант.
  fow::MyHashMap<fow::Point, int> points;
  points[{1, 2}] = 12;
  points[{2, 1}] = 21;
  EXPECT_EQ((points.at({1, 2})), 12);
  EXPECT_EQ(fow::DefaultHash<fow::Point>{}({3, 4}), fow::hash_value(fow::Point{3, 4}));
}

TEST(MyHashMap, RehashCopyAndMove) {
  fow::MyHashMap<std::uint32_t, std::uint32_t> a;
  const std::size_t initial = a.bucket_count();
  for (std::uint32_t i = 0; i < 10'000; ++i) {
    a.try_emplace(i, i * 2);
  }
  EXPECT_GT(a.bucket_count(), initial);
  EXPECT_LE(a.load_factor(), 1.0F);
  std::size_t visited = 0;
  for (const auto& [k, v] : a) {
    EXPECT_EQ(v, k * 2);
    ++visited;
  }
  EXPECT_EQ(visited, a.size());

  auto b = a;
  EXPECT_EQ(b.size(), 10'000U);
  auto c = std::move(a);
  EXPECT_EQ(c.size(), 10'000U);
  a[7] = 7;  // NOLINT(bugprone-use-after-move) — перемещённый объект пригоден к работе
  EXPECT_EQ(a.size(), 1U);
  c.swap(a);
  EXPECT_EQ(c.size(), 1U);
  b.clear();
  EXPECT_TRUE(b.empty());
}

TEST(MyHashMap, AgreesWithUnorderedMapOnRandomOps) {
  fow::MyHashMap<int, int> mine;
  std::unordered_map<int, int> ref;
  fow::SplitMix64 rng(17);
  for (int op = 0; op < 20'000; ++op) {
    const int key = rng.uniform(0, 500);
    switch (rng.uniform(0, 2)) {
      case 0:
        mine[key] = op;
        ref[key] = op;
        break;
      case 1: EXPECT_EQ(mine.erase(key), ref.erase(key)); break;
      default: EXPECT_EQ(mine.contains(key), ref.contains(key)); break;
    }
  }
  EXPECT_EQ(mine.size(), ref.size());
  for (const auto& [k, v] : ref) {
    EXPECT_EQ(mine.at(k), v);
  }
}

// -------------------------------------------------------------- RingBuffer
TEST(RingBuffer, OverwritesOldest) {
  fow::RingBuffer<int, 3> rb;
  EXPECT_TRUE(rb.empty());
  for (int i = 1; i <= 5; ++i) {
    rb.push(i);
  }
  EXPECT_TRUE(rb.full());
  EXPECT_EQ(rb[0], 3);
  EXPECT_EQ(rb.back(), 5);
  std::vector<int> seen(rb.begin(), rb.end());
  EXPECT_EQ(seen, (std::vector<int>{3, 4, 5}));
  rb.clear();
  EXPECT_EQ(rb.size(), 0U);
}
