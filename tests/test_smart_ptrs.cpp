// Собственные умные указатели: передача владения, счётчики ссылок,
// weak_ptr и отсутствие утечек (проверяется перегруженным operator new).
#include <gtest/gtest.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "fow/memory/my_shared_ptr.hpp"
#include "fow/memory/my_unique_ptr.hpp"
#include "support/alloc_counter.hpp"

using fow::testing::AllocScope;

namespace {

struct Tracked {
  static inline int alive = 0;
  int value;
  explicit Tracked(int v) : value(v) { ++alive; }
  Tracked(const Tracked&) = delete;
  Tracked& operator=(const Tracked&) = delete;
  virtual ~Tracked() { --alive; }
};

struct Derived : Tracked {
  explicit Derived(int v) : Tracked(v) {}
};

struct CountingDeleter {
  int* calls;
  void operator()(Tracked* p) const {
    ++*calls;
    delete p;  // NOLINT(cppcoreguidelines-owning-memory)
  }
};

}  // namespace

// -------------------------------------------------------------- my_unique_ptr
TEST(MyUniquePtr, TransferOfOwnership) {
  auto a = fow::make_my_unique<Tracked>(1);
  EXPECT_EQ(Tracked::alive, 1);
  fow::my_unique_ptr<Tracked> b = std::move(a);
  EXPECT_FALSE(a);  // NOLINT(bugprone-use-after-move)
  EXPECT_EQ(a, nullptr);
  ASSERT_TRUE(b);
  EXPECT_EQ(b->value, 1);
  fow::my_unique_ptr<Tracked> c;
  c = std::move(b);
  EXPECT_EQ((*c).value, 1);
  c = nullptr;
  EXPECT_EQ(Tracked::alive, 0);

  // reset / release / swap и преобразование Derived -> Base.
  fow::my_unique_ptr<Tracked> p(new Tracked(5));  // NOLINT(cppcoreguidelines-owning-memory)
  p.reset(new Tracked(6));                        // NOLINT(cppcoreguidelines-owning-memory)
  EXPECT_EQ(Tracked::alive, 1);
  Tracked* raw = p.release();
  EXPECT_EQ(p.get(), nullptr);
  fow::my_unique_ptr<Tracked> q(raw);
  fow::my_unique_ptr<Tracked> r = fow::make_my_unique<Derived>(7);  // Derived -> Base
  q.swap(r);
  EXPECT_EQ(q->value, 7);
  EXPECT_EQ(r->value, 6);
  r.reset();
  q.reset();
  EXPECT_EQ(Tracked::alive, 0);
}

TEST(MyUniquePtr, CustomDeleterAndNoLeaks) {
  int calls = 0;
  {
    fow::my_unique_ptr<Tracked, CountingDeleter> p(new Tracked(1),  // NOLINT
                                                   CountingDeleter{&calls});
    auto q = std::move(p);
    EXPECT_EQ(q.get_deleter().calls, &calls);
  }
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(Tracked::alive, 0);

  const AllocScope scope;
  {
    fow::my_unique_ptr<std::vector<int>> p = fow::make_my_unique<std::vector<int>>(1000, 1);
    auto q = std::move(p);
    q.reset(new std::vector<int>(10));  // NOLINT(cppcoreguidelines-owning-memory)
  }
  EXPECT_EQ(scope.live(), 0);
}

// -------------------------------------------------------------- my_shared_ptr
TEST(MySharedPtr, RefCountingAndReset) {
  auto a = fow::make_my_shared<Tracked>(3);
  EXPECT_EQ(a.use_count(), 1);
  {
    auto b = a;
    EXPECT_EQ(a.use_count(), 2);
    fow::my_shared_ptr<Tracked> c;
    c = b;
    EXPECT_EQ(a.use_count(), 3);
    auto d = std::move(c);
    EXPECT_EQ(a.use_count(), 3);
    EXPECT_EQ(c.use_count(), 0);  // NOLINT(bugprone-use-after-move)
    EXPECT_TRUE(d == a);
  }
  EXPECT_EQ(a.use_count(), 1);
  EXPECT_EQ(Tracked::alive, 1);
  a.reset();
  EXPECT_EQ(Tracked::alive, 0);
  EXPECT_EQ(a, nullptr);

  fow::my_shared_ptr<Tracked> p;
  EXPECT_FALSE(p);
  p.reset(new Tracked(1));  // NOLINT(cppcoreguidelines-owning-memory)
  EXPECT_TRUE(p);
  EXPECT_EQ(p.use_count(), 1);
  p.reset(new Tracked(2));  // NOLINT(cppcoreguidelines-owning-memory)
  EXPECT_EQ(Tracked::alive, 1);
  EXPECT_EQ(p->value, 2);
}

