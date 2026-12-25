if(TARGET rmlui_visual::workbench)
  foreach(workbench_views_suite IN ITEMS
      table_dialog
      collection
      settings
      dock
      chrome
      accessibility)
    set(target "workbench_views_${workbench_views_suite}_test")
    add_executable(${target} "${target}.cpp")
    if(MSVC)
      target_compile_options(${target} PRIVATE /utf-8)
    endif()
    target_link_libraries(${target} PRIVATE
      rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core nlohmann_json::nlohmann_json)
    target_compile_definitions(${target} PRIVATE
      "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
    add_test(NAME "workbench_views_${workbench_views_suite}" COMMAND ${target})
    # CanvasHarness opens a hidden OpenGL 3.3 / GLFW window per test target.
    set_tests_properties("workbench_views_${workbench_views_suite}" PROPERTIES RESOURCE_LOCK gl_window)
  endforeach()

  add_executable(workbench_views_visual_test workbench_views_visual_test.cpp)
  if(MSVC)
    target_compile_options(workbench_views_visual_test PRIVATE /utf-8)
  endif()
  target_link_libraries(workbench_views_visual_test PRIVATE
    rmlui_visual::workbench rmlui_visual::extensions rmlui_visual_test_lodepng
    glfw OpenGL::GL RmlUi::Core nlohmann_json::nlohmann_json)
  target_compile_definitions(workbench_views_visual_test PRIVATE
    "RMLUI_VISUAL_PARITY_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/parity\""
    "RMLUI_VISUAL_TEST_FONT=\"${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf\"")
  add_test(NAME workbench_views_visual
    COMMAND workbench_views_visual_test "${CMAKE_CURRENT_SOURCE_DIR}/parity/workbench_ui.json")
  set_tests_properties(workbench_views_visual PROPERTIES RESOURCE_LOCK gl_window)
endif()
