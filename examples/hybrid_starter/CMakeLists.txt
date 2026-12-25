cmake_minimum_required(VERSION 3.22)
project(rmlui_visual_hybrid_starter LANGUAGES CXX)

if(NOT TARGET rmlui_visual::web_bridge)
  set(hybrid_source "")
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../core/web_bridge/include/rmlui_visual/web_bridge.hpp")
    set(hybrid_source "${CMAKE_CURRENT_SOURCE_DIR}/../..")
  endif()
  set(WORKBENCH_SOURCE "${hybrid_source}" CACHE PATH
    "rmlui_visual source directory, or empty to use the installed CMake package")
  if(WORKBENCH_SOURCE)
    set(RMLUI_VISUAL_BUILD_WORKBENCH OFF)
    set(RMLUI_VISUAL_BUILD_WEB_BRIDGE ON)
    set(RMLUI_VISUAL_BUILD_EXAMPLE OFF)
    add_subdirectory("${WORKBENCH_SOURCE}" workbench)
  else()
    find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS web_bridge session)
  endif()
endif()

add_executable(rmlui_visual_hybrid_starter src/main.cpp)
target_compile_features(rmlui_visual_hybrid_starter PRIVATE cxx_std_17)
target_link_libraries(rmlui_visual_hybrid_starter PRIVATE
  rmlui_visual::session
  rmlui_visual::web_bridge
  rmlui_visual::extensions
  rmlui_visual::model)
target_compile_definitions(rmlui_visual_hybrid_starter PRIVATE
  "HYBRID_CONFIG_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/ui_config.json\"")
if(MSVC)
  target_compile_options(rmlui_visual_hybrid_starter PRIVATE /utf-8)
endif()

if(DEFINED rmlui_visual_RESOURCE_DIR)
  enable_testing()
  add_test(NAME hybrid_starter_installed
    COMMAND rmlui_visual_hybrid_starter --port 0 --print-port --max-seconds 0)
  set_tests_properties(hybrid_starter_installed PROPERTIES
    TIMEOUT 30
    PASS_REGULAR_EXPRESSION "WEB_BRIDGE_PORT=[1-9][0-9]*")
  rmlui_visual_add_contract_test(
    TARGET rmlui_visual_hybrid_starter
    MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/ui_config.json"
    FEATURES tables processing
    TEST_NAME hybrid_starter_contract)
endif()
