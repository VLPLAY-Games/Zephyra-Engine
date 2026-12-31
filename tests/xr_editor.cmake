cmake_minimum_required(VERSION 3.20)
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
execute_process(COMMAND ${EMULATOR} "${GENERATOR}" WORKING_DIRECTORY "${WORK}"
  RESULT_VARIABLE generated OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 30)
if(NOT generated STREQUAL "0")
  message(FATAL_ERROR "XR editor fixture generation: ${generated}: ${out}${err}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E env ZEPHYRA_AUTOTEST=xr
  "ZEPHYRA_EDITOR_CONFIG=${WORK}/editor-preferences.txt"
  "ZEPHYRA_SMOKE_SCREENSHOT=${WORK}/editor.png" XR_RUNTIME_JSON=/zephyra-no-runtime.json
  ${EMULATOR} "${EDITOR}" "${WORK}"
  WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 90)
file(WRITE "${WORK}/editor-smoke.log" "${out}\n${err}")
if(NOT result STREQUAL "0" OR NOT "${out}${err}" MATCHES "XR editor smoke passed")
  message(FATAL_ERROR "XR editor fallback/Stop failed: ${result}: ${out}${err}")
endif()
