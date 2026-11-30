add_executable(operators_test operators_test.cpp)
target_link_libraries(operators_test PRIVATE rmlui_visual::operators)
add_test(NAME operators COMMAND operators_test)

add_executable(jobs_test jobs_test.cpp)
target_link_libraries(jobs_test PRIVATE rmlui_visual::jobs)
add_test(NAME jobs COMMAND jobs_test)

add_executable(title_bar_test title_bar_test.cpp)
target_link_libraries(title_bar_test PRIVATE rmlui_visual::model)
add_test(NAME title_bar COMMAND title_bar_test)

if(RMLUI_VISUAL_BUILD_DAWN)
  add_executable(gpu_dawn_test gpu_dawn_test.cpp)
  target_link_libraries(gpu_dawn_test PRIVATE rmlui_visual::gpu_dawn RmlUi::Core glfw)
  add_test(NAME gpu_dawn COMMAND gpu_dawn_test "${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf")
  set_tests_properties(gpu_dawn PROPERTIES SKIP_RETURN_CODE 77)
endif()

if(TARGET rmlui_visual::workbench)
  add_executable(icons_test icons_test.cpp)
  target_link_libraries(icons_test PRIVATE rmlui_visual::workbench)
  add_test(NAME icons COMMAND icons_test)
endif()
