add_library(rmlui_visual_inspector STATIC
  src/controls_pane.cpp
  src/controls_pane_commit.cpp
  src/controls_pane_elements.cpp
  src/inspector_module.cpp
  src/properties_pane.cpp)
add_library(rmlui_visual::inspector ALIAS rmlui_visual_inspector)
set_target_properties(rmlui_visual_inspector PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME inspector)
target_compile_features(rmlui_visual_inspector PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_inspector PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_include_directories(rmlui_visual_inspector PRIVATE src)
target_link_libraries(rmlui_visual_inspector PUBLIC rmlui_visual::module rmlui_visual::scene
  rmlui_visual::inspector_model)
target_link_libraries(rmlui_visual_inspector PRIVATE RmlUi::Core)
if(MSVC)
  target_compile_options(rmlui_visual_inspector PRIVATE /utf-8)
endif()
