# Standalone consumer of the public workbench. The simulation runs in the
# HumanXX Studio process, not in the UI toolkit or its dependency graph.
find_package(Threads REQUIRED)
add_executable(rmlui_visual_humanxx EXCLUDE_FROM_ALL
  src/main.cpp src/shell.cpp src/session.cpp src/transport.cpp src/image.cpp src/view.cpp src/intents.cpp)
target_compile_features(rmlui_visual_humanxx PRIVATE cxx_std_17)
target_link_libraries(rmlui_visual_humanxx PRIVATE rmlui_visual::workbench
  RmlUi::Core nlohmann_json::nlohmann_json glfw OpenGL::GL Threads::Threads)
target_compile_definitions(rmlui_visual_humanxx PRIVATE
  "HUMANXX_FONT_DIR=\"${PROJECT_SOURCE_DIR}/examples/notes/resources\"")
if(MSVC)
  target_compile_options(rmlui_visual_humanxx PRIVATE /utf-8)
endif()
if(WIN32)
  target_compile_definitions(rmlui_visual_humanxx PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(rmlui_visual_humanxx PRIVATE ws2_32)
endif()
