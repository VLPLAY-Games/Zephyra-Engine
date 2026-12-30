# Desktop modules

Desktop Linux/MinGW editor configurations enable modules by default. Configure
with `-DZEPHYRA_DESKTOP_MODULES=OFF` for the static tools only, or build the
`ZephyraEditor` and `ZephyraPlayer` targets. This desktop profile
keeps the existing static exporters and produces an additional `modules/`
directory. The player needs core, render, physics, audio, UI and player.
The editor needs the same five runtime libraries plus editor, assets and
the asset tool. Copy each launcher with its matching libraries.

The launchers verify each module against `engine/include/zephyra/modules.h`
before entering the application. Run either with `--verify-modules` to
check the loaded ABI without opening a window. Linux uses origin-relative
loader paths. For stricter resolution run with `LD_BIND_NOW=1`. The thin launcher checks required files before loading the application module.
Missing files, loader failures and ABI mismatches produce a Hub repair diagnostic.
`--verify-modules` emits the diagnostic without a Windows dialog.

`module_contract.h` publishes the allocation-free `*_query_v1` C interface.
The launcher compares ABI, primitive/enum widths, public sizes/offsets, compiler
and Debug/Release configuration before calling application entry points.
Public structure changes still require an explicit ABI revision and rebuilding
the matching set. Keep the compiler and configuration consistent across updates. The static
player is still used for packaged games. Native Hub checks both launchers on component updates. Automatic
renderer selection applies to native builds from source.

# Dependency changes

The local Detour patch value-initializes tiles in allocated storage and initializes
slab bounds. SheenBidi checks paragraph ranges in release builds, rejects
empty run allocations and records intentional fallthrough. Generated unibreak
data is compiled through its owning source file once. The stb image writer
explicitly initializes all context members. HarfBuzz uses the GNU format
attribute when MinGW selects ANSI stdio. Its debug-symbol policy is unchanged.

Add `-DMODULES_linux=ON` or `-DMODULES_windows=ON` to LocalCatalog.cmake
alongside the corresponding build directory to generate a modular engine ZIP
and one ZIP per component. The packaged editor launcher keeps the historical
filename for project and Hub compatibility. The separately compiled SDK player
is still used by Build Game. Native Hub 0.2 checks the engine version,
replaces only the selected component, checks both launcher ABIs and keeps
a previous file for rollback. Never load untrusted catalogs or module ZIPs.

## Static renderer profiles

Native project builds from source offer Auto, 2D, 3D and Mixed. Auto reads
camera and content records in cooked scenes, Actors and prefabs. Graphs that
load scenes or spawn prefabs conservatively keep both renderers. Select Mixed
for runtime content that cannot be inferred. Conflicting explicit profiles
stop export. Portable SDKs can carry validated `profiles/2D` and `profiles/3D` players and
static archives. Auto selects an installed profile after scanning cooked content.
Legacy SDKs retain Mixed with an explicit diagnostic. An unavailable explicit
profile fails preflight.

Generated CMake projects set `ZEPHYRA_GAME_RENDERERS`. This separates scene
drawing and 2D lighting into `libzephyra_2d.a` and the 3D renderer into
`libzephyra_3d.a`. The shared archive still contains common scene data, UI,
physics, animation and serialization. The selection only excludes renderer
code. GNU builds write renderer.map in the generated build tree.

