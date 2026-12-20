include("${PROJECT_SOURCE_DIR}/cmake/AgentLocation.cmake")
_rmlui_visual_agent_location("${CMAKE_CURRENT_SOURCE_DIR}/src/agent_location.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/agent/main.mjs")

add_library(rmlui_visual_session STATIC
  src/agent_action_router.cpp
  src/agent_actions.cpp
  src/agent_history.cpp
  src/agent_process.cpp
  src/agent_session.cpp
  src/agent_tools.cpp
  src/agent_viewport.cpp
  src/session.cpp)
set_property(SOURCE src/agent_process.cpp APPEND PROPERTY COMPILE_DEFINITIONS
  "RMLUI_VISUAL_AGENT_INSTALL=\"${CMAKE_INSTALL_FULL_DATADIR}/rmlui_visual/agent/main.mjs\"")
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
  PRIVATE "$<BUILD_INTERFACE:nlohmann_json::nlohmann_json>" "$<BUILD_INTERFACE:rmlui_visual_agent_location>")
if(RMLUI_VISUAL_BUILD_WEB_BRIDGE)
  target_sources(rmlui_visual_session PRIVATE src/web_agent_tools.cpp)
  target_link_libraries(rmlui_visual_session PUBLIC rmlui_visual::web_bridge)
  target_compile_definitions(rmlui_visual_session PUBLIC RMLUI_VISUAL_WITH_WEB_BRIDGE=1)
endif()
if(MSVC)
  target_compile_options(rmlui_visual_session PRIVATE /utf-8)
endif()
