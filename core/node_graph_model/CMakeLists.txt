add_library(rmlui_visual_node_graph_model STATIC
  src/node_graph_connector.cpp
  src/node_graph_geometry.cpp)
add_library(rmlui_visual::node_graph_model ALIAS rmlui_visual_node_graph_model)
set_target_properties(rmlui_visual_node_graph_model PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME node_graph_model)
target_compile_features(rmlui_visual_node_graph_model PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_node_graph_model PRIVATE src)
target_include_directories(rmlui_visual_node_graph_model PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_node_graph_model PUBLIC rmlui_visual::model)
if(MSVC)
  target_compile_options(rmlui_visual_node_graph_model PRIVATE /utf-8)
endif()
