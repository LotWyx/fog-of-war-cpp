find_package(GTest 1.12 CONFIG QUIET)
if(NOT GTest_FOUND)
  message(STATUS "fow: GoogleTest not found — fetching it with FetchContent")
  include(FetchContent)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
  FetchContent_MakeAvailable(googletest)
endif()

add_executable(fow_tests
  support/alloc_counter.cpp
  test_allocators.cpp
  test_api.cpp
  test_concurrency.cpp
  test_constexpr.cpp
  test_containers.cpp
  test_engine.cpp
  test_fog_grid.cpp
  test_image.cpp
  test_masks.cpp
  test_smart_ptrs.cpp
  test_visibility.cpp)

target_link_libraries(fow_tests PRIVATE fow::fow GTest::gtest GTest::gtest_main)
target_include_directories(fow_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
fow_set_warnings(fow_tests)

include(GoogleTest)
gtest_discover_tests(fow_tests
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  DISCOVERY_TIMEOUT 60)
