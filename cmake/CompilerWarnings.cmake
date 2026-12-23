# Единый набор предупреждений для GCC/Clang и MSVC.
function(fow_set_warnings target)
  if(MSVC)
    set(warnings /W4 /permissive- /utf-8 /Zc:__cplusplus /w14242 /w14254 /w14263 /w14265
                 /w14287 /w14296 /w14311 /w14545 /w14546 /w14547 /w14549 /w14555 /w14640
                 /w14826 /w14905 /w14906 /w14928)
    if(FOW_WARNINGS_AS_ERRORS)
      list(APPEND warnings /WX)
    endif()
  else()
    set(warnings -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wold-style-cast
                 -Wcast-align -Woverloaded-virtual -Wdouble-promotion
                 -Wformat=2 -Wimplicit-fallthrough)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
      list(APPEND warnings -Wmisleading-indentation -Wduplicated-cond -Wduplicated-branches
                           -Wlogical-op)
    endif()
    if(FOW_WARNINGS_AS_ERRORS)
      list(APPEND warnings -Werror)
    endif()
  endif()
  target_compile_options(${target} PRIVATE ${warnings})
endfunction()

# Библиотека масок строится consteval-функциями: поднимаем лимиты вычислений
# на этапе компиляции (по умолчанию у Clang и MSVC они довольно малы).
function(fow_set_constexpr_limits target)
  if(MSVC)
    target_compile_options(${target} PUBLIC /constexpr:steps100000000)
  elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(${target} PUBLIC -fconstexpr-steps=100000000)
  elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(${target} PUBLIC -fconstexpr-ops-limit=1000000000)
  endif()
endfunction()
