add_executable(operators_test operators_test.cpp)
target_link_libraries(operators_test PRIVATE rmlui_visual::operators)
add_test(NAME operators COMMAND operators_test)
