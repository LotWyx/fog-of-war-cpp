// Пул рабочих потоков на std::jthread с кооперативной остановкой
// (std::stop_token) и синхронизацией завершения пакета задач через std::latch.
#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <stop_token>
#include <thread>
#include <vector>

namespace fow {

class TaskPool {
 public:
  // threads == 0 — по числу аппаратных потоков. Вызывающий поток тоже
  // участвует в работе, поэтому фоновых потоков создаётся threads - 1.
  explicit TaskPool(unsigned threads = 0);
  ~TaskPool();

  TaskPool(const TaskPool&) = delete;
  TaskPool& operator=(const TaskPool&) = delete;
  TaskPool(TaskPool&&) = delete;
  TaskPool& operator=(TaskPool&&) = delete;

  // Общее число исполнителей (фоновые + вызывающий поток).
  [[nodiscard]] unsigned size() const noexcept { return size_; }

  // Разбить [0, count) на не более чем size() непустых непрерывных частей и
  // выполнить fn(begin, end, part) параллельно; part пробегает [0, результат).
  // Блокирует до завершения всех частей. Исключение из любой части
  // пробрасывается вызывающему. Возвращает число частей.
  using RangeFn = std::function<void(std::size_t begin, std::size_t end, unsigned part)>;
  unsigned parallel_for(std::size_t count, const RangeFn& fn, unsigned max_parts = 0);

  [[nodiscard]] static unsigned hardware_threads() noexcept;

 private:
  void worker_loop(const std::stop_token& stop);

  unsigned size_;
  std::mutex mutex_;
  std::condition_variable_any cv_;
  std::deque<std::function<void()>> queue_;
  std::vector<std::jthread> workers_;  // последнее поле: потоки останавливаются первыми
};

}  // namespace fow
