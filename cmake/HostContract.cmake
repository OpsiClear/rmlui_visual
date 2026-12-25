# Registers a CTest contract gate for a downstream host target using the
# self-contained verifier installed under ${rmlui_visual_RESOURCE_DIR}.
# Note: all commands in this file are lowercase to satisfy CheckCodeStyle.cmake.

function(rmlui_visual_add_contract_test)
  cmake_parse_arguments(arg "NO_RCSS_TOKENS"
    "TARGET;HOST_DIR;STORIES;MESSAGES;WEB_ADAPTER;WEB_BUNDLE;TEST_NAME"
    "MANIFEST;FEATURES"
    ${ARGN})

  find_package(Python3 3.10 QUIET COMPONENTS Interpreter)
  if(NOT Python3_Interpreter_FOUND)
    message(STATUS "Python 3.10+ not found; skipping rmlui_visual contract test")
    return()
  endif()

  if(DEFINED rmlui_visual_RESOURCE_DIR AND EXISTS "${rmlui_visual_RESOURCE_DIR}/tools/verify_host.py")
    set(rv_verifier "${rmlui_visual_RESOURCE_DIR}/tools/verify_host.py")
    set(rv_contract "${rmlui_visual_RESOURCE_DIR}/contract_manifest.json")
  else()
    set(rv_verifier "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/contracts/verify_host.py")
    set(rv_contract "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../specs/contract_manifest.json")
  endif()

  if(NOT EXISTS "${rv_verifier}" OR NOT EXISTS "${rv_contract}")
    message(FATAL_ERROR "rmlui_visual contract verifier not found at ${rv_verifier}")
  endif()

  set(host_dir "${arg_HOST_DIR}")
  if(NOT host_dir)
    if(arg_TARGET)
      get_target_property(host_dir "${arg_TARGET}" SOURCE_DIR)
    else()
      set(host_dir "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
  endif()

  set(test_name "${arg_TEST_NAME}")
  if(NOT test_name)
    if(arg_TARGET)
      set(test_name "${arg_TARGET}_contract")
    else()
      set(test_name "rmlui_visual_host_contract")
    endif()
  endif()

  set(cmd "${Python3_EXECUTABLE}" "${rv_verifier}"
    --host "${host_dir}"
    --contract "${rv_contract}")

  if(arg_TARGET)
    get_target_property(target_sources "${arg_TARGET}" SOURCES)
    get_target_property(target_src_dir "${arg_TARGET}" SOURCE_DIR)
    if(target_sources)
      foreach(src IN LISTS target_sources)
        if(src MATCHES "^\\$<")
          continue()
        endif()
        if(NOT IS_ABSOLUTE "${src}")
          set(src "${target_src_dir}/${src}")
        endif()
        if(EXISTS "${src}")
          list(APPEND cmd --source "${src}")
        endif()
      endforeach()
    endif()
  endif()

  foreach(manifest IN LISTS arg_MANIFEST)
    list(APPEND cmd --manifest "${manifest}")
  endforeach()
  if(arg_STORIES)
    list(APPEND cmd --stories "${arg_STORIES}")
  endif()
  if(arg_MESSAGES)
    list(APPEND cmd --messages "${arg_MESSAGES}")
  endif()
  if(arg_WEB_ADAPTER)
    list(APPEND cmd --web-adapter "${arg_WEB_ADAPTER}")
  endif()
  if(arg_WEB_BUNDLE)
    list(APPEND cmd --web-bundle "${arg_WEB_BUNDLE}")
  endif()
  if(arg_FEATURES)
    list(JOIN arg_FEATURES "," features_csv)
    list(APPEND cmd --features "${features_csv}")
  endif()
  if(arg_NO_RCSS_TOKENS)
    list(APPEND cmd --no-rcss-tokens)
  endif()

  add_test(NAME "${test_name}" COMMAND ${cmd})
  set_tests_properties("${test_name}" PROPERTIES TIMEOUT 60)
endfunction()
