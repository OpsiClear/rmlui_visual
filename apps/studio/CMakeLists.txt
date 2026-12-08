add_executable(rmlui_visual_studio
  src/main.cpp
  src/studio.cpp
  src/studio_check.cpp
  src/checks/check_harness.cpp
  src/checks/check_workbench.cpp
  src/checks/check_scene.cpp
  src/checks/check_files.cpp
  src/checks/check_timeline.cpp)
# Beside the example, so that build-dawn/Release/rmlui_visual_studio runs from the repository root.
set_target_properties(rmlui_visual_studio PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
target_compile_features(rmlui_visual_studio PRIVATE cxx_std_17)
# The --check mode opens and saves back the project fixtures.
target_compile_definitions(rmlui_visual_studio PRIVATE
  "RMLUI_VISUAL_PROJECT_FIXTURES=\"${PROJECT_SOURCE_DIR}/tests/project_fixtures\"")
target_link_libraries(rmlui_visual_studio PRIVATE rmlui_visual::viewport rmlui_visual::timeline
  rmlui_visual::inspector rmlui_visual::scene rmlui_visual::gpu_dawn rmlui_visual::session rmlui_visual::jobs
  rmlui_visual::project rmlui_visual::animation rmlui_visual::canvas glfw RmlUi::Core)
if(RMLUI_VISUAL_BUILD_WEB_BRIDGE)
  target_sources(rmlui_visual_studio PRIVATE src/studio_web_bridge.cpp)
  target_link_libraries(rmlui_visual_studio PRIVATE rmlui_visual::web_bridge)
  target_compile_definitions(rmlui_visual_studio PRIVATE RMLUI_VISUAL_WITH_WEB_BRIDGE=1)
endif()
if(MSVC)
  target_compile_options(rmlui_visual_studio PRIVATE /utf-8)
endif()
