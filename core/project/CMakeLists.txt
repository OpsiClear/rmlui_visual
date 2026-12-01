add_library(rmlui_visual_project STATIC src/project.cpp)
add_library(rmlui_visual::project ALIAS rmlui_visual_project)
set_target_properties(rmlui_visual_project PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME project)
target_compile_features(rmlui_visual_project PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_project PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(rmlui_visual_project PUBLIC rmlui_visual::operators PRIVATE nlohmann_json::nlohmann_json)
