# Desktop modules

Configure the engine with `-DZEPHYRA_DESKTOP_MODULES=ON` and build the
`ZephyraEditor` and `ZephyraPlayer` targets. This experimental profile
keeps the existing static exporters and produces an additional `modules/`
directory. The player needs core, render, physics, audio, UI and player.
The editor needs the same five runtime libraries plus editor, assets and
the asset tool. Copy each launcher with its matching libraries.

The launchers verify each module against `engine/include/zephyra/modules.h`
before entering the application. Run either with `--verify-modules` to
check the loaded ABI without opening a window. Linux uses origin-relative
loader paths. For stricter resolution run with `LD_BIND_NOW=1`. The system
loader reports absent binaries or symbols before the ABI check can run.

The ABI currently covers entry points and a version handshake. Use one
compiler, architecture, build configuration and engine revision for all
modules. Public structures are still passed across boundaries. Changing
their layout requires rebuilding the set and advancing the ABI. The static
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
stop export. Portable prebuilt SDKs retain both renderers.

Generated CMake projects set `ZEPHYRA_GAME_RENDERERS`. This separates scene
drawing and 2D lighting into `libzephyra_2d.a` and the 3D renderer into
`libzephyra_3d.a`. The shared archive still contains common scene data, UI,
physics, animation and serialization. The selection only excludes renderer
code. GNU builds write renderer.map in the generated build tree.

Linux x64 Release measurements with the empty script registry, before stripping

| Profile | Executable bytes | Scene draw symbols |
| --- | ---: | --- |
| 2D | 2,984,704 | z_scene_render_lit |
| 3D | 3,145,344 | z_scene_render_3d |
| Mixed | 3,166,664 | Both |

## Windows startup compatibility

MinGW ABI 2 gives OpenGL loader pointers distinct linker names. Install
the full Windows package in a clean directory when moving from ABI 1.
Linux remains on ABI 1. The local catalog records the required ABI for
each module. Hub treats older entries without this field as ABI 1.

Run `ctest -R windows_gl_imports` in the MinGW build directory after
linking. Also open the packaged demo and enter Play. The launcher ABI
check alone never creates a GL context.
