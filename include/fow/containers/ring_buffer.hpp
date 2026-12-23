// Кольцевой буфер фиксированной ёмкости: новые элементы вытесняют старые.
// Используется для истории времени обновлений (скользящее среднее).
#pragma once

#include <array>
#include <cstddef>
#include <iterator>
#include <type_traits>

#include "fow/detail/macros.hpp"

namespace fow {

template <typename T, std::size_t N>
class RingBuffer {
  static_assert(N > 0, "ёмкость должна быть положительной");

 public:
  using value_type = T;
  using size_type = std::size_t;

  class const_iterator {
   public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = T;
    using difference_type = std::ptrdiff_t;
    using pointer = const T*;
    using reference = const T&;

    const_iterator() noexcept = default;
    const_iterator(const RingBuffer* rb, size_type i) noexcept : rb_(rb), i_(i) {}

    reference operator*() const noexcept { return (*rb_)[i_]; }
    pointer operator->() const noexcept { return &(*rb_)[i_]; }
    const_iterator& operator++() noexcept {
      ++i_;
      return *this;
    }
    const_iterator operator++(int) noexcept {
      const_iterator tmp = *this;
      ++i_;
      return tmp;
    }
    friend bool operator==(const const_iterator&, const const_iterator&) = default;

   private:
    const RingBuffer* rb_ = nullptr;
    size_type i_ = 0;
  };

  void push(const T& value) noexcept(std::is_nothrow_copy_assignable_v<T>) {
    data_[(head_ + size_) % N] = value;
    if (size_ < N) {
      ++size_;
    } else {
      head_ = (head_ + 1) % N;
    }
  }

  // 0 — самый старый элемент.
  const T& operator[](size_type i) const noexcept {
    FOW_ASSERT(i < size_);
    return data_[(head_ + i) % N];
  }

  [[nodiscard]] const T& back() const noexcept { return (*this)[size_ - 1]; }
  [[nodiscard]] size_type size() const noexcept { return size_; }
  [[nodiscard]] static constexpr size_type capacity() noexcept { return N; }
  [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
  [[nodiscard]] bool full() const noexcept { return size_ == N; }
  void clear() noexcept {
    head_ = 0;
    size_ = 0;
  }

  [[nodiscard]] const_iterator begin() const noexcept { return const_iterator(this, 0); }
  [[nodiscard]] const_iterator end() const noexcept { return const_iterator(this, size_); }

 private:
  std::array<T, N> data_{};
  size_type head_ = 0;
  size_type size_ = 0;
};

static_assert(std::forward_iterator<RingBuffer<int, 4>::const_iterator>);

}  // namespace fow
