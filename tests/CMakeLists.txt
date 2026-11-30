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

if(RMLUI_VISUAL_BUILD_MODULES)
  add_executable(module_test module_test.cpp)
  target_link_libraries(module_test PRIVATE rmlui_visual::module)
  add_test(NAME module COMMAND module_test)

  add_executable(scene_test scene_test.cpp)
  target_link_libraries(scene_test PRIVATE rmlui_visual::scene)
  add_test(NAME scene COMMAND scene_test)

  add_executable(inspector_test inspector_test.cpp)
  target_link_libraries(inspector_test PRIVATE rmlui_visual::inspector)
  add_test(NAME inspector COMMAND inspector_test)
endif()
