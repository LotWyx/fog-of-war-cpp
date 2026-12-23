// Хеш по умолчанию для собственных контейнеров.
// При наличии Boost используется boost::hash (он находит fow::hash_value через
// ADL — так подключаются собственные типы вроде fow::Point). Без Boost
// поведение то же самое, реализованное средствами стандартной библиотеки.
#pragma once

#include <cstddef>
#include <functional>

#include "fow/types.hpp"

#if defined(FOW_HAS_BOOST) && FOW_HAS_BOOST
#include <boost/container_hash/hash.hpp>
#endif

namespace fow {

#if defined(FOW_HAS_BOOST) && FOW_HAS_BOOST
inline constexpr bool kUsingBoostHash = true;

template <typename K>
using DefaultHash = boost::hash<K>;
#else
inline constexpr bool kUsingBoostHash = false;

template <typename K>
struct DefaultHash {
  std::size_t operator()(const K& key) const noexcept {
    if constexpr (requires { hash_value(key); }) {
      return hash_value(key);  // тот же протокол, что и у boost::hash
    } else {
      return std::hash<K>{}(key);
    }
  }
};
#endif

}  // namespace fow
