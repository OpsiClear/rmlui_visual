add_library(rmlui_visual_viewport STATIC
  src/scene_collector.cpp
  src/scene_geometry.cpp
  src/scene_gpu_cache.cpp
  src/scene_pipelines.cpp
  src/scene_renderer.cpp
  src/viewport_camera.cpp
  src/viewport_module.cpp
  src/viewport_stats.cpp
  src/viewport_tools.cpp
  src/viewport_view.cpp)
add_library(rmlui_visual::viewport ALIAS rmlui_visual_viewport)
set_target_properties(rmlui_visual_viewport PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME viewport)
# Public headers stay C++17 and use only Dawn's C API. Sources use webgpu_cpp.h, which needs C++20.
target_compile_features(rmlui_visual_viewport PUBLIC cxx_std_17 PRIVATE cxx_std_20)
target_include_directories(rmlui_visual_viewport PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_viewport PUBLIC rmlui_visual::module rmlui_visual::scene rmlui_visual::gpu_dawn
  PRIVATE RmlUi::Core "$<BUILD_INTERFACE:nlohmann_json::nlohmann_json>")
if(MSVC)
  target_compile_options(rmlui_visual_viewport PRIVATE /utf-8)
endif()