Current comparative measurements are recorded below under
[Comparative profile measurements](#comparative-profile-measurements).

## Windows startup compatibility

MinGW ABI 2 gives OpenGL loader pointers distinct linker names. Install
the full Windows package in a clean directory when moving from ABI 1.
The current contract uses Windows ABI 11 and Linux ABI 10,
with generated script ABI 3 and package ABI 3. Rebuild portable players and AOT kits together;
see [package capability and key handling](CONSOLE_GRAPH_AND_PACKAGE_WORKFLOWS.md#encrypted-packages).
see [scene scripts and properties](SCENE_SCRIPTS_AND_PROPERTIES.md).
Install a full engine package before installing individual updates for this ABI. The local catalog records the required ABI for
each module. Hub treats older entries without this field as ABI 1.

Run `ctest -R windows_gl_imports` in the MinGW build directory after
linking. Also open the packaged demo and enter Play. The launcher ABI
check alone never creates a GL context.

## Portable renderer SDKs

`tests/renderer_profile` is a small standalone CMake project that links the
runtime against the selected archives and writes `renderer.map`. Configure it
with `ZEPHYRA_GAME_RENDERERS=2D`, `3D` or `Mixed` and Debug/Release as needed.
`tests/check_renderer_profile.cmake` checks defined symbols in the final binary;
the unwanted scene renderer must be absent.

To assemble both Release profiles into an existing SDK:

```sh
cmake -DBUILD_ROOT=/absolute/profile-builds -DSDK=/absolute/sdk/linux \
  -DTARGET_OS=linux -DJOBS=4 -P cmake/BuildRendererSDK.cmake
```

Use `TARGET_OS=windows` with a MinGW toolchain or `TARGET_OS=switch` with the
Switch toolchain and a matching host-specific Switch SDK. `TOOLCHAIN` accepts
an absolute CMake toolchain file. Use fresh profile destination directories.
Archives, entry objects and public headers accompany each player. Checksums in
`renderer.files` are checked before AOT linking. Cross AOT reuses the base
compiler kit and replaces only its runtime entry/archive inputs with the
selected profile; the compiler is not duplicated. Installer validation retains
profiles and rejects damaged players, wrong descriptors and linked files.

Native Release CI assembles desktop profiles into both the editor SDK and the
separate player package. Switch CI assembles profiles into its local plugin.
LocalCatalog accepts `PROFILE_SDK_linux` / `PROFILE_SDK_windows`, or uses profiles
from the corresponding Native Release distribution. Build Game exposes Auto,
2D, 3D and Mixed; headless builds accept `--renderer <profile>`. The size report
records the runtime that was actually selected. Generated C registries include
only cooked graphs, including Actor-owned graphs.

CPU module recovery tests exercise absent files, corrupted libraries, an actual
ABI-mismatched application module, and restoration. A local Hub package check
also installs the modular Linux package and its individual component updates.
The Hub test `--test-module-updates <engine> <compatible-player> <bad-layout>`
uses an independently linked, ABI-compatible player revision. It compares every
unaffected launcher/library byte-for-byte and checks rollback after a rejected
layout. LocalCatalog also produces a separate `runtime-<os>-<version>.zip`
without editor code or editor assets.

All 18 Linux/Windows/Switch × Debug/Release × 2D/3D/Mixed builds pass
symbol and linker-map checks. Linux native tests pass 63/63; Windows Wine tests
pass 66/66. These are automated checks, not physical Switch or Windows certification.

### Comparative profile measurements

Linux Release, Mesa 25.2.8 SVGA3D, 1280×720, two driver worker threads.
The probe measures the first present from process constructors, then 60 frames
after 10 warm-up presents. Runs share a development host with other validation;
startup and frame times are indicative samples, not a performance guarantee.
Peak RSS includes graphics/audio drivers and differs little between profiles.

| Empty scene / renderer | Executable bytes | First present ms | Peak RSS KiB | FPS |
| --- | ---: | ---: | ---: | ---: |
| 2D / 2D | 2,998,416 | 1,569.740 | 91,576 | 946.28 |
| 2D / Mixed baseline | 3,176,280 | 1,715.179 | 91,808 | 1,176.35 |
| 3D / 3D | 3,159,048 | 2,081.016 | 105,212 | 161.41 |
| 3D / Mixed baseline | 3,176,280 | 2,284.041 | 105,324 | 163.70 |

These profiles remove unused **renderer** code. Scene data, physics, animation,
input, UI, audio, asset loading and scripting remain in the shared core. The
small 3D size difference is expected: the existing 2D renderer is small. No FPS
improvement is claimed. Physical-device startup/RAM checks remain release gates.

MinGW Debug uses big COFF objects for HarfBuzz's unity translation unit. This
retains Debug symbols and avoids the assembler section-count limit; Release
continues to omit only HarfBuzz debug sections.
