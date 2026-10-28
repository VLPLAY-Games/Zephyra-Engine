cmake_minimum_required(VERSION 3.16)
project(Zephyra VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(ZEPHYRA_BUILD_EDITOR "Build the Zephyra Editor" ON)

add_subdirectory(engine)
if(ZEPHYRA_BUILD_EDITOR)
  add_subdirectory(editor)
endif()

enable_testing()
add_executable(physics_test tests/physics_test.c)
target_link_libraries(physics_test PRIVATE zephyra)
add_test(NAME physics COMMAND physics_test)
add_test(NAME scripts COMMAND ${CMAKE_SOURCE_DIR}/tests/run_script_test.sh $<TARGET_FILE:zephyra> ${CMAKE_BINARY_DIR}/script_test_work)
