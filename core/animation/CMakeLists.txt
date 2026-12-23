add_library(rmlui_visual_animation STATIC src/animation.cpp src/animation_index.cpp src/key_edits.cpp
  src/structure_edits.cpp)
add_library(rmlui_visual::animation ALIAS rmlui_visual_animation)
set_target_properties(rmlui_visual_animation PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME animation)
target_compile_features(rmlui_visual_animation PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_animation PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_animation PUBLIC rmlui_visual::operators)
if(MSVC)
  target_compile_options(rmlui_visual_animation PRIVATE /utf-8)
else()
  # A fused multiply-add rounds once instead of twice, so a curve's value would depend on the processor in its last bits.
  target_compile_options(rmlui_visual_animation PRIVATE -ffp-contract=off)
endif()