TEST(MySharedPtr, CustomDeleterAndConversion) {
  int calls = 0;
  {
    fow::my_shared_ptr<Tracked> base(new Derived(9), CountingDeleter{&calls});  // NOLINT
    fow::my_shared_ptr<Derived> derived = fow::make_my_shared<Derived>(10);
    fow::my_shared_ptr<Tracked> converted = derived;  // Derived -> Base
    EXPECT_EQ(derived.use_count(), 2);
    EXPECT_EQ(converted->value, 10);
    base = converted;
    EXPECT_EQ(calls, 1);  // первый объект уничтожен через пользовательский делитер
    EXPECT_EQ(converted.use_count(), 3);
  }
  EXPECT_EQ(Tracked::alive, 0);
}

TEST(MySharedPtr, AtomicCountUnderContention) {
  auto shared = fow::make_my_shared<Tracked>(1);
  {
    std::vector<std::jthread> threads;
    for (int t = 0; t < 8; ++t) {
      threads.emplace_back([shared] {
        for (int i = 0; i < 10'000; ++i) {
          auto copy = shared;
          fow::my_weak_ptr<Tracked> weak = copy;
          EXPECT_TRUE(weak.lock());
        }
      });
    }
  }
  EXPECT_EQ(shared.use_count(), 1);
  EXPECT_EQ(Tracked::alive, 1);
  shared.reset();
  EXPECT_EQ(Tracked::alive, 0);
}

// -------------------------------------------------------------- my_weak_ptr
TEST(MyWeakPtr, LockAndExpire) {
  fow::my_weak_ptr<Tracked> weak;
  EXPECT_TRUE(weak.expired());
  EXPECT_FALSE(weak.lock());
  {
    auto strong = fow::make_my_shared<Tracked>(4);
    weak = strong;
    EXPECT_FALSE(weak.expired());
    EXPECT_EQ(weak.use_count(), 1);
    auto locked = weak.lock();
    ASSERT_TRUE(locked);
    EXPECT_EQ(locked->value, 4);
    EXPECT_EQ(strong.use_count(), 2);
  }
  EXPECT_TRUE(weak.expired());  // объект уничтожен, блок ещё жив
  EXPECT_FALSE(weak.lock());
  EXPECT_EQ(Tracked::alive, 0);
  fow::my_weak_ptr<Tracked> copy = weak;
  fow::my_weak_ptr<Tracked> moved = std::move(copy);
  EXPECT_TRUE(moved.expired());
  moved.reset();

  // Контрольный блок живёт, пока есть слабые ссылки, и освобождается вместе с последней.
  const AllocScope scope;
  {
    fow::my_weak_ptr<std::string> last_weak;
    {
      auto s = fow::make_my_shared<std::string>(100, 'x');
      last_weak = s;
    }
    EXPECT_TRUE(last_weak.expired());
    EXPECT_GT(scope.live(), 0);  // блок удерживается слабой ссылкой
  }
  EXPECT_EQ(scope.live(), 0);
}

TEST(MyWeakPtr, BreaksOwnershipCycles) {
  struct Node {
    fow::my_shared_ptr<Node> next;
    fow::my_weak_ptr<Node> prev;
  };
  const AllocScope scope;
  {
    auto a = fow::make_my_shared<Node>();
    auto b = fow::make_my_shared<Node>();
    a->next = b;
    b->prev = a;  // слабая обратная ссылка — цикла владения нет
    EXPECT_EQ(a.use_count(), 1);
    EXPECT_EQ(b.use_count(), 2);
  }
  EXPECT_EQ(scope.live(), 0);
}
