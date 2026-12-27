# Build the Windows packaging tools from a local switchbrew/switch-tools checkout.
cmake_minimum_required(VERSION 3.20)
foreach(input SOURCE DEST PLAYER)
  if(NOT IS_ABSOLUTE "${${input}}")
    message(FATAL_ERROR "Expected absolute ${input}")
  endif()
endforeach()
find_program(CC NAMES x86_64-w64-mingw32-gcc-posix x86_64-w64-mingw32-gcc REQUIRED)
set(DEVKITPRO "${DEST}/tools-stage")
set(bin "${DEVKITPRO}/tools/bin")
file(MAKE_DIRECTORY "${bin}" "${DEVKITPRO}/licenses/switch-tools")
configure_file("${SOURCE}/COPYING" "${DEVKITPRO}/licenses/switch-tools/COPYING" COPYONLY)
# elf2nro includes the NSO compression header but calls no LZ4 functions.
file(READ "${SOURCE}/src/elf2nro.c" code)
string(REPLACE "#include <lz4.h>" "/* Zephyra Windows build: unused lz4 include removed. */" code "${code}")
file(WRITE "${DEVKITPRO}/elf2nro.c" "${code}")
set(flags -std=gnu99 -D__USE_MINGW_ANSI_STDIO=1 -D_WIN32_WINNT=0x0600 -O2 -static -s)
execute_process(COMMAND "${CC}" ${flags} "${SOURCE}/src/nacptool.c" -o "${bin}/nacptool.exe"
                COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CC}" ${flags} "-I${SOURCE}/src" "${DEVKITPRO}/elf2nro.c"
                "${SOURCE}/src/romfs.c" "${SOURCE}/src/filepath.c" -o "${bin}/elf2nro.exe"
                COMMAND_ERROR_IS_FATAL ANY)
set(HOST_OS windows)
include("${CMAKE_CURRENT_LIST_DIR}/SwitchPlayer.cmake")
