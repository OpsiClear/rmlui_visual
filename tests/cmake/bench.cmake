# Standalone cost benchmarks extracted from functional tests so functional suites run in parallel.
# Every pure CPU benchmark shares RESOURCE_LOCK cpu_bench; Dawn GPU benchmarks also take gpu_dawn.

add_executable(operators_cost_test operators_cost_test.cpp)
target_link_libraries(operators_cost_test PRIVATE rmlui_visual::operators)
add_test(NAME operators_cost COMMAND operators_cost_test)
set_tests_properties(operators_cost PROPERTIES RESOURCE_LOCK cpu_bench)

add_executable(document_cost_test document_cost_test.cpp)
target_link_libraries(document_cost_test PRIVATE rmlui_visual::operators)
add_test(NAME document_cost COMMAND document_cost_test)
set_tests_properties(document_cost PROPERTIES RESOURCE_LOCK cpu_bench)

add_executable(evaluated_view_cost_test evaluated_view_cost_test.cpp)
target_link_libraries(evaluated_view_cost_test PRIVATE rmlui_visual::operators)
add_test(NAME evaluated_view_cost COMMAND evaluated_view_cost_test)
set_tests_properties(evaluated_view_cost PROPERTIES RESOURCE_LOCK cpu_bench)

add_executable(time_axis_cost_test time_axis_cost_test.cpp)
target_link_libraries(time_axis_cost_test PRIVATE rmlui_visual::model)
add_test(NAME time_axis_cost COMMAND time_axis_cost_test)
set_tests_properties(time_axis_cost PROPERTIES RESOURCE_LOCK cpu_bench)

if(RMLUI_VISUAL_BUILD_MODULES)
  add_executable(inspector_cost_test inspector_cost_test.cpp)
  target_link_libraries(inspector_cost_test PRIVATE rmlui_visual::inspector)
  add_test(NAME inspector_cost COMMAND inspector_cost_test)
  set_tests_properties(inspector_cost PROPERTIES RESOURCE_LOCK cpu_bench)

  add_executable(scale_cost_test scale_test.cpp)
  target_link_libraries(scale_cost_test PRIVATE rmlui_visual::inspector)
  add_test(NAME scale_cost COMMAND scale_cost_test)
  set_tests_properties(scale_cost PROPERTIES RESOURCE_LOCK cpu_bench)
endif()

if(RMLUI_VISUAL_BUILD_MODULES AND RMLUI_VISUAL_BUILD_DAWN)
  add_executable(viewport_cost_test viewport_cost_test.cpp)
  target_link_libraries(viewport_cost_test PRIVATE rmlui_visual::viewport rmlui_visual::animation RmlUi::Core)
  target_compile_definitions(viewport_cost_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME viewport_cost COMMAND viewport_cost_test)
  set_tests_properties(viewport_cost PROPERTIES SKIP_RETURN_CODE 77 RESOURCE_LOCK "cpu_bench;gpu_dawn")
endif()
