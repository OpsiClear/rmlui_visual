add_library(rmlui_visual_scene STATIC src/scene.cpp)
add_library(rmlui_visual::scene ALIAS rmlui_visual_scene)
set_target_properties(rmlui_visual_scene PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME scene)
target_compile_features(rmlui_visual_scene PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_scene PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_scene PUBLIC rmlui_visual::module rmlui_visual::scene_model)
if(MSVC)
  target_compile_options(rmlui_visual_scene PRIVATE /utf-8)
endif()
