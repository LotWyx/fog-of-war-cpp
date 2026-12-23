// Собственные my_shared_ptr / my_weak_ptr с атомарным контрольным блоком.
//
// strong — число владеющих ссылок; weak — число слабых ссылок плюс одна,
// принадлежащая всей группе сильных. Объект уничтожается при strong == 0,
// контрольный блок — при weak == 0.
#pragma once

#include <atomic>
#include <concepts>
#include <cstddef>
#include <memory>
#include <utility>

#include "fow/detail/macros.hpp"

namespace fow {

namespace detail {

class ControlBlockBase {
 public:
  ControlBlockBase() noexcept = default;
  ControlBlockBase(const ControlBlockBase&) = delete;
  ControlBlockBase& operator=(const ControlBlockBase&) = delete;
  ControlBlockBase(ControlBlockBase&&) = delete;
  ControlBlockBase& operator=(ControlBlockBase&&) = delete;

  void add_strong() noexcept { strong_.fetch_add(1, std::memory_order_relaxed); }

  // Для my_weak_ptr::lock(): увеличить счётчик, только если объект ещё жив.
  [[nodiscard]] bool try_add_strong() noexcept {
    long count = strong_.load(std::memory_order_relaxed);
    while (count != 0) {
      if (strong_.compare_exchange_weak(count, count + 1, std::memory_order_acq_rel,
                                        std::memory_order_relaxed)) {
        return true;
      }
    }
    return false;
  }

  void release_strong() noexcept {
    if (strong_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
      destroy_object();
      release_weak();
    }
  }

  void add_weak() noexcept { weak_.fetch_add(1, std::memory_order_relaxed); }

  void release_weak() noexcept {
    if (weak_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
      destroy_self();
    }
  }

  [[nodiscard]] long use_count() const noexcept { return strong_.load(std::memory_order_relaxed); }

 protected:
  // Защищённый невиртуальный деструктор: блок удаляет себя сам (destroy_self)
  // через свой конечный тип, удаление через указатель на базу невозможно.
  ~ControlBlockBase() = default;

 private:
  virtual void destroy_object() noexcept = 0;
  virtual void destroy_self() noexcept = 0;

  std::atomic<long> strong_{1};
  std::atomic<long> weak_{1};
};

template <typename T, typename D>
class ControlBlockPtr final : public ControlBlockBase {
 public:
  ControlBlockPtr(T* p, D d) noexcept : ptr_(p), deleter_(std::move(d)) {}

 private:
  void destroy_object() noexcept override { deleter_(ptr_); }
  void destroy_self() noexcept override { delete this; }  // NOLINT(cppcoreguidelines-owning-memory)

  T* ptr_;
  FOW_NO_UNIQUE_ADDRESS D deleter_;
};

}  // namespace detail

template <typename T>
class my_weak_ptr;

template <typename T>
class my_shared_ptr {
 public:
  using element_type = T;

  constexpr my_shared_ptr() noexcept = default;
  constexpr my_shared_ptr(std::nullptr_t) noexcept {}  // NOLINT(*-explicit-constructor)

  template <typename Y>
    requires std::convertible_to<Y*, T*>
  explicit my_shared_ptr(Y* p) : my_shared_ptr(p, std::default_delete<Y>{}) {}

  template <typename Y, typename D>
    requires std::convertible_to<Y*, T*> && std::invocable<D&, Y*>
  my_shared_ptr(Y* p, D deleter) {
    try {
      // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
      cb_ = new detail::ControlBlockPtr<Y, D>(p, deleter);
    } catch (...) {
      deleter(p);  // не допускаем утечки, если блок не выделился
      throw;
    }
    ptr_ = p;
  }

  my_shared_ptr(const my_shared_ptr& other) noexcept : cb_(other.cb_), ptr_(other.ptr_) {
    if (cb_ != nullptr) {
      cb_->add_strong();
    }
  }

  my_shared_ptr(my_shared_ptr&& other) noexcept
      : cb_(std::exchange(other.cb_, nullptr)), ptr_(std::exchange(other.ptr_, nullptr)) {}

  template <typename Y>
    requires std::convertible_to<Y*, T*>
  my_shared_ptr(const my_shared_ptr<Y>& other) noexcept  // NOLINT(*-explicit-constructor)
      : cb_(other.cb_), ptr_(other.ptr_) {
    if (cb_ != nullptr) {
      cb_->add_strong();
    }
  }

