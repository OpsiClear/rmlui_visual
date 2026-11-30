add_executable(operators_test operators_test.cpp)
target_link_libraries(operators_test PRIVATE rmlui_visual::operators)
add_test(NAME operators COMMAND operators_test)

add_executable(jobs_test jobs_test.cpp)
target_link_libraries(jobs_test PRIVATE rmlui_visual::jobs)
add_test(NAME jobs COMMAND jobs_test)
