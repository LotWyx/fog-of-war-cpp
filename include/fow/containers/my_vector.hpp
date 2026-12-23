// Динамический массив с random-access итератором и поддержкой произвольного
// аллокатора через std::allocator_traits.
#pragma once

#include <algorithm>
#include <compare>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "fow/core/concepts.hpp"
#include "fow/detail/macros.hpp"

namespace fow {

template <typename T, typename Alloc = std::allocator<T>>
class MyVector {
  using traits = std::allocator_traits<Alloc>;

 public:
  using value_type = T;
  using allocator_type = Alloc;
  using size_type = std::size_t;
  using difference_type = std::ptrdiff_t;
  using reference = T&;
  using const_reference = const T&;
  using pointer = T*;
  using const_pointer = const T*;

  template <bool Const>
  class basic_iterator {
   public:
    using iterator_category = std::random_access_iterator_tag;
    using iterator_concept = std::random_access_iterator_tag;
    using value_type = T;
    using difference_type = std::ptrdiff_t;
    using pointer = std::conditional_t<Const, const T*, T*>;
    using reference = std::conditional_t<Const, const T&, T&>;

    basic_iterator() noexcept = default;
    explicit basic_iterator(pointer p) noexcept : p_(p) {}

    // iterator -> const_iterator
    template <bool OtherConst>
      requires(Const && !OtherConst)
    // NOLINTNEXTLINE(*-explicit-constructor)
    basic_iterator(const basic_iterator<OtherConst>& other) noexcept : p_(other.base()) {}

    [[nodiscard]] pointer base() const noexcept { return p_; }

    reference operator*() const noexcept { return *p_; }
    pointer operator->() const noexcept { return p_; }
    reference operator[](difference_type n) const noexcept { return p_[n]; }

    basic_iterator& operator++() noexcept {
      ++p_;
      return *this;
    }
    basic_iterator operator++(int) noexcept {
      basic_iterator tmp = *this;
      ++p_;
      return tmp;
    }
    basic_iterator& operator--() noexcept {
      --p_;
      return *this;
    }
    basic_iterator operator--(int) noexcept {
      basic_iterator tmp = *this;
      --p_;
      return tmp;
    }
    basic_iterator& operator+=(difference_type n) noexcept {
      p_ += n;
      return *this;
    }
    basic_iterator& operator-=(difference_type n) noexcept {
      p_ -= n;
      return *this;
    }
    friend basic_iterator operator+(basic_iterator it, difference_type n) noexcept {
      return it += n;
    }
    friend basic_iterator operator+(difference_type n, basic_iterator it) noexcept {
      return it += n;
    }
    friend basic_iterator operator-(basic_iterator it, difference_type n) noexcept {
      return it -= n;
    }
    friend difference_type operator-(const basic_iterator& a, const basic_iterator& b) noexcept {
      return a.p_ - b.p_;
    }

    friend bool operator==(const basic_iterator&, const basic_iterator&) = default;
    friend auto operator<=>(const basic_iterator&, const basic_iterator&) = default;

   private:
    pointer p_ = nullptr;
  };

  using iterator = basic_iterator<false>;
  using const_iterator = basic_iterator<true>;

  // ------------------------------------------------------------ создание
  MyVector() noexcept(noexcept(Alloc())) : alloc_() {}
  // NOLINTNEXTLINE(modernize-pass-by-value)
  explicit MyVector(const Alloc& alloc) noexcept : alloc_(alloc) {}

  // NOLINTNEXTLINE(modernize-pass-by-value)
  MyVector(size_type count, const T& value, const Alloc& alloc = Alloc()) : alloc_(alloc) {
    assign_fill(count, value);
  }

  explicit MyVector(size_type count, const Alloc& alloc = Alloc()) : alloc_(alloc) {
    resize(count);
  }

  MyVector(std::initializer_list<T> init, const Alloc& alloc = Alloc()) : alloc_(alloc) {
    reserve(init.size());
    for (const T& v : init) {
      push_back(v);
    }
  }

  MyVector(const MyVector& other)
      : alloc_(traits::select_on_container_copy_construction(other.alloc_)) {
    reserve(other.size_);
    for (const T& v : other) {
      push_back(v);
    }
  }

