add_library(rmlui_visual_viewport STATIC
  src/scene_geometry.cpp
  src/test_scene_renderer.cpp
  src/viewport_camera.cpp
  src/viewport_module.cpp
  src/viewport_view.cpp)
add_library(rmlui_visual::viewport ALIAS rmlui_visual_viewport)
set_target_properties(rmlui_visual_viewport PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME viewport)
# Public headers stay C++17 and use only Dawn's C API. Sources use webgpu_cpp.h, which needs C++20.
target_compile_features(rmlui_visual_viewport PUBLIC cxx_std_17 PRIVATE cxx_std_20)
target_include_directories(rmlui_visual_viewport PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(rmlui_visual_viewport PUBLIC rmlui_visual::module rmlui_visual::scene rmlui_visual::gpu_dawn
  PRIVATE RmlUi::Core nlohmann_json::nlohmann_json)
if(WIN32)
  target_link_libraries(rmlui_visual_viewport PRIVATE windowscodecs ole32)
endif()
if(MSVC)
  target_compile_options(rmlui_visual_viewport PRIVATE /utf-8)
endif()
