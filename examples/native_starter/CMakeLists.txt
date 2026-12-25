cmake_minimum_required(VERSION 3.22)
project(rmlui_visual_native_starter LANGUAGES CXX)

if(NOT TARGET rmlui_visual::workbench)
  set(starter_source "")
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../core/workbench/include/rmlui_visual/workbench.hpp")
    set(starter_source "${CMAKE_CURRENT_SOURCE_DIR}/../..")
  endif()
  set(WORKBENCH_SOURCE "${starter_source}" CACHE PATH
    "rmlui_visual source directory, or empty to use the installed CMake package")
  if(WORKBENCH_SOURCE)
    set(RMLUI_VISUAL_BUILD_EXAMPLE OFF)
    add_subdirectory("${WORKBENCH_SOURCE}" workbench)
    find_package(OpenGL REQUIRED)
  else()
    find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS workbench)
  endif()
endif()

if(DEFINED rmlui_visual_RESOURCE_DIR)
  set(starter_font_dir "${rmlui_visual_RESOURCE_DIR}/fonts")
else()
  set(starter_font_dir "${CMAKE_CURRENT_SOURCE_DIR}/../notes/resources")
endif()

add_executable(rmlui_visual_native_starter src/main.cpp)
target_compile_features(rmlui_visual_native_starter PRIVATE cxx_std_17)
target_link_libraries(rmlui_visual_native_starter PRIVATE
  rmlui_visual::workbench
  RmlUi::Core
  glfw
  OpenGL::GL)
target_compile_definitions(rmlui_visual_native_starter PRIVATE
  "STARTER_MANIFEST_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/manifest.json\""
  "STARTER_FONT_DIR=\"${starter_font_dir}\"")
if(MSVC)
  target_compile_options(rmlui_visual_native_starter PRIVATE /utf-8)
endif()

if(NOT WORKBENCH_SOURCE AND DEFINED rmlui_visual_RESOURCE_DIR)
  enable_testing()
  add_test(NAME native_starter_installed COMMAND rmlui_visual_native_starter --check)
  set_tests_properties(native_starter_installed PROPERTIES TIMEOUT 60)
  rmlui_visual_add_contract_test(
    TARGET rmlui_visual_native_starter
    MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/manifest.json"
    FEATURES appearance workbench settings
    TEST_NAME native_starter_contract)
endif()
