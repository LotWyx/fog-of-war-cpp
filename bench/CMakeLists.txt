add_executable(fow_bench fow_bench.cpp ${PROJECT_SOURCE_DIR}/tests/support/alloc_counter.cpp)
target_link_libraries(fow_bench PRIVATE fow::fow)
fow_set_warnings(fow_bench)
