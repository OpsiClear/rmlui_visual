add_library(rmlui_visual_timeline STATIC
  src/timeline_module.cpp
  src/timeline_scene.cpp
  src/timeline_view.cpp
  src/timeline_view_drag.cpp
  src/timeline_view_strip.cpp
  src/timeline_view_sync.cpp)
add_library(rmlui_visual::timeline ALIAS rmlui_visual_timeline)
set_target_properties(rmlui_visual_timeline PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME timeline)
target_compile_features(rmlui_visual_timeline PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_timeline PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_timeline PUBLIC rmlui_visual::module rmlui_visual::scene rmlui_visual::animation
  rmlui_visual::timeline_model rmlui_visual::canvas)
# The pane's elements; the public headers stay free of RmlUi.
target_link_libraries(rmlui_visual_timeline PRIVATE RmlUi::Core)
if(MSVC)
  target_compile_options(rmlui_visual_timeline PRIVATE /utf-8)
endif()
