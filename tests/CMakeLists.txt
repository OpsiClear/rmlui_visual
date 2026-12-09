add_executable(operators_test operators_test.cpp)
target_link_libraries(operators_test PRIVATE rmlui_visual::operators)
add_test(NAME operators COMMAND operators_test)
# Cost cases time their runs, so a test that holds them never runs beside another test.
set_tests_properties(operators PROPERTIES RUN_SERIAL TRUE)

add_executable(document_test document_test.cpp)
target_link_libraries(document_test PRIVATE rmlui_visual::operators)
add_test(NAME document COMMAND document_test)
set_tests_properties(document PROPERTIES RUN_SERIAL TRUE)

add_executable(evaluated_view_test evaluated_view_test.cpp)
target_link_libraries(evaluated_view_test PRIVATE rmlui_visual::operators)
add_test(NAME evaluated_view COMMAND evaluated_view_test)
set_tests_properties(evaluated_view PROPERTIES RUN_SERIAL TRUE)

add_executable(jobs_test jobs_test.cpp)
target_link_libraries(jobs_test PRIVATE rmlui_visual::jobs)
add_test(NAME jobs COMMAND jobs_test)

add_executable(table_test table_test.cpp)
target_link_libraries(table_test PRIVATE rmlui_visual::model)
add_test(NAME table COMMAND table_test)

add_executable(viewport2d_model_test viewport2d_model_test.cpp)
target_link_libraries(viewport2d_model_test PRIVATE rmlui_visual::model)
add_test(NAME viewport2d_model COMMAND viewport2d_model_test)

