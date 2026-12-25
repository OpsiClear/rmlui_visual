# The icon name table is generated into the build tree from the committed Material Symbols subset.
set(icon_directory "${PROJECT_SOURCE_DIR}/third_party/material-symbols")
set(icon_generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${icon_directory}/codepoints.txt")
file(STRINGS "${icon_directory}/codepoints.txt" icon_lines)
list(SORT icon_lines COMPARE STRING)
set(icon_table "")
foreach(line IN LISTS icon_lines)
  string(REPLACE " " ";" parts "${line}")
  list(GET parts 0 icon_name)
  list(GET parts 1 icon_code)
  string(APPEND icon_table "    {\"${icon_name}\", 0x${icon_code}},
")
endforeach()
file(CONFIGURE OUTPUT "${icon_generated}/icon_table.inc" CONTENT "${icon_table}" @ONLY)

add_library(rmlui_visual_model STATIC
  src/action_stories.cpp
  src/actions.cpp
  src/activity_bar.cpp
  src/collection.cpp
  src/color_theme.cpp
  src/context_keys.cpp
  src/editor_tabs.cpp
  src/grid.cpp
  src/icon_names.cpp
  src/interaction_timings.cpp
  src/layout_state.cpp
  src/locale.cpp
  src/native_builtin_themes.cpp
  src/polygon2d.cpp
  src/property_field.cpp
  src/quick_pick.cpp
  src/search_text.cpp
  src/settings.cpp
  src/shortcuts.cpp
  src/split_view.cpp
  src/story_guide.cpp
  src/table.cpp
  src/time_axis.cpp
  src/title_bar.cpp
  src/user_message.cpp
  src/view_header.cpp
  src/view_state.cpp
  src/viewport2d_model.cpp
  src/viewport2d_overlay.cpp
  src/views.cpp
  src/visible_containers_tracker.cpp
  src/vscode_builtin_themes.cpp
  src/vscode_color_registry.cpp
  src/workbench_layout.cpp
  "${PROJECT_SOURCE_DIR}/third_party/utf8proc/utf8proc.c")
add_library(rmlui_visual::model ALIAS rmlui_visual_model)
set_target_properties(rmlui_visual_model PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME model)
target_compile_features(rmlui_visual_model PUBLIC cxx_std_17)
target_compile_definitions(rmlui_visual_model PRIVATE UTF8PROC_STATIC)
if(MSVC)
  target_compile_options(rmlui_visual_model PRIVATE /utf-8)
endif()
if(APPLE)
  target_link_libraries(rmlui_visual_model PRIVATE "-framework CoreFoundation")
endif()
target_include_directories(rmlui_visual_model PRIVATE "${PROJECT_SOURCE_DIR}/third_party/utf8proc" src "${icon_generated}")
target_include_directories(rmlui_visual_model PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
