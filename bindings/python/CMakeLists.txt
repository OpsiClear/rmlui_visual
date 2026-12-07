find_package(Python 3.10 COMPONENTS Interpreter Development.Module REQUIRED)

if(NOT DEFINED nanobind_DIR)
  execute_process(
    COMMAND "${Python_EXECUTABLE}" -m nanobind --cmake_dir
    OUTPUT_VARIABLE rmlui_visual_nanobind_dir
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE rmlui_visual_nanobind_result)
  if(rmlui_visual_nanobind_result EQUAL 0 AND EXISTS "${rmlui_visual_nanobind_dir}")
    set(nanobind_DIR "${rmlui_visual_nanobind_dir}")
  endif()
endif()

find_package(nanobind CONFIG REQUIRED)

nanobind_add_module(_native src/module.cpp)
target_link_libraries(_native PRIVATE rmlui_visual::session)
if(RMLUI_VISUAL_BUILD_WEB_BRIDGE)
  target_link_libraries(_native PRIVATE rmlui_visual::web_bridge)
  target_compile_definitions(_native PRIVATE RMLUI_VISUAL_WITH_WEB_BRIDGE=1)
endif()
target_compile_features(_native PRIVATE cxx_std_17)
if(MSVC)
  target_compile_options(_native PRIVATE /utf-8)
endif()
