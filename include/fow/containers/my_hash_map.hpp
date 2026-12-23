// Хеш-таблица с цепочками. Узлы выделяются аллокатором Alloc, переназначенным
// (rebind) на тип узла, — с PoolAllocator вставка/удаление не вызывают malloc.
// Число корзин — степень двойки; индекс получается фибоначчиевым хешированием.
#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "fow/containers/hash.hpp"
#include "fow/containers/my_vector.hpp"
#include "fow/core/concepts.hpp"
#include "fow/detail/macros.hpp"

namespace fow {

template <typename K, typename V, typename Hash = DefaultHash<K>, typename KeyEq = std::equal_to<K>,
          typename Alloc = std::allocator<std::pair<const K, V>>>
  requires HashFor<Hash, K>
class MyHashMap {
 public:
  using key_type = K;
  using mapped_type = V;
  using value_type = std::pair<const K, V>;
  using size_type = std::size_t;
  using difference_type = std::ptrdiff_t;
  using hasher = Hash;
  using key_equal = KeyEq;
  using allocator_type = Alloc;

 private:
  struct Node {
    template <typename KK, typename... Args>
    explicit Node(KK&& key, Args&&... args)
        : kv(std::piecewise_construct, std::forward_as_tuple(std::forward<KK>(key)),
             std::forward_as_tuple(std::forward<Args>(args)...)) {}

    value_type kv;
    Node* next = nullptr;
  };

  using NodeAlloc = typename std::allocator_traits<Alloc>::template rebind_alloc<Node>;
  using NodeTraits = std::allocator_traits<NodeAlloc>;
  using BucketAlloc = typename std::allocator_traits<Alloc>::template rebind_alloc<Node*>;
  using Buckets = MyVector<Node*, BucketAlloc>;

 public:
  template <bool Const>
  class basic_iterator {
   public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = MyHashMap::value_type;
    using difference_type = std::ptrdiff_t;
    using pointer = std::conditional_t<Const, const value_type*, value_type*>;
    using reference = std::conditional_t<Const, const value_type&, value_type&>;

    basic_iterator() noexcept = default;
    basic_iterator(const Buckets* buckets, size_type bucket, Node* node) noexcept
        : buckets_(buckets), bucket_(bucket), node_(node) {}

    template <bool OtherConst>
      requires(Const && !OtherConst)
    // NOLINTNEXTLINE(*-explicit-constructor)
    basic_iterator(const basic_iterator<OtherConst>& o) noexcept
        : buckets_(o.buckets_), bucket_(o.bucket_), node_(o.node_) {}

    reference operator*() const noexcept { return node_->kv; }
    pointer operator->() const noexcept { return &node_->kv; }

    basic_iterator& operator++() noexcept {
      node_ = node_->next;
      if (node_ == nullptr) {
        advance_to_next_bucket();
      }
      return *this;
    }

    basic_iterator operator++(int) noexcept {
      basic_iterator tmp = *this;
      ++*this;
      return tmp;
    }

    friend bool operator==(const basic_iterator& a, const basic_iterator& b) noexcept {
      return a.node_ == b.node_;
    }

   private:
    friend class MyHashMap;
    template <bool>
    friend class basic_iterator;

    void advance_to_next_bucket() noexcept {
      while (++bucket_ < buckets_->size()) {
        if ((*buckets_)[bucket_] != nullptr) {
          node_ = (*buckets_)[bucket_];
          return;
        }
      }
      node_ = nullptr;
    }

    const Buckets* buckets_ = nullptr;
    size_type bucket_ = 0;
    Node* node_ = nullptr;
  };

  using iterator = basic_iterator<false>;
  using const_iterator = basic_iterator<true>;

  // ------------------------------------------------------------ создание
  MyHashMap() : MyHashMap(kInitialBuckets) {}

  explicit MyHashMap(size_type bucket_count, const Hash& hash = Hash(), const KeyEq& eq = KeyEq(),
                     const Alloc& alloc = Alloc())
      : buckets_(BucketAlloc(alloc)), hash_(hash), eq_(eq), node_alloc_(alloc) {
    init_buckets(bucket_count);
  }

  explicit MyHashMap(const Alloc& alloc) : MyHashMap(kInitialBuckets, Hash(), KeyEq(), alloc) {}

  MyHashMap(const MyHashMap& other)
      : buckets_(BucketAlloc(other.node_alloc_)),
        hash_(other.hash_),
        eq_(other.eq_),
        node_alloc_(NodeTraits::select_on_container_copy_construction(other.node_alloc_)) {
    init_buckets(other.buckets_.size());
    for (const value_type& kv : other) {
      try_emplace(kv.first, kv.second);
    }
  }

