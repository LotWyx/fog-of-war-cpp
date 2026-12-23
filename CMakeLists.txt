cmake_minimum_required(VERSION 3.24)

project(FogOfWar
  VERSION 1.0.0
  DESCRIPTION "Fog of War system with constexpr visibility masks"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(FOW_BUILD_TESTS "Build unit tests" ON)
option(FOW_BUILD_BENCH "Build benchmarks" ON)
option(FOW_BUILD_APPS "Build the command-line tool" ON)
option(FOW_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(FOW_ENABLE_COVERAGE "Instrument for code coverage (GCC/Clang)" OFF)
option(FOW_REQUIRE_BOOST "Fail if Boost is not found" OFF)
set(FOW_SANITIZERS "" CACHE STRING "Semicolon list: address;undefined;thread;leak")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(Sanitizers)

fow_enable_sanitizers("${FOW_SANITIZERS}")
if(FOW_ENABLE_COVERAGE)
  fow_enable_coverage()
endif()

# ---------------------------------------------------------------- зависимости
find_package(Threads REQUIRED)

if(FOW_REQUIRE_BOOST)
  find_package(Boost 1.81 REQUIRED CONFIG)
else()
  find_package(Boost 1.81 QUIET CONFIG)
endif()
if(Boost_FOUND)
  message(STATUS "fow: Boost ${Boost_VERSION} found — using boost::hash")
else()
  message(STATUS "fow: Boost not found — using the std fallback for hashing")
endif()

# ---------------------------------------------------------------- библиотека
add_library(fow STATIC
  src/fog_of_war.cpp
  src/image.cpp
  src/image_processor.cpp
  src/task_pool.cpp)
add_library(fow::fow ALIAS fow)

target_include_directories(fow
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_compile_features(fow PUBLIC cxx_std_23)
target_link_libraries(fow PUBLIC Threads::Threads)
target_compile_definitions(fow PRIVATE FOW_VERSION_STRING="${PROJECT_VERSION}")

if(Boost_FOUND)
  target_link_libraries(fow PUBLIC Boost::headers)
  target_compile_definitions(fow PUBLIC FOW_HAS_BOOST=1)
endif()

fow_set_warnings(fow)
fow_set_constexpr_limits(fow)

# ---------------------------------------------------------------- подпроекты
if(FOW_BUILD_APPS)
  add_subdirectory(apps/fow_cli)
endif()

if(FOW_BUILD_BENCH)
  add_subdirectory(bench)
endif()

if(FOW_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# ---------------------------------------------------------------- установка
include(GNUInstallDirs)
install(TARGETS fow EXPORT fowTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/fow DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT fowTargets NAMESPACE fow:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/fow)