  template <typename Y>
    requires std::convertible_to<Y*, T*>
  my_shared_ptr(my_shared_ptr<Y>&& other) noexcept  // NOLINT(*-explicit-constructor)
      : cb_(std::exchange(other.cb_, nullptr)), ptr_(std::exchange(other.ptr_, nullptr)) {}

  my_shared_ptr& operator=(const my_shared_ptr& other) noexcept {
    my_shared_ptr(other).swap(*this);
    return *this;
  }

  my_shared_ptr& operator=(my_shared_ptr&& other) noexcept {
    my_shared_ptr(std::move(other)).swap(*this);
    return *this;
  }

  ~my_shared_ptr() {
    if (cb_ != nullptr) {
      cb_->release_strong();
    }
  }

  void reset() noexcept { my_shared_ptr().swap(*this); }

  template <typename Y>
    requires std::convertible_to<Y*, T*>
  void reset(Y* p) {
    my_shared_ptr(p).swap(*this);
  }

  void swap(my_shared_ptr& other) noexcept {
    std::swap(cb_, other.cb_);
    std::swap(ptr_, other.ptr_);
  }

  [[nodiscard]] T* get() const noexcept { return ptr_; }
  T& operator*() const noexcept { return *ptr_; }
  T* operator->() const noexcept { return ptr_; }
  explicit operator bool() const noexcept { return ptr_ != nullptr; }
  [[nodiscard]] long use_count() const noexcept { return cb_ != nullptr ? cb_->use_count() : 0; }

  template <typename U>
  friend bool operator==(const my_shared_ptr& a, const my_shared_ptr<U>& b) noexcept {
    return a.get() == b.get();
  }
  friend bool operator==(const my_shared_ptr& a, std::nullptr_t) noexcept {
    return a.ptr_ == nullptr;
  }

 private:
  template <typename U>
  friend class my_shared_ptr;
  friend class my_weak_ptr<T>;

  // Принимает уже учтённую сильную ссылку.
  my_shared_ptr(detail::ControlBlockBase* cb, T* p) noexcept : cb_(cb), ptr_(p) {}

  detail::ControlBlockBase* cb_ = nullptr;
  T* ptr_ = nullptr;
};

template <typename T>
class my_weak_ptr {
 public:
  constexpr my_weak_ptr() noexcept = default;

  my_weak_ptr(const my_shared_ptr<T>& shared) noexcept  // NOLINT(*-explicit-constructor)
      : cb_(shared.cb_), ptr_(shared.ptr_) {
    if (cb_ != nullptr) {
      cb_->add_weak();
    }
  }

  my_weak_ptr(const my_weak_ptr& other) noexcept : cb_(other.cb_), ptr_(other.ptr_) {
    if (cb_ != nullptr) {
      cb_->add_weak();
    }
  }

  my_weak_ptr(my_weak_ptr&& other) noexcept
      : cb_(std::exchange(other.cb_, nullptr)), ptr_(std::exchange(other.ptr_, nullptr)) {}

  my_weak_ptr& operator=(const my_weak_ptr& other) noexcept {
    my_weak_ptr(other).swap(*this);
    return *this;
  }

  my_weak_ptr& operator=(my_weak_ptr&& other) noexcept {
    my_weak_ptr(std::move(other)).swap(*this);
    return *this;
  }

  ~my_weak_ptr() {
    if (cb_ != nullptr) {
      cb_->release_weak();
    }
  }

  void swap(my_weak_ptr& other) noexcept {
    std::swap(cb_, other.cb_);
    std::swap(ptr_, other.ptr_);
  }

  void reset() noexcept { my_weak_ptr().swap(*this); }

  [[nodiscard]] long use_count() const noexcept { return cb_ != nullptr ? cb_->use_count() : 0; }
  [[nodiscard]] bool expired() const noexcept { return use_count() == 0; }

  [[nodiscard]] my_shared_ptr<T> lock() const noexcept {
    if (cb_ != nullptr && cb_->try_add_strong()) {
      return my_shared_ptr<T>(cb_, ptr_);
    }
    return {};
  }

 private:
  detail::ControlBlockBase* cb_ = nullptr;
  T* ptr_ = nullptr;
};

template <typename T, typename... Args>
[[nodiscard]] my_shared_ptr<T> make_my_shared(Args&&... args) {
  // Объект и контрольный блок выделяются отдельно; если блок не выделится,
  // конструктор my_shared_ptr сам удалит объект.
  return my_shared_ptr<T>(new T(std::forward<Args>(args)...));  // NOLINT(*-owning-memory)
}

}  // namespace fow
