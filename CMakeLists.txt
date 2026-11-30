cmake_minimum_required(VERSION 3.22...3.24)
project(rmlui_visual VERSION 0.1.0 LANGUAGES C CXX)

include(GNUInstallDirs)

option(RMLUI_VISUAL_BUILD_WORKBENCH "Build the GLFW/OpenGL workbench renderer" ON)
option(RMLUI_VISUAL_BUILD_EXAMPLE "Build the standalone workbench example" ${PROJECT_IS_TOP_LEVEL})
option(RMLUI_VISUAL_INSTALL "Install the rmlui_visual CMake package" ${PROJECT_IS_TOP_LEVEL})
option(RMLUI_VISUAL_BUILD_TESTS "Build and register the workbench tests" ${PROJECT_IS_TOP_LEVEL})
set(rmlui_visual_bundled_glfw OFF)
set(rmlui_visual_bundled_freetype OFF)
set(rmlui_visual_bundled_rmlui OFF)
set(rmlui_visual_rmlui_config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/RmlUi")

if((RMLUI_VISUAL_INSTALL OR PROJECT_IS_TOP_LEVEL) AND NOT DEFINED RMLUI_VISUAL_NOTICE_DIRECTORY)
  set(RMLUI_VISUAL_NOTICE_DIRECTORY "${CMAKE_INSTALL_DATADIR}/rmlui_visual/licenses")
endif()

add_library(rmlui_visual_model STATIC src/actions.cpp src/activity_bar.cpp src/collection.cpp src/context_keys.cpp
  src/editor_tabs.cpp src/grid.cpp src/split_view.cpp src/views.cpp
  src/view_header.cpp src/workbench_layout.cpp src/quick_pick.cpp src/search_text.cpp src/settings.cpp src/shortcuts.cpp
  third_party/utf8proc/utf8proc.c)
add_library(rmlui_visual::model ALIAS rmlui_visual_model)
set_target_properties(rmlui_visual_model PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME model)
target_compile_features(rmlui_visual_model PUBLIC cxx_std_17)
target_compile_definitions(rmlui_visual_model PRIVATE UTF8PROC_STATIC)
target_include_directories(rmlui_visual_model PRIVATE third_party/utf8proc)
target_include_directories(rmlui_visual_model PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

if(RMLUI_VISUAL_NOTICE_DIRECTORY)
  install(FILES third_party/utf8proc/LICENSE.md DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/utf8proc")
endif()

if(NOT RMLUI_VISUAL_BUILD_WORKBENCH)
  if(RMLUI_VISUAL_INSTALL)
    include(cmake/InstallPackage.cmake)
  endif()
  if(RMLUI_VISUAL_NOTICE_DIRECTORY)
    install(FILES LICENSE DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/rmlui_visual")
  endif()
  return()
endif()

include(FetchContent)
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)

if(NOT TARGET nlohmann_json::nlohmann_json)
  set(JSON_BuildTests OFF)
  set(JSON_Install OFF)
  FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa)
  FetchContent_MakeAvailable(json)
  set(workbench_json_source "${json_SOURCE_DIR}")
endif()

add_library(rmlui_visual_extensions STATIC src/extension_store.cpp src/extensions.cpp src/native_provider.cpp)
add_library(rmlui_visual::extensions ALIAS rmlui_visual_extensions)
set_target_properties(rmlui_visual_extensions PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME extensions)
target_link_libraries(rmlui_visual_extensions PUBLIC rmlui_visual::model
  PRIVATE "$<BUILD_INTERFACE:nlohmann_json::nlohmann_json>" ${CMAKE_DL_LIBS})

if(NOT TARGET glfw)
  set(GLFW_BUILD_DOCS OFF)
  set(GLFW_BUILD_TESTS OFF)
  set(GLFW_BUILD_EXAMPLES OFF)
  set(GLFW_INSTALL ${RMLUI_VISUAL_INSTALL})
  FetchContent_Declare(glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 7b6aead9fb88b3623e3b3725ebb42670cbe4c579)
  FetchContent_MakeAvailable(glfw)
  set(rmlui_visual_bundled_glfw ON)
endif()

if(NOT TARGET RmlUi::Core)
  if(NOT TARGET Freetype::Freetype)
    if(NOT TARGET freetype)
      foreach(codec ZLIB BZIP2 PNG HARFBUZZ BROTLI)
        set(FT_DISABLE_${codec} ON)
      endforeach()
      FetchContent_Declare(freetype
        URL https://codeload.github.com/freetype/freetype/zip/534ad3456055ee1f65ecde3bcf22a656a31514d1
        URL_HASH SHA256=fa3be35dcd192c98c29531ecea16ad4cbc24b4d24694f52db905c83fcc0e3fa5)
      FetchContent_MakeAvailable(freetype)
      if(NOT RMLUI_VISUAL_INSTALL)
        set_property(DIRECTORY "${freetype_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
      endif()
      set_target_properties(freetype PROPERTIES POSITION_INDEPENDENT_CODE ON)
      set(rmlui_visual_bundled_freetype ON)
    endif()
    add_library(Freetype::Freetype ALIAS freetype)
  endif()

  set(RMLUI_SAMPLES OFF)
  set(RMLUI_LUA_BINDINGS OFF)
  set(RMLUI_SVG_PLUGIN OFF)
  set(RMLUI_LOTTIE_PLUGIN OFF)
  set(RMLUI_FONT_ENGINE freetype)
  FetchContent_Declare(rmlui
    URL https://codeload.github.com/mikke89/RmlUi/zip/ba95ffe8bfb6370efb2cdcca927eaad4710c5413
    URL_HASH SHA256=ed3162ef67d24b7d91557d710b3734433cfc2a8659c55b4d68a11de38b178487)
  FetchContent_MakeAvailable(rmlui)
  if(RMLUI_VISUAL_INSTALL)
    if(RMLUI_INSTALL_TARGETS_DIR)
      set(rmlui_visual_rmlui_config_dir "${RMLUI_INSTALL_TARGETS_DIR}")
    endif()
    # The pinned RmlUi declares its export set in subdirectory builds. It
    # leaves installation of that set to the parent that ships its linkage.
    install(EXPORT RmlUiTargets NAMESPACE RmlUi:: FILE RmlUiTargets.cmake
      DESTINATION "${rmlui_visual_rmlui_config_dir}")
  else()
    set_property(DIRECTORY "${rmlui_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
  endif()
  set_target_properties(rmlui_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
  set(rmlui_visual_bundled_rmlui ON)
endif()

# A host may provide targets before adding this directory. RmlUi's backends
# must come from the same source revision as its Core target.
function(rmlui_visual_dependency_source result dependency target marker)
  FetchContent_GetProperties(${dependency} SOURCE_DIR candidate)
  if(candidate AND EXISTS "${candidate}/${marker}")
    set(${result} "${candidate}" PARENT_SCOPE)
    return()
  endif()
  string(TOUPPER "${dependency}" name)
  set(override "${RMLUI_VISUAL_${name}_SOURCE_DIR}")
  if(override)
    if(NOT EXISTS "${override}/${marker}")
      message(FATAL_ERROR "RMLUI_VISUAL_${name}_SOURCE_DIR does not contain ${marker}")
    endif()
    set(${result} "${override}" PARENT_SCOPE)
    return()
  endif()
  if(TARGET "${target}")
    get_target_property(candidate "${target}" SOURCE_DIR)
  endif()
  foreach(level RANGE 2)
    if(candidate AND EXISTS "${candidate}/${marker}")
      set(${result} "${candidate}" PARENT_SCOPE)
      return()
    endif()
    cmake_path(GET candidate PARENT_PATH candidate)
  endforeach()
  set(${result} "" PARENT_SCOPE)
endfunction()

rmlui_visual_dependency_source(rmlui_source rmlui RmlUi::Core Backends/RmlUi_Renderer_GL3.cpp)
if(NOT rmlui_source)
  message(FATAL_ERROR "Set RMLUI_VISUAL_RMLUI_SOURCE_DIR to the sources matching the host's RmlUi::Core target")
endif()

find_package(OpenGL REQUIRED)
add_library(rmlui_visual_workbench STATIC
  src/collection_view.cpp
  src/contrast.cpp
  src/contrast_stylesheet.cpp
  src/design_tokens.cpp
  src/extension_manager.cpp
  src/glfw_input.cpp
  src/media_widgets.cpp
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
target_include_directories(rmlui_visual_workbench PRIVATE "${rmlui_source}/Backends")
target_link_libraries(rmlui_visual_workbench PUBLIC rmlui_visual::extensions PRIVATE RmlUi::Core glfw OpenGL::GL)
if(WIN32)
  target_link_libraries(rmlui_visual_workbench PRIVATE uiautomationcore oleaut32 comctl32 user32)
endif()
if(MSVC)
  target_compile_options(rmlui_visual_workbench PRIVATE /utf-8)
endif()

if(RMLUI_VISUAL_NOTICE_DIRECTORY)
  include(cmake/InstallNotices.cmake)
  if(workbench_json_source)
    install(FILES "${workbench_json_source}/LICENSE.MIT" DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/nlohmann-json")
  endif()
endif()

if(RMLUI_VISUAL_INSTALL)
  include(cmake/InstallPackage.cmake)
endif()

if(RMLUI_VISUAL_BUILD_EXAMPLE)
  add_executable(rmlui_visual_example examples/workbench.cpp)
  target_link_libraries(rmlui_visual_example PRIVATE rmlui_visual::workbench glfw OpenGL::GL)
  if(PROJECT_IS_TOP_LEVEL)
    install(TARGETS rmlui_visual_example RUNTIME DESTINATION bin)
  endif()
endif()

if(RMLUI_VISUAL_BUILD_TESTS)
  enable_testing()
  add_test(NAME design_tokens_literals
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckDesignTokens.cmake)
endif()
