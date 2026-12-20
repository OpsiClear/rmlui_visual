cmake_minimum_required(VERSION 3.24)
project(workbench_notes LANGUAGES C CXX)

set(workbench_source "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../core/workbench/include/rmlui_visual/workbench.hpp")
  set(workbench_source "${CMAKE_CURRENT_SOURCE_DIR}/../..")
endif()
set(WORKBENCH_SOURCE "${workbench_source}" CACHE PATH
  "rmlui_visual source directory, or empty to use the installed CMake package")
if(WORKBENCH_SOURCE)
  set(RMLUI_VISUAL_BUILD_EXAMPLE OFF)
  set(RMLUI_VISUAL_NOTICE_DIRECTORY share/notes/notices)
  add_subdirectory("${WORKBENCH_SOURCE}" workbench)
  find_package(OpenGL REQUIRED)
else()
  find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS workbench jobs)
endif()

add_library(workbench_notes_draft_index MODULE draft_index.c)
target_compile_features(workbench_notes_draft_index PRIVATE c_std_11)
target_compile_definitions(workbench_notes_draft_index PRIVATE RVIS_PROVIDER_MODULE)
target_include_directories(workbench_notes_draft_index PRIVATE
  "$<TARGET_PROPERTY:rmlui_visual::extensions,INTERFACE_INCLUDE_DIRECTORIES>")
set_target_properties(workbench_notes_draft_index PROPERTIES C_VISIBILITY_PRESET hidden)

add_executable(workbench_notes notes.cpp)
add_dependencies(workbench_notes workbench_notes_draft_index)
target_compile_definitions(workbench_notes PRIVATE
  WORKBENCH_NOTES_CATALOG="${CMAKE_CURRENT_SOURCE_DIR}/extensions"
  WORKBENCH_NOTES_DRAFT_INDEX="$<TARGET_FILE_NAME:workbench_notes_draft_index>")
target_link_libraries(workbench_notes PRIVATE rmlui_visual::workbench rmlui_visual::jobs glfw OpenGL::GL)

if(NOT WORKBENCH_SOURCE)
  enable_testing()
  add_test(NAME workbench_notes_installed COMMAND workbench_notes
    "${rmlui_visual_RESOURCE_DIR}/fonts/IBMPlexSans-Regular.ttf"
    --extensions "${rmlui_visual_RESOURCE_DIR}/examples/notes/extensions" --check)
  set_tests_properties(workbench_notes_installed PROPERTIES TIMEOUT 90)
endif()

if(WIN32)
  add_executable(workbench_notes_accessibility_check EXCLUDE_FROM_ALL accessibility_check.cpp)
  target_compile_features(workbench_notes_accessibility_check PRIVATE cxx_std_17)
  target_link_libraries(workbench_notes_accessibility_check PRIVATE uiautomationcore ole32 oleaut32)
  if(MSVC)
    target_compile_options(workbench_notes_accessibility_check PRIVATE /utf-8)
  endif()
endif()
