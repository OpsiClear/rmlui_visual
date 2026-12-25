add_library(rmlui_visual_node_graph STATIC
  src/node_graph_cards.cpp
  src/node_graph_decorations.cpp
  src/node_graph_edges.cpp
  src/node_graph_groups_guides.cpp
  src/node_graph_overlay.cpp
  src/node_graph_renderer.cpp
  src/node_graph_routing.cpp
  src/node_graph_theme.cpp
  src/node_graph_view.cpp
  src/node_graph_view_camera.cpp
  src/node_graph_view_input.cpp)
add_library(rmlui_visual::node_graph ALIAS rmlui_visual_node_graph)
set_target_properties(rmlui_visual_node_graph PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME node_graph)
target_compile_features(rmlui_visual_node_graph PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_node_graph PRIVATE src "${PROJECT_SOURCE_DIR}/third_party/utf8proc")
target_compile_definitions(rmlui_visual_node_graph PRIVATE UTF8PROC_STATIC)
target_include_directories(rmlui_visual_node_graph PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_node_graph
  PUBLIC rmlui_visual::workbench rmlui_visual::canvas rmlui_visual::node_graph_model
  PRIVATE RmlUi::Core)
if(MSVC)
  target_compile_options(rmlui_visual_node_graph PRIVATE /utf-8)
endif()