  MyVector(MyVector&& other) noexcept
      : data_(std::exchange(other.data_, nullptr)),
        size_(std::exchange(other.size_, 0)),
        capacity_(std::exchange(other.capacity_, 0)),
        alloc_(std::move(other.alloc_)) {}

  MyVector& operator=(const MyVector& other) {
    if (this != &other) {
      // Копия строится сразу нужным аллокатором, затем меняемся содержимым.
      MyVector copy(traits::propagate_on_container_copy_assignment::value ? other.alloc_ : alloc_);
      copy.reserve(other.size_);
      for (const T& v : other) {
        copy.push_back(v);
      }
      swap_storage(copy);
      using std::swap;
      swap(alloc_, copy.alloc_);
    }
    return *this;
  }

  MyVector& operator=(MyVector&& other) noexcept(
      traits::propagate_on_container_move_assignment::value || traits::is_always_equal::value) {
    if (this == &other) {
      return *this;
    }
    if constexpr (traits::propagate_on_container_move_assignment::value ||
                  traits::is_always_equal::value) {
      destroy_and_deallocate();
      if constexpr (traits::propagate_on_container_move_assignment::value) {
        alloc_ = std::move(other.alloc_);
      }
      data_ = std::exchange(other.data_, nullptr);
      size_ = std::exchange(other.size_, 0);
      capacity_ = std::exchange(other.capacity_, 0);
    } else if (alloc_ == other.alloc_) {
      destroy_and_deallocate();
      data_ = std::exchange(other.data_, nullptr);
      size_ = std::exchange(other.size_, 0);
      capacity_ = std::exchange(other.capacity_, 0);
    } else {
      // Разные ресурсы памяти: поэлементный перенос.
      clear();
      reserve(other.size_);
      for (T& v : other) {
        push_back(std::move(v));
      }
      other.clear();
    }
    return *this;
  }

  ~MyVector() { destroy_and_deallocate(); }

