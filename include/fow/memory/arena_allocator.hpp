// Арена (линейный / monotonic-аллокатор): выделение сдвигом указателя,
// освобождение — только целиком через reset(). Подходит для временных
// данных одного кадра. Используется через std::pmr (наследник memory_resource).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <vector>

namespace fow {

class Arena final : public std::pmr::memory_resource {
 public:
  explicit Arena(std::size_t block_bytes = std::size_t{64} * 1024,
                 std::pmr::memory_resource* upstream = std::pmr::new_delete_resource())
      : block_bytes_(block_bytes), upstream_(upstream) {}

  Arena(const Arena&) = delete;
  Arena& operator=(const Arena&) = delete;
  Arena(Arena&&) = delete;
  Arena& operator=(Arena&&) = delete;

  ~Arena() override { release(); }

  // «Освободить» всё разом: блоки остаются и переиспользуются.
  void reset() noexcept {
    current_ = 0;
    offset_ = 0;
    used_ = 0;
  }

  // Вернуть блоки upstream-ресурсу.
  void release() noexcept {
    for (const Block& b : blocks_) {
      upstream_->deallocate(b.ptr, b.bytes, alignof(std::max_align_t));
    }
    blocks_.clear();
    reset();
  }

  [[nodiscard]] std::size_t used() const noexcept { return used_; }
  [[nodiscard]] std::size_t block_count() const noexcept { return blocks_.size(); }
  [[nodiscard]] std::size_t capacity() const noexcept {
    std::size_t total = 0;
    for (const Block& b : blocks_) {
      total += b.bytes;
    }
    return total;
  }

 private:
  struct Block {
    std::byte* ptr;
    std::size_t bytes;
  };

  void* do_allocate(std::size_t bytes, std::size_t align) override {
    while (true) {
      if (current_ < blocks_.size()) {
        const Block& b = blocks_[current_];
        const auto base = reinterpret_cast<std::uintptr_t>(b.ptr);  // NOLINT
        const std::uintptr_t aligned = (base + offset_ + align - 1) & ~(std::uintptr_t{align} - 1);
        const std::size_t start = aligned - base;
        if (start + bytes <= b.bytes) {
          offset_ = start + bytes;
          used_ += bytes;
          return b.ptr + start;
        }
        // Текущий блок исчерпан — переходим к следующему (если есть).
        if (current_ + 1 < blocks_.size()) {
          ++current_;
          offset_ = 0;
          continue;
        }
      }
      grow(bytes + align);
    }
  }

  void do_deallocate(void* /*p*/, std::size_t /*bytes*/, std::size_t /*align*/) noexcept override {
    // Монотонная арена: память возвращается только через reset()/release().
  }

  [[nodiscard]] bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
    return this == &other;
  }

  void grow(std::size_t min_bytes) {
    const std::size_t bytes = std::max(block_bytes_, min_bytes);
    auto* ptr = static_cast<std::byte*>(upstream_->allocate(bytes, alignof(std::max_align_t)));
    blocks_.push_back(Block{ptr, bytes});
    current_ = blocks_.size() - 1;
    offset_ = 0;
  }

  std::size_t block_bytes_;
  std::pmr::memory_resource* upstream_;
  std::vector<Block> blocks_;
  std::size_t current_ = 0;
  std::size_t offset_ = 0;
  std::size_t used_ = 0;
};

}  // namespace fow
