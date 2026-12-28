# Run on Windows with a local SDK, or pass -DRUNNER=wine from Linux.
cmake_minimum_required(VERSION 3.20)
if(NOT IS_ABSOLUTE "${EDITOR}" OR NOT EXISTS "${EDITOR}" OR NOT IS_ABSOLUTE "${OUT}" OR EXISTS "${OUT}")
  message(FATAL_ERROR "Set EDITOR to an absolute Windows editor path and OUT to a fresh absolute directory")
endif()
foreach(os linux switch)
  set(dir "${OUT}/${os}")
  file(COPY "${CMAKE_CURRENT_LIST_DIR}/fixtures/v1/" DESTINATION "${dir}")
  file(WRITE "${dir}/Assets/quit.zgraph" [=[ZGRAPH 1
name "Quit"
node 1 on_start 0 0 0 0 0 0 0 0 0 "" ""
node 2 quit_game 100 0 0 0 0 0 0 0 0 "" ""
link 1 0 2 0
]=])
  if(os STREQUAL linux)
    set(scene "${dir}/Assets/Scenes/Main.zscene")
    file(READ "${scene}" content)
    string(REPLACE "identity 1 0" "identity 1 0\nscript \"Assets/quit.zgraph\"" content "${content}")
    file(WRITE "${scene}" "${content}")
  endif()
  execute_process(COMMAND ${RUNNER} "${EDITOR}" --build . --release --target ${os} --aot
    WORKING_DIRECTORY "${dir}" TIMEOUT 120 COMMAND_ERROR_IS_FATAL ANY)
  set(game "${dir}/Build/ZephyraDemo")
  if(os STREQUAL linux)
    file(READ "${game}" magic LIMIT 4 HEX)
    if(NOT magic STREQUAL "7f454c46")
      message(FATAL_ERROR "Expected an ELF player")
    endif()
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL Linux)
      file(CHMOD "${game}" PERMISSIONS OWNER_READ OWNER_EXECUTE)
      execute_process(COMMAND "${game}" WORKING_DIRECTORY "${dir}/Build" TIMEOUT 20 COMMAND_ERROR_IS_FATAL ANY)
    endif()
  else()
    execute_process(COMMAND "${CHECK_NRO}" "${game}.nro" "${dir}/Build/generated/romfs"
      COMMAND_ERROR_IS_FATAL ANY)
  endif()
endforeach()
