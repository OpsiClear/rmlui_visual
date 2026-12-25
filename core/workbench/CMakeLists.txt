# The icon font is embedded into the build tree from the committed subset. The name table lives in the model target.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake")
set(icon_directory "${PROJECT_SOURCE_DIR}/third_party/material-symbols")
set(icon_generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
rmlui_visual_embed_binary("${icon_generated}/icon_font.cpp" rmlui_visual_icon_font_data
  "${icon_directory}/MaterialSymbolsOutlined-subset.ttf")

set(lodepng_source "${rmlui_source}/Tests/Dependencies/lodepng")
if(NOT EXISTS "${lodepng_source}/lodepng.cpp" OR NOT EXISTS "${lodepng_source}/lodepng.h")
  message(FATAL_ERROR "The workbench needs LodePNG in Tests/Dependencies/lodepng. "
    "Supply the full RmlUi source tree matching RmlUi::Core via RMLUI_VISUAL_RMLUI_SOURCE_DIR.")
endif()
set(lodepng_source "${lodepng_source}" PARENT_SCOPE)
if(RMLUI_VISUAL_BUILD_TESTS)
  # Screenshot checks also need the decoder and file I/O, which are not part of the SDK.
  add_library(rmlui_visual_test_lodepng STATIC "${lodepng_source}/lodepng.cpp")
  target_include_directories(rmlui_visual_test_lodepng PUBLIC "${lodepng_source}")
endif()

# Drivers round a glyph's coverage times its ink differently. The browser's text engine truncates the product to 12 bits,
# as NVIDIA's driver does. Do that in the shader, so that every driver shows the colors of the browser.
set(gl3_renderer_source "${rmlui_source}/Backends/RmlUi_Renderer_GL3.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${gl3_renderer_source}")
file(READ "${gl3_renderer_source}" gl3_renderer)
string(REPLACE "finalColor = fragColor * texColor;" "finalColor = floor(fragColor * texColor * 4096.0) / 4096.0;"
  gl3_renderer "${gl3_renderer}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/RmlUi_Renderer_GL3.cpp" CONTENT "${gl3_renderer}" @ONLY)

add_library(rmlui_visual_workbench STATIC
  src/agent_pane.cpp
  src/collection_view.cpp
  src/context_menu.cpp
  src/contrast.cpp
  src/contrast_stylesheet.cpp
  src/design_tokens.cpp
  src/dialog_overlay.cpp
  src/editor_controller.cpp
  src/editor_presentation.cpp
  src/extension_manager.cpp
  src/framework_settings.cpp
  src/glfw_input.cpp
  src/icon_markup.cpp
  src/icons.cpp
  src/jobs_view_pane.cpp
  src/media_widgets.cpp
  src/mounted_pane.cpp
  src/opengl_backend.cpp
  src/pane_toolbar.cpp
  src/preferences_editor.cpp
  src/property_panel.cpp
  src/quick_pick_view.cpp
  src/rml_panes.cpp
  src/rounded_box.cpp
  src/settings_pane.cpp
  src/status_bar_view.cpp
  src/system_fonts.cpp
  src/table_view.cpp
  src/text_engine.cpp
  src/text_font_engine.cpp
  src/title_bar_frame.cpp
  src/view_stack.cpp
  src/viewport_image.cpp
  src/widget_manager.cpp
  src/widgets.cpp
  src/workbench.cpp
  src/workbench_accessibility.cpp
  src/workbench_check.cpp
  src/workbench_drag.cpp
  src/workbench_input.cpp
  src/workbench_layout_io.cpp
  src/workbench_manifest.cpp
  src/workbench_manifest_loader.cpp
  src/workbench_menus.cpp
  src/workbench_mounts.cpp
  src/workbench_regions.cpp
  src/workbench_registration_settings.cpp
  src/workbench_runtime.cpp
  src/workbench_tooltip.cpp
  "${harfbuzz_source}/src/harfbuzz.cc"
  "${sheenbidi_source}/Source/SheenBidi.c"
  "${CMAKE_CURRENT_BINARY_DIR}/RmlUi_Renderer_GL3.cpp"
  "${rmlui_source}/Backends/RmlUi_Platform_GLFW.cpp"
  "${icon_generated}/icon_font.cpp")
add_library(rmlui_visual::workbench ALIAS rmlui_visual_workbench)
set_target_properties(rmlui_visual_workbench PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME workbench)
target_compile_features(rmlui_visual_workbench PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_workbench PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_include_directories(rmlui_visual_workbench PRIVATE src "${icon_generated}" "${rmlui_source}/Backends"
  "${harfbuzz_source}/src" "${sheenbidi_source}/Headers" "${PROJECT_SOURCE_DIR}/third_party/utf8proc")
target_compile_definitions(rmlui_visual_workbench PRIVATE UTF8PROC_STATIC)
set_property(SOURCE src/viewport_image.cpp PROPERTY INCLUDE_DIRECTORIES "${lodepng_source}")
set_property(SOURCE src/viewport_image.cpp PROPERTY COMPILE_DEFINITIONS
  LODEPNG_NO_COMPILE_DECODER LODEPNG_NO_COMPILE_DISK LODEPNG_NO_COMPILE_CPP LODEPNG_NO_COMPILE_ANCILLARY_CHUNKS)
set_property(SOURCE "${sheenbidi_source}/Source/SheenBidi.c" PROPERTY COMPILE_DEFINITIONS SB_CONFIG_UNITY)
set_property(SOURCE "${harfbuzz_source}/src/harfbuzz.cc" PROPERTY COMPILE_DEFINITIONS
  HB_NO_MMAP HB_NO_OPEN HB_NO_SETLOCALE HB_NO_GETENV HB_NO_ATEXIT HB_NO_STDIO
  HB_NO_BUFFER_MESSAGE HB_NO_BUFFER_SERIALIZE HB_NO_BUFFER_VERIFY)
target_link_libraries(rmlui_visual_workbench PUBLIC rmlui_visual::extensions
  PRIVATE "$<BUILD_INTERFACE:nlohmann_json::nlohmann_json>" RmlUi::Core Freetype::Freetype glfw OpenGL::GL)
set(accessibility_source src/window_accessibility.cpp)
if(WIN32)
  target_link_libraries(rmlui_visual_workbench PRIVATE uiautomationcore oleaut32 comctl32 dwmapi shell32 user32)
elseif(rmlui_visual_cocoa_accessibility)
  # CXX compiles a .mm file as Objective-C++. Enabling OBJCXX here would also claim the .m files of GLFW, whose directory
  # is already configured without that language.
  set(accessibility_source src/window_accessibility_cocoa.mm)
  set_source_files_properties("${accessibility_source}" PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  target_link_libraries(rmlui_visual_workbench PRIVATE "-framework AppKit" objc)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  option(RMLUI_VISUAL_REQUIRE_ATK "Fail if the Linux workbench cannot expose controls over AT-SPI" OFF)
  set(atk_modules "atk>=2.36" "atk-bridge-2.0>=2.36")
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(RMLUI_VISUAL_ATK QUIET IMPORTED_TARGET GLOBAL ${atk_modules})
  endif()
  if(TARGET PkgConfig::RMLUI_VISUAL_ATK)
    set(accessibility_source src/window_accessibility_linux.cpp)
    target_link_libraries(rmlui_visual_workbench PRIVATE PkgConfig::RMLUI_VISUAL_ATK)
    # Static SDK consumers must rediscover the same libraries on their own system.
    set(rmlui_visual_atk_modules "${atk_modules}" PARENT_SCOPE)
  elseif(RMLUI_VISUAL_REQUIRE_ATK)
    message(FATAL_ERROR "Linux accessibility requires pkg-config and ${atk_modules}")
  else()
    message(WARNING "Building without AT-SPI accessibility. Install pkg-config and ${atk_modules} to enable it.")
  endif()
endif()
target_sources(rmlui_visual_workbench PRIVATE "${accessibility_source}")
if(MSVC)
  target_compile_options(rmlui_visual_workbench PRIVATE /utf-8)
  set_property(SOURCE "${harfbuzz_source}/src/harfbuzz.cc" PROPERTY COMPILE_OPTIONS /bigobj)
endif()
