find_package(Threads REQUIRED)

add_library(rmlui_visual_jobs STATIC src/jobs.cpp)
add_library(rmlui_visual::jobs ALIAS rmlui_visual_jobs)
set_target_properties(rmlui_visual_jobs PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME jobs)
target_compile_features(rmlui_visual_jobs PUBLIC cxx_std_17)
target_include_directories(rmlui_visual_jobs PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(rmlui_visual_jobs PUBLIC Threads::Threads)
