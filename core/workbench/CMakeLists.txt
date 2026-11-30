add_library(rmlui_visual_workbench STATIC
  src/collection_view.cpp
  src/contrast.cpp
  src/contrast_stylesheet.cpp
  src/design_tokens.cpp
  src/extension_manager.cpp
  src/glfw_input.cpp
  src/media_widgets.cpp
  src/opengl_backend.cpp
  src/preferences_editor.cpp
  src/property_panel.cpp
  src/quick_pick_view.cpp
  src/rml_panes.cpp
  src/status_bar_view.cpp
  src/view_stack.cpp
  src/widget_manager.cpp
  src/widgets.cpp
  src/window_accessibility.cpp
  src/workbench.cpp
  "${rmlui_source}/Backends/RmlUi_Renderer_GL3.cpp"
  "${rmlui_source}/Backends/RmlUi_Platform_GLFW.cpp")
add_library(rmlui_visual::workbench ALIAS rmlui_visual_workbench)
set_target_properties(rmlui_visual_workbench PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME workbench)
target_compile_features(rmlui_visual_workbench PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_workbench PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_include_directories(rmlui_visual_workbench PRIVATE src "${rmlui_source}/Backends")
target_link_libraries(rmlui_visual_workbench PUBLIC rmlui_visual::extensions PRIVATE RmlUi::Core glfw OpenGL::GL)
if(WIN32)
  target_link_libraries(rmlui_visual_workbench PRIVATE uiautomationcore oleaut32 comctl32 user32)
endif()
if(MSVC)
  target_compile_options(rmlui_visual_workbench PRIVATE /utf-8)
endif()
