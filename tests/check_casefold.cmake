# Run with -DINPUT=/path/to/CaseFolding.txt -DGENERATOR=/path/to/generate_casefold
# Source: https://raw.githubusercontent.com/unicode-org/icu/release-72-1/icu4c/source/data/unidata/CaseFolding.txt
cmake_minimum_required(VERSION 3.20)
file(SHA256 "${INPUT}" digest)
if(NOT digest STREQUAL "cdd49e55eae3bbf1f0a3f6580c974a0263cb86a6a08daa10fbf705b4808a56f7")
  message(FATAL_ERROR "Expected the Unicode 15.0.0 reference file from ICU 72.1")
endif()
execute_process(COMMAND "${GENERATOR}" "${INPUT}" OUTPUT_VARIABLE actual COMMAND_ERROR_IS_FATAL ANY)
file(READ "${CMAKE_CURRENT_LIST_DIR}/../editor/src/content_casefold.inc" expected)
if(NOT actual STREQUAL expected)
  message(FATAL_ERROR "Editor search data differs from Unicode 15.0.0")
endif()
