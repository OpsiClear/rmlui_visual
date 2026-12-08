add_library(rmlui_visual_scene_model STATIC
  src/image_codecs.cpp
  src/image_decode.cpp
  src/scene_model.cpp
  src/scene_types.cpp
  src/world_matrix.cpp)
add_library(rmlui_visual::scene_model ALIAS rmlui_visual_scene_model)
set_target_properties(rmlui_visual_scene_model PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME scene_model)
target_compile_features(rmlui_visual_scene_model PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_scene_model PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_scene_model PUBLIC rmlui_visual::operators rmlui_visual::model)
if(WIN32)
  target_link_libraries(rmlui_visual_scene_model PRIVATE windowscodecs ole32)
endif()
if(MSVC)
  target_compile_options(rmlui_visual_scene_model PRIVATE /utf-8)
endif()