  MyHashMap(MyHashMap&& other) noexcept
      : buckets_(std::move(other.buckets_)),
        size_(std::exchange(other.size_, 0)),
        shift_(other.shift_),
        hash_(std::move(other.hash_)),
        eq_(std::move(other.eq_)),
        node_alloc_(std::move(other.node_alloc_)) {}

  MyHashMap& operator=(const MyHashMap& other) {
    if (this != &other) {
      MyHashMap copy(other);
      swap(copy);
    }
    return *this;
  }

  MyHashMap& operator=(MyHashMap&& other) noexcept {
    if (this != &other) {
      clear();
      buckets_ = std::move(other.buckets_);
      size_ = std::exchange(other.size_, 0);
      shift_ = other.shift_;
      hash_ = std::move(other.hash_);
      eq_ = std::move(other.eq_);
      node_alloc_ = std::move(other.node_alloc_);
    }
    return *this;
  }

  ~MyHashMap() { clear(); }

  void swap(MyHashMap& other) noexcept {
    using std::swap;
    buckets_.swap(other.buckets_);
    swap(size_, other.size_);
    swap(shift_, other.shift_);
    swap(hash_, other.hash_);
    swap(eq_, other.eq_);
    swap(node_alloc_, other.node_alloc_);
  }

  // ------------------------------------------------------------ ёмкость
  [[nodiscard]] size_type size() const noexcept { return size_; }
  [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
  [[nodiscard]] size_type bucket_count() const noexcept { return buckets_.size(); }
  [[nodiscard]] float load_factor() const noexcept {
    return buckets_.empty() ? 0.0F
                            : static_cast<float>(size_) / static_cast<float>(buckets_.size());
  }

  // ------------------------------------------------------------ итерация
  iterator begin() noexcept { return first<false>(); }
  iterator end() noexcept { return iterator(&buckets_, buckets_.size(), nullptr); }
  const_iterator begin() const noexcept { return first<true>(); }
  const_iterator end() const noexcept {
    return const_iterator(&buckets_, buckets_.size(), nullptr);
  }

  // ------------------------------------------------------------ поиск
  iterator find(const K& key) noexcept {
    if (buckets_.empty()) {
      return end();
    }
    const size_type b = bucket_of(key);
    return iterator(&buckets_, b, find_in_bucket(b, key));
  }

  const_iterator find(const K& key) const noexcept {
    if (buckets_.empty()) {
      return end();
    }
    const size_type b = bucket_of(key);
    return const_iterator(&buckets_, b, find_in_bucket(b, key));
  }

  [[nodiscard]] bool contains(const K& key) const noexcept {
    return find_in_bucket(bucket_of(key), key) != nullptr;
  }

  V& at(const K& key) {
    Node* n = find_in_bucket(bucket_of(key), key);
    if (n == nullptr) {
      throw std::out_of_range("MyHashMap::at: key not found");
    }
    return n->kv.second;
  }

  [[nodiscard]] const V& at(const K& key) const {
    const Node* n = find_in_bucket(bucket_of(key), key);
    if (n == nullptr) {
      throw std::out_of_range("MyHashMap::at: key not found");
    }
    return n->kv.second;
  }

  V& operator[](const K& key) { return try_emplace(key).first->second; }

  // ------------------------------------------------------------ вставка
  template <typename KK, typename... Args>
  std::pair<iterator, bool> try_emplace(KK&& key, Args&&... args) {
    if (buckets_.empty()) {
      init_buckets(kInitialBuckets);  // объект после перемещения снова пригоден к работе
    }
    size_type b = bucket_of(key);
    if (Node* existing = find_in_bucket(b, key)) {
      return {iterator(&buckets_, b, existing), false};
    }
    if (static_cast<float>(size_ + 1) > kMaxLoadFactor * static_cast<float>(buckets_.size())) {
      rehash(buckets_.size() * 2);
      b = bucket_of(key);
    }
    Node* node = NodeTraits::allocate(node_alloc_, 1);
    try {
      NodeTraits::construct(node_alloc_, node, std::forward<KK>(key), std::forward<Args>(args)...);
    } catch (...) {
      NodeTraits::deallocate(node_alloc_, node, 1);
      throw;
    }
    node->next = buckets_[b];
    buckets_[b] = node;
    ++size_;
    return {iterator(&buckets_, b, node), true};
  }

  std::pair<iterator, bool> insert(const value_type& kv) {
    return try_emplace(kv.first, kv.second);
  }

  template <typename VV>
  std::pair<iterator, bool> insert_or_assign(const K& key, VV&& value) {
    auto [it, inserted] = try_emplace(key, std::forward<VV>(value));
    if (!inserted) {
      it->second = std::forward<VV>(value);
    }
    return {it, inserted};
  }

  // ------------------------------------------------------------ удаление
  size_type erase(const K& key) {
    if (buckets_.empty()) {
      return 0;
    }
    const size_type b = bucket_of(key);
    Node** link = &buckets_[b];
    while (*link != nullptr) {
      if (eq_((*link)->kv.first, key)) {
        Node* victim = *link;
        *link = victim->next;
        destroy_node(victim);
        --size_;
        return 1;
      }
      link = &(*link)->next;
    }
    return 0;
  }

  void clear() noexcept {
    for (Node*& head : buckets_) {
      while (head != nullptr) {
        Node* next = head->next;
        destroy_node(head);
        head = next;
      }
    }
    size_ = 0;
  }

  void reserve(size_type count) {
    const auto needed = static_cast<size_type>(static_cast<float>(count) / kMaxLoadFactor) + 1;
    if (needed > buckets_.size()) {
      rehash(needed);
    }
  }

  void rehash(size_type bucket_count) {
    const size_type n = std::bit_ceil(std::max<size_type>(bucket_count, kInitialBuckets));
    Buckets fresh(n, nullptr, buckets_.get_allocator());
    const unsigned shift = shift_for(n);
    for (Node*& head : buckets_) {
      while (head != nullptr) {
        Node* next = head->next;
        const size_type b = index_for(hash_(head->kv.first), shift);
        head->next = fresh[b];
        fresh[b] = head;
        head = next;
      }
    }
    buckets_ = std::move(fresh);
    shift_ = shift;
  }

 private:
  static constexpr size_type kInitialBuckets = 16;
  static constexpr float kMaxLoadFactor = 1.0F;

  static constexpr unsigned shift_for(size_type n) noexcept {
    return static_cast<unsigned>(64 - std::countr_zero(static_cast<std::uint64_t>(n)));
  }

  // Фибоначчиево хеширование: хорошо перемешивает даже последовательные ключи.
  static constexpr size_type index_for(std::size_t h, unsigned shift) noexcept {
    return static_cast<size_type>((static_cast<std::uint64_t>(h) * 0x9E3779B97F4A7C15ULL) >> shift);
  }

  void init_buckets(size_type bucket_count) {
    const size_type n = std::bit_ceil(std::max<size_type>(bucket_count, kInitialBuckets));
    buckets_.resize(n, nullptr);
    shift_ = shift_for(n);
  }

  [[nodiscard]] size_type bucket_of(const K& key) const noexcept {
    if (buckets_.empty()) {
      return 0;
    }
    return index_for(hash_(key), shift_);
  }

  [[nodiscard]] Node* find_in_bucket(size_type b, const K& key) const noexcept {
    if (b >= buckets_.size()) {
      return nullptr;
    }
    for (Node* n = buckets_[b]; n != nullptr; n = n->next) {
      if (eq_(n->kv.first, key)) {
        return n;
      }
    }
    return nullptr;
  }

  void destroy_node(Node* node) noexcept {
    NodeTraits::destroy(node_alloc_, node);
    NodeTraits::deallocate(node_alloc_, node, 1);
  }

  template <bool Const>
  basic_iterator<Const> first() const noexcept {
    for (size_type b = 0; b < buckets_.size(); ++b) {
      if (buckets_[b] != nullptr) {
        return basic_iterator<Const>(&buckets_, b, buckets_[b]);
      }
    }
    return basic_iterator<Const>(&buckets_, buckets_.size(), nullptr);
  }

  Buckets buckets_;
  size_type size_ = 0;
  unsigned shift_ = 0;
  FOW_NO_UNIQUE_ADDRESS Hash hash_;
  FOW_NO_UNIQUE_ADDRESS KeyEq eq_;
  FOW_NO_UNIQUE_ADDRESS NodeAlloc node_alloc_;
};

static_assert(AssociativeContainer<MyHashMap<int, int>>);
static_assert(std::forward_iterator<MyHashMap<int, int>::iterator>);
static_assert(std::forward_iterator<MyHashMap<int, int>::const_iterator>);

}  // namespace fow
