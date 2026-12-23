// Собственные концепты проекта (C++20). Ограничивают шаблоны движка,
// контейнеров и аллокаторов и дают читаемые сообщения об ошибках.
#pragma once

#include <concepts>
#include <cstddef>
#include <iterator>

#include "fow/types.hpp"

namespace fow {

// Препятствия: «непрозрачна ли клетка» + размеры сетки.
template <typename O>
concept Occluder = requires(const O& o, int x, int y) {
  { o.is_opaque(x, y) } noexcept -> std::convertible_to<bool>;
  { o.width() } noexcept -> std::convertible_to<int>;
  { o.height() } noexcept -> std::convertible_to<int>;
};

// Источник обзора: юнит, здание, вышка.
template <typename S>
concept VisionSource = requires(const S& s) {
  { s.position() } noexcept -> std::convertible_to<Point>;
  { s.radius() } noexcept -> std::convertible_to<int>;
  { s.team() } noexcept -> std::convertible_to<TeamId>;
  { s.shape() } noexcept -> std::same_as<VisionShape>;
  { s.facing() } noexcept -> std::same_as<Facing>;
};

// Маска видимости, заданная относительно центра.
template <typename M>
concept VisibilityMask = requires(const M& m, int dx, int dy) {
  { m.test(dx, dy) } noexcept -> std::same_as<bool>;
  { m.radius() } noexcept -> std::convertible_to<int>;
  { m.count() } noexcept -> std::convertible_to<std::size_t>;
};

// Битовый слой видимости (std::bitset и совместимые типы).
template <typename B>
concept BitLayer = requires(B b, const B cb, std::size_t i) {
  b.set(i);
  b.reset();
  { cb.test(i) } -> std::same_as<bool>;
  { cb.count() } -> std::convertible_to<std::size_t>;
  { cb.size() } -> std::convertible_to<std::size_t>;
  { b |= cb } -> std::same_as<B&>;
};

// Хеш-функция для ключа K.
template <typename H, typename K>
concept HashFor = requires(const H& h, const K& k) {
  { h(k) } -> std::convertible_to<std::size_t>;
};

// Последовательный контейнер (как в методических указаниях, раздел 2.3).
template <typename C>
concept Container = requires(C c, const C cc) {
  typename C::value_type;
  typename C::size_type;
  typename C::iterator;
  { cc.size() } noexcept -> std::convertible_to<std::size_t>;
  { cc.empty() } noexcept -> std::convertible_to<bool>;
  { c.begin() } -> std::input_or_output_iterator;
  { c.end() } -> std::input_or_output_iterator;
  { c.clear() } -> std::same_as<void>;
};

template <typename C>
concept IndexableContainer = Container<C> && requires(C c, std::size_t i) {
  { c[i] } -> std::same_as<typename C::value_type&>;
};

template <typename M>
concept AssociativeContainer = requires(M m, const typename M::key_type& k) {
  typename M::key_type;
  typename M::mapped_type;
  { m.contains(k) } -> std::convertible_to<bool>;
  { m.find(k) } -> std::same_as<typename M::iterator>;
};

// Минимальный интерфейс аллокатора по стандарту.
template <typename A>
concept SimpleAllocator = std::copy_constructible<A> && std::equality_comparable<A> &&
                          requires(A a, typename A::value_type* p, std::size_t n) {
                            typename A::value_type;
                            { a.allocate(n) } -> std::same_as<typename A::value_type*>;
                            { a.deallocate(p, n) };
                          };

}  // namespace fow
