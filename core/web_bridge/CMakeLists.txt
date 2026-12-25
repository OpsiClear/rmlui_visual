find_package(Threads REQUIRED)

add_library(rmlui_visual_web_bridge STATIC
  src/sha1_base64.cpp
  src/http_ws_server.cpp
  src/web_bridge_http.cpp
  src/web_bridge_codec.cpp
  src/web_bridge_dispatch.cpp
  src/web_bridge.cpp)
add_library(rmlui_visual::web_bridge ALIAS rmlui_visual_web_bridge)
set_target_properties(rmlui_visual_web_bridge PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME web_bridge)
target_compile_features(rmlui_visual_web_bridge PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_web_bridge PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
  PRIVATE src)
target_link_libraries(rmlui_visual_web_bridge PUBLIC
  rmlui_visual::model rmlui_visual::extensions rmlui_visual::operators rmlui_visual::jobs
  PRIVATE "$<BUILD_INTERFACE:nlohmann_json::nlohmann_json>" Threads::Threads)
if(WIN32)
  target_link_libraries(rmlui_visual_web_bridge PRIVATE ws2_32)
endif()
