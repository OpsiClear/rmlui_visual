add_library(rmlui_visual_operators STATIC
  src/document.cpp
  src/evaluated_view.cpp
  src/object_types.cpp
  src/operators.cpp
  src/refusal_queue.cpp
  src/selection.cpp
  src/sha256.cpp
  src/undo.cpp)
add_library(rmlui_visual::operators ALIAS rmlui_visual_operators)
set_target_properties(rmlui_visual_operators PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME operators)
target_compile_features(rmlui_visual_operators PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_operators PRIVATE src)
target_include_directories(rmlui_visual_operators PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_operators PUBLIC rmlui_visual::model)
if(MSVC)
  target_compile_options(rmlui_visual_operators PRIVATE /utf-8)
endif()
