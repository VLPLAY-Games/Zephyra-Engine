# Zephyra Editor: C++17 UI layer (Dear ImGui, docking) on top of the C engine core.
set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui)

add_library(imgui STATIC
  ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp
  ${IMGUI_DIR}/imgui.cpp
  ${IMGUI_DIR}/imgui_demo.cpp
  ${IMGUI_DIR}/imgui_draw.cpp
  ${IMGUI_DIR}/imgui_tables.cpp
  ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
if(UNIX)
  target_link_libraries(imgui PUBLIC ${CMAKE_DL_LIBS})
endif()

add_executable(zephyra_editor
  src/main.cpp
  src/save_review.cpp
  src/save_selection.cpp
  src/asset_import.cpp
  src/panel_level_tools.cpp
  src/panel_scenes.cpp
  src/editor_history.cpp
  src/editor.cpp
  src/build.cpp
  src/hub.cpp
  src/panel_graph.cpp
  src/panel_material.cpp
  src/panel_authoring.cpp
  src/auxiliary_workspace.cpp
  src/actor_editor.cpp
  src/panel_animation.cpp
  src/panel_controller.cpp
  src/panel_profiler.cpp
  src/panel_viewport3d.cpp
  src/panel_timeline.cpp
  src/panel_settings.cpp
  src/editor_preferences.cpp
  src/interface_language.cpp
  src/platform_imgui.cpp
  src/theme.cpp
  src/icons.cpp
  src/panel_hierarchy.cpp
  src/panel_inspector.cpp
  src/panel_viewport.cpp
  src/asset_document.cpp
  src/asset_properties.cpp
  src/content_preview.cpp
  src/panel_content.cpp
  src/panel_console.cpp)
find_package(Threads REQUIRED)
target_link_libraries(zephyra_editor PRIVATE zephyra imgui Threads::Threads)
target_compile_definitions(zephyra_editor PRIVATE Z_LOG_ORIGIN="editor")
target_compile_definitions(zephyra_editor PRIVATE ZEPHYRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}" ZEPHYRA_CMAKE="${CMAKE_COMMAND}")
target_include_directories(zephyra_editor PRIVATE src ${CMAKE_SOURCE_DIR}/third_party ${CMAKE_SOURCE_DIR}/third_party/stb)
if(WIN32)
  target_link_libraries(zephyra_editor PRIVATE ole32 shell32 uuid)
  set_target_properties(zephyra_editor PROPERTIES WIN32_EXECUTABLE ON)
endif()
if(MSVC)
  target_compile_options(zephyra_editor PRIVATE /W4)
  target_link_options(zephyra_editor PRIVATE /ENTRY:mainCRTStartup)
else()
  target_compile_options(zephyra_editor PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# Ship editor assets (fonts, ...) next to the executable.
add_custom_command(TARGET zephyra_editor POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:zephyra_editor>/assets)

# Copy only native tools. Older build trees may still contain legacy scripts.
add_custom_command(TARGET zephyra_editor POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:zephyra_assets> $<TARGET_FILE_DIR:zephyra_editor>)

include("${CMAKE_SOURCE_DIR}/cmake/CodecNotices.cmake")
file(GLOB codec_inputs CONFIGURE_DEPENDS "${codec_dir}/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${codec_inputs})
configure_file(src/codec_notices.h.in "${CMAKE_CURRENT_BINARY_DIR}/codec_notices.h" @ONLY NEWLINE_STYLE UNIX)
target_include_directories(zephyra_editor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

# Pin portable SDK components to the binaries built alongside this editor.
set(native_hashes "${CMAKE_CURRENT_BINARY_DIR}/sdk/$<CONFIG>/native_hashes.h")
add_custom_command(OUTPUT "${native_hashes}"
  COMMAND ${CMAKE_COMMAND} "-DPLAYER=$<TARGET_FILE:zephyra_player>"
    "-DASSETS=$<TARGET_FILE:zephyra_assets>" "-DOUTPUT=${native_hashes}"
    -P "${CMAKE_SOURCE_DIR}/cmake/NativeHashes.cmake"
  DEPENDS zephyra_player zephyra_assets "${CMAKE_SOURCE_DIR}/cmake/NativeHashes.cmake"
  VERBATIM)
target_sources(zephyra_editor PRIVATE "${native_hashes}")
target_include_directories(zephyra_editor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/sdk/$<CONFIG>")
if(WIN32)
  target_link_libraries(zephyra_editor PRIVATE bcrypt)
endif()

target_sources(zephyra_editor PRIVATE src/store.cpp src/starter.cpp src/player_plugins.cpp)
if(WIN32)
  target_link_libraries(zephyra_editor PRIVATE winhttp)
else()
  find_package(CURL REQUIRED)
  target_link_libraries(zephyra_editor PRIVATE CURL::libcurl)
endif()
if(WIN32)
  target_sources(zephyra_editor PRIVATE icon.rc)
  target_include_directories(zephyra_editor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  set_property(SOURCE icon.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/zephyra.ico")
else()
  set(ZEPHYRA_INSTALL_ROOT "${CMAKE_CURRENT_BINARY_DIR}")
  configure_file(zephyra.desktop.in zephyra.desktop @ONLY)
endif()
# Refresh the staged window icon when only artwork changed.
set_property(TARGET zephyra_editor APPEND PROPERTY LINK_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/zephyra-128.png")

add_executable(store_install_test ../tests/store_install.cpp src/starter.cpp)
target_include_directories(store_install_test PRIVATE src)
target_link_libraries(store_install_test PRIVATE zephyra)
if(WIN32)
  target_link_libraries(store_install_test PRIVATE bcrypt winhttp)
else()
  target_link_libraries(store_install_test PRIVATE CURL::libcurl)
endif()

add_executable(player_profiles_test ../tests/player_profiles_test.cpp src/player_plugins.cpp src/interface_language.cpp)
target_include_directories(player_profiles_test PRIVATE src)
target_link_libraries(player_profiles_test PRIVATE zephyra imgui)
if(WIN32)
  target_link_libraries(player_profiles_test PRIVATE bcrypt)
endif()
if(MSVC)
  target_compile_options(player_profiles_test PRIVATE /UNDEBUG)
else()
  target_compile_options(player_profiles_test PRIVATE -UNDEBUG)
endif()
