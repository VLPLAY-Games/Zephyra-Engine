# Builds, personal preferences and diagnostics

**Build → Build Window**, **Editor Settings** and **Project Settings** share the UI/CLI build backend.

## Building

```sh
zephyra_editor --build /path/to/project --release --jobs 4
zephyra_editor --build /path/to/project --debug --jobs 4 --dependencies
```

The defaults are Release and the personal compile-job limit, or Auto (up to eight logical processors). This controls compilation parallelism, not CPU affinity. Import and compilation run sequentially; nested CMake builds receive the same limit. CLI `--jobs` overrides the personal preference. CMake arguments are passed directly to the process.

Build Window offers profile selection, `data.zpak` or loose Assets, dependency-only packaging, phase progress, cancellation, logs and Build and Run. A native toolchain must be installed; CMake reports compiler-discovery failures. `--target native` selects the current platform. Cross Linux/Windows and Switch require the stage 4 toolchains and packagers; unavailable targets currently report why they cannot run.

Dependency-only export includes the start scene, localization, icon, input actions and transitive asset-database dependencies. For paths constructed at runtime, add `dependencies_explicit` to the relevant root asset's `.zmeta`, or package everything. All `.zgraph` files are compiled; runtime content selection is separate. `Build/size-report.txt` reports executable, asset and other file sizes. `generated` and `_cmake` are intermediate directories, excluded from distribution size.

Import cancellation is cooperative; compilation cancellation terminates the child process group (Windows Job Object / POSIX process group). Editor shutdown joins the worker. Source assets are retained. `Build` is a working directory: do not distribute a cancelled build as a completed artifact. The size report and success message are produced after successful compilation.

Product, company/developer, version and icon path are project settings copied into `game.zproject`. The player loads the window icon. `.exe`/`.nro` resources and platform validation belong to stage 4.

HarfBuzz includes debug information in Debug. Release, RelWithDebInfo and MinSizeRel disable only HarfBuzz debug information (`-g0` on GNU/Clang); library features and optimization settings are unchanged.

## Editor Settings

Personal preferences live in user data at `ZephyraEditor/settings.txt`; set `ZEPHYRA_EDITOR_CONFIG` for an isolated configuration. Eleven Ctrl+letter shortcuts, the Actor preview grid, theme, UI font scale and fly-navigation speed apply immediately. Autosave writes a separate `Library/autosave.zscene` in Edit mode while no edit or background job is active. It does not replace the original scene.

Cache and Build contains compile jobs (0 = Auto), build-cache location, Assimp CLI executable and Library relocation. Build caches are separated by project and profile. Library can move only to a separate empty directory; checks cover nested paths, access and free space. The shared `.zephyra-jobs.lock` advisory lock coordinates CLI/UI writers. The editor blocks relocation/cleanup during its own background jobs. The old directory remains as `Library.before-move` for rollback; a `Library` directory link preserves existing cook/cache paths and keys. Windows requires directory-symlink privileges. Cleanup removes only `artifacts` and `cache`, retaining Assets, operation history and originals.

Project Settings stores shared defaults in `.zproject`; rendering/lighting sections identify scene settings. Section search, Save/Revert and project-default reset are available. Personal preferences do not override shared project data.

## Diagnostics

Profiler shows frame-time history, CPU scopes with thread IDs, render statistics and streamed GPU texture bytes. CPU scope recording is thread-safe; scopes begun in another frame are not charged to the new frame. Closing Profiler disables capture.

Frame debugger / GPU timing captures the last render graph: order/dependencies, logical resource lifetimes and mesh submissions (indices × instances). This inspects metadata, rather than replaying GPU commands or inspecting pixel history. Freeze retains the current capture. Up to 2048 mesh submissions are recorded, with overflow displayed. Fullscreen post draws appear as passes rather than individual mesh entries.

GPU timestamps use a four-slot ring and check availability before reading; results never wait for the GPU. Pending/unavailable is displayed until completion or when entrypoints are missing. Results describe a completed earlier capture, not the current CPU frame. Actual VRAM residency and driver allocations are outside this API.

Memory: the Debug engine allocator tracks live/peak bytes, block counts and thread-local allocation tags; snapshots show deltas. Third-party malloc and allocator overhead are excluded. Release omits allocator hooks and the runtime console. Profiler/render capture requires explicit editor/API activation.

Physics inspection lists collider shapes, active pairs and recent 3D contact events. Scene gizmos show all 3D colliders. Capture retains the last 64 ordinary 3D raycast/overlap queries and draws rays over the scene. Navigation-bake batch/snapshot queries are not traced.

## Console

Fullscreen expands the editor Console to the workspace; Restore returns its previous docking/position. Filtering, history, logs and search remain available. Double-click copies a line; Copy visible copies filtered lines. Tab completes commands; Up/Down navigate history. Execution context is explicit: Editor scene or Play runtime.

Fullscreen keeps the compact docked Console alive underneath the expanded view,
preserving its dock node through repeated toggles and main-window resizing.
Errors are red, warnings amber, import messages teal and build messages violet.
Explicit `[error]`, `[warn]` and `[warning]` tags also set severity for filters and
counters. Log text is displayed literally, including `##` and multiline output.
Native Release checks Fullscreen/Restore twice, resizes the main window and
retains a screenshot and completion report with the CI validation artifacts.

Background threads enqueue messages for the UI thread. The pending queue holds
up to 2,000 lines, limits individual messages to 16 KiB and reports dropped
messages after an overflow. Clear removes pending and displayed output. Command
help remains visible while arguments are entered, and Tab preserves those arguments.

The shared registry includes `help`, `stats`, `entities`, `render.get <key>`, `render.set <key> <number>`, `get <entity> <variable>`, `set <entity> <variable> <number>`, `pause` and `resume`. The editor routes pause/resume through Play state. get/set require initialized runtime variables. Quote names containing spaces, for example `get "Actor With Spaces" health`. Render and variable writes reject trailing arguments before modifying values. Numeric variable writes reject non-finite values.

In a Debug player, the grave key opens the overlay, F11 switches half/full screen and Escape closes it. FPS/frame time/draw calls, command input, Tab completion, history and mouse-wheel log scrolling are available. Keyboard/gamepad actions and mouse input are withheld from gameplay while it is open. Command entry is ASCII; output uses the Unicode font runtime. `DebugConsole.ttf` and its license ship only in Debug. Release contains no console state, font, callback or console input handling.

## Portable Windows SDK and package settings

Portable desktop packages use prebuilt players with interpreted graphs by default;
a native Windows target does not automatically enable an AOT kit. Cross-target
AOT is optional and requires a matching compiler kit in addition to the prebuilt
export plugin. Prebuilt Linux/Windows/Switch export plugins do not include these
compilers. Source-tree builds with an installed native toolchain remain separate.

Build Game's **Single data.zpak** checkbox marks Project Settings dirty. Build
saves it before loading the project on the worker; packed output is
`Build/data.zpak`, and a later loose export removes that archive. Internal
`Build/generated/cooked/Assets` is build staging, not the deployment's loose
`Build/Assets` directory.

**Project Settings → Build → Obfuscation key** selects optional package
obfuscation; zero disables it and packed assets are required. Build Game links
to these settings. This is not cryptographic encryption; audio and streamed
scenes stay readable. Full package encryption is not currently implemented.
