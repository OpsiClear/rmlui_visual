cmake_minimum_required(VERSION 3.24)
project(installed_agent LANGUAGES CXX)

option(INSTALLED_AGENT_WORKBENCH "Capture viewport PNGs with the installed workbench" OFF)
if(INSTALLED_AGENT_WORKBENCH)
  find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS session workbench)
else()
  find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS session)
endif()
find_program(node NAMES node REQUIRED)

# Exercise both static propagation and a shared host with a private dependency on the SDK.
add_library(agent_host host.cpp)
set_target_properties(agent_host PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
target_link_libraries(agent_host PRIVATE rmlui_visual::session)
if(INSTALLED_AGENT_WORKBENCH)
  target_link_libraries(agent_host PRIVATE rmlui_visual::workbench)
  target_compile_definitions(agent_host PRIVATE INSTALLED_AGENT_WORKBENCH=1)
endif()
add_executable(installed_agent main.cpp)
target_link_libraries(installed_agent PRIVATE agent_host)

enable_testing()
add_test(NAME installed_agent COMMAND installed_agent)
set_tests_properties(installed_agent PROPERTIES TIMEOUT 10 ENVIRONMENT
  "RMLUI_VISUAL_NODE=${node};RMLUI_VISUAL_AGENT_RUNTIME=;RMLUI_VISUAL_AGENT_URL=invalid;RMLUI_VISUAL_AGENT_API_KEY=;EXPECTED_ENTRY=${rmlui_visual_RESOURCE_DIR}/agent/main.mjs;NODE_OPTIONS=--require \"${CMAKE_CURRENT_SOURCE_DIR}/check_entry.cjs\"")
