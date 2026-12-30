# C11 public API; isolated C++ Recast/Detour implementation.
enable_language(CXX)
set(CMAKE_CXX_STANDARD 17)
file(GLOB RECAST_SOURCES CONFIGURE_DEPENDS
  ../third_party/recast/Recast/Source/*.cpp
  ../third_party/recast/Detour/Source/*.cpp
  ../third_party/recast/DetourCrowd/Source/*.cpp)
set(render_2d src/lighting.c src/render2d.c)
set(render_3d src/render3d.c)
set(render_sources ${render_2d} ${render_3d})
if(DEFINED ZEPHYRA_GAME_RENDERERS)
  if(NOT ZEPHYRA_GAME_RENDERERS MATCHES "^(2D|3D|Mixed)$")
    message(FATAL_ERROR "Expected 2D, 3D or Mixed for ZEPHYRA_GAME_RENDERERS")
  endif()
  set(render_sources "")
endif()
add_library(zephyra STATIC
  src/interface_language.c
  src/core.c
  src/package_protection.c
  ../third_party/monocypher/monocypher.c
  src/function.c
  src/composite.cpp
  src/data_type.cpp
  src/value.c
  src/diagnostics.cpp
  src/commands.cpp
  src/script_values.c
  src/assets.c
  src/gl.c
  src/platform_common.c
  src/input.c
  src/input_devices.c
  src/input_libnx.c
  src/platform_x11.c
  src/physics.c
  src/graph.c
  src/graph_inheritance.cpp
  src/script.c
  src/runtime_settings.cpp
  src/audio_event.c
  src/audio.c
  src/audio_settings.c
  src/audio_mp3.c
  src/audio_alsa.c
  src/audio_win32.c
  src/animation.c
  src/animation_tools.cpp
  src/animation3d.c
  src/animation3d_asset.c
  src/ui.c
  src/tilemap.c
  src/particles.c
  src/timeline.c
  ${render_sources}
  src/mesh.c
  src/nav_poly.cpp
  src/ai_runtime.c
  src/ai.c
  ${RECAST_SOURCES}
  src/nav.c
  src/gltf.c
  src/level_tools.cpp
  src/terrain.c
  src/physics3d.c
  src/render_graph.c
  src/forward_plus.c
  src/lighting3d.c
  src/lighting3d_bake.c
  src/material.c
  src/render_pipeline.c
  src/scene_opt.c
  src/texture_stream.c
  src/post3d.c
  src/profiler.cpp
  src/pathfinding.c
  src/localization.c
  src/postfx.c
  src/save.c
  src/project.c
  src/platform_win32.c
  src/sprite2d.c
  src/skeleton2d.c
  src/renderer.c
  src/scene_stream.cpp
  src/scene.c
  src/scene_mount.c
  src/prefab.c
  src/actor.cpp)

target_include_directories(zephyra PUBLIC include)
if(ZEPHYRA_BUILD_EDITOR)
  target_compile_definitions(zephyra PUBLIC ZEPHYRA_EDITOR_DIAGNOSTICS)
endif()
target_include_directories(zephyra PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/stb)

if(MSVC)
  target_compile_options(zephyra PRIVATE /W4)
else()
  target_compile_options(zephyra PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

if(NINTENDO_SWITCH)
  target_sources(zephyra PRIVATE src/platform_switch.c src/audio_switch.c)
  find_path(NX_EGL_INCLUDE EGL/egl.h REQUIRED)
  set_source_files_properties(src/platform_switch.c PROPERTIES COMPILE_DEFINITIONS EGL_NO_X11 INCLUDE_DIRECTORIES "${NX_EGL_INCLUDE}")
  set_property(TARGET zephyra PROPERTY C_EXTENSIONS ON)
  target_link_libraries(zephyra PUBLIC EGL glapi drm_nouveau nx)
elseif(WIN32)
  target_link_libraries(zephyra PUBLIC opengl32 gdi32 user32 winmm imm32)
else()
  target_compile_definitions(zephyra PRIVATE _GNU_SOURCE)
  find_package(Threads REQUIRED)
  find_package(X11 REQUIRED)
  find_package(OpenGL REQUIRED)
  target_link_libraries(zephyra PUBLIC X11::X11 OpenGL::GL m ${CMAKE_DL_LIBS} Threads::Threads)
endif()

target_include_directories(zephyra PRIVATE ../third_party/recast/Recast/Include ../third_party/recast/Detour/Include ../third_party/recast/DetourCrowd/Include)

# Pinned Unicode implementations, built into libzephyra for exported games.
file(GLOB UNIBREAK_SOURCES ../third_party/unibreak/*.c)
list(FILTER UNIBREAK_SOURCES EXCLUDE REGEX "/tests.c$")
# These generated tables are included directly by their consumers.
list(FILTER UNIBREAK_SOURCES EXCLUDE REGEX "/(eastasianwidth|emoji|graphemebreak|indicconjunctbreak|wordbreak)data[.]c$")
target_sources(zephyra PRIVATE src/ui_runtime.c src/text.c ../third_party/harfbuzz/src/harfbuzz.cc
  ../third_party/sheenbidi/Source/SheenBidi.c ${UNIBREAK_SOURCES})
target_include_directories(zephyra PRIVATE ../third_party/harfbuzz/src
  ../third_party/sheenbidi/Headers ../third_party/unibreak)
set_source_files_properties(../third_party/harfbuzz/src/harfbuzz.cc PROPERTIES
  COMPILE_DEFINITIONS "HB_NO_SUBSET;HB_NO_MT;HB_NO_MMAP;HB_NO_OPEN;HB_NO_SETLOCALE;HB_NO_GETENV")
# HarfBuzz keeps debug information in Debug. Other configurations omit only
# its debug sections; optimization and feature flags are unchanged.
if(NOT MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set_property(SOURCE ../third_party/harfbuzz/src/harfbuzz.cc APPEND PROPERTY COMPILE_OPTIONS "$<$<CONFIG:Debug>:-g>" "$<$<NOT:$<CONFIG:Debug>>:-g0>")
endif()
if(MINGW)
  # The Debug unity object exceeds standard COFF's section limit.
  set_property(SOURCE ../third_party/harfbuzz/src/harfbuzz.cc APPEND PROPERTY COMPILE_OPTIONS -Wa,-mbig-obj)
endif()
set_source_files_properties(../third_party/sheenbidi/Source/SheenBidi.c PROPERTIES COMPILE_DEFINITIONS SB_CONFIG_UNITY)

if(ZEPHYRA_DESKTOP_MODULES AND NOT NINTENDO_SWITCH)
  include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/RuntimeModules.cmake")
endif()

# Generated games use separate static renderer archives. The SDK and editor
# keep their single archive for toolchain and legacy packaging compatibility.
if(DEFINED ZEPHYRA_GAME_RENDERERS)
  foreach(dimension 2d 3d)
    string(TOUPPER "${dimension}" profile)
    if(ZEPHYRA_GAME_RENDERERS STREQUAL "Mixed" OR ZEPHYRA_GAME_RENDERERS STREQUAL profile)
      add_library(zephyra_${dimension} STATIC ${render_${dimension}})
      target_link_libraries(zephyra_${dimension} PRIVATE zephyra)
      target_include_directories(zephyra_${dimension} PRIVATE ../third_party/stb)
      target_link_libraries(zephyra PUBLIC zephyra_${dimension})
    else()
      target_compile_definitions(zephyra INTERFACE ZEPHYRA_NO_${profile}_RENDERER)
      set_property(SOURCE src/commands.cpp src/postfx.c APPEND PROPERTY COMPILE_DEFINITIONS ZEPHYRA_NO_${profile}_RENDERER)
    endif()
  endforeach()
endif()

target_include_directories(zephyra PRIVATE ../third_party)
