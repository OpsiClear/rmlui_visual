add_library(rmlui_visual_extensions STATIC src/action_stories_loader.cpp src/extension_store.cpp src/extensions.cpp
  src/native_provider.cpp src/color_theme_loader.cpp src/portable_preferences.cpp src/setting_rows.cpp
  src/settings_store.cpp src/ui_config.cpp)
add_library(rmlui_visual::extensions ALIAS rmlui_visual_extensions)
set_target_properties(rmlui_visual_extensions PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME extensions)
target_include_directories(rmlui_visual_extensions PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_include_directories(rmlui_visual_extensions PRIVATE src)
target_link_libraries(rmlui_visual_extensions PUBLIC rmlui_visual::model
  PRIVATE "$<BUILD_INTERFACE:nlohmann_json::nlohmann_json>" ${CMAKE_DL_LIBS})
