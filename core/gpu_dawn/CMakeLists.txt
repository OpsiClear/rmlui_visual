add_library(rmlui_visual_gpu_dawn STATIC
  src/dawn_backend.cpp
  src/gpu_device.cpp)
add_library(rmlui_visual::gpu_dawn ALIAS rmlui_visual_gpu_dawn)
set_target_properties(rmlui_visual_gpu_dawn PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME gpu_dawn)
# Public headers stay C++17 and use only Dawn's C API. Sources use webgpu_cpp.h, which needs C++20.
target_compile_features(rmlui_visual_gpu_dawn PUBLIC cxx_std_17 PRIVATE cxx_std_20)
target_include_directories(rmlui_visual_gpu_dawn PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_include_directories(rmlui_visual_gpu_dawn PRIVATE src)
target_link_libraries(rmlui_visual_gpu_dawn PUBLIC rmlui_visual::workbench vispy_native::webgpu_dawn
  PRIVATE glfw RmlUi::Core)
# The SDK's recorded compiler flag. PUBLIC carries it to consumers in a parent project, which the root
# CMakeLists.txt's directory-wide definition does not reach.
target_compile_definitions(rmlui_visual_gpu_dawn PUBLIC _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
if(MSVC)
  target_compile_options(rmlui_visual_gpu_dawn PRIVATE /utf-8)
endif()
