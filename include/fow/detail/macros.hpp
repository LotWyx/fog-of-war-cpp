// Служебные макросы, скрывающие различия компиляторов.
#pragma once

#include <cassert>

// MSVC игнорирует стандартный [[no_unique_address]], но понимает свой вариант.
#if defined(_MSC_VER) && !defined(__clang__)
#define FOW_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define FOW_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif

// Проверки инвариантов: в релизной сборке не генерируют кода.
#if defined(NDEBUG)
#define FOW_ASSERT(expr) static_cast<void>(0)
#else
#define FOW_ASSERT(expr) assert(expr)
#endif
