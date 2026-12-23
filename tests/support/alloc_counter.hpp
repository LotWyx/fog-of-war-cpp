// Подсчёт вызовов глобальных operator new / operator delete.
// Определение замещающих операторов — в alloc_counter.cpp (подключается
// только к тестам и бенчмаркам, но не к библиотеке).
#pragma once

#include <atomic>
#include <cstddef>

namespace fow::testing {

struct AllocCounters {
  std::atomic<std::size_t> news{0};
  std::atomic<std::size_t> deletes{0};
  std::atomic<std::size_t> bytes{0};
};

AllocCounters& alloc_counters() noexcept;

// Снимок счётчиков: сколько выделений/освобождений случилось с момента создания.
class AllocScope {
 public:
  AllocScope() noexcept
      : news_(alloc_counters().news.load()),
        deletes_(alloc_counters().deletes.load()),
        bytes_(alloc_counters().bytes.load()) {}

  [[nodiscard]] std::size_t news() const noexcept { return alloc_counters().news.load() - news_; }
  [[nodiscard]] std::size_t deletes() const noexcept {
    return alloc_counters().deletes.load() - deletes_;
  }
  [[nodiscard]] std::size_t bytes() const noexcept {
    return alloc_counters().bytes.load() - bytes_;
  }
  // Баланс выделений: 0 — утечек нет.
  [[nodiscard]] long long live() const noexcept {
    return static_cast<long long>(news()) - static_cast<long long>(deletes());
  }

 private:
  std::size_t news_;
  std::size_t deletes_;
  std::size_t bytes_;
};

}  // namespace fow::testing
