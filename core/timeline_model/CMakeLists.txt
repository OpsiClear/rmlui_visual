add_library(rmlui_visual_timeline_model STATIC
  src/timeline_controller.cpp
  src/timeline_operators.cpp
  src/transport.cpp)
add_library(rmlui_visual::timeline_model ALIAS rmlui_visual_timeline_model)
set_target_properties(rmlui_visual_timeline_model PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME timeline_model)
target_compile_features(rmlui_visual_timeline_model PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_timeline_model PRIVATE src)
target_include_directories(rmlui_visual_timeline_model PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_timeline_model PUBLIC rmlui_visual::operators rmlui_visual::model
  rmlui_visual::scene_model rmlui_visual::animation)
if(MSVC)
  target_compile_options(rmlui_visual_timeline_model PRIVATE /utf-8)
endif()
