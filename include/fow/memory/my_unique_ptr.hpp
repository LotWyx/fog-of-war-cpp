// Собственная реализация эксклюзивного владения (аналог std::unique_ptr).
#pragma once

#include <concepts>
#include <cstddef>
#include <memory>
#include <utility>

#include "fow/detail/macros.hpp"

namespace fow {

template <typename T, typename Deleter = std::default_delete<T>>
class my_unique_ptr {
 public:
  using element_type = T;
  using pointer = T*;
  using deleter_type = Deleter;

  constexpr my_unique_ptr() noexcept = default;
  constexpr my_unique_ptr(std::nullptr_t) noexcept {}  // NOLINT(*-explicit-constructor)
  explicit my_unique_ptr(T* p) noexcept : ptr_(p) {}
  my_unique_ptr(T* p, Deleter d) noexcept : ptr_(p), deleter_(std::move(d)) {}

  my_unique_ptr(const my_unique_ptr&) = delete;
  my_unique_ptr& operator=(const my_unique_ptr&) = delete;

  my_unique_ptr(my_unique_ptr&& other) noexcept
      : ptr_(std::exchange(other.ptr_, nullptr)), deleter_(std::move(other.deleter_)) {}

  // Преобразование Derived -> Base.
  template <typename U, typename E>
    requires std::convertible_to<U*, T*> && std::constructible_from<Deleter, E&&>
  my_unique_ptr(my_unique_ptr<U, E>&& other) noexcept  // NOLINT(*-explicit-constructor)
      : ptr_(other.release()), deleter_(std::move(other.get_deleter())) {}

  my_unique_ptr& operator=(my_unique_ptr&& other) noexcept {
    if (this != &other) {
      reset(other.release());
      deleter_ = std::move(other.deleter_);
    }
    return *this;
  }

  my_unique_ptr& operator=(std::nullptr_t) noexcept {
    reset();
    return *this;
  }

  ~my_unique_ptr() { reset(); }

  [[nodiscard]] T* release() noexcept { return std::exchange(ptr_, nullptr); }

  void reset(T* p = nullptr) noexcept {
    T* old = std::exchange(ptr_, p);
    if (old != nullptr) {
      deleter_(old);
    }
  }

  void swap(my_unique_ptr& other) noexcept {
    using std::swap;
    swap(ptr_, other.ptr_);
    swap(deleter_, other.deleter_);
  }

  [[nodiscard]] T* get() const noexcept { return ptr_; }
  [[nodiscard]] Deleter& get_deleter() noexcept { return deleter_; }
  [[nodiscard]] const Deleter& get_deleter() const noexcept { return deleter_; }
  explicit operator bool() const noexcept { return ptr_ != nullptr; }
  T& operator*() const noexcept { return *ptr_; }
  T* operator->() const noexcept { return ptr_; }

  friend bool operator==(const my_unique_ptr& p, std::nullptr_t) noexcept {
    return p.ptr_ == nullptr;
  }

 private:
  T* ptr_ = nullptr;
  FOW_NO_UNIQUE_ADDRESS Deleter deleter_{};
};

template <typename T, typename... Args>
[[nodiscard]] my_unique_ptr<T> make_my_unique(Args&&... args) {
  // Анализатор не отслеживает владение через собственный умный указатель.
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory,clang-analyzer-cplusplus.NewDeleteLeaks)
  return my_unique_ptr<T>(new T(std::forward<Args>(args)...));
}

// Пустой делитер не увеличивает размер указателя.
static_assert(sizeof(my_unique_ptr<int>) == sizeof(int*));

}  // namespace fow
