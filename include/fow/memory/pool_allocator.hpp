// Пул-аллокатор с сегрегированными free-list'ами (классы размеров 16 Б…16 КБ).
//
// PoolResource — наследник std::pmr::memory_resource, поэтому его можно
// использовать и напрямую со std::pmr-контейнерами. PoolAllocator<T> —
// тонкая типизированная обёртка в стиле стандартного Allocator, разделяющая
// один ресурс между всеми копиями и rebind-преобразованиями через my_shared_ptr.
//
// Ресурс не потокобезопасен: движок обращается к нему под своим мьютексом.
#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <memory_resource>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

#include "fow/core/concepts.hpp"
#include "fow/memory/my_shared_ptr.hpp"

namespace fow {

struct PoolStats {
  std::size_t chunks = 0;             // обращений к upstream за новым блоком
  std::size_t allocations = 0;        // выдано слотов
  std::size_t deallocations = 0;      // возвращено слотов
  std::size_t large_allocations = 0;  // запросы в обход пула (крупные/выровненные)
};

class PoolResource final : public std::pmr::memory_resource {
 public:
  static constexpr std::size_t kMinSlot = 16;
  static constexpr std::size_t kMaxSlot = std::size_t{16} * 1024;
  static constexpr std::size_t kChunkBytes = std::size_t{64} * 1024;
  static constexpr std::size_t kClassCount =
      static_cast<std::size_t>(std::countr_zero(kMaxSlot) - std::countr_zero(kMinSlot)) + 1;

  explicit PoolResource(
      std::pmr::memory_resource* upstream = std::pmr::new_delete_resource()) noexcept
      : upstream_(upstream) {}

  PoolResource(const PoolResource&) = delete;
  PoolResource& operator=(const PoolResource&) = delete;
  PoolResource(PoolResource&&) = delete;
  PoolResource& operator=(PoolResource&&) = delete;

  ~PoolResource() override { release(); }

  // Вернуть все блоки upstream-ресурсу (все выданные указатели становятся недействительны).
  void release() noexcept {
    for (const Chunk& c : chunks_) {
      upstream_->deallocate(c.ptr, c.bytes, alignof(std::max_align_t));
    }
    chunks_.clear();
    free_.fill(nullptr);
  }

  [[nodiscard]] const PoolStats& stats() const noexcept { return stats_; }

  // Класс размера: 16 -> 0, 32 -> 1, ... 16384 -> 10.
  [[nodiscard]] static constexpr std::size_t class_index(std::size_t bytes) noexcept {
    const std::size_t slot = bytes <= kMinSlot ? kMinSlot : std::bit_ceil(bytes);
    return static_cast<std::size_t>(std::countr_zero(slot) - std::countr_zero(kMinSlot));
  }

  [[nodiscard]] static constexpr std::size_t slot_size(std::size_t cls) noexcept {
    return kMinSlot << cls;
  }

 private:
  struct FreeNode {
    FreeNode* next;
  };
  struct Chunk {
    void* ptr;
    std::size_t bytes;
  };

  [[nodiscard]] static constexpr bool pooled(std::size_t bytes, std::size_t align) noexcept {
    return bytes <= kMaxSlot && align <= alignof(std::max_align_t);
  }

  void* do_allocate(std::size_t bytes, std::size_t align) override {
    if (!pooled(bytes, align)) {
      ++stats_.large_allocations;
      return upstream_->allocate(bytes, align);
    }
    const std::size_t cls = class_index(bytes);
    if (free_[cls] == nullptr) {
      refill(cls);
    }
    FreeNode* node = free_[cls];
    free_[cls] = node->next;
    ++stats_.allocations;
    return node;
  }

  void do_deallocate(void* p, std::size_t bytes, std::size_t align) override {
    if (!pooled(bytes, align)) {
      upstream_->deallocate(p, bytes, align);
      return;
    }
    const std::size_t cls = class_index(bytes);
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory) — placement new в собственный слот
    auto* node = ::new (p) FreeNode{free_[cls]};
    free_[cls] = node;
    ++stats_.deallocations;
  }

