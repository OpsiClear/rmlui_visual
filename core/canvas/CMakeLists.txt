add_library(rmlui_visual_canvas STATIC
  src/canvas.cpp
  src/canvas_diagnostics.cpp
  src/canvas_element.cpp
  src/canvas_input.cpp
  src/canvas_mesh.cpp
  src/canvas_navigation.cpp
  src/canvas_scene.cpp
  src/canvas_text.cpp
  src/canvas_theme.cpp
  src/canvas_widgets.cpp)
add_library(rmlui_visual::canvas ALIAS rmlui_visual_canvas)
set_target_properties(rmlui_visual_canvas PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME canvas)
target_compile_features(rmlui_visual_canvas PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_canvas PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_include_directories(rmlui_visual_canvas PRIVATE src)
target_link_libraries(rmlui_visual_canvas PUBLIC rmlui_visual::workbench PRIVATE RmlUi::Core)
if(MSVC)
  target_compile_options(rmlui_visual_canvas PRIVATE /utf-8)
endif()
