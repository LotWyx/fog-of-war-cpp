#include "fow/concurrency/task_pool.hpp"

#include <algorithm>
#include <exception>
#include <latch>
#include <utility>

#include "fow/detail/macros.hpp"

namespace fow {

unsigned TaskPool::hardware_threads() noexcept {
  return std::max(1U, std::thread::hardware_concurrency());
}

TaskPool::TaskPool(unsigned threads) : size_(threads == 0 ? hardware_threads() : threads) {
  workers_.reserve(size_ - 1);
  for (unsigned i = 1; i < size_; ++i) {
    workers_.emplace_back([this](const std::stop_token& stop) { worker_loop(stop); });
  }
}

TaskPool::~TaskPool() {
  for (std::jthread& w : workers_) {
    w.request_stop();
  }
  cv_.notify_all();
  // std::jthread выполняет join() в своём деструкторе.
}

void TaskPool::worker_loop(const std::stop_token& stop) {
  while (true) {
    std::function<void()> task;
    {
      std::unique_lock lock(mutex_);
      // wait с stop_token просыпается и при запросе остановки.
      if (!cv_.wait(lock, stop, [this] { return !queue_.empty(); })) {
        return;
      }
      task = std::move(queue_.front());
      queue_.pop_front();
    }
    task();
  }
}

unsigned TaskPool::parallel_for(std::size_t count, const RangeFn& fn, unsigned max_parts) {
  if (count == 0) {
    return 0;
  }
  unsigned parts = size_;
  if (max_parts != 0) {
    parts = std::min(parts, max_parts);
  }
  parts = static_cast<unsigned>(std::min<std::size_t>(parts, count));
  if (parts <= 1) {
    fn(0, count, 0);
    return 1;
  }

  const std::size_t chunk = (count + parts - 1) / parts;
  // Пересчитываем число частей, чтобы ни одна не оказалась пустой.
  parts = static_cast<unsigned>((count + chunk - 1) / chunk);
  std::latch done(static_cast<std::ptrdiff_t>(parts - 1));
  std::vector<std::exception_ptr> errors(parts);

  {
    std::scoped_lock lock(mutex_);
    for (unsigned p = 1; p < parts; ++p) {
      const std::size_t begin = std::min(count, p * chunk);
      const std::size_t end = std::min(count, begin + chunk);
      queue_.emplace_back([&fn, &done, &errors, begin, end, p] {
        try {
          fn(begin, end, p);
        } catch (...) {
          errors[p] = std::current_exception();
        }
        done.count_down();
      });
    }
  }
  cv_.notify_all();

  // Первая часть выполняется в вызывающем потоке.
  try {
    fn(0, std::min(count, chunk), 0);
  } catch (...) {
    errors[0] = std::current_exception();
  }
  done.wait();
  // В libstdc++ 16 после пробуждения wait() читает счётчик внутри libstdc++.so, и
  // ThreadSanitizer не видит эту acquire-загрузку. Явная acquire-загрузка в нашем коде
  // делает отношение happens-before с count_down() (release) видимым для TSan.
  [[maybe_unused]] const bool finished = done.try_wait();
  FOW_ASSERT(finished);

  for (const std::exception_ptr& e : errors) {
    if (e) {
      std::rethrow_exception(e);
    }
  }
  return parts;
}

}  // namespace fow
