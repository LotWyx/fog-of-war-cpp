// Замещающие глобальные operator new/delete со счётчиками.
// Кроссплатформенно: выровненное выделение через _aligned_malloc на MSVC
// и std::aligned_alloc на POSIX-системах.
#include "alloc_counter.hpp"

#include <cstdlib>
#include <new>

#if defined(_MSC_VER)
#include <malloc.h>
#endif

namespace fow::testing {

AllocCounters& alloc_counters() noexcept {
  static AllocCounters counters;
  return counters;
}

}  // namespace fow::testing

namespace {

void* counted_alloc(std::size_t n) {
  auto& c = fow::testing::alloc_counters();
  c.news.fetch_add(1, std::memory_order_relaxed);
  c.bytes.fetch_add(n, std::memory_order_relaxed);
  if (void* p = std::malloc(n == 0 ? 1 : n)) {  // NOLINT(cppcoreguidelines-no-malloc)
    return p;
  }
  throw std::bad_alloc();
}

void counted_free(void* p) noexcept {
  if (p != nullptr) {
    fow::testing::alloc_counters().deletes.fetch_add(1, std::memory_order_relaxed);
    std::free(p);  // NOLINT(cppcoreguidelines-no-malloc)
  }
}

void* counted_aligned_alloc(std::size_t n, std::align_val_t al) {
  auto& c = fow::testing::alloc_counters();
  c.news.fetch_add(1, std::memory_order_relaxed);
  c.bytes.fetch_add(n, std::memory_order_relaxed);
  const auto align = static_cast<std::size_t>(al);
#if defined(_MSC_VER)
  void* p = _aligned_malloc(n == 0 ? 1 : n, align);
#else
  const std::size_t rounded = ((n == 0 ? 1 : n) + align - 1) / align * align;
  void* p = std::aligned_alloc(align, rounded);
#endif
  if (p == nullptr) {
    throw std::bad_alloc();
  }
  return p;
}

void counted_aligned_free(void* p) noexcept {
  if (p != nullptr) {
    fow::testing::alloc_counters().deletes.fetch_add(1, std::memory_order_relaxed);
#if defined(_MSC_VER)
    _aligned_free(p);
#else
    std::free(p);  // NOLINT(cppcoreguidelines-no-malloc)
#endif
  }
}

}  // namespace

// NOLINTBEGIN(misc-new-delete-overloads)
void* operator new(std::size_t n) { return counted_alloc(n); }
void* operator new[](std::size_t n) { return counted_alloc(n); }
void* operator new(std::size_t n, std::align_val_t al) { return counted_aligned_alloc(n, al); }
void* operator new[](std::size_t n, std::align_val_t al) { return counted_aligned_alloc(n, al); }

// nothrow-варианты тоже замещаются: иначе память, выделенная ими (например,
// внутри GoogleTest), освобождалась бы «чужим» operator delete.
void* operator new(std::size_t n, const std::nothrow_t& /*tag*/) noexcept {
  try {
    return counted_alloc(n);
  } catch (...) {
    return nullptr;
  }
}
void* operator new[](std::size_t n, const std::nothrow_t& /*tag*/) noexcept {
  try {
    return counted_alloc(n);
  } catch (...) {
    return nullptr;
  }
}
void* operator new(std::size_t n, std::align_val_t al, const std::nothrow_t& /*tag*/) noexcept {
  try {
    return counted_aligned_alloc(n, al);
  } catch (...) {
    return nullptr;
  }
}
void* operator new[](std::size_t n, std::align_val_t al, const std::nothrow_t& /*tag*/) noexcept {
  try {
    return counted_aligned_alloc(n, al);
  } catch (...) {
    return nullptr;
  }
}
void operator delete(void* p, const std::nothrow_t& /*tag*/) noexcept { counted_free(p); }
void operator delete[](void* p, const std::nothrow_t& /*tag*/) noexcept { counted_free(p); }
void operator delete(void* p, std::align_val_t /*al*/, const std::nothrow_t& /*tag*/) noexcept {
  counted_aligned_free(p);
}
void operator delete[](void* p, std::align_val_t /*al*/, const std::nothrow_t& /*tag*/) noexcept {
  counted_aligned_free(p);
}

void operator delete(void* p) noexcept { counted_free(p); }
void operator delete[](void* p) noexcept { counted_free(p); }
void operator delete(void* p, std::size_t /*n*/) noexcept { counted_free(p); }
void operator delete[](void* p, std::size_t /*n*/) noexcept { counted_free(p); }
void operator delete(void* p, std::align_val_t /*al*/) noexcept { counted_aligned_free(p); }
void operator delete[](void* p, std::align_val_t /*al*/) noexcept { counted_aligned_free(p); }
void operator delete(void* p, std::size_t /*n*/, std::align_val_t /*al*/) noexcept {
  counted_aligned_free(p);
}
void operator delete[](void* p, std::size_t /*n*/, std::align_val_t /*al*/) noexcept {
  counted_aligned_free(p);
}
// NOLINTEND(misc-new-delete-overloads)
