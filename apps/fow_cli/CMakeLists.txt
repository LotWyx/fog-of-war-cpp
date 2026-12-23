add_executable(fow_cli main.cpp args.hpp)
target_link_libraries(fow_cli PRIVATE fow::fow)
fow_set_warnings(fow_cli)
install(TARGETS fow_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Пример из README — собирается, чтобы документация не расходилась с кодом.
add_executable(fow_quickstart ${PROJECT_SOURCE_DIR}/docs/examples/quickstart.cpp)
target_link_libraries(fow_quickstart PRIVATE fow::fow)
fow_set_warnings(fow_quickstart)
