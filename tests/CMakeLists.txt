add_executable(operators_test operators_test.cpp)
target_link_libraries(operators_test PRIVATE rmlui_visual::operators)
add_test(NAME operators COMMAND operators_test)

add_executable(jobs_test jobs_test.cpp)
target_link_libraries(jobs_test PRIVATE rmlui_visual::jobs)
add_test(NAME jobs COMMAND jobs_test)

if(RMLUI_VISUAL_BUILD_DAWN)
  add_executable(gpu_dawn_test gpu_dawn_test.cpp)
  target_link_libraries(gpu_dawn_test PRIVATE rmlui_visual::gpu_dawn RmlUi::Core glfw)
  add_test(NAME gpu_dawn COMMAND gpu_dawn_test "${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf")
  set_tests_properties(gpu_dawn PROPERTIES SKIP_RETURN_CODE 77)
endif()

add_executable(color_theme_test color_theme_test.cpp)
target_link_libraries(color_theme_test PRIVATE rmlui_visual::model)
add_test(NAME color_theme COMMAND color_theme_test)

add_executable(theme_loader_test theme_loader_test.cpp)
target_link_libraries(theme_loader_test PRIVATE rmlui_visual::extensions)
add_test(NAME theme_loader COMMAND theme_loader_test "${CMAKE_CURRENT_SOURCE_DIR}/theme_fixtures")
