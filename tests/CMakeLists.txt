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

add_executable(collection_test collection_test.cpp)
target_link_libraries(collection_test PRIVATE rmlui_visual::model)
add_test(NAME collection COMMAND collection_test)

add_executable(quick_pick_test quick_pick_test.cpp)
target_link_libraries(quick_pick_test PRIVATE rmlui_visual::model)
add_test(NAME quick_pick COMMAND quick_pick_test)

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

add_executable(settings_test settings_test.cpp)
target_link_libraries(settings_test PRIVATE rmlui_visual::model)
if(TARGET rmlui_visual::extensions)
  target_link_libraries(settings_test PRIVATE rmlui_visual::extensions)
  target_compile_definitions(settings_test PRIVATE
    PORTABLE_PREFERENCES_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/parity/portable_preferences.json")
endif()
add_test(NAME settings COMMAND settings_test)

add_executable(locale_test locale_test.cpp)
target_link_libraries(locale_test PRIVATE rmlui_visual::model)
add_test(NAME locale COMMAND locale_test)

add_executable(title_bar_test title_bar_test.cpp)
target_link_libraries(title_bar_test PRIVATE rmlui_visual::model)
add_test(NAME title_bar COMMAND title_bar_test)

add_executable(time_axis_test time_axis_test.cpp)
target_link_libraries(time_axis_test PRIVATE rmlui_visual::model)
add_test(NAME time_axis COMMAND time_axis_test)
set_tests_properties(time_axis PROPERTIES RUN_SERIAL TRUE)

add_executable(node_graph_model_test node_graph_model_test.cpp)
target_link_libraries(node_graph_model_test PRIVATE rmlui_visual::node_graph_model)
add_test(NAME node_graph_model COMMAND node_graph_model_test)

add_executable(visual_layout_test visual_layout_test.cpp)
target_link_libraries(visual_layout_test PRIVATE rmlui_visual::model nlohmann_json::nlohmann_json)
if(MSVC)
  target_compile_options(visual_layout_test PRIVATE /utf-8)
endif()
find_program(RMLUI_VISUAL_DENO_EXECUTABLE deno)
if(RMLUI_VISUAL_DENO_EXECUTABLE)
  add_test(NAME visual_layout_parity
    COMMAND "${RMLUI_VISUAL_DENO_EXECUTABLE}" run --no-config --cached-only
      "--allow-run=$<TARGET_FILE:visual_layout_test>" "${PROJECT_SOURCE_DIR}/web/scripts/checkVisualLayout.ts"
      "$<TARGET_FILE:visual_layout_test>")
else()
  add_test(NAME visual_layout COMMAND visual_layout_test)
endif()

if(RMLUI_VISUAL_BUILD_DAWN)
  add_executable(gpu_dawn_test gpu_dawn_test.cpp)
  target_link_libraries(gpu_dawn_test PRIVATE rmlui_visual::gpu_dawn RmlUi::Core glfw)
  add_test(NAME gpu_dawn COMMAND gpu_dawn_test "${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf")
  set_tests_properties(gpu_dawn PROPERTIES SKIP_RETURN_CODE 77)
endif()

add_executable(interaction_policy_test interaction_policy_test.cpp)
target_link_libraries(interaction_policy_test PRIVATE rmlui_visual::model nlohmann_json::nlohmann_json)
target_compile_definitions(interaction_policy_test PRIVATE
  "RMLUI_VISUAL_INTERACTION_CASES=\"${CMAKE_CURRENT_SOURCE_DIR}/parity/interaction_policy.json\"")
if(RMLUI_VISUAL_DENO_EXECUTABLE)
  add_test(NAME interaction_policy_parity
    COMMAND "${RMLUI_VISUAL_DENO_EXECUTABLE}" run --no-config --cached-only
      "--allow-run=$<TARGET_FILE:interaction_policy_test>" "${PROJECT_SOURCE_DIR}/web/scripts/checkInteractionPolicy.ts"
      "$<TARGET_FILE:interaction_policy_test>")
else()
  add_test(NAME interaction_policy COMMAND interaction_policy_test)
endif()

if(TARGET rmlui_visual::workbench)
  add_executable(text_engine_test text_engine_test.cpp)
  target_link_libraries(text_engine_test PRIVATE rmlui_visual::workbench nlohmann_json::nlohmann_json)
  if(MSVC)
    target_compile_options(text_engine_test PRIVATE /utf-8)
  endif()
  if(RMLUI_VISUAL_DENO_EXECUTABLE)
    # The parity runner executes the native assertions and replays their exact inputs in the shipped WASM.
    add_test(NAME text_engine_parity
      COMMAND "${RMLUI_VISUAL_DENO_EXECUTABLE}" run --no-config --cached-only --allow-read
        "--allow-run=$<TARGET_FILE:text_engine_test>" "${PROJECT_SOURCE_DIR}/web/scripts/checkTextEngine.ts"
        "$<TARGET_FILE:text_engine_test>")
  else()
    add_test(NAME text_engine COMMAND text_engine_test)
    set_tests_properties(text_engine PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
  endif()

  add_executable(viewport_image_test viewport_image_test.cpp)
  target_link_libraries(viewport_image_test PRIVATE rmlui_visual::workbench rmlui_visual_test_lodepng)
  add_test(NAME viewport_image COMMAND viewport_image_test)

  add_executable(workbench_views_test workbench_views_test.cpp)
  if(MSVC)
    target_compile_options(workbench_views_test PRIVATE /bigobj /utf-8)
  endif()
  target_link_libraries(workbench_views_test PRIVATE rmlui_visual::workbench rmlui_visual_test_lodepng
    glfw OpenGL::GL RmlUi::Core nlohmann_json::nlohmann_json)
  target_compile_definitions(workbench_views_test PRIVATE
    "RMLUI_VISUAL_PARITY_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/parity\""
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME workbench_views COMMAND workbench_views_test "${CMAKE_CURRENT_SOURCE_DIR}/parity/workbench_ui.json")

  add_executable(icons_test icons_test.cpp)
  target_link_libraries(icons_test PRIVATE rmlui_visual::workbench)
  add_test(NAME icons COMMAND icons_test)
  if(RMLUI_VISUAL_DENO_EXECUTABLE)
    add_test(NAME symbol_parity
      COMMAND "${RMLUI_VISUAL_DENO_EXECUTABLE}" run "--allow-run=$<TARGET_FILE:icons_test>"
        scripts/checkSymbolParity.ts "$<TARGET_FILE:icons_test>")
    set_tests_properties(symbol_parity PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/web")
    # A combined Studio + web checkout can compare both real renderers without making native SDK builds fetch Deno packages.
    if(PROJECT_IS_TOP_LEVEL AND TARGET rmlui_visual_studio AND TARGET rmlui_visual::web_bridge
        AND EXISTS "${PROJECT_SOURCE_DIR}/web/build/index.html")
      foreach(size IN ITEMS 1280x800 1264x832 920x700)
        add_test(NAME studio_live_${size}
          COMMAND "${RMLUI_VISUAL_DENO_EXECUTABLE}" task check:studio-live "$<TARGET_FILE:rmlui_visual_studio>"
            --size "${size}" --output "${CMAKE_CURRENT_BINARY_DIR}/studio-live/${size}")
        set_tests_properties(studio_live_${size} PROPERTIES
          WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/web" RUN_SERIAL TRUE TIMEOUT 120)
      endforeach()
    endif()
  endif()

  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET PkgConfig::RMLUI_VISUAL_ATK)
    add_executable(window_accessibility_linux_test window_accessibility_linux_test.cpp)
    target_include_directories(window_accessibility_linux_test PRIVATE "${PROJECT_SOURCE_DIR}/core/workbench/src")
    target_link_libraries(window_accessibility_linux_test PRIVATE rmlui_visual::workbench glfw PkgConfig::RMLUI_VISUAL_ATK)
    add_test(NAME window_accessibility_linux COMMAND window_accessibility_linux_test)
    set_tests_properties(window_accessibility_linux PROPERTIES TIMEOUT 15)
  endif()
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
  target_link_libraries(session_test PRIVATE rmlui_visual::session nlohmann_json::nlohmann_json)
  add_test(NAME session COMMAND session_test)

  add_executable(agent_history_test agent_history_test.cpp)
  target_link_libraries(agent_history_test PRIVATE rmlui_visual::session)
  add_test(NAME agent_history COMMAND agent_history_test)

  add_executable(agent_viewport_test agent_viewport_test.cpp)
  target_link_libraries(agent_viewport_test PRIVATE rmlui_visual::session)
  add_test(NAME agent_viewport COMMAND agent_viewport_test)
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

if(RMLUI_VISUAL_BUILD_MODULES AND TARGET rmlui_visual::node_graph)
  add_executable(locale_views_test locale_views_test.cpp)
  target_link_libraries(locale_views_test PRIVATE rmlui_visual::timeline rmlui_visual::inspector rmlui_visual::scene
    rmlui_visual::node_graph rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core nlohmann_json::nlohmann_json)
  target_compile_definitions(locale_views_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME locale_views
    COMMAND locale_views_test "${CMAKE_CURRENT_SOURCE_DIR}/parity/workbench_registration.json")
endif()

if(TARGET rmlui_visual::extensions)
  add_executable(action_stories_test action_stories_test.cpp)
  target_link_libraries(action_stories_test PRIVATE rmlui_visual::extensions nlohmann_json::nlohmann_json)
  add_test(NAME action_stories COMMAND action_stories_test "${CMAKE_CURRENT_SOURCE_DIR}/parity/action_stories.json")

  add_executable(story_guide_test story_guide_test.cpp)
  target_link_libraries(story_guide_test PRIVATE rmlui_visual::extensions nlohmann_json::nlohmann_json)
  add_test(NAME story_guide COMMAND story_guide_test "${CMAKE_CURRENT_SOURCE_DIR}/parity/story_guide.json")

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

  add_executable(workbench_registration_test workbench_registration_test.cpp)
  target_link_libraries(workbench_registration_test PRIVATE rmlui_visual::workbench glfw nlohmann_json::nlohmann_json)
  target_compile_definitions(workbench_registration_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME workbench_registration
    COMMAND workbench_registration_test "${CMAKE_CURRENT_SOURCE_DIR}/parity/workbench_registration.json")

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

  add_executable(node_graph_test node_graph_test.cpp)
  target_link_libraries(node_graph_test PRIVATE rmlui_visual::node_graph rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core)
  target_compile_definitions(node_graph_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME node_graph COMMAND node_graph_test)

  add_executable(interaction_view_test interaction_view_test.cpp)
  target_link_libraries(interaction_view_test PRIVATE rmlui_visual::node_graph rmlui_visual::workbench
    glfw OpenGL::GL RmlUi::Core nlohmann_json::nlohmann_json)
  target_compile_definitions(interaction_view_test PRIVATE
    "RMLUI_VISUAL_INTERACTION_CASES=\"${CMAKE_CURRENT_SOURCE_DIR}/parity/interaction_views.json\""
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  # Do not make a native-only checkout install browser packages or fetch them during CTest.
  if(DEFINED ENV{BROWSER_BIN})
    set(RMLUI_VISUAL_TEST_BROWSER "$ENV{BROWSER_BIN}")
  else()
    find_program(RMLUI_VISUAL_TEST_BROWSER
      NAMES google-chrome chromium chromium-browser microsoft-edge chrome msedge "Google Chrome" "Microsoft Edge"
      PATHS "C:/Program Files/Google/Chrome/Application" "C:/Program Files (x86)/Microsoft/Edge/Application"
        "C:/Program Files/Microsoft/Edge/Application" "/Applications/Google Chrome.app/Contents/MacOS"
        "/Applications/Microsoft Edge.app/Contents/MacOS")
  endif()
  if(RMLUI_VISUAL_DENO_EXECUTABLE AND RMLUI_VISUAL_TEST_BROWSER
      AND EXISTS "${PROJECT_SOURCE_DIR}/web/node_modules/solid-js"
      AND EXISTS "${PROJECT_SOURCE_DIR}/web/node_modules/@kobalte/core"
      AND EXISTS "${PROJECT_SOURCE_DIR}/web/node_modules/vite"
      AND EXISTS "${PROJECT_SOURCE_DIR}/web/node_modules/vite-plugin-solid")
    add_test(NAME interaction_view_parity
      COMMAND "${RMLUI_VISUAL_DENO_EXECUTABLE}" run -A --cached-only scripts/checkInteractionViews.ts
        "$<TARGET_FILE:interaction_view_test>")
    # Waiting for Chromium to exit can take 30 s by itself on a busy machine.
    set_tests_properties(interaction_view_parity PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/web"
      ENVIRONMENT "BROWSER_BIN=${RMLUI_VISUAL_TEST_BROWSER}" TIMEOUT 180)
  else()
    add_test(NAME interaction_view COMMAND interaction_view_test)
  endif()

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
  target_compile_definitions(viewport_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME viewport COMMAND viewport_test)
  set_tests_properties(viewport PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
  add_executable(viewport2d_test viewport2d_test.cpp)
  target_link_libraries(viewport2d_test PRIVATE rmlui_visual::viewport2d RmlUi::Core)
  target_compile_definitions(viewport2d_test PRIVATE
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME viewport2d COMMAND viewport2d_test)
  set_tests_properties(viewport2d PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
endif()

if(TARGET rmlui_visual::session)
  find_program(rmlui_visual_node NAMES node)
  if(rmlui_visual_node)
    add_executable(agent_test agent_test.cpp)
    target_link_libraries(agent_test PRIVATE rmlui_visual::session nlohmann_json::nlohmann_json)
    add_test(NAME agent COMMAND agent_test "${CMAKE_CURRENT_SOURCE_DIR}/agent/driver.mjs")
    set_tests_properties(agent PROPERTIES TIMEOUT 40 ENVIRONMENT "RMLUI_VISUAL_NODE=${rmlui_visual_node}")
  endif()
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
  function(add_agent_cli_tests target)
    add_test(NAME ${target}_tools_without_agent COMMAND ${target} ${ARGN} --agent-tools --web-token test)
    add_test(NAME ${target}_tools_without_token COMMAND ${target} ${ARGN} --agent --agent-tools)
    set_tests_properties(${target}_tools_without_agent ${target}_tools_without_token PROPERTIES
      TIMEOUT 10 PASS_REGULAR_EXPRESSION "--agent-tools requires --agent and --web-token")
    add_test(NAME ${target}_conflicting_agent_access COMMAND ${target} ${ARGN}
      --dangerously-skip-permissions --allow-dangerous-agent-access)
    set_tests_properties(${target}_conflicting_agent_access PROPERTIES TIMEOUT 10
      PASS_REGULAR_EXPRESSION "Cannot combine --allow-dangerous-agent-access and --dangerously-skip-permissions")
    add_test(NAME ${target}_dangerous_without_token COMMAND ${target} ${ARGN} --agent --dangerously-skip-permissions)
    set_tests_properties(${target}_dangerous_without_token PROPERTIES TIMEOUT 10
      PASS_REGULAR_EXPRESSION "--agent requires --web-token")
  endfunction()
  if(TARGET rmlui_visual_studio)
    add_agent_cli_tests(rmlui_visual_studio "${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf")
  endif()
  if(TARGET rmlui_visual_web_bridge_headless)
    add_agent_cli_tests(rmlui_visual_web_bridge_headless)
    foreach(flag IN ITEMS allow-dangerous-agent-access dangerously-skip-permissions)
      add_test(NAME web_bridge_headless_${flag}_without_agent COMMAND rmlui_visual_web_bridge_headless
        --web-token test --${flag})
      set_tests_properties(web_bridge_headless_${flag}_without_agent PROPERTIES TIMEOUT 10
        PASS_REGULAR_EXPRESSION "Dangerous Assistant access requires --agent")
      add_test(NAME web_bridge_headless_${flag} COMMAND rmlui_visual_web_bridge_headless
        --port 0 --print-port --max-seconds 0 --agent --web-token test --${flag})
      set_tests_properties(web_bridge_headless_${flag} PROPERTIES TIMEOUT 10
        PASS_REGULAR_EXPRESSION "WEB_BRIDGE_PORT=[1-9][0-9]*")
    endforeach()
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
