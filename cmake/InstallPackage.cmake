include(CMakePackageConfigHelpers)

set(rmlui_visual_config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/rmlui_visual")
set(rmlui_visual_resource_dir "${CMAKE_INSTALL_DATADIR}/rmlui_visual")

function(rmlui_visual_install_target component)
  install(TARGETS rmlui_visual_${component} EXPORT rmlui_visual_${component}_targets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
  install(EXPORT rmlui_visual_${component}_targets NAMESPACE rmlui_visual::
    FILE rmlui_visual-${component}-targets.cmake DESTINATION "${rmlui_visual_config_dir}")
endfunction()

rmlui_visual_install_target(model)
install(DIRECTORY core/model/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
rmlui_visual_install_target(jobs)
install(DIRECTORY core/jobs/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
rmlui_visual_install_target(operators)
install(DIRECTORY core/operators/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
  PATTERN "detail" EXCLUDE)
rmlui_visual_install_target(animation)
install(DIRECTORY core/animation/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
rmlui_visual_install_target(scene_model)
install(DIRECTORY core/scene_model/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
rmlui_visual_install_target(inspector_model)
install(DIRECTORY core/inspector_model/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
rmlui_visual_install_target(timeline_model)
install(DIRECTORY core/timeline_model/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
rmlui_visual_install_target(node_graph_model)
install(DIRECTORY core/node_graph_model/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(FILES README.md AGENTS.md CLAUDE.md docs/USING_THE_UI_FRAMEWORK.md docs/NATIVE_UI_INTEGRATION.md
  specs/feature_ownership.json
  DESTINATION "${rmlui_visual_resource_dir}")
install(FILES docs/USING_THE_UI_FRAMEWORK.md docs/NATIVE_UI_INTEGRATION.md
  DESTINATION "${rmlui_visual_resource_dir}/docs")
install(DIRECTORY docs/reference DESTINATION "${rmlui_visual_resource_dir}/docs")
install(FILES specs/feature_ownership.json specs/contract_manifest.json
  DESTINATION "${rmlui_visual_resource_dir}/specs")
install(FILES specs/contract_manifest.json DESTINATION "${rmlui_visual_resource_dir}")
install(DIRECTORY specs/schemas DESTINATION "${rmlui_visual_resource_dir}"
  FILES_MATCHING PATTERN "*.schema.json")
install(DIRECTORY specs/schemas DESTINATION "${rmlui_visual_resource_dir}/specs"
  FILES_MATCHING PATTERN "*.schema.json")
install(FILES tools/contracts/verify_host.py DESTINATION "${rmlui_visual_resource_dir}/tools")
install(FILES cmake/HostContract.cmake DESTINATION "${rmlui_visual_config_dir}")
install(FILES web/sdk/package.json web/sdk/index.d.ts web/sdk.mjs
  DESTINATION "${rmlui_visual_resource_dir}/web")
install(DIRECTORY examples/web_starter DESTINATION "${rmlui_visual_resource_dir}/examples")
install(FILES third_party/material-symbols/codepoints.txt
  DESTINATION "${rmlui_visual_resource_dir}/third_party/material-symbols")

if(RMLUI_VISUAL_BUILD_WORKBENCH OR RMLUI_VISUAL_BUILD_WEB_BRIDGE)
  rmlui_visual_install_target(extensions)
  install(DIRECTORY core/extensions/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    PATTERN "detail" EXCLUDE)
  rmlui_visual_install_target(project)
  install(DIRECTORY core/project/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
  if(RMLUI_VISUAL_BUILD_WEB_BRIDGE)
    rmlui_visual_install_target(web_bridge)
    install(DIRECTORY core/web_bridge/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    install(FILES examples/hybrid_starter/CMakeLists.txt examples/hybrid_starter/ui_config.json
      DESTINATION "${rmlui_visual_resource_dir}/examples/hybrid_starter")
    install(FILES examples/hybrid_starter/src/main.cpp
      DESTINATION "${rmlui_visual_resource_dir}/examples/hybrid_starter/src")
  endif()
  rmlui_visual_install_target(session)
  install(DIRECTORY core/session/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
  install(FILES cmake/AgentLocation.cmake core/session/src/agent_location.cpp DESTINATION "${rmlui_visual_config_dir}")
  install(DIRECTORY core/session/agent DESTINATION "${rmlui_visual_resource_dir}"
    FILES_MATCHING PATTERN "*.mjs" PATTERN "package*.json"
    PATTERN "*.test.mjs" EXCLUDE PATTERN "node_modules" EXCLUDE)
endif()

if(RMLUI_VISUAL_BUILD_WORKBENCH)
  rmlui_visual_install_target(workbench)
  install(DIRECTORY core/workbench/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    PATTERN "detail" EXCLUDE)
  rmlui_visual_install_target(canvas)
  install(DIRECTORY core/canvas/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
  rmlui_visual_install_target(node_graph)
  install(DIRECTORY core/node_graph/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
  if(RMLUI_VISUAL_BUILD_DAWN)
    rmlui_visual_install_target(gpu_dawn)
    install(DIRECTORY core/gpu_dawn/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
  endif()
  if(RMLUI_VISUAL_BUILD_MODULES)
    rmlui_visual_install_target(module)
    install(DIRECTORY core/module/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    rmlui_visual_install_target(scene)
    install(DIRECTORY modules/scene/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    rmlui_visual_install_target(inspector)
    install(DIRECTORY modules/inspector/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    rmlui_visual_install_target(timeline)
    install(DIRECTORY modules/timeline/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    if(RMLUI_VISUAL_BUILD_DAWN)
      rmlui_visual_install_target(viewport)
      install(DIRECTORY modules/viewport/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
      rmlui_visual_install_target(viewport2d)
      install(DIRECTORY modules/viewport2d/include/rmlui_visual DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    endif()
  endif()
  set(notes_dir "${rmlui_visual_resource_dir}/examples/notes")
  install(FILES examples/notes/CMakeLists.txt examples/notes/notes.cpp
    examples/notes/accessibility_check.cpp examples/notes/draft_index.c DESTINATION "${notes_dir}")
  install(DIRECTORY examples/notes/extensions DESTINATION "${notes_dir}"
    FILES_MATCHING PATTERN "*.rvis.json")
  set(starter_dir "${rmlui_visual_resource_dir}/examples/native_starter")
  install(FILES examples/native_starter/CMakeLists.txt examples/native_starter/manifest.json
    DESTINATION "${starter_dir}")
  install(FILES examples/native_starter/src/main.cpp DESTINATION "${starter_dir}/src")
  install(FILES examples/notes/resources/IBMPlexSans-Regular.ttf
    examples/notes/resources/IBMPlexSans-Semibold.ttf
    examples/notes/resources/IBMPlexSans-OFL.txt
    DESTINATION "${rmlui_visual_resource_dir}/fonts")
  set(bundled_pc_files "")
  if(rmlui_visual_bundled_glfw)
    list(APPEND bundled_pc_files glfw3.pc)
  endif()
  if(rmlui_visual_bundled_freetype)
    list(APPEND bundled_pc_files freetype2.pc)
  endif()
  if(bundled_pc_files)
    configure_file(cmake/RelocateDependencyMetadata.cmake.in
      "${CMAKE_CURRENT_BINARY_DIR}/RelocateDependencyMetadata.cmake" @ONLY)
    install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/RelocateDependencyMetadata.cmake")
  endif()
endif()

configure_package_config_file(cmake/rmlui_visual-config.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/rmlui_visual-config.cmake"
  INSTALL_DESTINATION "${rmlui_visual_config_dir}"
  PATH_VARS rmlui_visual_resource_dir CMAKE_INSTALL_LIBDIR rmlui_visual_rmlui_config_dir)
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/rmlui_visual-config-version.cmake"
  COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/rmlui_visual-config.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/rmlui_visual-config-version.cmake"
  DESTINATION "${rmlui_visual_config_dir}")