  [[nodiscard]] bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
    return this == &other;
  }

  void refill(std::size_t cls) {
    const std::size_t slot = slot_size(cls);
    const std::size_t count = std::max<std::size_t>(4, kChunkBytes / slot);
    const std::size_t bytes = slot * count;
    auto* chunk = static_cast<std::byte*>(upstream_->allocate(bytes, alignof(std::max_align_t)));
    chunks_.push_back(Chunk{chunk, bytes});
    ++stats_.chunks;
    // Нарезаем блок на слоты и связываем их в список (в обратном порядке,
    // чтобы первым выдавался слот с наименьшим адресом).
    for (std::size_t i = count; i-- > 0;) {
      // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
      free_[cls] = ::new (static_cast<void*>(chunk + i * slot)) FreeNode{free_[cls]};
    }
  }

  std::pmr::memory_resource* upstream_;
  std::array<FreeNode*, kClassCount> free_{};
  std::vector<Chunk> chunks_;
  PoolStats stats_;
};

static_assert(PoolResource::kClassCount == 11);
static_assert(PoolResource::class_index(1) == 0 && PoolResource::class_index(17) == 1);
static_assert(PoolResource::class_index(8192) == 9);

template <typename T>
class PoolAllocator {
 public:
  using value_type = T;
  using propagate_on_container_copy_assignment = std::true_type;
  using propagate_on_container_move_assignment = std::true_type;
  using propagate_on_container_swap = std::true_type;
  using is_always_equal = std::false_type;

  template <typename U>
  struct rebind {
    using other = PoolAllocator<U>;
  };

  PoolAllocator() : resource_(make_my_shared<PoolResource>()) {}
  explicit PoolAllocator(my_shared_ptr<PoolResource> resource) noexcept
      : resource_(std::move(resource)) {}

  // rebind-преобразование разделяет тот же ресурс — копии взаимозаменяемы.
  template <typename U>
  PoolAllocator(const PoolAllocator<U>& other) noexcept  // NOLINT(*-explicit-constructor)
      : resource_(other.shared_resource()) {}

  [[nodiscard]] T* allocate(std::size_t n) {
    if (n > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
      throw std::bad_array_new_length();
    }
    // NOLINTNEXTLINE(bugprone-multi-level-implicit-pointer-conversion)
    return static_cast<T*>(resource_->allocate(n * sizeof(T), alignof(T)));
  }

  void deallocate(T* p, std::size_t n) noexcept {
    // NOLINTNEXTLINE(bugprone-multi-level-implicit-pointer-conversion)
    resource_->deallocate(p, n * sizeof(T), alignof(T));
  }

  [[nodiscard]] PoolResource* resource() const noexcept { return resource_.get(); }
  [[nodiscard]] const my_shared_ptr<PoolResource>& shared_resource() const noexcept {
    return resource_;
  }

  template <typename U>
  friend bool operator==(const PoolAllocator& a, const PoolAllocator<U>& b) noexcept {
    return a.resource() == b.resource();
  }

 private:
  my_shared_ptr<PoolResource> resource_;
};

static_assert(SimpleAllocator<PoolAllocator<int>>);
static_assert(std::is_same_v<std::allocator_traits<PoolAllocator<int>>::rebind_alloc<double>,
                             PoolAllocator<double>>);

// Делитер для my_unique_ptr / std::unique_ptr: возвращает объект в пул.
template <typename T>
class PoolDeleter {
 public:
  PoolDeleter() = default;
  explicit PoolDeleter(PoolAllocator<T> alloc) noexcept : alloc_(std::move(alloc)) {}

  void operator()(T* p) const noexcept {
    std::destroy_at(p);
    alloc_.deallocate(p, 1);
  }

 private:
  mutable PoolAllocator<T> alloc_;
};

}  // namespace fow
