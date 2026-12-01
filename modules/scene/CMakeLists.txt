add_library(rmlui_visual_scene STATIC src/scene.cpp src/world_matrix.cpp)
add_library(rmlui_visual::scene ALIAS rmlui_visual_scene)
set_target_properties(rmlui_visual_scene PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME scene)
target_compile_features(rmlui_visual_scene PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_scene PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(rmlui_visual_scene PUBLIC rmlui_visual::module)