  // ------------------------------------------------------------ доступ
  [[nodiscard]] size_type size() const noexcept { return size_; }
  [[nodiscard]] size_type capacity() const noexcept { return capacity_; }
  [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
  [[nodiscard]] T* data() noexcept { return data_; }
  [[nodiscard]] const T* data() const noexcept { return data_; }
  [[nodiscard]] allocator_type get_allocator() const noexcept { return alloc_; }

  reference operator[](size_type i) noexcept {
    FOW_ASSERT(i < size_);
    return data_[i];
  }
  const_reference operator[](size_type i) const noexcept {
    FOW_ASSERT(i < size_);
    return data_[i];
  }

  reference at(size_type i) {
    if (i >= size_) {
      throw std::out_of_range("MyVector::at: index out of range");
    }
    return data_[i];
  }
  [[nodiscard]] const_reference at(size_type i) const {
    if (i >= size_) {
      throw std::out_of_range("MyVector::at: index out of range");
    }
    return data_[i];
  }

  reference front() noexcept { return data_[0]; }
  const_reference front() const noexcept { return data_[0]; }
  reference back() noexcept { return data_[size_ - 1]; }
  const_reference back() const noexcept { return data_[size_ - 1]; }

  iterator begin() noexcept { return iterator(data_); }
  iterator end() noexcept { return iterator(data_ + size_); }
  const_iterator begin() const noexcept { return const_iterator(data_); }
  const_iterator end() const noexcept { return const_iterator(data_ + size_); }
  const_iterator cbegin() const noexcept { return begin(); }
  const_iterator cend() const noexcept { return end(); }

  // ------------------------------------------------------------ изменение
  void reserve(size_type new_cap) {
    if (new_cap > capacity_) {
      reallocate(new_cap);
    }
  }

  void shrink_to_fit() {
    if (capacity_ > size_) {
      reallocate(size_);
    }
  }

  template <typename... Args>
  reference emplace_back(Args&&... args) {
    if (size_ == capacity_) {
      return grow_emplace(std::forward<Args>(args)...);
    }
    traits::construct(alloc_, data_ + size_, std::forward<Args>(args)...);
    return data_[size_++];
  }

  void push_back(const T& value) { emplace_back(value); }
  void push_back(T&& value) { emplace_back(std::move(value)); }

  void pop_back() noexcept {
    FOW_ASSERT(size_ > 0);
    --size_;
    traits::destroy(alloc_, data_ + size_);
  }

  void resize(size_type count) {
    if (count < size_) {
      truncate(count);
      return;
    }
    reserve(count);
    while (size_ < count) {
      emplace_back();
    }
  }

  void resize(size_type count, const T& value) {
    if (count < size_) {
      truncate(count);
      return;
    }
    reserve(count);
    while (size_ < count) {
      emplace_back(value);
    }
  }

  void clear() noexcept { truncate(0); }

  // Удаление с сохранением порядка: O(n).
  iterator erase(const_iterator pos) {
    const auto index = static_cast<size_type>(pos - cbegin());
    FOW_ASSERT(index < size_);
    std::move(data_ + index + 1, data_ + size_, data_ + index);
    pop_back();
    return iterator(data_ + index);
  }

  // Удаление без сохранения порядка: O(1) — последний элемент на место удалённого.
  void swap_remove(size_type index) {
    FOW_ASSERT(index < size_);
    if (index + 1 != size_) {
      data_[index] = std::move(data_[size_ - 1]);
    }
    pop_back();
  }

  void swap(MyVector& other) noexcept {
    if constexpr (traits::propagate_on_container_swap::value) {
      using std::swap;
      swap(alloc_, other.alloc_);
    }
    swap_storage(other);
  }

  friend bool operator==(const MyVector& a, const MyVector& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
  }

 private:
  void swap_storage(MyVector& other) noexcept {
    std::swap(data_, other.data_);
    std::swap(size_, other.size_);
    std::swap(capacity_, other.capacity_);
  }

  void assign_fill(size_type count, const T& value) {
    reserve(count);
    for (size_type i = 0; i < count; ++i) {
      push_back(value);
    }
  }

  void truncate(size_type count) noexcept {
    while (size_ > count) {
      pop_back();
    }
  }

  [[nodiscard]] size_type next_capacity() const noexcept {
    return capacity_ == 0 ? 4 : capacity_ * 2;
  }

  // Переносим элементы в новый буфер; при исключении буфер освобождается.
  void move_into(T* dst) {
    size_type moved = 0;
    try {
      for (; moved < size_; ++moved) {
        traits::construct(alloc_, dst + moved, std::move_if_noexcept(data_[moved]));
      }
    } catch (...) {
      for (size_type i = 0; i < moved; ++i) {
        traits::destroy(alloc_, dst + i);
      }
      throw;
    }
  }

  void reallocate(size_type new_cap) {
    T* fresh = traits::allocate(alloc_, new_cap);
    try {
      move_into(fresh);
    } catch (...) {
      traits::deallocate(alloc_, fresh, new_cap);
      throw;
    }
    const size_type count = size_;
    destroy_and_deallocate();
    data_ = fresh;
    size_ = count;
    capacity_ = new_cap;
  }

  // Новый элемент создаётся до переноса старых: аргументы могут ссылаться
  // на элементы самого вектора (v.push_back(v[0])).
  template <typename... Args>
  reference grow_emplace(Args&&... args) {
    const size_type new_cap = next_capacity();
    T* fresh = traits::allocate(alloc_, new_cap);
    try {
      traits::construct(alloc_, fresh + size_, std::forward<Args>(args)...);
    } catch (...) {
      traits::deallocate(alloc_, fresh, new_cap);
      throw;
    }
    try {
      move_into(fresh);
    } catch (...) {
      traits::destroy(alloc_, fresh + size_);
      traits::deallocate(alloc_, fresh, new_cap);
      throw;
    }
    const size_type count = size_;
    destroy_and_deallocate();
    data_ = fresh;
    size_ = count + 1;
    capacity_ = new_cap;
    return data_[count];
  }

  void destroy_and_deallocate() noexcept {
    truncate(0);
    if (data_ != nullptr) {
      traits::deallocate(alloc_, data_, capacity_);
      data_ = nullptr;
      capacity_ = 0;
    }
  }

  T* data_ = nullptr;
  size_type size_ = 0;
  size_type capacity_ = 0;
  FOW_NO_UNIQUE_ADDRESS Alloc alloc_;
};

static_assert(Container<MyVector<int>>);
static_assert(IndexableContainer<MyVector<int>>);
static_assert(std::random_access_iterator<MyVector<int>::iterator>);
static_assert(std::random_access_iterator<MyVector<int>::const_iterator>);
static_assert(std::convertible_to<MyVector<int>::iterator, MyVector<int>::const_iterator>);

}  // namespace fow
