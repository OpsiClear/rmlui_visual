add_executable(animation_eval_test animation_eval_test.cpp)
target_link_libraries(animation_eval_test PRIVATE rmlui_visual::animation)
add_test(NAME animation_eval COMMAND animation_eval_test)

add_executable(animation_keying_test animation_keying_test.cpp)
target_link_libraries(animation_keying_test PRIVATE rmlui_visual::animation)
add_test(NAME animation_keying COMMAND animation_keying_test)

add_executable(animation_edits_test animation_edits_test.cpp)
target_link_libraries(animation_edits_test PRIVATE rmlui_visual::animation)
add_test(NAME animation_edits COMMAND animation_edits_test)

add_executable(animation_cost_test animation_cost_test.cpp)
target_link_libraries(animation_cost_test PRIVATE rmlui_visual::animation)
add_test(NAME animation_cost COMMAND animation_cost_test)
# Cost cases time their runs, so animation_cost shares the cpu_bench lock with other benchmarks.
set_tests_properties(animation_cost PROPERTIES RESOURCE_LOCK cpu_bench)
