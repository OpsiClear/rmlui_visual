file(MAKE_DIRECTORY "${TEST_DIR}/Café 雪")
set(font "${TEST_DIR}/Café 雪/font.ttf")
file(COPY_FILE "${SOURCE_DIR}/examples/notes/resources/IBMPlexSans-Regular.ttf" "${font}")
execute_process(COMMAND "${STUDIO}" "${font}" --check
  WORKING_DIRECTORY "${SOURCE_DIR}"
  RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status STREQUAL "0")
  message(FATAL_ERROR "Studio with a Unicode font path failed (${status}):\n${output}${error}")
endif()
message(STATUS "Studio accepted a Unicode font path")
