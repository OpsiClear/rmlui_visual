add_library(rmlui_visual_model STATIC
  src/actions.cpp
  src/activity_bar.cpp
  src/collection.cpp
  src/color_theme.cpp
  src/context_keys.cpp
  src/editor_tabs.cpp
  src/grid.cpp
  src/quick_pick.cpp
  src/search_text.cpp
  src/settings.cpp
  src/shortcuts.cpp
  src/split_view.cpp
  src/view_header.cpp
  src/views.cpp
  src/vscode_builtin_themes.cpp
  src/vscode_color_registry.cpp
  src/workbench_layout.cpp
  "${PROJECT_SOURCE_DIR}/third_party/utf8proc/utf8proc.c")
add_library(rmlui_visual::model ALIAS rmlui_visual_model)
set_target_properties(rmlui_visual_model PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME model)
target_compile_features(rmlui_visual_model PUBLIC cxx_std_17)
target_compile_definitions(rmlui_visual_model PRIVATE UTF8PROC_STATIC)
target_include_directories(rmlui_visual_model PRIVATE "${PROJECT_SOURCE_DIR}/third_party/utf8proc" src)
target_include_directories(rmlui_visual_model PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
