cmake_minimum_required(VERSION 3.22...3.24)
project(rmlui_visual VERSION 0.1.0 LANGUAGES C CXX)

include(GNUInstallDirs)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/HostContract.cmake")

option(RMLUI_VISUAL_BUILD_WEB_BRIDGE "Build the opt-in headless HTTP/WebSocket web bridge" OFF)
option(RMLUI_VISUAL_BUILD_WORKBENCH "Build the GLFW/OpenGL workbench renderer" ON)
option(RMLUI_VISUAL_BUILD_EXAMPLE "Build the standalone examples for enabled components" ${PROJECT_IS_TOP_LEVEL})
option(RMLUI_VISUAL_INSTALL "Install the rmlui_visual CMake package" ${PROJECT_IS_TOP_LEVEL})
option(RMLUI_VISUAL_BUILD_TESTS "Build and register the workbench tests" ${PROJECT_IS_TOP_LEVEL})
option(RMLUI_VISUAL_BUILD_DAWN "Build the Dawn device and renderer from VispyNativeSDK" OFF)
option(RMLUI_VISUAL_BUILD_MODULES "Build the module contract and the linked modules" OFF)
option(RMLUI_VISUAL_BUILD_STUDIO "Build the studio reference app" OFF)
option(RMLUI_VISUAL_BUILD_PYTHON "Build the optional nanobind Python bindings" OFF)
set(rmlui_visual_bundled_glfw OFF)
set(rmlui_visual_bundled_freetype OFF)
set(rmlui_visual_bundled_rmlui OFF)
set(rmlui_visual_rmlui_config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/RmlUi")

if((RMLUI_VISUAL_INSTALL OR PROJECT_IS_TOP_LEVEL) AND NOT DEFINED RMLUI_VISUAL_NOTICE_DIRECTORY)
  set(RMLUI_VISUAL_NOTICE_DIRECTORY "${CMAKE_INSTALL_DATADIR}/rmlui_visual/licenses")
endif()

# VispyNativeSDK ships one Release build of Dawn for MSVC x64 with the /MD runtime. Every target must match it.
if(RMLUI_VISUAL_BUILD_DAWN)
  if(NOT RMLUI_VISUAL_BUILD_WORKBENCH)
    message(FATAL_ERROR "RMLUI_VISUAL_BUILD_DAWN needs RMLUI_VISUAL_BUILD_WORKBENCH")
  endif()
  if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "RMLUI_VISUAL_BUILD_DAWN needs MSVC for x64: VispyNativeSDK is Windows-only")
  endif()
  get_property(rmlui_visual_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
  if(rmlui_visual_multi_config)
    set(rmlui_visual_configuration_variable CMAKE_CONFIGURATION_TYPES)
  else()
    set(rmlui_visual_configuration_variable CMAKE_BUILD_TYPE)
  endif()
  if(NOT "${${rmlui_visual_configuration_variable}}" STREQUAL "Release")
    message(FATAL_ERROR
      "RMLUI_VISUAL_BUILD_DAWN needs a Release-only build: pass -D${rmlui_visual_configuration_variable}=Release")
  endif()
  if(CMAKE_MSVC_RUNTIME_LIBRARY AND NOT CMAKE_MSVC_RUNTIME_LIBRARY STREQUAL "MultiThreadedDLL")
    message(FATAL_ERROR
      "RMLUI_VISUAL_BUILD_DAWN needs CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL: VispyNativeSDK uses /MD")
  endif()
  add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
  find_package(VispyNativeSDK CONFIG REQUIRED)
endif()
if(RMLUI_VISUAL_BUILD_MODULES AND NOT RMLUI_VISUAL_BUILD_WORKBENCH)
  message(FATAL_ERROR "RMLUI_VISUAL_BUILD_MODULES needs RMLUI_VISUAL_BUILD_WORKBENCH")
endif()
if(RMLUI_VISUAL_BUILD_STUDIO AND NOT (RMLUI_VISUAL_BUILD_DAWN AND RMLUI_VISUAL_BUILD_MODULES))
  message(FATAL_ERROR "RMLUI_VISUAL_BUILD_STUDIO needs RMLUI_VISUAL_BUILD_DAWN and RMLUI_VISUAL_BUILD_MODULES")
endif()

add_subdirectory(core/model)
add_subdirectory(core/operators)
add_subdirectory(core/jobs)
add_subdirectory(core/animation)
add_subdirectory(core/scene_model)
add_subdirectory(core/inspector_model)
add_subdirectory(core/timeline_model)
add_subdirectory(core/node_graph_model)

if(RMLUI_VISUAL_NOTICE_DIRECTORY)
  install(FILES third_party/utf8proc/LICENSE.md DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/utf8proc")
endif()

function(rmlui_visual_add_tests)
  # Source-checkout test only. Embedded native hosts need neither Python nor the web sources.
  if(PROJECT_IS_TOP_LEVEL)
    find_package(Python3 3.10 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
      add_test(NAME ui_ownership
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/contracts/check_ui_ownership.py")
      add_test(NAME locales
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/contracts/check_locales.py")
      set_tests_properties(ui_ownership locales PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    endif()
    # The rules' own checker imports PyYAML, so uv runs this script as CI does.
    find_program(RMLUI_VISUAL_UV_EXECUTABLE uv)
    if(RMLUI_VISUAL_UV_EXECUTABLE)
      add_test(NAME design_rules_profile
        COMMAND "${RMLUI_VISUAL_UV_EXECUTABLE}" run "${PROJECT_SOURCE_DIR}/tools/design_rules/generate_profile.py" --check)
      add_test(NAME design_rules
        COMMAND "${RMLUI_VISUAL_UV_EXECUTABLE}" run "${PROJECT_SOURCE_DIR}/tools/design_rules/check.py")
      set_tests_properties(design_rules_profile design_rules PROPERTIES
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" SKIP_RETURN_CODE 77)
    else()
      message(STATUS "design_rules gate not registered: uv not found")
    endif()
  endif()
  add_test(NAME design_tokens_literals
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckDesignTokens.cmake)
  add_test(NAME boundaries
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckBoundaries.cmake)
  add_test(NAME code_style
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckCodeStyle.cmake)
  add_test(NAME code_style_detect_violation
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR}/tests/style_fixture -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckCodeStyle.cmake)
  set_tests_properties(code_style_detect_violation PROPERTIES
    PASS_REGULAR_EXPRESSION "bad[.]cpp: using namespace std is forbidden")
  # Each fixture must produce its own message, so a broken script cannot satisfy these tests.
  function(add_boundary_fixture name fixture expected)
    add_test(NAME ${name}
      COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR}/tests/${fixture} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckBoundaries.cmake)
    set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "${expected}")
  endfunction()
  add_boundary_fixture(boundaries_detect_violation boundary_fixture
    "model may not include[ \n]+rmlui_visual/workbench[.]hpp")
  add_boundary_fixture(boundaries_reject_unmapped boundary_fixture_unmapped
    "core/mystery has no entry in the[ \n]+allowed-dependency map")
  add_boundary_fixture(boundaries_reject_quoted_owner boundary_fixture_quoted_owner
    "quoted[.]cpp:1: model may not include[ \n]+rmlui_visual/workbench[.]hpp")
  add_boundary_fixture(boundaries_reject_dawn boundary_fixture_dawn
    "dawn[.]cpp:1: workbench may not include[ \n]+webgpu/webgpu[.]h")
  add_boundary_fixture(boundaries_reject_public_rmlui boundary_fixture_public_rmlui
    "bad[.]hpp:1: workbench may not include[ \n]+RmlUi/Core[.]h")
  add_boundary_fixture(boundaries_reject_module_dependency boundary_fixture_layers
    "scene[.]cpp:1: scene may not include[ \n]+rmlui_visual/inspector[.]hpp")
  add_boundary_fixture(boundaries_reject_app_private_include boundary_fixture_layers
    "main[.]cpp:1: studio may not include")
  add_test(NAME boundaries_accept_unresolved_quoted
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR}/tests/boundary_fixture_quoted_ok -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckBoundaries.cmake)
  add_subdirectory(tests)
endfunction()

if(NOT RMLUI_VISUAL_BUILD_WORKBENCH AND NOT RMLUI_VISUAL_BUILD_WEB_BRIDGE)
  if(RMLUI_VISUAL_INSTALL)
    include(cmake/InstallPackage.cmake)
  endif()
  if(RMLUI_VISUAL_NOTICE_DIRECTORY)
    install(FILES LICENSE DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/rmlui_visual")
    install(FILES third_party/vscode/LICENSE.txt DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/vscode")
    install(FILES third_party/material-symbols/LICENSE DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/material-symbols")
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

add_subdirectory(core/extensions)
add_subdirectory(core/project)

if(RMLUI_VISUAL_BUILD_WEB_BRIDGE)
  add_subdirectory(core/web_bridge)
endif()

add_subdirectory(core/session)

if(RMLUI_VISUAL_BUILD_PYTHON)
  add_subdirectory(bindings/python)
endif()

if(RMLUI_VISUAL_BUILD_WEB_BRIDGE AND RMLUI_VISUAL_BUILD_EXAMPLE)
  add_subdirectory(examples/hybrid_starter)
  add_executable(rmlui_visual_web_bridge_headless examples/web_bridge_headless.cpp)
  target_link_libraries(rmlui_visual_web_bridge_headless PRIVATE rmlui_visual::session rmlui_visual::web_bridge
    rmlui_visual::operators rmlui_visual::extensions rmlui_visual::model)
endif()

if(NOT RMLUI_VISUAL_BUILD_WORKBENCH)
  if(RMLUI_VISUAL_BUILD_TESTS)
    enable_testing()
    rmlui_visual_add_tests()
  endif()
  if(RMLUI_VISUAL_INSTALL)
    include(cmake/InstallPackage.cmake)
  endif()
  if(RMLUI_VISUAL_NOTICE_DIRECTORY)
    install(FILES LICENSE DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/rmlui_visual")
    install(FILES third_party/vscode/LICENSE.txt DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/vscode")
    install(FILES third_party/material-symbols/LICENSE DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/material-symbols")
  endif()
  if(RMLUI_VISUAL_NOTICE_DIRECTORY AND workbench_json_source)
    install(FILES "${workbench_json_source}/LICENSE.MIT" DESTINATION "${RMLUI_VISUAL_NOTICE_DIRECTORY}/nlohmann-json")
  endif()
  return()
endif()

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

# The workbench rasterizer needs FreeType even when the host supplies RmlUi.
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

# Fetch sources only. The workbench archive contains the same amalgamations as WebAssembly.
if(RMLUI_VISUAL_HARFBUZZ_SOURCE_DIR)
  cmake_path(ABSOLUTE_PATH RMLUI_VISUAL_HARFBUZZ_SOURCE_DIR NORMALIZE OUTPUT_VARIABLE harfbuzz_source)
else()
  FetchContent_Declare(harfbuzz
    URL https://codeload.github.com/harfbuzz/harfbuzz/zip/refs/tags/10.4.0
    URL_HASH SHA256=1af1d03abfef15e556ba7bee2ef3b62643387836affffb66f458ce74dcbeba04
    SOURCE_SUBDIR src)
  FetchContent_MakeAvailable(harfbuzz)
  set(harfbuzz_source "${harfbuzz_SOURCE_DIR}")
endif()
if(NOT EXISTS "${harfbuzz_source}/src/harfbuzz.cc")
  message(FATAL_ERROR "Set RMLUI_VISUAL_HARFBUZZ_SOURCE_DIR to the HarfBuzz sources containing src/harfbuzz.cc")
endif()

if(RMLUI_VISUAL_SHEENBIDI_SOURCE_DIR)
  cmake_path(ABSOLUTE_PATH RMLUI_VISUAL_SHEENBIDI_SOURCE_DIR NORMALIZE OUTPUT_VARIABLE sheenbidi_source)
else()
  FetchContent_Declare(sheenbidi
    URL https://codeload.github.com/Tehreer/SheenBidi/zip/refs/tags/v2.9.0
    URL_HASH SHA256=c690c3b2e249efe997bf23d7c3941268823df1bd31f28d19148fb5fc48dbd277
    SOURCE_SUBDIR Source)
  FetchContent_MakeAvailable(sheenbidi)
  set(sheenbidi_source "${sheenbidi_SOURCE_DIR}")
endif()
if(NOT EXISTS "${sheenbidi_source}/Source/SheenBidi.c")
  message(FATAL_ERROR "Set RMLUI_VISUAL_SHEENBIDI_SOURCE_DIR to the SheenBidi sources containing Source/SheenBidi.c")
endif()

if(NOT TARGET RmlUi::Core)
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
set(rmlui_visual_cocoa_accessibility OFF)
# A host-provided GLFW may not expose its build options. Respect an explicit
# opt-out because GLFW then omits glfwGetCocoaWindow entirely.
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND (NOT DEFINED GLFW_BUILD_COCOA OR GLFW_BUILD_COCOA))
  set(rmlui_visual_cocoa_accessibility ON)
endif()
add_subdirectory(core/workbench)
add_subdirectory(core/canvas)
add_subdirectory(core/node_graph)
if(RMLUI_VISUAL_BUILD_DAWN)
  add_subdirectory(core/gpu_dawn)
endif()
if(RMLUI_VISUAL_BUILD_MODULES)
  add_subdirectory(core/module)
  add_subdirectory(modules/scene)
  add_subdirectory(modules/inspector)
  add_subdirectory(modules/timeline)
  if(RMLUI_VISUAL_BUILD_DAWN)
    add_subdirectory(modules/viewport)
    add_subdirectory(modules/viewport2d)
  endif()
endif()
if(RMLUI_VISUAL_BUILD_STUDIO)
  add_subdirectory(apps/studio)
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
  add_subdirectory(apps/humanxx)
  add_subdirectory(examples/native_starter)
  add_executable(rmlui_visual_example examples/workbench.cpp)
  target_link_libraries(rmlui_visual_example PRIVATE rmlui_visual::workbench rmlui_visual::canvas RmlUi::Core glfw
    OpenGL::GL)
  if(RMLUI_VISUAL_BUILD_WEB_BRIDGE)
    target_link_libraries(rmlui_visual_example PRIVATE rmlui_visual::web_bridge)
    target_compile_definitions(rmlui_visual_example PRIVATE RMLUI_VISUAL_WITH_WEB_BRIDGE=1)
  endif()
  # The --check mode loads the test fixture theme extension unless --theme names another folder.
  target_compile_definitions(rmlui_visual_example PRIVATE
    "RMLUI_VISUAL_THEME_FIXTURE=\"${PROJECT_SOURCE_DIR}/tests/theme_fixtures/ext\"")
  if(PROJECT_IS_TOP_LEVEL)
    install(TARGETS rmlui_visual_example RUNTIME DESTINATION bin)
  endif()
endif()

if(RMLUI_VISUAL_BUILD_TESTS)
  enable_testing()
  rmlui_visual_add_tests()
  if(RMLUI_VISUAL_BUILD_STUDIO)
    add_test(NAME studio
      COMMAND rmlui_visual_studio "${PROJECT_SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf" --check)
    set_tests_properties(studio PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120 RESOURCE_LOCK gpu_dawn)
  endif()
endif()
