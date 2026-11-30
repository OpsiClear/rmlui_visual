add_library(rmlui_visual_module INTERFACE)
add_library(rmlui_visual::module ALIAS rmlui_visual_module)
set_target_properties(rmlui_visual_module PROPERTIES EXPORT_NAME module)
target_compile_features(rmlui_visual_module INTERFACE cxx_std_17)
target_include_directories(rmlui_visual_module INTERFACE
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(rmlui_visual_module INTERFACE rmlui_visual::workbench rmlui_visual::operators)