if(WIN32 AND TARGET rmlui_visual_studio)
  add_test(NAME studio_cli_unicode
    COMMAND ${CMAKE_COMMAND} "-DSTUDIO=$<TARGET_FILE:rmlui_visual_studio>"
      "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/studio-cli"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/studio_cli_unicode.cmake")
  set_tests_properties(studio_cli_unicode PROPERTIES RUN_SERIAL TRUE)
endif()

add_executable(title_bar_test title_bar_test.cpp)
target_link_libraries(title_bar_test PRIVATE rmlui_visual::model)
add_test(NAME title_bar COMMAND title_bar_test)

add_executable(time_axis_test time_axis_test.cpp)
target_link_libraries(time_axis_test PRIVATE rmlui_visual::model)
add_test(NAME time_axis COMMAND time_axis_test)
set_tests_properties(time_axis PROPERTIES RUN_SERIAL TRUE)

if(RMLUI_VISUAL_BUILD_DAWN)
  add_executable(gpu_dawn_test gpu_dawn_test.cpp)
  target_link_libraries(gpu_dawn_test PRIVATE rmlui_visual::gpu_dawn RmlUi::Core glfw)
  add_test(NAME gpu_dawn COMMAND gpu_dawn_test "${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf")
  set_tests_properties(gpu_dawn PROPERTIES SKIP_RETURN_CODE 77)
endif()

if(TARGET rmlui_visual::workbench)
  add_executable(workbench_views_test workbench_views_test.cpp)
  target_link_libraries(workbench_views_test PRIVATE rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core)
  target_compile_definitions(workbench_views_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME workbench_views COMMAND workbench_views_test)

  add_executable(icons_test icons_test.cpp)
  target_link_libraries(icons_test PRIVATE rmlui_visual::workbench)
  add_test(NAME icons COMMAND icons_test)
endif()
add_executable(color_theme_test color_theme_test.cpp)
target_link_libraries(color_theme_test PRIVATE rmlui_visual::model)
add_test(NAME color_theme COMMAND color_theme_test "${PROJECT_SOURCE_DIR}/tools/vscode_themes/color_ids.txt")

add_executable(animation_test animation_test.cpp)
target_link_libraries(animation_test PRIVATE rmlui_visual::animation)
add_test(NAME animation COMMAND animation_test)
set_tests_properties(animation PROPERTIES RUN_SERIAL TRUE)

if(TARGET rmlui_visual::project)
  add_executable(project_test project_test.cpp)
  target_link_libraries(project_test PRIVATE rmlui_visual::project)
  add_test(NAME project COMMAND project_test "${CMAKE_CURRENT_SOURCE_DIR}/project_fixtures")
endif()

if(TARGET rmlui_visual::session)
  add_executable(session_test session_test.cpp)
  target_link_libraries(session_test PRIVATE rmlui_visual::session)
  add_test(NAME session COMMAND session_test)
endif()

if(RMLUI_VISUAL_BUILD_MODULES)
  add_executable(module_test module_test.cpp)
  target_link_libraries(module_test PRIVATE rmlui_visual::module rmlui_visual::scene)
  add_test(NAME module COMMAND module_test)

  add_executable(scene_test scene_test.cpp)
  target_link_libraries(scene_test PRIVATE rmlui_visual::scene)
  add_test(NAME scene COMMAND scene_test)

  add_executable(inspector_test inspector_test.cpp)
  target_link_libraries(inspector_test PRIVATE rmlui_visual::inspector)
  add_test(NAME inspector COMMAND inspector_test)
  set_tests_properties(inspector PROPERTIES RUN_SERIAL TRUE)

  # The Properties pane drawn in a hidden OpenGL window through canvas_harness.hpp.
  add_executable(inspector_pane_test inspector_pane_test.cpp)
  target_link_libraries(inspector_pane_test PRIVATE rmlui_visual::inspector rmlui_visual::workbench glfw OpenGL::GL
    RmlUi::Core)
  target_compile_definitions(inspector_pane_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME inspector_pane COMMAND inspector_pane_test)

  add_executable(scale_test scale_test.cpp)
  target_link_libraries(scale_test PRIVATE rmlui_visual::inspector)
  add_test(NAME scale COMMAND scale_test)
  set_tests_properties(scale PROPERTIES RUN_SERIAL TRUE)

  add_executable(timeline_test timeline_test.cpp)
  # The view's cases draw in a hidden OpenGL window through canvas_harness.hpp, and with Dawn again on DawnBackend.
  target_link_libraries(timeline_test PRIVATE rmlui_visual::timeline rmlui_visual::inspector rmlui_visual::project
    rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core)
  target_compile_definitions(timeline_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME timeline COMMAND timeline_test)
  set_tests_properties(timeline PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
  if(RMLUI_VISUAL_BUILD_DAWN)
    target_link_libraries(timeline_test PRIVATE rmlui_visual::gpu_dawn)
    target_compile_definitions(timeline_test PRIVATE RMLUI_VISUAL_CANVAS_DAWN)
    add_test(NAME timeline_dawn COMMAND timeline_test --dawn)
    set_tests_properties(timeline_dawn PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
  endif()
endif()

if(TARGET rmlui_visual::extensions)
  add_executable(theme_loader_test theme_loader_test.cpp)
  target_link_libraries(theme_loader_test PRIVATE rmlui_visual::extensions)
  add_test(NAME theme_loader COMMAND theme_loader_test "${CMAKE_CURRENT_SOURCE_DIR}/theme_fixtures")

  add_executable(ui_config_test ui_config_test.cpp)
  target_link_libraries(ui_config_test PRIVATE rmlui_visual::extensions nlohmann_json::nlohmann_json)
  add_test(NAME ui_config COMMAND ui_config_test "${PROJECT_SOURCE_DIR}/examples/ui_config/studio_workbench.json")
endif()

if(TARGET rmlui_visual::workbench)
  add_executable(extensions_manifest_test extensions_manifest_test.cpp)
  target_link_libraries(extensions_manifest_test PRIVATE rmlui_visual::workbench)
  add_test(NAME extensions_manifest COMMAND extensions_manifest_test)

  add_executable(property_panel_test property_panel_test.cpp)
  target_link_libraries(property_panel_test PRIVATE rmlui_visual::workbench)
  add_test(NAME property_panel COMMAND property_panel_test)

  add_executable(editor_views_test editor_views_test.cpp)
  target_link_libraries(editor_views_test PRIVATE rmlui_visual::workbench)
  add_test(NAME editor_views COMMAND editor_views_test)

  add_executable(canvas_test canvas_test.cpp)
  target_link_libraries(canvas_test PRIVATE rmlui_visual::canvas rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core)
  # The elision tests call the private CanvasText, and one test limits the scene's build passes through its hook.
  target_include_directories(canvas_test PRIVATE "${PROJECT_SOURCE_DIR}/core/canvas/src")
  target_compile_definitions(canvas_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME canvas COMMAND canvas_test)

  # The diagnostics scene drawn on OpenGL and on Dawn in one process, compared. It exits 77 without a Vulkan adapter.
  if(RMLUI_VISUAL_BUILD_DAWN)
    add_executable(canvas_backends_test canvas_backends_test.cpp)
    target_link_libraries(canvas_backends_test PRIVATE rmlui_visual::canvas rmlui_visual::gpu_dawn glfw OpenGL::GL
      RmlUi::Core)
    target_compile_definitions(canvas_backends_test PRIVATE RMLUI_VISUAL_CANVAS_DAWN
      "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
    add_test(NAME canvas_backends COMMAND canvas_backends_test)
    set_tests_properties(canvas_backends PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endif()

if(RMLUI_VISUAL_BUILD_MODULES AND RMLUI_VISUAL_BUILD_DAWN)
  add_executable(viewport_test viewport_test.cpp)
  target_link_libraries(viewport_test PRIVATE rmlui_visual::viewport rmlui_visual::animation RmlUi::Core)
  add_test(NAME viewport COMMAND viewport_test)
  set_tests_properties(viewport PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
  add_executable(viewport2d_test viewport2d_test.cpp)
  target_link_libraries(viewport2d_test PRIVATE rmlui_visual::viewport2d)
  add_test(NAME viewport2d COMMAND viewport2d_test)
  set_tests_properties(viewport2d PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
endif()

if(TARGET rmlui_visual::web_bridge)
  add_executable(web_bridge_test web_bridge_test.cpp)
  target_link_libraries(web_bridge_test PRIVATE rmlui_visual::web_bridge rmlui_visual::session rmlui_visual::operators
    rmlui_visual::extensions nlohmann_json::nlohmann_json)
  if(WIN32)
    target_link_libraries(web_bridge_test PRIVATE ws2_32)
  endif()
  add_test(NAME web_bridge COMMAND web_bridge_test "${PROJECT_SOURCE_DIR}/examples/ui_config/studio_workbench.json")
  set_tests_properties(web_bridge PROPERTIES TIMEOUT 30)
  if(TARGET rmlui_visual_web_bridge_headless)
    add_test(NAME web_bridge_headless_start COMMAND rmlui_visual_web_bridge_headless
      --port 0 --print-port --max-seconds 0 --config "${PROJECT_SOURCE_DIR}/examples/ui_config/studio_workbench.json")
    set_tests_properties(web_bridge_headless_start PROPERTIES TIMEOUT 10 PASS_REGULAR_EXPRESSION "WEB_BRIDGE_PORT=[1-9][0-9]*")
  endif()
endif()

if(TARGET rmlui_visual::extensions)
  add_executable(parity_test parity_test.cpp)
  target_link_libraries(parity_test PRIVATE rmlui_visual::model rmlui_visual::extensions rmlui_visual::scene_model
    rmlui_visual::inspector_model nlohmann_json::nlohmann_json)
  target_include_directories(parity_test PRIVATE "${PROJECT_SOURCE_DIR}/core/web_bridge/include")
  add_test(NAME parity COMMAND parity_test "${PROJECT_SOURCE_DIR}")
endif()

if(TARGET rmlui_visual::scene_model)
  add_executable(image_decode_test image_decode_test.cpp)
  target_link_libraries(image_decode_test PRIVATE rmlui_visual::scene_model)
  add_test(NAME image_decode COMMAND image_decode_test)
endif()
