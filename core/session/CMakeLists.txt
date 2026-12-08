add_library(rmlui_visual_session STATIC src/session.cpp)
add_library(rmlui_visual::session ALIAS rmlui_visual_session)
set_target_properties(rmlui_visual_session PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME session)
target_compile_features(rmlui_visual_session PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_session PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_session PUBLIC
  rmlui_visual::model rmlui_visual::extensions rmlui_visual::operators rmlui_visual::jobs
  rmlui_visual::project rmlui_visual::animation rmlui_visual::scene_model
  rmlui_visual::inspector_model rmlui_visual::timeline_model
  PRIVATE "$<BUILD_INTERFACE:nlohmann_json::nlohmann_json>")
if(RMLUI_VISUAL_BUILD_WEB_BRIDGE)
  target_link_libraries(rmlui_visual_session PUBLIC rmlui_visual::web_bridge)
  target_compile_definitions(rmlui_visual_session PUBLIC RMLUI_VISUAL_WITH_WEB_BRIDGE=1)
endif()
if(MSVC)
  target_compile_options(rmlui_visual_session PRIVATE /utf-8)
endif()
