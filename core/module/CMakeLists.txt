add_library(rmlui_visual_module STATIC src/parameter_prompt.cpp)
add_library(rmlui_visual::module ALIAS rmlui_visual_module)
set_target_properties(rmlui_visual_module PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME module)
target_compile_features(rmlui_visual_module PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_module PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_module PUBLIC rmlui_visual::workbench rmlui_visual::operators)
if(MSVC)
  target_compile_options(rmlui_visual_module PRIVATE /utf-8)
endif()
