add_library(rmlui_visual_viewport2d STATIC
  src/viewport2d_renderer.cpp
  src/viewport2d_vectors.cpp
  src/viewport2d_view.cpp
  src/viewport2d_module.cpp)
add_library(rmlui_visual::viewport2d ALIAS rmlui_visual_viewport2d)
set_target_properties(rmlui_visual_viewport2d PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME viewport2d)
target_compile_features(rmlui_visual_viewport2d PUBLIC cxx_std_17 PRIVATE cxx_std_20)
target_include_directories(rmlui_visual_viewport2d PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_viewport2d PUBLIC rmlui_visual::module rmlui_visual::scene
  rmlui_visual::scene_model rmlui_visual::jobs rmlui_visual::gpu_dawn PRIVATE RmlUi::Core)
if(MSVC)
  target_compile_options(rmlui_visual_viewport2d PRIVATE /utf-8)
endif()

