if(TARGET rmlui_visual::timeline)
  # Controller, operator, and transport tests (no GLFW/OpenGL window).
  add_executable(timeline_controller_test timeline_controller_test.cpp)
  target_link_libraries(timeline_controller_test PRIVATE rmlui_visual::timeline rmlui_visual::inspector
    rmlui_visual::project rmlui_visual::workbench RmlUi::Core)
  add_test(NAME timeline_controller COMMAND timeline_controller_test)

  # Pure scene-model construction and layer tests (no GLFW/OpenGL window).
  add_executable(timeline_scene_test timeline_scene_test.cpp)
  target_link_libraries(timeline_scene_test PRIVATE rmlui_visual::timeline rmlui_visual::inspector
    rmlui_visual::project rmlui_visual::workbench RmlUi::Core)
  add_test(NAME timeline_scene COMMAND timeline_scene_test)

  # Core view, rendering, selection, focus, theme, and layout tests sharing one ViewSuite CanvasHarness.
  add_executable(timeline_view_core_test timeline_view_core_test.cpp)
  target_link_libraries(timeline_view_core_test PRIVATE rmlui_visual::timeline rmlui_visual::inspector
    rmlui_visual::project rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core)
  target_compile_definitions(timeline_view_core_test PRIVATE
    RMLUI_VISUAL_TIMELINE_TEST_VIEW
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME timeline_view_core COMMAND timeline_view_core_test)
  set_tests_properties(timeline_view_core PROPERTIES TIMEOUT 180)

  # Editing view tests (drag, trim, marquee, key strip, drafts, and context menus) sharing one ViewSuite CanvasHarness.
  add_executable(timeline_view_editing_test timeline_view_editing_test.cpp)
  target_link_libraries(timeline_view_editing_test PRIVATE rmlui_visual::timeline rmlui_visual::inspector
    rmlui_visual::project rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core)
  target_compile_definitions(timeline_view_editing_test PRIVATE
    RMLUI_VISUAL_TIMELINE_TEST_VIEW
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME timeline_view_editing COMMAND timeline_view_editing_test)
  set_tests_properties(timeline_view_editing PROPERTIES TIMEOUT 180)

  # Scaling/cost tests isolated behind cpu_bench so timing ratios are never distorted by parallel suites.
  add_executable(timeline_cost_test timeline_cost_test.cpp)
  target_link_libraries(timeline_cost_test PRIVATE rmlui_visual::timeline rmlui_visual::inspector
    rmlui_visual::project rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core)
  target_compile_definitions(timeline_cost_test PRIVATE
    RMLUI_VISUAL_TIMELINE_TEST_VIEW
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME timeline_cost COMMAND timeline_cost_test)
  set_tests_properties(timeline_cost PROPERTIES TIMEOUT 300 RESOURCE_LOCK cpu_bench)

  if(RMLUI_VISUAL_BUILD_DAWN)
    target_link_libraries(timeline_view_core_test PRIVATE rmlui_visual::gpu_dawn)
    target_compile_definitions(timeline_view_core_test PRIVATE RMLUI_VISUAL_CANVAS_DAWN)
    add_test(NAME timeline_dawn COMMAND timeline_view_core_test --dawn)
    set_tests_properties(timeline_dawn PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 RESOURCE_LOCK gpu_dawn)

    target_link_libraries(timeline_view_editing_test PRIVATE rmlui_visual::gpu_dawn)
    target_compile_definitions(timeline_view_editing_test PRIVATE RMLUI_VISUAL_CANVAS_DAWN)
    add_test(NAME timeline_dawn_editing COMMAND timeline_view_editing_test --dawn)
    set_tests_properties(timeline_dawn_editing PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 RESOURCE_LOCK gpu_dawn)
  endif()
endif()
