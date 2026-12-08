add_library(rmlui_visual_inspector_model STATIC
  src/document_gui_model.cpp
  src/inspector_model.cpp)
add_library(rmlui_visual::inspector_model ALIAS rmlui_visual_inspector_model)
set_target_properties(rmlui_visual_inspector_model PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME inspector_model)
target_compile_features(rmlui_visual_inspector_model PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_inspector_model PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_inspector_model PUBLIC rmlui_visual::operators rmlui_visual::model
  rmlui_visual::scene_model)
if(MSVC)
  target_compile_options(rmlui_visual_inspector_model PRIVATE /utf-8)
endif()
