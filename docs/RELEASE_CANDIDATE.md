# Stage 4 engineering builds

These are candidate contracts. The 1.0.0 format freeze, platform certification and redistribution review remain open.

## Candidate data contracts

| Record | Reader and migration contract |
| --- | --- |
| ZPROJECT 1 | Quoted metadata, scene path, window, physics, packaging and save settings. Missing fields inherit project defaults. Reject empty and unknown headers before replacing settings. |
| ZSCENE 1 | Scene, prefab and Actor records share entity and component serialization. Preserve persistent IDs on round trip. |
| ZGRAPH 1 | Nodes, links, variables and inheritance. Reject unknown headers before replacing a graph. Generated C is disposable. |
| ZINPUT and ZPIPELINE | Read versions 1 and 2. Convert legacy bindings to the default context and initialize missing render settings through the existing readers. Explicit save writes version 2. |
| ZPAK 1 and 2 | Binary header with a 32-bit version, 64-bit index offset and 32-bit count. Version 2 supports optional obfuscation. Regenerate from source assets. |
| ZPKE 1 | Optional authenticated envelope around a complete ZPAK archive. Requires package ABI 3; old readers reject the magic. Key handling and temporary storage are documented in [package workflows](CONSOLE_GRAPH_AND_PACKAGE_WORKFLOWS.md#encrypted-packages). |
| ZQUALITY 1 | Transactionally validated runtime quality preset: pipeline, lighting, camera draw distance and LUT reference. Older ZPIPELINE presets remain readable. |
| ZASSETS, ZSCENES, ZOVERRIDES, ZSAVE, ZLOC | Version 1 records. Keep source paths and IDs independent of cache paths. |
| ZANIM, ZANIM3D, ZRETARGET3D, ZCTRL, ZTIMELINE, ZBEHAVIOR, ZAUDIOEVENT | Version 1 authoring records. |
| ZTIMELINE 1 validation | Reject unknown versions, empty files, non-finite numbers, invalid interpolation/track types and capacity overflow. Failed loads preserve the previously loaded Timeline. |
| ZANIM 1 / ZCTRL 1 validation | Reject empty and unknown-version files without replacing loaded assets. Validate sprite grids and frame indices, controller state/parameter references, transitions, conditions and finite values. |
| ZSAVE 1 validation | Failed slot selection preserves the active slot and unsaved values. Unsupported or malformed saves cannot be flushed over following a failed initialization. Missing slots still start empty. |
| ZMAT, ZSHADERGRAPH, ZFONT, zatlas, zskel2d, ZBRUSH, ZSPLINE, ZSCATTER | Version 1 asset records. |
| ZHGT | Read legacy resolution and float grid or version 1 (zero marker, version, resolution, grid). Save version 1 on explicit edit. Reject unknown versions, invalid sizes and non-finite values. |

Run the contracts CTest against [v1 samples](../tests/fixtures/v1). It writes new files only in the build directory. These fixtures cover project defaults, scene identity, input and pipeline migration. Graph round trips and future project/graph rejection are also checked. Expand immutable fixtures to all record families and verify unknown-field retention before 4.9. See [asset pipeline](ASSET_PIPELINE.md) for source formats, sidecars and rebuildable Library data. Recompile clients against the matching C headers. Rebuild archives when changing compiler, target, C++ runtime, feature definitions or ABI.

## Distribution inventory

The contracts test also verifies that future input and render-pipeline versions leave existing settings intact. Input headers with trailing non-whitespace characters are rejected, preserving existing actions.

- Runtime uses Recast/Detour (zlib), stb and minimp3 (embedded notices), plus [HarfBuzz, SheenBidi and libunibreak](../third_party/README.unicode.md). Retain the individual notices alongside Zephyra's Apache 2.0 license.
- Editor adds Dear ImGui (MIT), Roboto (bundled license) and [offline codec dependencies](../third_party/README.assets.md). Assimp is an optional external converter. Review project fonts, imported content and generated example data individually.
- Linux uses X11, GL and dynamically loaded ALSA. Windows uses Win32, WGL, IME and waveOut. SDL2 controller support requires an available SDL2 runtime. Audit shipped compiler runtime DLLs and their notices before publication.
- Switch uses devkitA64, libnx, Mesa EGL/glapi, Nouveau, the compiler runtime, nacptool and elf2nro. Record exact package versions and notices for statically linked libraries and replace or clear the default icon for redistribution. Local builds do not authorize distributing a toolchain.

## Desktop checks

Run `cmake -P tests/native_release.cmake` with Ninja and a GL 3.3 display on Linux or UCRT64 MinGW on Windows. The workflow builds all native test targets, runs their complete CTest suite and rejects skipped tests. Repository-only Python integration tests run separately in Linux validation. Native validation saves `build/release-ci/validation.log` and CTest diagnostics as CI artifacts, including on failure. The workflow also imports a project under a Unicode path, runs the demo for 30 frames and captures the editor. Portable player exports use the bundled native asset utility and SDK. Verify on native Windows with physical input, DPI, IME, clipboard, audio and an exported game before declaring Windows support.

Both Windows modular launchers embed the UTF-8 application manifest. The Windows resource tests verify the editor and player manifests, and the editor smoke check opens a project with Russian and Japanese characters in its path. The interpreted/generated-C comparison uses a CMake harness and supports the configured cross emulator.

## Switch 1 homebrew

With devkitPro and Switch EGL portlibs installed, run from the repository root.

```sh
cmake -S . -B build/nx -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch.cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build build/nx -j3
cmake -S . -B build/host
cmake --build build/host --target check_nro
build/host/check_nro build/nx/zephyra_nx.nro
```

The default demo embeds the compatibility scene. For a game, point ZEPHYRA_ROMFS at a clean staging folder with game.zproject and data.zpak or Assets. For scripts set ZEPHYRA_AOT_DIR to the matching Build/generated folder containing registry.c and generated C files. Set ZEPHYRA_GAME_NAME, ZEPHYRA_GAME_AUTHOR, ZEPHYRA_GAME_VERSION and optionally ZEPHYRA_GAME_ICON (256×256 JPEG). The layout checker expects the default demo.

The player mounts RomFS, saves under sdmc:/switch, requests desktop OpenGL 3.3 core through EGL, uses the libnx controller backend and queues stereo PCM through audout. The system owns the fullscreen surface. Desktop clipboard and window controls are unavailable. Check actual GL entry points and shaders, frame pacing, suspend/resume, save persistence, memory pressure, audio, Joy-Con/Pro hot-plug and HD Rumble on hardware. The NRO layout check cannot establish these results.

### Emulator evidence

Tested with devkitA64 r29.2, GCC 15.2.0, libnx 4.12.0, switch-tools 1.13.1, Mesa 20.1.0 and Nouveau 1.0.1. Configure with `-DZEPHYRA_NX_TRACE=ON` for startup diagnostics in `sdmc:/zephyra-startup.log`. The default build leaves tracing disabled. On the Linux test VM the default Vulkan driver failed to initialize. The following invocation selected software rendering for Eden only.

```sh
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json eden-cli build/nx/zephyra_nx.nro
```

The initial EGL dimensions were zero. Setting and querying the libnx native window fixed the black frame. Eden 0.2.1 displayed the marker against the camera background at 1280×720. A single 22 FPS observation on Lavapipe is not a hardware benchmark. The guest opened a 48 kHz audio device and logged 60 swap calls. Audible playback, controllers, vibration, suspend and device performance remain unverified. The emulator emitted invalid-instruction diagnostics in its Maxwell shader decoder despite the visible frame.

## Desktop player packages

The Native Release workflow produces a host editor and a separate player package for each desktop platform. Extract the entire editor archive first. Extract the opposite platform's player archive beside the editor so that its manifest lives at `sdk/windows/player.manifest` or `sdk/linux/player.manifest`. On Linux, restore executable permissions on the editor, native player and asset tool if the archive format discarded them. For a Linux game copied through Windows, restore executable permissions on the game after transfer.

Select the Beta target under Build Game, choose Release with all assets, then Verify Toolchain and Build. The equivalent CLI invocation is `zephyra_editor --build path/to/project --release --target windows` or `--target linux`. Build and Run is restricted to native games. Export uses the interpreted graph player and supports both loose assets and data.zpak. Cross-AOT and Switch packaging require the optional target kits below.

The editor embeds SHA-256 digests of its own native player and asset utility. An opposite-platform manifest binds the target player to the platform, architecture, engine version, profile and checksum. This detects accidental file damage. The manifest is part of the package and cannot establish publisher identity. Install packages only from trusted releases.

## Starter pack installation

In Zephyra Hub, select an existing project in **Library**, select the corresponding installed engine and open **Assets**. Choose **Install into project** or **Install local ZIP** with the [starter-0.1.0.zip](https://github.com/VLPLAY-Games/zephyra-assets/releases/download/starter-0.1.0/starter-0.1.0.zip) path. The offline CLI equivalent is `zephyra_editor --install-starter PROJECT ARCHIVE`. The editor verifies this specific archive against a pinned digest, stages files under Assets and renames the completed folder to Assets/Starter. Existing installations are preserved.

Linux builds need libcurl development headers and a shared libcurl runtime. Verification uses libcrypto.so.3 on Linux and BCrypt on Windows. The Windows downloader uses WinHTTP.

Choose **Engines & Plugins** in Hub, select the matching plugin and click **Install plugins for selected engine**. The headless equivalent is `zephyra_editor --install-player windows /path/to/sdk/windows` or the corresponding Linux target. Reinstallation preserves the previous folder under sdk for desktop players.

## Console and Scene inspection

Use `stat fps`, `stat render` and `stat memory` to toggle individual counters, `stat all` to enable them and `stat off` to hide them. These settings last for the session. `stats` prints a snapshot. `clear` removes output and keeps command history. In the editor, use arrows and Tab to select a suggestion, or click it and press Enter. In Debug games, close the console to see the overlay.

Mesh submission counts include repeated depth and shadow passes. The Scene Triangles mode colors individual meshes by index count after visibility selection. Green means under 1,000 triangles, amber means 1,000–9,999 and red means at least 10,000. This view disables static batching to preserve object boundaries. Unlit and Normals are preview modes and leave project settings intact.

## Local Hub catalog

Use a fresh absolute output directory. The sibling Hub repository builds independently. The following example uses local Linux and MinGW build trees, a devkitPro installation and an installed Linux Hub folder.

```sh
cmake -DHOST_OS=linux -DDEVKITPRO="$DEVKITPRO" -DPLAYER="$PWD/build/nx/zephyra_nx.elf" \
  -DDEST="$PWD/build/switch-local" -P cmake/SwitchPlayer.cmake
cmake -DBUILD_linux="$PWD/build" -DBUILD_windows="$PWD/build/win4" \
  -DSWITCH_linux="$PWD/build/switch-local/sdk/switch" -DHUB_linux="$PWD/build/hub-local" \
  -DOUT="$PWD/build/local-catalog" -P cmake/LocalCatalog.cmake
```

Open the resulting index in Hub. Use trusted catalogs only. The local package test accepts the index as an argument, installs into a temporary directory, then exports the demo for each installed target. Keep the package ZIP files beside the index.

For Linux-host AOT, run `cmake/AotKit.cmake` with absolute `SDK` (a fresh target package directory containing player.manifest), `BUILD` (matching target build) and `PREFIX` (toolchain root). The supported layouts are `TARGET_OS=windows` with Ubuntu MinGW GCC 13-posix under the extracted usr directory, and `TARGET_OS=switch` with devkitA64 GCC 15.2.0 under DEVKITPRO. Pass the resulting Windows package directory as `KIT_windows` or the Switch package directory as `SWITCH_linux` during local catalog assembly. The editor validates the installed compiler, linker, headers and libraries before `--build PROJECT --release --target windows --aot` or `--target switch --aot`. These kits are for local verification. Compiler and system library redistribution review is pending.

### Windows-host Switch packaging

Use MinGW GCC and a local checkout of [switch-tools](https://github.com/switchbrew/switch-tools) at `22756068dd0ed6ff9734c59cb4f99ebd3f62555b`. The build uses the same ARM64 Release player as the Linux plugin. It builds native Windows tools for metadata and RomFS packaging.

```sh
cmake -DSOURCE="$PWD/build/nx-win-src" -DDEST="$PWD/build/nx-win" \
  -DPLAYER="$PWD/build/nx/zephyra_nx.elf" -P cmake/WindowsSwitchKit.cmake
```

Pass `-DSWITCH_windows="$PWD/build/nx-win/sdk/switch"` and `-DHUB_windows="/absolute/path/to/installed/windows-hub"` to LocalCatalog. Build the demo with the Windows editor using `--build demo --release --target switch`. Repeat after changing the packing mode. On the host run `build/check_nro demo/Build/ZephyraDemo.nro demo/Build/generated/romfs` to compare embedded content against the exported settings and data. Omit the second argument only for the CMake fixture. The editor writes normalized project settings. Windows-host compilation of user graphs into the Switch player still needs a separate compiler kit.


## Switch 1 hardware checklist

1. Use an existing homebrew-capable Switch 1 environment. Copy the test NRO into its own folder under `sdmc:/switch/` and retain the adjacent notices. Back up existing save files first.
2. Launch in full application mode. For the compatibility demo, look for the blue marker and check for flicker, freezes and unexpected exits. Record the model, OS version, launch mode and package version.
3. Test handheld and docked display, sleep and resume, then exit and relaunch. Record any black screen or hang and the last visible frame. With a tracing build, include `sdmc:/zephyra-startup.log`.
4. Use a project with mapped actions, rumble events, audio and save/load for those checks. The marker fixture alone cannot verify them. Disconnect and reconnect Joy-Con and a Pro Controller during play. Record button, axis, vibration, sound and save persistence results separately.
5. Measure frame time and memory on a representative level. Record session length, frame drops and any emulator-only differences.

## Linux frame measurements

Run these commands from the repository root with an OpenGL display. The optional Linux target uses the standalone player entry point and the empty script registry. Only this test executable wraps the window swap to measure successive frame intervals. Each scene starts in a fresh process and uses 10 warm-up frames and 60 measured frames. VSync and the game frame cap are disabled.

```sh
cmake --build build --target frame_probe -j3
LP_NUM_THREADS=2 MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 nice -n 15 tests/frame_probe.sh
```

One local RelWithDebInfo run used the virtual SVGA3D LLVM renderer at 1280×720. RSS is the process high-water mark. This environment does not expose dedicated VRAM counters. These short measurements characterize this virtual machine only.

| Scene | FPS | Mean frame, ms | p95, ms | Peak RSS, KiB |
| --- | ---: | ---: | ---: | ---: |
| 2D camera | 681.29 | 1.468 | 6.792 | 91,568 |
| Sprite demo | 74.67 | 13.392 | 16.424 | 94,252 |
| 3D camera | 111.20 | 8.993 | 17.703 | 104,988 |
| Instanced forest | 27.06 | 36.961 | 45.549 | 158,732 |

The empty cases retain their respective camera and render settings. The sprite and forest cases use the repository examples directly. For a physical GPU comparison, record the driver, resolution, frame cap, render settings and available memory counters alongside a longer trace.

### Windows-host C11 cross-compilation

Build the target Release player and static engine from the same revision.
On Linux, prepare a fresh Windows-host SDK containing the appropriate
player.manifest. Use the Windows x86_64 Zig 0.13.0 distribution
(archive SHA-256 `d859994725ef9402381e557c60bb57497215682e355204d754ee3df75ee3c158`).
The kit generator pins the executable digest. It expects the Ubuntu x86_64
GCC/glibc library layout for Linux and devkitA64 15.2.0 for Switch.

```sh
cmake -DTARGET_OS=linux -DSDK="$LINUX_SDK" -DBUILD="$LINUX_BUILD" \
  -DZIG="$ZIG_WINDOWS" -P cmake/WindowsAotKit.cmake
cmake -DTARGET_OS=switch -DSDK="$SWITCH_SDK" -DBUILD="$NX_BUILD" \
  -DZIG="$ZIG_WINDOWS" -DDEVKITPRO="$DEVKITPRO" -P cmake/WindowsAotKit.cmake
```

Use absolute paths. Pass KIT_linux and SWITCH_windows to LocalCatalog.cmake.
Use only locally generated trusted packages pending redistribution review.
The Linux executable needs the system libraries from the build host or
compatible versions. Restore its executable bit after copying from Windows.

Run the integration test from Linux with the installed Windows editor, Wine,
an OpenGL display and the host check_nro executable.

```sh
cmake -DEDITOR="$EDITOR_EXE" -DRUNNER=wine -DCHECK_NRO="$PWD/build/check_nro" \
  -DOUT="$PWD/build/fresh-cross-check" -P tests/windows_aot.cmake
```

The Linux graph exits on start. The Switch scene keeps the marker visible
for the emulator comparison. The local Eden 0.2.1 Lavapipe run matched the
devkitA64 control at 320 × 180. Both runs logged Maxwell shader decoder
diagnostics. Native Windows and physical Switch validation remain open.

### Project catalog installation

The editor uses the bundled index until **Refresh online** loads the shared
catalog. Search includes package IDs, descriptions, contents, categories,
license and targets. Use **Compatible only** to hide packages with an
unsupported host, engine mismatch or missing dependencies. Install required
packages first. Data plugins use Plugins and asset packs use Assets. Build
toolchains remain in Hub.

Each new installation stages a hidden .zpackage receipt together with the
content. Its first line is ZPACKAGE 1 and the second is the verified archive
SHA-256. It records the installed revision without tracking subsequent local
edits. A folder without a matching receipt remains protected from replacement.
The editor requests asset import and reindexing after successful installation.

### Codec notices

The editor, native Hub and exported games include licenses/Codecs.txt.
Player packages include third_party/stb/Codecs.txt. CMake compares the
shared terms in four stb files and extracts the minimp3 dedication.
Use a fresh staging directory to avoid retaining old source files.
The local test removed 211,485 compressed payload bytes from the Linux
Hub archive's codec notices. This check does not cover compiler runtimes,
system libraries or platform SDK redistribution.
