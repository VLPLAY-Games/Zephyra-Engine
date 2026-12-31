# Zephyra roadmap: release 1.0.0

Status: stages 2 and 3.1–3.8 are implemented within their documented limits. The 3.7–3.8 package also added an isolated Actor Editor and typed variables. The four pre-stage-4 fixes below are implemented and verified. **Stage 4 is underway. See the stage 4 checkpoint for tested builds and remaining gates.** Release 1.0.0 follows stage 5, including OpenXR.

This document distinguishes completed work from future requirements. S/M/L indicate relative complexity, not delivery dates. New stage 5 entries are plans, not implemented features.

## Execution rules

- Follow stage 2 → stage 3 → pre-stage-4 fixes → stage 4 → stage 5 → 1.0.0. Verify each stage's exit criteria before moving on.
- Within a stage, implement data/runtime foundations before tools and integration, in the numbered order below.
- Extend existing systems while preserving old projects; avoid parallel incompatible implementations.
- For each system: data format/ownership → implementation → scene/persistence integration → example → correctness/performance checks → documented limits.
- Minimal loaders, fixtures and property inspectors can accompany stage 2 runtime. Full visual authoring and import tooling belong to stage 3.
- Add relevant tests with features. Stage 4 CI consolidates automation; it does not defer correctness checks until release.
- Keep the core C API isolated from C++ SDKs/tools. Heavy import SDKs and decoders must not automatically enter every game.
- Before adopting a dependency, verify its API, platforms, license and size. Apache-2.0 does not replace dependency licenses/notices.
- Bring forward stage 5 dependencies when needed for distribution. Complete editor and runtime additions before OpenXR.

## Delivery checklist

- [x] Stage 1 foundations documented below
- [x] 2.1. Unified input
- [x] 2.2. 3D animation
- [x] 2.3. AI and polygonal navigation
- [x] 2.4. Audio
- [x] 2.5. Runtime UI and localized text
- [x] 3.1. Asset database, importers and Library
- [x] 3.2. Content Browser
- [x] 3.3. Scenes and shared editing history
- [x] 3.4. Level tools
- [x] 3.5. Animation tools
- [x] 3.6. Actor classes, visual-script inheritance and runtime settings
- [x] 3.7. Build window, Editor Settings and Project Settings
- [x] 3.8. Debugging tools
- [x] Required fixes before stage 4
- [ ] 4.1. Candidate 1.0 contracts and distribution audit
- [ ] 4.2. Windows and native Release builds
- [ ] 4.3. Switch 1 through the open stack
- [ ] 4.4. Cross-build plugins
- [ ] 4.5. Catalog repository and starter assets
- [x] 4.6. HTTPS downloader and installation management
- [ ] 4.7. Zephyra Hub
- [ ] 4.8. Full CI/CD matrix
- [ ] 4.9. Repository and distribution readiness
- [ ] 5.1. Audit candidate systems and register unfinished work
- [ ] 5.2. Format and migration requirements
- [ ] 5.3. Complete unfinished stage 2–4 systems
- [x] 5.4. Shared desktop modules and selective 2D/3D linking (implementation; hardware gates below)
- [x] 5.5. Warning-free engine builds
- [x] 5.6. Native auxiliary editor windows and tabbed documents (implementation; hardware gates below)
- [x] 5.7. Scene-owned scripts
- [x] 5.8. Asset property editors and discoverable Content Browser menus
- [x] 5.9. Console, logs and Scene diagnostic view modes
- [x] 5.10. In-editor visual-script compilation and selective Save All
- [x] 5.11. Object references, widgets and richer visual-script data (implementation; hardware gates in 5.18)
- [x] 5.12. Optional packaged-content protection
- [x] 5.13. Built-in Russian and Japanese localization (implementation; native IME/hardware gates in 5.18)
- [x] 5.14. OpenXR backend and VR lifecycle (optional C API; hardware acceptance in 5.18)
- [x] 5.15. XR rig, actions and interaction (controller baseline; hardware acceptance in 5.18)
- [ ] 5.16. Stereo render graph and VR quality (two-pass implementation complete; expanded quality validation remains)
- [ ] 5.17. XR editor, builds and examples (editor/SDK/demo implemented; actual XR AOT kit matrix remains)
- [ ] 5.18. Compatibility baseline, hardware validation and release 1.0.0

## Existing foundation

The starting APIs include 2D sprite clips/state control and skeletal meshes, named Input Actions/Linux joystick, audio buses/voices/fades/decoding, anchored Canvas/widgets/basic text, height-grid navigation, glTF import, and basic timeline/profiler/export/Hub. These are foundations: height-grid navigation is not polygonal navigation, stereo pan is not HRTF, and a profiler window alone does not provide memory/frame debugging.

## Stage 2. Gameplay systems

### 2.1. Unified input — M — implemented

Separate devices from actions with stable IDs, multiple gamepads/players and hot-plug. Extend `.zinput` with button/value/vector2, Gameplay/UI maps, composites/priorities and correct pressed/released behavior on context changes. Provide runtime remapping with cancellation/conflict detection/persistent overrides/default restore, radial/axial deadzones, trigger thresholds and stick curves. Use SDL Gamepad and/or XInput without duplicate devices; browser Gamepad API depends on a future web target. Share rumble capabilities/duration/disconnect cancellation, with distinct HD Rumble frequency/amplitude data. Isolate the libnx Joy-Con/Pro Controller adapter and paired/single configurations.

Result: `.zinput` v1/v2 compatibility, SDL2 desktop devices/actions/remapping, and a libnx adapter compiled with devkitA64. Hardware controllers/rumble and native Windows/Switch execution remain stage 4 checks. Remaps survive restart; unplugging releases actions and reconnecting works. [API and limits](examples/gameplay/README.md).

### 2.2. 3D animation — L — implemented

Shared skeleton/bind/inverse-bind/clip data, glTF TRS sampling and GPU skinning with CPU reference; reusable pose buffers; crossfade, 1D/2D blend trees, layers/masks/additive poses; state parameters/triggers/exit times/interruption/synchronization; queued animation events across loops/transitions/large dt; collision-aware root-motion ownership and fixed/render timing; two-bone/FABRIK with poles/limits/weights; explicit source/target/reference-pose retargeting with scale/root compensation.

Result: `.zanim3d`, scene/serialization/Inspector/export integration. 2D blends use distance weights and retargeting uses explicit mappings. Automatic foot placement and a full humanoid auto-mapper are not claimed. Visual graph/rig authoring follows in stage 3. Validation combines locomotion/blends/root motion/collisions/IK/events and one clip on two rigs. [Details](examples/gameplay/README.md).

### 2.3. AI and polygonal navigation — L — implemented

Behavior trees/blackboards with sequence/selector/parallel/decorators, abort/reset and budgets; vision/LOS, hearing and memory with staggered updates; Recast/Detour bake from geometry through rasterization/clearance/erosion/regions/contours/polygon/detail mesh/tiles; nearest polygon/corridor/funnel/area costs/masks and versioned bake data; one-/two-way off-mesh links and gameplay action handoff; seek/arrive/separation/avoidance/crowd/path queues/recovery. Keep one owner of movement across navigation, physics and root motion.

Result: Recast/Detour/DetourCrowd 1.6.0 behind a C API, `.zbt`/`.znav`, AI Agent, scene persistence/Inspector and movement/animation integration; legacy grid API retained. Dynamic carving/tile streaming and visual behavior/off-mesh authoring remain open. Gameplay jumps/root-motion controllers use C API/custom logic. [Details](examples/ai_audio/README.md).

### 2.4. Audio — M — implemented

Separate control/audio/decoder execution with bounded commands and stable handles; no I/O, mutexes or allocation in the audio callback. Stream with background decode/rings/seek/loop/crossfade/underrun handling; buses/routing/sends/EQ/reverb/snapshots; isolated spatial/HRTF backend with an inexpensive fallback; priorities/voice stealing/virtual voices; versioned event assets with random variants/parameters/layers/cooldown/concurrency and animation/AI integration. Event-based authoring does not imply FMOD/Wwise bank compatibility.

Result: SPSC commands, 256 logical/up to 64 real voices, WAV/OGG streaming from loose/zpak, fades/seek/loop, analytical FIR HRTF, `.zaudioevent` and scene source settings. MP3 currently decodes clips only. Measured HRIR, listening tests and native Windows/Switch checks remain open. [Details](examples/ai_audio/README.md).

### 2.5. Runtime UI and localized text — L — implemented

Unicode shaping/bidi/fallback/dynamic glyph atlases, line breaking/clusters/caret/hit testing and IME preedit; documented flex subset with row/column/wrap/grow/shrink/min/max/gap/alignment/invalidation; styles/themes/states/transitions/DPI and anchored-Canvas compatibility; action-based focus/navigation/scroll/clipping; typed two-way bindings with lifetime checks; UI animation; localization fallback/plurals/named formatting/runtime language switching.

Result: HarfBuzz 8.3.0, SheenBidi 2.6 and libunibreak 6.1; `.zfont` v1, `.zloc` v1, XIM/IMM preedit API, retained geometry and legacy scene compatibility. Limits: fixed CSS subset, 127-byte legacy widget text, listed-language integer plural rules rather than full ICU MessageFormat, no color emoji/variable axes/OS accessibility. Native IME services and real controllers/rumble remain hardware/platform checks. The standard export runs language/audio graphs and UI actions; custom C host Remap/Wave buttons belong to the standalone example and are disabled in the ordinary export fixture. [Details](examples/runtime_ui/README.md).

### Stage 2 exit criteria

A standalone example combines AI, animated characters, audio, action-based UI and localized text at multiple window sizes. Keep hardware-dependent Switch/IME/controller verification explicit in stage 4: compile/mock checks do not count as hardware validation.

## Stage 3. Editor and asset pipeline

### 3.1. Asset database, importers and Library — L — implemented

Stable asset IDs/metadata/type registry/typed references/dependencies and legacy-path migration underpin safe moves. Cache keys combine source/settings/dependency hashes, importer/schema versions and platform profiles. Background jobs support cancellation, writer locks and atomic publication of immutable generations. Force reimport keeps previously referenced generations valid; corrupted cache, cycles and source changes during import are checked.

Platform profiles control Max In-Game Resolution, resize/color space/normal renormalization/mips and supported compression. Keep originals separate. Explicit source downsizing requires preview/hash checks and byte-exact backup outside Library, rather than silently changing originals through import settings. Batch settings/reimport/previews/errors/cost reports use **Window → Asset Import**. CLI/UI builds package cooked assets.

Formats: PNG/JPEG/BMP/TGA/HDR RGBE; flattened RGB8 PSD raw/RLE; a strict RGBA Aseprite subset with sheet/`.zanim`; WAV/OGG/MP3 and FLAC→PCM16 WAV; glTF/GLB geometry/nodes/materials/skin/animation/embedded textures. FBX/USD are model/scene formats, converted through separate Blender **4.2 LTS** tooling, with tested FBX 7400/USDA materials/two-bone skinning/animation. Indirect USD binary-composition dependencies may need `dependencies_explicit`. Arbitrary lossless PSD/FBX/USD is not promised. Python 3.8+/Blender are host tools, excluded from games.

Static OBJ/glTF/GLB/converter results use meshoptimizer **0.22**: percentage reduction (0% preserves geometry), error/border constraints, UV/hard-normal seams, UV2/color streams/material boundaries and up to three independently configured distance LODs. Cache keys include settings; support preview/counts/batch/reimport/cancel/profiles. Skin/morph/animated meshes reject static reduction. For triangulated input, polygon count equals triangle count. Report actual reduction when constraints prevent the requested percentage. Fixture: **512→256** triangles, LOD1 **128**, requested 90% LOD2 **62**, explicitly `limited_by_constraints`. Original OBJ component-material behavior remains; glTF supports runtime material slots.

Desktop/switch/mobile profiles reduce actual disk/build/GPU data. Fixture PNG: **2048² / 16,784,447 bytes → 512² / 1,049,316 bytes** base; derivatives total about 1.46 MB; RGBA8 base GPU storage **16→1 MiB**. Original bytes remain intact. Compression is currently PNG/RGBE; **BC/ASTC/ETC are unimplemented** and unknown settings are rejected. Normal mips load through the ordinary texture cache from Library/loose/zpak. Embedded/streamed textures retain the existing GPU-mip path after the cooked base.

[Formats, workflow and limits](docs/ASSET_PIPELINE.md). Validation: **50/50 CTest**, **9 executed GL tests**, Blender adapter; **40/40 CPU ASAN/UBSAN**; manifest/ID/compiled-script, invalidation/corruption/cycles/locks/cancel/profiles/original backups, PSD/Aseprite/FLAC, mesh streams/LOD, real normal-mip pixels, GUI and standalone Release export/player.

### 3.2. Content Browser — M — implemented within documented limits

Unicode-casefold search/type/tag filters; dependencies and reverse references including Project Settings; copy path/ID; file/folder move/rename preserving IDs and rewriting known serialized paths; duplicate with new IDs; reference-aware deletion; extensible project-template creation menus. Background indexing/file operations share cancellation/writer locks and a recovery journal for errors, cancellation and interrupted processes. Clean documents reload; shared Undo follows in 3.3.

Audio thumbnails expose hover Play/Stop, one preview voice, duration/volume and a separate editor bus; hovering alone does not play. Preview stops on project change/deletion. Dockable PNG/JPG/JPEG/ICO preview supports zoom/pan/fit/1:1/transparency and embedded PNG/BI_RGB DIB frame selection, with decode errors and no source mutation. Font preview supports TTF/OTF/`.zfont`, editable samples/size/family/style/coverage/missing/fallback counts with runtime CJK/RTL shaping.

Limits: unknown binary references are not rewritten; FBX/USD need fresh discovery and unsupported moves are blocked. Additional ICO compression, font collections and variable axes are not implemented. Font cache retains the 64-face/size runtime limit. New interaction defects are separately listed in the pre-stage-4 section; historical implementation status does not close them.

[Guide](docs/CONTENT_BROWSER.md). Validation: **53/53 CTest**, **9 GL**, **43/43 CPU ASAN/UBSAN**, 13 Content Browser scenarios, content-assets/ICO tests and image/font GUI smoke.

### 3.3. Scenes and shared editing history — M — implemented within documented limits

Bounded editor document/file transactions, grouped drags, stable entity IDs, mixed-value multi-edit; prefab variants/base refresh/source-ID child matching and overrides; independent additive scene instances/namespaces/references/unload; async streaming prepare with cancellation/priority/CPU activation budgets; Scenes window/`.zscenes`; viewport quality/wireframe/grid/angle/surface snapping and gizmo Undo.

Limits: component-group overrides do not constitute property-level or structural/nested patches/rebase; full reflected multi-edit, automatic merged physics/nav/script worlds, GPU resource prewarming and Undo of all external/native Save/bake/import operations remain open. Scene streaming must release shared resources correctly without dangling references. [Details](docs/SCENE_EDITING.md).

Validation: **54/54 CTest**, **9 GL**, **44/44 CPU ASAN/UBSAN**, `scene_editing`, 14 Content Browser scenarios and GUI Undo/Redo/mixed 3D editing.

### 3.4. Level tools — L — implemented within documented limits

Shared selection/history; vertex/edge/face modeling with extrude/inset/split/merge, hard normals/planar UV and OBJ bake; Catmull–Rom point editing/closed curves/ribbons; terrain raise/lower/smooth/flatten and four albedo layers with normalized RGBA weights; deterministic seed/mask/density/slope/height/spacing scatter on rigid surfaces/terrain/splines, `.zscatter` recipes and sphere erase. Independent source/height/weight revisions support Undo/Redo. Authoring components serialize/copy/prefab-override and participate in reference moves. Existing LOD/instancing/streaming render placed instances.

Regional Recast baking rasterizes dirty tiles/borders and copies unchanged tiles. Persistent-ID comparison detects geometry changes; terrain dirties conservatively. Full CPU geometry collection remains global. Grid/vertical bounds are fixed by full bake; loaded navmeshes, custom areas/off-mesh links or expanded bounds need Full bake. Fixture: **1/36 tiles**, about **0.7 ms** on the development VM, not a gameplay benchmark.

Limits: box collision proxy, not precise mesh collision/CSG/full DCC; Convert regenerates UV seams; world-up ribbons lack transport frames/banking; terrain albedo bakes to 512² and rebuilds the whole selected terrain, without GPU patches/per-layer normals/roughness. Scatter uses saved child renderers, up to 4096 UI attempts, upright rigid OBJ/primitive/terrain projection and panel-defined sphere erase. Continuous foliage brushes, compact instance assets, persistent bindings/automatic regeneration, background large bakes and revision GC remain open under 5.3 (level-tool follow-ups).

[Guide](docs/LEVEL_TOOLS.md), [project generator](examples/level_tools/README.md). Validation: **56/56 CTest**, **10 GL**, **45/45 CPU ASAN/UBSAN**; modeling/splines/heights/weights/scatter/regional nav/invalid inputs/prefab round trips, actual terrain pixels/map restoration/GPU instancing, 15 Content Browser scenarios, GUI Undo/Redo/save and real standalone Release player.

### 3.5. Animation tools — M — implemented within documented limits

Curve editor/shared sampling; Timeline 3D TRS, animation/audio/property/FOV/light/animator/event→graph-function/camera-blend tracks, safe scrubbing and persistence. Perspective cameras have follow/look-at/damping/ray clearance. Animation Tools edits real runtime controller parameters/states/transitions/blend trees/layers/masks/events/IK. Independent 2D/3D rig documents support child bones/bind poses/clips/TRS keys, normalized four-influence painting and skinning/retarget preview. Supported glTF channels/skins/material factors/base-color/normal images export without hierarchy inflation; `.zskel2d`/`.zretarget` use runtime validation. Rig/weight/key edits participate in shared document history and normal Library/export workflows.

Limits: Linear/Step/Smooth runtime curves; CPU/X-ray painting with four influences; no preservation of unknown glTF extensions/morphs/unsupported texture slots. Camera collision is ray+clearance, not sphere sweep; Look At assumes no rotated parent. State-machine preview uses ordinary Play; pose preview uses shared sampling/skinning/retargeting. File Save/Export is separate from in-memory Undo. [Guide](docs/ANIMATION_ACTORS.md), [example](examples/animation_authoring/README.md).

### 3.6. Actor classes, visual-script inheritance and runtime settings — M — implemented

`.zactor` classes share stable prefab/scene composition: root/components, Static/Skeletal Mesh, colliders, lights/audio/scripts, one parent, placement, named exposed defaults and instance overrides. Base refresh preserves component-group overrides; inherited components cannot be removed/reparented in editor without changing the base or Unpack. Actor classes, prefab variants and instances keep distinct roles with one shared data/refresh model.

Graph inheritance merges defaults/functions/events, supports overrides/Call Parent and validates cycles/depth/capacity through one Play/C-codegen resolver. Graphs without parents retain IDs. Child Actor classes can inherit an unchanged graph; creating a child graph is explicit. Reference moves update Actor/parent graph paths. Typed pins, integer conversion/math, bounded arrays, project-read/user-read-write text APIs and validated render/LUT/resolution/user-graphics nodes extend existing input/animation/audio/AI/physics/UI nodes. Renderer target reallocation happens at frame boundaries and MSAA respects capabilities.

The initial 3.6 authoring preview used level instances and numeric exposed values; 3.7–3.8 superseded those limits with isolated Actor documents and typed variables. Component-group patch granularity and filesystem/graph limits still apply. File APIs neither read all `.zpak` entries nor sandbox untrusted native code. [Current contract](docs/ANIMATION_ACTORS.md).

The combined 3.5–3.6 package was tested **after 3.6 implementation**: **58/58 CTest**, **11 GL**, **46/46 CPU ASAN/UBSAN**, `authoring`/`authoring_gl`, 16 Content Browser scenarios, compilation of context-valid nodes/interpreter-C parity, GUI bind-pose/property Undo/Redo/save and an exported animated Actor Release game.

### 3.7. Build window, Editor Settings and Project Settings — M — implemented

One CLI/UI backend provides native target/profile discovery, Release/Debug, `.zpak`/loose assets, dependency-root inclusion, phase progress/cancel/logs, Build and Run and executable/assets/other size reports. Product/version/developer/icon metadata is project-owned. Missing targets explain unavailable toolchains; cross builds and `.exe`/`.nro` icon embedding remain stage 4.

Personal Editor Settings cover theme/UI font scale, 11 Ctrl+letter shortcut mappings, fly navigation, preview grid, autosave and tool paths. Cache and Build exposes Auto/manual compile jobs, build-cache location and Library relocation/cleanup. Jobs propagate to nested builds without multiplied parallelism; they do not set CPU affinity. CLI jobs override personal defaults. Preferences persist in user config; Project Settings defaults remain version controlled, with section search, reset, Save/Revert and scope labels.

Library relocation validates empty destination/path/space and uses a shared process lock, directory link and retained rollback copy. Windows needs symlink privileges. Dynamic runtime paths need explicit dependency metadata in dependency-only packaging. Cancelled working Build directories are not completed distribution artifacts. **HarfBuzz has symbols in Debug and no debug sections in Release/RelWithDebInfo/MinSizeRel, without extra optimization changes.** [Workflow and limits](docs/BUILD_DIAGNOSTICS.md).

### 3.8. Debugging tools — M — implemented within documented limits

Thread-safe CPU scopes with thread IDs; nonblocking GPU timestamp ring with availability/pending/unavailable handling; render-graph metadata capture for passes/logical resources/mesh submissions and Freeze; physics shapes/pairs/contacts/recent queries; Debug allocator tags/live/peak/snapshot deltas and GPU texture/target estimates. This does not provide GPU command replay/pixel history or actual driver VRAM residency.

Shared command registry, editor Console fullscreen/restore/filter/copy/history/Tab completion, explicit Editor/Play execution contexts and a Debug-player console with FPS/frame time/draw calls, F11 and gameplay-input capture. Release player omits runtime console/font/registry and capture/profiler call sites. Further console UX/stat overlays/log categorization are stage 5 requirements below. [Details](docs/BUILD_DIAGNOSTICS.md).

Actor supplement: double-click opens an isolated tabbed Actor Editor; dragging places instances in 2D/3D Scene. Class documents own components/preview/graph/defaults, child-class/child-graph creation and typed overrides. Types include Float/int32/Bool/Unicode Char/String/Actor runtime reference/Vector3/Array/Double/int64. Typed Get/Set, name/class count/index lookup and cross-Actor access/copy are implemented within bounded containers/token lifetime/float-arithmetic limits. Level and class histories remain separate; files save explicitly. Expanded class/widget/object references and general functions/structs/enums are future stage 5 work, not implied by current tokens. [Details](docs/ANIMATION_ACTORS.md).

Validation for 3.7–3.8: **59/59 CTest**, **11 executed GL scenarios**, **47/47 CPU ASAN/UBSAN**. GUI checks cover Actor isolation/components/Undo/Redo/save, preference persistence/locking/Library relocation+rollback and process-group cancellation. Exported Debug console stats/pause/resume/F11/shutdown and packed Release player were exercised. Local logs: `build/stage3738-*` (not source-controlled).

### Required fixes before stage 4 — implemented and verified

These stage 3 follow-up defects have been fixed without starting stage 4. The list retains the original reproduction requirements and records the verified changes below.

1. **Empty-folder context menu:** right-clicking empty space in an empty Content Browser folder must open the appropriate menu. Verify empty/nonempty folders, nested folders and file/background hit testing.
2. **Add/Refresh indexing and black flash:** Add currently stays at “Updating asset database” without completing; Add and Refresh briefly turn the whole editor black. Reproduce both paths, correct job completion/error/cancellation/state restoration and keep normal editor rendering visible while indexing. Verify successful additions/refreshes, repeated operations, failures and project changes.
3. **Recursive folder scope:** recursive browsing must search the selected current folder and descendants, rather than always starting at the project root. Verify toggling Recursive, navigating folders, search/type filters and root behavior.
4. **Apply in creation dialogs:** Actor Class creation and other affected creation dialogs must actually apply the entered data/create the asset, report validation failures and close or remain open consistently. Audit all dialogs using the same action path; verify saved assets reopen correctly and appear in Content Browser.

Implemented results:

- The grid drop target now forwards right-click to the blank-space creation popup, including in an empty folder, while file/folder context actions remain separate.
- Opening Add no longer requests indexing on mouse release. Only an actual creation/change or explicit Refresh requests work. Background indexing keeps the full editor drawing and interactive; mutations retain visible viewports/panels with controls temporarily disabled and cancellation available. Import and content writers are not launched concurrently; failed/cancelled indexing preserves the previous index, and successful Refresh clears stale failure status.
- Recursive and nonempty search/type/tag filters enumerate only the current folder and descendants. Unfiltered/nonrecursive listing shows direct children; hidden directories, sidecars and symlinks are excluded from traversal.
- Creation/copy/duplicate/tag operations no longer require clean scene/graph documents or reload/discard them after success. Apply explains temporary job/Play restrictions, and accepted commands wait through a newly started import instead of being dropped. Move/delete still require saved documents, including Actor workspaces, because existing references can change.

Verification: **59/59 CTest**, including **11 real OpenGL scenarios**; **47/47 CPU ASAN/UBSAN**. The `editor_runtime` test covers actual grid enumeration, nested/root/empty/missing folders, hidden metadata and symlink exclusion. The real-window `ZEPHYRA_AUTOTEST=contentfixes` scenario clicks empty-grid context, Add and Apply for all twelve shared creators, reopens the new Actor, preserves dirty scene/graph state, checks rendered windows during indexing/mutations, exercises scoped Recursive/search/type filters, rejects an invalid destination and cancels/refreshes indexing successfully. Local logs/screenshots: `build/content-fixes-*` (not source-controlled). [Workflow and reproduction](docs/CONTENT_BROWSER.md#content-browser-regression-checks).

All four follow-up defects are closed.

### Stage 3 exit criteria

A new project completes import → search/move → scenes/prefabs/terrain → animation/graphs → standalone build → diagnostics in the editor. Verify cold/warm import, Undo/Redo, corrupt cache, cancellation, reopen and legacy projects. Formats/APIs are ready for platform stabilization. **The four follow-up defects above are closed.**

## Stage 4. Platform support and distribution

### Stage 4 checkpoint — local packages

- [x] **Hub 0.1.1** Library with engine and project tiles, recent project discovery, search and thumbnails. Hub manages engine installations, optional plugins and version-checked asset downloads. The editor project browser creates and opens projects. The in-editor Asset Store remains available for active projects.
- [x] **Windows-host Switch packaging** Build native nacptool and elf2nro from the pinned open-source checkout. Verified loose and repeated packed exports through Wine, including the NRO metadata and staged RomFS contents. Fixed repeated license copies on Windows.
- [x] **Local validation** Engine 62/62 including project plugin installation and Hub 2/2 on Linux. Verified the Starter archive, incompatible version, corrupt package, cancellation and existing directory cases. Tested Linux Hub 0.1.0 forwarding to the activated 0.1.1 slot. Verified nine local ZIPs. Starter installed through libcurl and WinHTTP under Wine. Pages timed out locally. The fallback URL returned the same index as the snapshot. The Hub UI successfully downloaded Starter into a temporary project.

The final local Linux run passed 62/62 tests and the Windows editor linked under MinGW. The complete CI, Linux validation, Native Release and Switch workflows passed on `f46edab`. All four workflows also passed on `3b74a36`. The [Hub](https://github.com/VLPLAY-Games/zephyra-hub) and [storefront](https://github.com/VLPLAY-Games/zephyra-assets) have independent repositories. No new Hub or engine binaries were released publicly.

- [x] **4.2** Native C++ asset coordinator and codecs, profile settings, cache checks, PNG backup, FLAC, Aseprite, mesh LODs, FBX via Assimp and a single-mesh USDA subset. The old importer is reference code under tests. Release Windows PE subsystem verified on a Unicode export path.
- [x] **4.3–4.4** Linux-host Switch package, metadata, icon, loose and packed RomFS exports. Linux-host AOT linked a real graph for both Windows and Switch with an empty PATH. Interpreted cross-export passed in both desktop directions. Missing cross targets display installation status in Build Game.
- [x] **4.5** Pages storefront with category, platform and type filters, search, package details, preview and direct download. Editor catalog snapshot, online refresh, project installation and offline Starter verification.
- [x] **4.6–4.7** Standalone C++ Hub under Apache-2.0. Local catalog, engine and plugin selection, checksums, dependency checks, patch replacement, parallel minor lines, rollback, project launching and versioned Hub self-update. Tested local installation with engine, Windows and Switch components and exports from the installed Linux editor.
- [x] **4.8** Hosted Switch compilation and NRO inspection, native Release and cross-export checks, Linux Debug and ASan/UBSan with headless GL. Fixed flat HDR decoding and isolated the keyboard round-trip test from physical gamepads.
- [ ] **Remaining gates** Complete 4.1 schema and redistribution review. Check native Windows hardware and taskbar behavior, physical Switch behavior, Windows-host AOT on native hardware, full USD variants, catalog networking and update recovery on both hosts. Validate production plugin integration, full online Hub update recovery and the remaining 4.8–4.9 release checks. Publish development archives only as clearly marked TEST ONLY prereleases; stable catalogs remain gated by the release checklist.

### 4.1. Candidate 1.0 contracts and distribution audit

- [x] Generate compact stb and minimp3 notices for desktop editor, Hub, player SDKs, and exported games. Check that the component terms match the vendored sources.

- [x] Version terrain height grids. Read legacy files, test migration, and prevent fallback terrain from replacing damaged or unsupported input.
- [x] Verify future input and render-pipeline versions preserve loaded settings. Reject malformed input version headers without replacing existing actions. Linux contracts and input-system tests pass.
- [x] Make Timeline loading transactional. Reject unsupported headers, empty files, invalid numeric values, out-of-range track/interpolation types and track/key overflow while preserving the open document. Linux Timeline regression tests pass.
- [x] Preserve loaded sprite animation clips and controllers on rejected files. Validate version headers, frame grids/indices, finite numeric values, controller transitions and condition references before accepting data. Preserve the active save slot and unsaved values on malformed/future save files, and prevent flushing over an unsupported save after initialization failure. All 66 Linux tests, including OpenGL, pass. Windows contracts, controllers, saves and Timeline pass under Wine.

Inventory formats/dependencies/licenses/third-party data; establish candidate schemas, migrators and compatibility fixtures. Freeze formats at the end of stage 5. Distinguish file/source-API compatibility from static-library ABI/toolchain compatibility rather than freezing every ABI byte.

Candidate inventory and migration samples are in [Release candidate](docs/RELEASE_CANDIDATE.md). The contracts test passed on Linux and under Wine. Complete coverage of legacy records and redistribution notices remains open.

### 4.2. Windows and native Release builds — M

- [x] Request 24-bit depth in the Windows pixel format. The full native Windows CI exposed a depth-copy error when rendering to an unspecified window depth buffer. Add a default-framebuffer depth regression; Linux and Wine checks pass. Hosted confirmation remains pending.

- [x] Embed the UTF-8 manifest in both modular Windows launchers. Verify resource contents and open a Russian/Japanese project path under Wine. Native Hub uses the same manifest and passes startup from a Unicode installation path under Wine. Native Windows hardware checks remain open.

- [x] Share distribution auditing between native CI and local catalog assembly. Reject interpreter files regardless of letter case, bytecode/archive extensions, runtime libraries, interpreter shebangs and symbolic links. Existing Linux and Windows editor staging folders pass the audit.

- [x] Replace the offline search table generator with C++17. Verify all 1,530 mappings against Unicode 15.0.0 with `tests/check_casefold.cmake`. Check the local Linux engine and Windows engine, Hub, player and module archives for script files and interpreter names.
- [ ] Audit Windows and Linux package assembly, including manual test archives that copied `asset_pipeline/*.py`. Trace every remaining Python dependency in import, conversion, AOT and export. Port required functionality to native tools and remove scripts, bytecode, caches, interpreter dependencies and Python references from the engine pipeline, shipped files and UI. Check archive contents and run end-to-end on clean hosts without Python. Separate repository-only tests from shipped tools.
- [x] Fix Windows Release game exports. Link every Release player and generated game with `/SUBSYSTEM:WINDOWS` or the equivalent MinGW flag. Check the PE subsystem for native and cross exports, launch from Explorer without a console flash and retain the console only in Debug.

Ship a relocatable editor with separate fonts, codecs, native asset tools and host SDK. No user-installed Visual Studio or Python should be required. Keep cross-target components optional. Test Play latency, all nine Canvas widgets, native directory selection with fallback, GUI launch without a console and Unicode installation paths.

Complete Windows platform/window/input/audio/filesystem/process/thread/export/editor integration, including Unicode paths, case sensitivity, DPI, clipboard and IME. Verify actual editor/player execution, not compilation alone. Provide Linux/Windows Release CI artifacts and smoke tests. Native builds become the reference for cross builds.

Linux Release and MinGW x64 editor/player builds launched with GL and audio on Linux and under Wine respectively. Native imports and Unicode-path editor startup passed under Wine. Native Release CI covers the editor and repeated Release exports. Physical hardware checks remain open.

### 4.3. Switch 1 through the open stack — M, high platform risk

- [x] Open-stack compilation, NRO metadata/RomFS validation and emulator smoke (see checkpoint below).
- [ ] Physical Switch rendering, controllers, hot-plug, HD Rumble and performance acceptance.

Isolate toolchain/libnx, window/display/EGL and available GL backend, Joy-Con/Pro/HD Rumble, filesystem/audio/threading, memory/render/asset constraints and elf2nro metadata/icon packaging. Produce an example `.nro`; verify actual capabilities/effects rather than assuming matching GL version numbers imply support. Performance/hot-plug/HD Rumble require real hardware. This is a homebrew target without proprietary SDKs, protection bypass or unauthorized components.

Built the ARM64 demo with libnx, EGL, audout, RomFS and NACP. The NRO layout and embedded assets passed verification. Eden 0.2.1 with Lavapipe displayed the blue marker at 1280×720. Guest logs confirmed a 48 kHz audio device and 60 swap calls. Eden logged Maxwell decoder assertions. Investigate these on another backend and verify on hardware. The Linux suite passed 60/60. See [build instructions and remaining checks](docs/RELEASE_CANDIDATE.md).

### 4.4. Cross-build plugins — L

- [x] In Build Game, mark missing target SDKs or plugins as **[Not Installed]** and disable Build for that target. **Install in Zephyra Hub** opens the matching plugin for download and installation. Refresh availability and rerun verification on return without losing build settings.

- [x] Portable host Release player for interpreted graphs and runtime-ready assets. Linux and Wine smoke checks cover loose files and packed builds. See the checkpoint for optional converters and compiler kits.
- [x] Build steps, basic host checks and diagnostic report UI.
- [x] Embedded SHA-256 checks for the host player and native asset helper. Linux preflight rejected an altered player. Added negative CI cases for both components.
- [x] Beta desktop player package generation and export selection. Verified Linux to Windows export by byte comparison. Windows editor cross-compiled locally.
- [x] Windows to Linux export under Wine, verified by binary comparison. Hub and Build Game share an offline plugin installer with SHA-256 checks, staging and retained backups. Tested reinstall and rejection of a corrupt upgrade on Linux.
- [x] Windows-host C11 AOT on Wine. Install both local compiler packages through native Hub, launch the resulting Linux player, validate Switch NRO and RomFS, and compare the Eden test frame with devkitA64.
- [ ] Native Windows hardware verification, authenticated cross SDK distribution and full preflight failure coverage.

Versioned host/target/architecture/engine ABI/compiler/flags/dependency manifests; toolchain discovery; static runtime+headers+target libraries+compiler+packager bundles. Cover Windows→Linux/Switch and Linux→Windows/Switch, validating libc/sysroot/backend/compiler compatibility. A runtime archive alone is insufficient. Verify clean-host offline builds, package sizes and redistribution licenses; do not assume a portable Switch toolchain exists on every host.

Add a **Verify Toolchain** action in Build Game and run the same pre-flight automatically before starting every build. Verify the installed plugin against its published SHA-256 manifest using an established hash implementation; check all required compiler, linker and packager binaries (including `elf2nro`), executable permissions, system headers/libraries and available disk space for temporary and final outputs. Missing, corrupt or incompatible components must stop the build with a plain-language explanation naming the component and an action opening **Zephyra Hub → Plugins** to install/reinstall it, rather than raw compiler errors. Test missing files, corrupted packages, non-executable tools and insufficient space.

Expose explicit build phases with a current step and failure location: for example **[1/4] C11 AOT generation**, **[2/4] Compilation and linking**, **[3/4] data.zpak packaging**, **[4/4] .exe/.nro creation**. Adapt the sequence to the actual target and packaging mode; do not display steps that did not run. On failure, show **Copy Diagnostic Report** in Build Game. Copy the engine version, host OS/architecture, target platform, installed plugin version, Verify Toolchain result and last **40 lines** of the build log into a ready-to-paste GitHub Issues report. Verify clipboard behavior and reports for both pre-flight and later build failures.

### 4.5. Catalog repository and starter assets — S + M

- [x] Build a full public asset and plugin storefront on GitHub Pages. Support browsing by category, search, filters, detail pages with previews, descriptions, licenses, versions and compatibility, and direct downloads from GitHub Releases.
- [x] Bring the same storefront into the editor using the shared catalog index. Offer the same browsing, search, filters and package details, plus **Install into Project** for assets and project plugins. Show the target project, check compatibility and package integrity, and register installed content without manual extraction. Keep engine-wide build plugins in Hub.

- [x] [Public catalog](https://github.com/VLPLAY-Games/zephyra-assets), [Pages index](https://vlplay-games.github.io/zephyra-assets/index.json) and [Starter 0.1.0](https://github.com/VLPLAY-Games/zephyra-assets/releases/tag/starter-0.1.0). Verified local import and portable export of 26 assets. Package size 19,014 bytes.
- [x] Verify Starter installation in Hub on Linux and under Wine.
- [x] Verify desktop, Switch and low-resolution cooking limits, exported mipmaps and source preservation with the native importer. The Starter files also cook and export through the Switch profile on Linux and under Wine; the 2048² grid becomes 1024².
- [ ] Verify Starter rendering and interaction on physical Switch hardware.

Create `VLPLAY-Games/zephyra-assets`: stable IDs/versions/engine-host-target requirements/sizes/SHA-256/dependencies/licenses/URLs. Releases hold archives; Pages hosts the index. Provide original/licensed textures up to 2048² and smaller variants, materials/shaders/meshes/rigs/2D–3D animations/LUTs. Validate provenance/import/platform profiles, starting with a small coherent set.

### 4.6. HTTPS downloader and installation management — M

- [x] Starter 0.1.0 offline installation via Hub and CLI. Verified extracted contents and license, rejection of a modified archive and preservation of an existing destination.
- [x] Online Starter installation via libcurl and WinHTTP under Wine, including HTTPS redirects and archive verification.
- [x] Native Hub offline recovery on Linux and Wine. Test interrupted directory swaps, live installer exclusion, module recovery and toolchain rollback. Verify local catalogs on both hosts.
- [x] General package updates, offline recovery and rollback across Linux and Windows/Wine. The native lifecycle fixture covers patch replacement, parallel minor lines, corrupted/missing archives, cancellation and retry; recovery also covers nested native AOT kits. Catalog/lifecycle/recovery tests pass 3/3 on each host. Live Hub activation and physical hardware acceptance remain separate 4.7/5.18 gates.

Use libcurl on Linux and WinHTTP on Windows behind one interface: progress/cancel/timeouts/retries/HTTP errors/TLS verification/checksums/trusted manifests. Temporary downloads, safe extraction/path checks, atomic install/rollback/version conflicts and a separate updater when replacing a running application. Test redirects and offline failures.

### 4.7. Zephyra Hub — M

- [x] Independent Apache-2.0 C++ Hub repository, local engine/plugin installation and version slots.
- [x] Patch replacement, rollback, parallel minor-version installations and versioned self-update implementation.
- [ ] Complete online self-update/recovery acceptance and native Windows hardware validation.

Native Hub 0.2 preview uses C++17 and Dear ImGui. Local Linux and MinGW builds include version slots, projects, asset installation, optional toolchains, modular updates and rollback. Hub reviews dependencies and disk requirements before installation and retries remaining packages. Qt remains available for regression comparison. Verify live update recovery, all interaction paths and physical Windows before closing this gate.

Maintain [Zephyra Hub](https://github.com/VLPLAY-Games/zephyra-hub) as an independent C++ desktop application under Apache-2.0. Install Hub updates in versioned directories and activate after restart. Keep one engine slot per major.minor line. Replace patches within that line with rollback, while preserving other lines and project files.

Build on catalog/download/install services: engine/project lists; install/update/remove engines; compatible build plugins; assets with preview/license; progress/cancel/errors/retry; project engine selection and rollback. Installation updates and project migrations remain separate; preview and back up migrations.

Before downloading or installing an engine version, offer an optional package/plugin selection step in Hub, including cross-platform build toolchains. Show host/engine compatibility, dependencies, Beta status, download sizes and total required disk space. Allow engine-only installation or a combined engine-plus-selected-packages operation; resolve dependencies before download, display per-component progress and failures, and support retry without reinstalling successful components. Keep packages available for later installation through Hub → Plugins. Verify both engine-only and combined installation paths.

Mark cross-build plugins (**Cross-Windows/Linux** and **Switch 1 .nro**) with a discreet **Beta** badge in both Hub and Build Game. Keep install/reinstall navigation and pre-flight status consistent between these interfaces.

### 4.8. Full CI/CD matrix — M

- [x] Current local checkpoint: Linux 73/73 CPU/OpenGL, Windows/Wine 61/61 CPU plus the executed render-pipeline GL regression. Hosted results for the new commits remain pending.

- [x] Run all available native CPU/OpenGL tests in Native Release, reject skipped tests and preserve validation logs on failure. Port interpreted/generated-C comparison to a CMake harness with emulator support. Local Linux Release passes 60/60 native tests and complete packaging/export/preflight checks. Windows under Wine passes all 63 tests after correcting the deterministic input fixture. Hosted results for this package remain pending.
- [x] Cover missing, modified and non-executable player/helper files in native preflight tests. Linux package validation passes these cases before successful repeated export.

- [x] Add modular launchers and store window smoke checks to the native Release workflow. Check OpenGL imports and GUI subsystem on MinGW. Local Linux and Wine checks passed. Hosted workflow results remain separate.

Run CPU, genuinely executed headless OpenGL 3.3, ASAN/UBSAN/available thread checks, Linux/Windows Release, Switch compilation, export/pack/unpack/migration smoke, plugin builds and index validation on each push where runners exist. Preserve artifacts/logs/notices/reproducible toolchain versions. Skipped GL tests do not count as coverage. Real Switch/GPU gates use explicit hardware runners; compilation does not replace them.

### 4.9. Repository and distribution readiness — M

- [x] Repository bug/feature issue templates and PR template are present. README documents architecture, platform status, Hub quick start and Apache-2.0 licensing.

- [x] [Linux player frame and RSS measurements](docs/RELEASE_CANDIDATE.md#linux-frame-measurements) for empty cameras, sprites and the instanced forest. The virtual GPU has no dedicated VRAM counter.
- [x] Per-user Linux application menu entries for the unpacked editor and Hub. Both entries passed desktop-file-validate in an isolated installation.

- [x] Original marshmallow icon, SVG, 16–256 px PNGs, multi-resolution ICO, Windows executable resource, Hub/editor window icons and Linux build-tree desktop entry.
- [x] Launch both installed Linux desktop entries with GIO and verify X11 class, process ID and window icon. Extract all seven icon resources from the Windows editor and Hub under Wine.
- [ ] Verify native Windows taskbar rendering on hardware.

Create an original engine icon: editable vector source, multiple PNG sizes and multi-size ICO; integrate editor/Hub windows, Windows executables and Linux desktop entries, checking small/taskbar rendering and source licensing. Engine and game icons are separate assets.

Keep format candidates provisional until 5.18. Document importer versions and Library rebuilds separately.

Prepare release-facing repository documentation and contribution templates:

- `.github/ISSUE_TEMPLATE/bug_report.md`: engine/plugin versions, host OS and GPU or Switch revision/Atmosphere version, reproduction steps, expected/actual behavior and Diagnostic Report/build-log insertion.
- `.github/ISSUE_TEMPLATE/feature_request.md`: problem, proposed behavior and relevant use cases.
- `.github/PULL_REQUEST_TEMPLATE.md`: change summary, linked issue and validation evidence.
- Root `README.md`: C11 architecture and AOT visual graphs, a roughly **3 MB** minimal-game size claim tied to a reproducible measured configuration (separate game/runtime size from editor/SDK size), platform/support status for **Windows x64**, **Linux x64** and **Nintendo Switch 1 .nro homebrew**, quick start through Zephyra Hub, a link to the public template/demo and the **Apache 2.0** license. Publish actual links and verified support levels; do not present planned support or unmeasured sizes as established facts.

Release candidate → end-to-end target projects → empty/loaded 2D–3D FPS/frame times, game/SDK sizes and peak RAM/VRAM → blocker fixes → docs/examples/licenses → internal packages for stage 5.

### Stage 4 exit criteria

Editor, Hub, exports and plugins install/run on declared host/target combinations. Full CI, explicit hardware validation, compatibility and known limits are documented. Toolchain pre-flight, actionable recovery, Beta labels, phased build diagnostics and clipboard reports are verified; repository templates, Hub quick start and the public demo link are ready. No release blockers remain; mock/compile-only results are never represented as hardware verification.

## Stage 5. Editor, runtime, OpenXR and release 1.0.0

### 5.1. Audit candidate systems and register unfinished work — M

Compare every stage 2–4 requirement with implementation/docs/tests/hardware evidence. Record original item → current behavior → specific remainder → dependency → acceptance criterion → test/measurement → status. Include documented limits, unclaimed features and required hardware checks from 3.1–3.8 and 4.1–4.9. Keep historical limits until verified replacements exist. Capture the 1.0.0 baseline: fixtures/public APIs/sizes/CPU/GPU/memory/platforms/known issues. Check existing implementations before duplicating new requirements.

### 5.2. Format and migration requirements — L

Track stable IDs, references, unknown extensions and candidate schemas during development. Preview changes, back up sources and roll back failed migrations. Rebuild Library independently. Test SDK ABI separately. Freeze one compatibility baseline after all additions in 5.18.

### 5.3. Complete unfinished stage 2–4 systems — L

Use the entire 5.1 registry. For each remainder: data/API → runtime → editor → export/migration → tests/profiling, with measurable acceptance rather than “optimize everything.”

- **Animation/AI:** improve distance-weighted 2D blends, automatic reference mapping/foot placement, dynamic carving/tile streaming, visual behavior/off-mesh authoring and gameplay link conditions. Keep a single movement owner.
- **Audio/input/UI:** licensed measured HRIR/listening tests, missing streaming codecs, real IME/controllers/rumble, legacy text-limit removal, richer plural/message formatting, variable/color fonts and accessibility; preserve existing asset compatibility.
- **Import/Content Browser:** remaining documented converters/formats, font collections/axes/ICO variants, binary dependency discovery, large-database performance/recovery and complex linked moves.
- **Scenes/Undo/prefabs:** property-level/structural/nested patches/rebase, reflected multi-edit, additive physics/nav/script scheduling, GPU prewarming/unload and journaling remaining native operations without reverting external edits implicitly.
- **Level tools:** exact/convex mesh collision, modeling/UV expansion, transport-frame/banked sweeps, per-layer normal/roughness/GPU-tiled terrain, local dirty regions/loaded nav/custom areas/off-mesh support, continuous foliage brushes/compact instances/persistent bindings/regeneration, revision GC/budgets respecting saved scenes/prefabs/Undo, cancellation/background large bakes.
- **Authoring/diagnostics:** remaining 3.5–3.8 authoring/track/node/editor/profiling coverage, audited against [BUILD_DIAGNOSTICS.md](docs/BUILD_DIAGNOSTICS.md) and the other guides.
- **Distribution/platforms:** post-1.0 enhancements to Hub/catalog/download/cross-build plugins/CI, startup/size/CPU/GPU memory budgets and hardware quality. Required 1.0 platform gates must already be complete in stage 4.

Each remainder needs implementation, documentation and reproducible evidence; unsupported features/hardware limits stay visible until resolved.

### 5.4. Shared desktop modules and selective 2D/3D linking — L

- [x] Fix the Windows modular editor startup crash at the first OpenGL query. Verify MinGW imports and open the packaged demo in Wine. Native Windows hardware validation remains open.

The [experimental module build](docs/DESKTOP_MODULES.md) produces both launchers, five runtime libraries and editor/player modules on Linux and MinGW. LocalCatalog can package individual updates. Native and portable SDK builds select 2D, 3D or Mixed renderer profiles. Versioned C contracts, separate runtime packages and ABI/layout/configuration recovery fixtures are implemented. Automated validation and physical-hardware gates are recorded separately below.

- [x] Turn the desktop editor and player into thin launchers (`ZephyraEditor.exe` and `ZephyraPlayer.exe` on Windows). Ship `zephyra_core`, `zephyra_render`, `zephyra_physics`, `zephyra_audio`, `zephyra_ui` and editor-only `zephyra_editor` as Windows DLLs and Linux shared objects. Publish versioned C interfaces in `include/zephyra/*.h`.
- [x] Package runtime dependencies separately from editor modules. Verify an ABI-compatible module update through Hub without rebuilding or redistributing the launcher or unaffected modules. Check version mismatches, missing modules and rollback. Apply selective static linking below inside renderer builds and on static targets.

Split shared core and independent `libzephyra_2d.a` / `libzephyra_3d.a` (corresponding Windows `.lib`). Analyze scenes/Actors/graphs/asset dependencies/declared dynamic loads and automatically link only required subsystems. Mixed projects link both. Undetectable dynamic requirements use explicit Auto / 2D / 3D / Mixed overrides and diagnostics, never silent omission. Share input/UI/audio/assets/scripts/serialization without duplication; generated-script registration must not pull everything through one symbol table. Coordinate OpenXR and cross-build plugins.

Retain 1.0.0 project/scene/Actor/graph compatibility across build profiles: linking policy is a build choice, not incompatible content. Test 2D-only/3D-only/Mixed, runtime/dynamic loads, Linux/Windows/Switch, Debug/Release and loose/packed assets. Compare executable/archive sizes/startup/RAM to baseline; linker maps must prove unwanted subsystem exclusion. Follow 5.2.

Implementation checkpoint: desktop modules are enabled by default on supported
Linux/MinGW editor builds. Thin launchers now diagnose missing/corrupt modules
before application startup. Recovery tests include a deliberately wrong ABI.
Portable SDK profiles, their static archives/public headers, profile-preserving
installation and AOT runtime selection are implemented; the build report records
the selected renderer. Local Linux Hub module installation and CPU tests pass.
Linux, Windows and Switch 2D/3D/Mixed Debug/Release linker matrices pass (18 combinations). Linux and Wine module-update tests verify an independently linked replacement, untouched launcher/dependencies and rollback. Renderer partitioning excludes the unused renderer; common scene data, physics and animation remain shared. Comparative startup/RAM results are recorded in the module guide. Physical Windows/Switch checks remain release gates.

### 5.5. Warning-free engine builds — M

Completed the established local compiler matrix: Linux GCC 13.3, Windows cross-GCC 13-posix and Switch devkitA64 15.2, each in Debug and Release, with zero compiler warnings and warnings treated as errors. Corrected graph-inheritance prefix handling and the key-name buffer instead of suppressing diagnostics. Clean Linux/Windows UCRT64 CI and both Switch configurations now enforce the warning gate; renderer profile CI does the same. CI execution and physical hardware are separate release gates. See [coverage and usage](docs/SCENE_SCRIPTS_AND_PROPERTIES.md#warning-regression-gate) and [dependency changes](docs/DESKTOP_MODULES.md).

Clean-build the engine/editor/tools/examples in supported compiler/platform/configuration combinations and inventory every warning by source and toolchain. Correct actual causes, including integration/local dependency patches where appropriate; do not hide issues with blanket suppression, disabled warnings or removed features. Document unavoidable toolchain-specific exceptions explicitly instead of calling such a build warning-free. Preserve upstream licenses and record dependency patches.

Done when supported clean Debug/Release build logs contain **zero warnings** at the established warning level, relevant tests pass and CI prevents warning regressions. Clarify build coverage separately from unsupported toolchains. This is an engine-build quality requirement, not just a quieter runtime log.

### 5.6. Native auxiliary editor windows and tabbed documents — L

- [x] Reorganize editor panels, Inspector, Actor and visual-script editors into UE5-style collapsible Details categories with accent headers and grouped properties.
- [x] Give each `.zactor` its own **Viewport** and **Event Graph** tabs. Store and edit the graph inside the Actor without requiring a separate `.zgraph`. Preserve existing external graph references and verify save, reopen, inheritance, compilation, Play and export.
- [x] Add persistent nested folders to Scene Hierarchy. Drag objects and folders between folders and the root, prevent cycles, preserve transforms and support Undo/Redo.

Project Settings, Editor Settings, Actor editing and comparable tools open in an additional native window associated with the main editor, supporting minimize/maximize/restore/resizing and normal OS focus/taskbar behavior. Reuse the auxiliary workspace when it is already open: add or activate tabs across its top instead of creating duplicate native windows/documents. Reopening a settings page focuses its existing tab; Actor documents occupy separate tabs in that workspace.

Retain document state, Undo/Redo, preview render contexts, keyboard focus, dirty-close prompts and safe main-window shutdown. Persist placement/DPI/tab state where appropriate and verify multi-monitor Linux/Windows behavior, minimizing/restoring/maximizing and switching Play/Actor/settings contexts. Native child-window ownership/lifecycle must be explicit; in-editor docking alone does not satisfy this requirement.

Implementation checkpoint: [native document workspace](docs/EDITOR_WORKSPACE.md)
now hosts settings and one top-level tab per Actor. Actor-owned graphs save in
`.zactor`, retaining external graph compatibility. Hierarchy folders serialize,
reparent without changing world transforms, reject cycles and use scene history.
Actor sections/graph categories, document persistence, dirty-close review,
independent input contexts, native window state/placement and DPI events are
implemented. Linux and Wine GUI checkpoints pass after correcting ImGui context
selection and incremental helper staging. Physical multi-monitor/DPI and native
Windows filesystem confirmation remain open; no HTTP 403 blocker remains.
The final combined results are recorded in the workspace documentation.

### 5.7. Scene-owned scripts — M

Implemented native scene-owned state, Begin/Update/End events, per-instance persistent-ID object references, Actor communication, asynchronous additive activation/unload and scoped timer/spawn cleanup. Editor Play runs the composed world and restores its authoring backup on Stop; scene assignment serializes as an optional compatible field. Interpreter/generated C11 tests execute the same reference/variable/lifecycle scenario, and runtime tests cover duplicate scene instances, generation invalidation, unload ordering and reset. SDK script ABI 3 now rejects stale packages. See [scene execution and reference lifetime](docs/SCENE_SCRIPTS_AND_PROPERTIES.md#scene-owned-visual-scripts).

Give each scene a dedicated visual script analogous to a level Blueprint, accessible directly from scene tools. Define scene begin/update/end events, scene-object references and communication with Actors. Connect scene save/load, additive scene-instance ownership, streaming activation/unload, Play resets and generated builds to one execution model. Do not simulate scene ownership with an unexplained hidden Actor. Preserve scenes without scripts and specify reference lifetime across unload.

### 5.8. Asset property editors and discoverable Content Browser menus — M

- [x] Create Actors, scenes, materials and other assets immediately in the current folder with a unique default filename. Focus inline rename in the new tile instead of opening a naming dialog. Test collisions, cancel and reference updates.
- [x] Verify the existing **Save All** toolbar action opens the shared review dialog. Hide the idle **Preview volume** toolbar row; audio controls appear after choosing an audio preview.
- [x] Repair **Exact Type** and provide clickable **All, Actor, Scene, Material, Texture, Audio, Input, Font** and **Model** filters. Accept case-insensitive registered types and extensions, trim whitespace, and classify known extensions while metadata indexing is pending. Headless checks and all 12 scoped Content Browser creation/regression scenarios pass on Linux and under Wine.

- [x] Searchable right-click and Add menus, grouped creation categories, empty results and Enter activation. Linux content UI regression passed for all 12 creation dialogs, including empty-folder right-click, Apply, scoped search and unsaved document preservation.
- [x] WAV/audio defaults with validated sidecars, draft preview, explicit source overrides, offline playback checks, loose/pak loading, reference-aware move, duplication, deletion and content history.
- [x] Independent `.zinput` property documents with contexts/actions/bindings/deadzones; render-pipeline properties, validated source editors and an audited capability table for all registered extensions. Unsupported binary schemas are explicitly read-only.
- [x] Property tabs share the native workspace and support document Undo/Redo, Save All, dirty-close review, reload/conflict protection and atomic validated saves. Linux and Wine document regressions pass. See [property workflows and capabilities](docs/SCENE_SCRIPTS_AND_PROPERTIES.md#property-documents).

1. **WAV/audio settings:** expose editable file/source path, default volume, looping and other supported playback/import settings, with preview, validation, persistence, Undo and correct runtime defaults/instance overrides. Path changes must update references through the asset workflow rather than leave stale data.
2. **Other asset types:** audit registered extensions, including `.zinput`, and provide appropriate settings/properties editors for currently unsupported ones. Keep a capability table; display unsupported fields/types honestly rather than an empty panel.
3. **Searchable context actions:** right-click a file or empty space to open a context menu with search at the top. Typing while it is open automatically focuses/updates search. Filter available actions/create types, preserve keyboard navigation and show an explicit empty result.
4. **Categorized menus:** group creation/actions by meaningful categories instead of one flat list, respecting selection/type/folder context. Search spans categories; Add and right-click share the action registry where applicable. Keep empty-folder right-click and creation Apply regression tests from the pre-stage-4 fixes.

### 5.9. Console, logs and Scene diagnostic view modes — M

- [x] Fix Console **Fullscreen** while retaining the original compact docked window. Linux and Windows under Wine pass two real-click Fullscreen/Restore cycles and main-window resizing. Native Windows hardware confirmation remains open.
- [x] Fix Console log rendering and category colors. Errors are red, warnings amber, import teal and build violet. Explicit severity tags feed filters and counters, and `##` remains visible in literal text. Inspect Linux/Wine screenshots and include console reports/screenshots in Native Release CI artifacts.
- [x] Expand Scene preview settings and matching visual-script nodes for post-processing, shadow quality, anti-aliasing, lighting, exposure and draw distance. Linux and Windows/Wine encrypted game exports pass live menu changes to AA, exposure, shadows and draw distance. View-local diagnostics retain the render graph and saved materials.

- [x] Shared clear/stat commands with registry tests, editor suggestions and initial severity styling, Debug console hints and counters. Scene modes include Unlit, Normals and per-mesh triangle cost. Linux CPU and GL suite passed 60/60.
- [x] Structured origin/subsystem/context records, thread-safe bounded delivery, selectable runtime/editor suggestions, Unicode input and grapheme deletion. CPU/GPU/memory availability is explicit; Linux and Wine event/GL/UI checks pass. Physical hardware remains in 5.18.
- [x] Support quoted Actor/variable names in console get/set. Reject trailing arguments before modifying render settings or variables, reject non-finite variable writes, and validate no-argument host/statistics commands. Linux and Wine regression tests pass.
- [x] Queue background editor logs before updating UI-owned history. Bound pending messages and line lengths, report overflow, and clear pending output with the console. Concurrent-producer and overflow tests plus Linux console delivery checks pass.
- [x] Keep command help visible while entering arguments. Tab preserves existing arguments and history navigation remains available. Hide uppercase metadata sidecars and hidden service directories consistently in browsing and native import; wrap category buttons in narrow panels.

1. Extend the shared editor/Debug command registry with `clear` and other useful documented commands, consistent help/arguments/history/context and error feedback.
2. Add `stat` commands that enable live statistics **over the Scene preview**, analogous to UE viewport statistics, not only text printed once in Console. Define command aliases if retaining existing `stats`, toggles/reset and overlay lifetime; cover FPS/frame time/draw calls/triangles and available CPU/GPU/memory data without inventing unavailable measurements.
3. Color/highlight log severities appropriately (error/warning/info/debug), retaining readable text/labels, filters/copy/fullscreen behavior and consistent runtime/editor treatment.
4. While command text is being entered, show matching commands/help **above the input field**, automatically updating with keyboard/mouse selection, completion and empty-result behavior. Existing Tab-only completion is insufficient.
5. Expand structured engine logs with subsystem, severity and explicit engine/editor/game origin/context, lifecycle/asset/build/script failures and actionable details. Avoid per-frame spam; bound storage and preserve useful failure context across worker threads.
6. Add Scene optimization/debug view modes, including **Unlit**, triangle counts/density and other supported geometry/render-cost views comparable in purpose to UE. Explain the metric/legend, preserve picking/gizmos and restore normal rendering without mutating saved materials or gameplay settings. Validate mode costs and compatibility with the render graph.

### 5.10. In-editor visual-script compilation and selective Save All — M

The editor now routes exit, project switching and window close through Save All. Content Browser has a Save All button. Compile previews track live document revisions and dependency contents, including timestamp-preserving edits. Tests cover partial writes, retry and companion path conflicts. Scene scripts, content-based dependency invalidation and close review are integrated. See [console, graph and package workflows](docs/CONSOLE_GRAPH_AND_PACKAGE_WORKFLOWS.md).

- [x] Route both the window close button and **File → Exit** through one dirty-document dialog listing every modified scene, Actor and other asset, including inactive tabs. Offer **Save Selected**, **Save All**, **Don't Save** and **Cancel**. Confirm before discarding unchecked changes. Cancel or failed writes must keep the editor open with unsaved work intact.

- [x] Visual Script and Actor graph Compile action with shared export validation, C11 generation, diagnostics and last successful preview. Compile does not invoke the native compiler.
- [x] File → Save All (Ctrl+Alt+S) lists dirty scenes, graphs, Actors, materials, animation documents, timelines, project settings and input actions. Companion files are grouped. Build checks outstanding documents and save failures.
- [x] Scene Compile action, live graph/Undo invalidation and parent content fingerprints (including unchanged timestamps), last-valid output retention, unsaved-parent guard and disabled compilation during Play. Real Save All/close button checks cover Cancel, selected scene saves, discard Back, partial failure, retry and persisted scene-script reopen on Linux and Wine. Windows Unicode destination aliases are rejected.

Historical checkpoint after 82b7660: Linux CPU and OpenGL tests passed 60/60, the Content Browser interaction test passed and the MinGW Windows editor linked. Native Windows confirmation remains open. The stage 4 checkpoint supersedes the earlier input, lighting and Windows CI failures. Stages 4 and 5 remain in progress.

Provide a visible Compile action/status in the visual-script/Actor/scene editors to validate and compile graphs directly, with node-linked errors/warnings and clear dirty/out-of-date/success indicators. Use the same resolver/type checking/code generation as exported games; preserve the last valid result on failure and do not require a full game export merely to check a graph. Define safe Play interaction and dependent-graph invalidation.

Add **Save All** opening a review dialog listing every dirty scene/Actor/graph/asset/settings document, with per-file selection, select-all/none and save/cancel. Save only selected files, retain unselected dirty state, report failures accurately and respect dependencies/shared files without silently discarding edits. Integrate shortcuts, native tabs and close/build prompts. Test partial save/failure and reopen persisted results.

Shared 5.9 / 5.10 / 5.12 checkpoint: Linux Release **72/72** and Debug **67/67** CPU/OpenGL checks pass. Windows/MinGW is built with fatal warnings and validated under Wine; the shared batch includes **60 CPU checks**, diagnostic GL modes, real Save All/close buttons and encrypted game exports. Linux/Windows archives are read by the opposite runtime. Switch Debug/Release builds and host NRO layout checks pass. Native Windows hardware and physical Switch remain in 5.18. Current package/temporary-storage/key limitations are documented in [the workflow guide](docs/CONSOLE_GRAPH_AND_PACKAGE_WORKFLOWS.md). GitHub Actions verification follows the push; local validation is distinct from native hardware certification.

### 5.11. Object references, widgets and richer visual-script data — L

- [x] Explicit Actor Class / Actor Reference / UI Widget Reference types, typed pins/defaults and process-monotonic, generation/persistent-identity checked runtime tokens.
- [x] Widget creation, attachment, removal, additive ownership and invalidation. Shared helper tests cover cycles/removal; C11/interpreter parity includes actual widget creation and typed variables.
- [x] Typed Functions / Pure Functions: four inputs, two outputs, scoped slots, 16 call frames, shared 200,000-node event budget, expression/cycle validation and C11/interpreter parity for strings, int64 and typed arrays.
- [x] Struct/Enum assets and property editors, stable identities/member IDs, explicit migrations, schema validation, typed member/array access and encoded-reference transactions.
- [x] Nested Struct fields, array-valued fields and arrays of Structs within explicit inline budgets; recursive-schema rejection, transactional migration, recursive property authoring, named function ports, dependency validation and reference-preserving moves. See [limits and acceptance](docs/RICH_SCRIPT_DATA_AND_INTERFACE.md).

Extend the current limited Actor tokens into explicit **Actor Class**, **Actor Reference** and **UI Widget Reference** types with compatible pins/pickers/defaults, null/type validation and clear runtime/persistent ownership. Add widget creation/spawn/attachment/removal and reference access analogous to Blueprint workflows. Validate object destruction, scene unload, class inheritance, garbage/lifetime behavior and generated/interpreted parity; never reuse stale references as different objects.

Implement user-defined **Functions and Pure Functions** with typed input/output parameters and local variables. Define call frames, scoped lifetime, multi-output wiring, recursion/cycle/budget policy and pure-node evaluation without hidden execution side effects. Support editor authoring, inheritance/overrides where defined, validation/debug diagnostics, serialization and export; preserve old function/event graphs through explicit migration.

Add Content Browser **Struct** and **Enum** asset creation/editing. Support typed fields/defaults/member access and stable enum identities/values, with references/dependency tracking/rename/migration/validation. Integrate variables, arrays, function parameters and object/widget types without silently changing existing serialized values. Update documented current container/type limits only after implementation and tests. All new formats obey 5.2, with explicit diagnostics when 1.0.0-compatible export cannot represent them.

### 5.12. Optional packaged-content protection — M

Completed optional authenticated `ZPKE 1` envelopes with unmodified Monocypher 4.0.2, distinct from [legacy ZPAK v2 obfuscation](docs/PACKAGE_OBFUSCATION.md). Encryption covers the whole archive, including streams, graph assets and localization. v1/v2 readers remain available. Generated/native outputs stay outside the archive. See [key, storage, compatibility and validation policy](docs/CONSOLE_GRAPH_AND_PACKAGE_WORKFLOWS.md#encrypted-packages).

- [x] Project Settings key entry/generation/rotation, project-local Git exclusions, optional offline key shipping or host-supplied key, atomic restricted-permission key writes and secret-free diagnostics.
- [x] Chunked authenticated I/O, full verification before mounting, bounded working memory and private temporary archive cleanup. Missing/wrong keys, corruption, truncation, unknown envelopes and temporary storage failures have diagnostics.
- [x] Package ABI 3 capability gates and SDK/license propagation, Linux/Windows cross-reader checks and actual encrypted game exports with live graphics-menu changes. Turning encryption off restores v1 packaging and removes stale offline keys. Physical Switch validation stays in 5.18; compilation and NRO checks are tracked in the shared batch report.

Add optional encryption/obfuscation of `data.zpak` and packaged compiled `.zgraph`/text localization data, configured with a project-specific key in Project Settings. Define exactly which build outputs are covered: source graph assets, generated/intermediate/native outputs and runtime localization representations have different packaging paths. Clearly distinguish encryption from obfuscation and document client-distributed key limitations without claiming absolute extraction prevention.

Use established cryptographic libraries and supported formats for encryption; define key input/storage, access controls, secret-free logs/version-control defaults, key rotation and clear missing/wrong-key errors. Keep the feature optional, default behavior compatible, and original source assets intact. Test functional round trips, corrupt/missing-key handling, loose/packed behavior, export reproducibility policy and platform interoperability. Do not invent cryptographic algorithms or weaken existing protection. Version package changes through 5.2 and report incompatibility explicitly for old readers rather than silently producing unusable 1.0.0 builds.

### 5.13. Built-in Russian and Japanese localization — M

- [x] Persistent language selectors and initial English/Russian/Japanese interface tables.
- [x] Translate package-key controls and their result messages; retain language-independent stored status text so switching language updates the displayed result.
- [x] Shared built-in catalog with 1,441 stable-key English/Russian/Japanese rows, translated static captions/node titles/combos, stable ImGui IDs, placeholder checks and complete catalog glyph coverage in the licensed compact font subset.
- [x] Shared static and rendered diagnostic/caption coverage, safe substitution of filenames/values, language-independent stored results and defined English fallback for external/unregistered messages.
- [x] Bundled catalog glyphs, expanding captions, Cyrillic/Japanese composition/commit bridge and language persistence checks across editor and native Hub. Native OS IME and hardware visual acceptance remain in 5.18.

The editor and native Hub now share the built-in interface catalog and retain persistent language selectors. Static editor/Actor/asset controls, node titles and common combo values are translated. Rendered diagnostics, composition/commit support and language persistence use the same catalog and platform bridge; physical input-method acceptance is tracked separately in 5.18. See [implementation, limits and checks](docs/RICH_SCRIPT_DATA_AND_INTERFACE.md).

Ship Russian and Japanese interface translations with the engine, alongside English, without requiring a separate language-pack download. Cover the editor, Zephyra Hub, settings, Actor/asset editors, menus, tooltips, dialogs, build/install progress and user-facing diagnostics. Provide a persistent language selector in Editor Settings and Hub, a defined English fallback for missing entries and stable translation keys independent of project asset names or serialized identifiers. Keep engine interface localization separate from each game's localization data and preserve the 5.2 project compatibility contract.

Bundle appropriately licensed fonts with Cyrillic and Japanese glyph coverage; reuse the Unicode/shaping infrastructure from 2.5. Verify glyph rendering, text entry/IME, layout expansion and clipping in all supported interfaces, plus switching languages and restarting. Check translation completeness and placeholders automatically and review Russian/Japanese terminology and usability before release.

### 5.14. OpenXR backend and VR lifecycle — L

- [x] Optional `zephyra_xr` C API with pinned official headers/license, dynamic loader and available-extension discovery; ordinary builds have no XR dependency.
- [x] Desktop WGL/GLX bindings, actual GL requirements, HMD/system, stereo swapchains, LOCAL/VIEW/optional STAGE spaces and clear desktop fallback diagnostics.
- [x] State events, predicted wait/begin/end, located views/head/hands, image ownership/retry, focus/tracking release, scheduled reference changes and teardown/recreation contract.
- [x] Linux/Windows compilation, dispatch/failure fixtures and published coverage matrix. Physical runtime/headset acceptance stays in 5.18; stereo presentation stays in 5.16.

Implementation and limits: [OpenXR backend and rig](docs/OPENXR_BACKEND_AND_RIG.md).

Use the [OpenXR standard](https://www.khronos.org/openxr/) and [loader contract](https://registry.khronos.org/OpenXR/specs/1.1/loader.html). Verify header/loader versions, licenses and actual OS/runtime/graphics bindings before implementation. Application support is not an XR-runtime implementation or conformance claim.

Optional C-API module: runtime/extensions discovery → instance/system/graphics requirements → session/reference spaces (view/local/stage where available) → swapchains/state events. Implement wait/begin/end frame, predicted display time, located views/poses/tracking validity, focus/session loss/pause/resume/shutdown/restart. Check required GL version/binding explicitly: not every runtime accepts GL 3.3. Unsupported configurations need clear diagnostics/desktop fallback without forcing a new backend on ordinary games.

Start with available Windows/Linux desktop VR hardware and publish the tested matrix. Android standalone XR, AR/passthrough, eye tracking and vendor extensions require separate capability-gated tasks. Do not declare Switch an XR target without a verified stack.

### 5.15. XR rig, actions and interaction — L

- [x] Meter-based origin/head/grip/aim rig, head-pivot snap/smooth turn, recenter and reference-change continuity with explicit Actor/physics ownership.
- [x] Controller actions/profiles, existing Input Actions remap/deadzone/haptic adapter, reconnect/one-hand assignment and released input on focus/tracking loss.
- [x] Reachable-navmesh teleport, comfort/fade requests, full-transform grabs with body restoration, physics rays and independent controller UI capture.
- [x] Actual world-space Canvas rendering with depth/state checks and one head-local spatial-audio/HRTF listener adapter.
- [x] Joint lifecycle/rig/Canvas tests. Physical profiles/haptics/seated/standing/long-session checks remain in 5.18. Optional hand-tracking/vendor extensions remain capability-gated follow-up work.

Implementation and limits: [OpenXR backend and rig](docs/OPENXR_BACKEND_AND_RIG.md).

XR origin/head/hands, meters/coordinate conventions, recenter/reference-space changes, grip/aim/pose/buttons/axes/interaction profiles and released actions on focus/tracking loss. Integrate existing maps/remapping/haptics through an adapter without confusing tracked poses with Actor/physics/root motion.

Provide navmesh teleport, comfort settings/snap/smooth turn, grab/interact, ray/controller UI selection and world-space UI. Drive the spatial-audio listener from the head once, avoiding double rotation/HRTF. Hand tracking/extra haptics require extensions and controller fallback. Verify hands/profile changes/hot-plug/seated/standing/tracking loss, retaining desktop controls in the same project.

### 5.16. Stereo render graph and VR quality — L

- [x] Runtime eye images, off-axis projections/poses, acquire/wait/render/release and projection-layer submission, plus desktop mirror.
- [x] Independent eye framebuffers/depth/temporal histories/occlusion resources, shared head-centred LOD choice and independent lighting/shadow preparation.
- [x] Existing HDR/depth/shadow/opaque/transparent/post graph, per-eye MSAA/FXAA/TAA and effect fixtures, runtime-owned distortion/reprojection and composited comfort fade.
- [x] Application CPU/GPU timing, refresh budget, budget overruns and predicted-display gap diagnostics. No headset performance claim is made from synthetic/mirror figures.
- [ ] Complete the explicit stereo image/comfort matrix, including LUT/camera-cut cases, and measure defaults/latency/missed frames on declared headsets in 5.18. Multiview/foveation stay gated on separate capability implementations.

Current implementation and stop-boundary evidence: [OpenXR backend and rig](docs/OPENXR_BACKEND_AND_RIG.md).

Per-eye views/projections/runtime swapchains; acquire/wait/render/release, composition layers and desktop mirror. Integrate HDR/depth/shadows/transparent/post passes, per-eye temporal history/previous poses/aspect/viewports/color space/near-far and stereo-aware culling. Share lighting/shadow preparation only where valid; never reuse a single desktop TAA history for stereo.

Validate AA/SSR/AO/DoF/motion blur/fog/LUT under stereo/head movement. Set measured comfort/performance defaults with optional effects. Establish correct two-pass stereo before capability-gated multiview/instanced stereo/foveation. Runtime compositor owns reprojection/distortion. Measure CPU/GPU budgets/missed frames/latency against headset refresh; mirror FPS is not proof of 90/120 Hz VR.

### 5.17. XR editor, builds and examples — M

- [x] Optional ZXR 1 project settings, runtime/GL preflight, XR Play/Game mirror, Stop/input/audio/vsync restoration and pose/controller/session/timing diagnostics.
- [x] Separate ordinary/XR Release/Debug players, SDK capability/manifest checks, optional source linking, packed export/fallback and OpenXR license propagation.
- [x] XR AOT entry/archive staging and compiler adapters implemented without adding XR code to ordinary entry objects.
- [x] Editable desktop/VR example: locomotion, teleport, grab, controller proxies, world-space localized UI, spatial audio and persistent input/quality/volume/language preferences.
- [x] Linux 80/80 and Windows/Wine 78/78 combined suites, including joint XR export/editor/GL checks; warning-clean Linux/MinGW builds. Final affected XR reruns are recorded in the implementation report.
- [ ] Validate actual XR AOT kit installation/link/run for the supported host/target/profile matrix and integrate any remaining packaging corrections. Fixture coverage does not replace this acceptance.
- [ ] Add an explicit configurable GL context request if needed by the accepted runtime matrix. Current windows request GL 3.3; XR checks the actual version and provides clear desktop fallback when requirements are unmet.
- [ ] Native runtime/headset/driver reproduction and installation matrix, haptics/reconnect/long-session acceptance: finish with physical checks in 5.18.

Current implementation and stop-boundary evidence: [OpenXR backend and rig](docs/OPENXR_BACKEND_AND_RIG.md), [example](examples/xr/README.md).

Project XR enable/capabilities/rig; XR Play mirror/safe Stop/input restore; pose/controller/session diagnostics and frame timing. Include optional XR dependencies only in XR builds; ordinary games/editor launch without XR runtime. Preflight missing runtimes/bindings where detectable.

One project supports desktop/VR locomotion/interactions/hands/world-space localized UI/3D audio/persistent settings. Document tested headsets/runtimes/drivers/reproduction/install/build/fallback; do not redistribute closed vendor components without rights.

### 5.18. Compatibility baseline, hardware validation and release 1.0.0

Carry-forward physical checks from 5.4/5.6/5.7/5.8 (implementation and automated checks complete):

- [ ] Native Windows module/launcher behavior and NTFS cache relocation.
- [ ] Windows/Linux multi-monitor DPI transitions, removed-monitor placement and taskbar ownership.
- [ ] Physical Switch execution, startup, memory and performance for renderer profiles.

Freeze immutable fixtures for projects, scenes, prefabs, scripts, rigs, UI, localization, input, assets and packaging. Exercise open, save, reopen, export and run on supported targets. Reject unsupported major versions without modifying originals. Require future 1.x releases to migrate these projects losslessly. Test both loose and packed deployments.

Validate headset interaction, haptics, long sessions and reconnects on declared devices. Measure flat and stereo performance, memory and sizes. Resolve blockers, publish known limits, upgrade instructions and licenses, then tag and distribute 1.0.0.

## Historical verification record

Roadmap 5.5/5.7/5.8 combined validation: Linux Release **70/70** and Debug **65/65**, including OpenGL, with no skips; Windows under Wine **58/58** CPU checks and **6/6** affected Debug checks. Native property-workspace smoke checks pass on Linux and Wine for tab reuse, Undo/Redo, Save All, persisted audio defaults and independent input maps. Switch Debug/Release NRO structures pass the host checker. Native Windows hardware and physical Switch execution remain 5.18 gates. Full results and compiler coverage: [scene scripts and asset properties](docs/SCENE_SCRIPTS_AND_PROPERTIES.md).

These measurements describe their original fixtures/configurations, not current universal performance guarantees. Later packages supersede suite counts without invalidating earlier evidence.

### Package 2.1–2.2

Core/editor/examples built. **35 CPU tests**, **7 real Mesa/SVGA3D OpenGL 3.3 tests**, and **35 CPU ASAN/UBSAN tests** passed; animation GL also passed under sanitizers. Leak detection was not claimed. SDL virtual-controller attach/buttons/sticks/disconnect/reconnect passed, not physical rumble. CPU/GPU skinning images matched; root motion stopped at static collision. Warm graph evaluation avoided per-frame allocation. Two-rig sampling and independent scene copies/legacy controllers were checked. Packed Release export/player and editor screenshot smoke passed. Isolated libnx input modules compiled with devkitA64, not a full Switch target. Sanitizers also found/fixed zero-length scene memcpy and an old settings-fixture length; script tests accept CFLAGS/LDFLAGS.

### Package 2.3–2.4

Core/editor/examples/export built; C11 public API wraps isolated C++ Recast/Detour and exported linking includes its runtime. **37 CPU / 7 real GL / 37 CPU ASAN/UBSAN** passed. Two new tests separately passed LeakSanitizer outside sandbox ptrace restrictions.

`ai_polygon_navigation` covered overlapping floors, tiled/partial/unreachable paths, area costs/flags, off-mesh link toggles, `.znav` round trips, reactive abort/budgets/parallel, wall LOS, hearing/vision memory, scene components and standard runtime. On the Linux VM RelWithDebInfo fixture (600 updates at 1/30 s), crowd updates/Detour allocation bytes were: **16 agents ~0.109 ms / 224792**, **32 ~0.269 ms / 252760**, **64 ~0.581 ms / 308696**, **128 ~0.836 ms / 420568**. Island arrivals in 20 s: **16/16, 32/32, 58/64, 73/128**; shared links/destinations queue. Nav tiles occupied **12356 bytes**, excluding query pools/wrappers/allocator overhead/build scratch; live tracked allocations returned to zero. This is crowd-update cost, not game FPS.

`audio_advanced` covered virtual/real transport/priorities, stale handles, HRTF ITD/channel energy, buses/EQ/snapshots/reverb, WAV zpak, OGG 44.1→48 kHz/seek/events/cooldown/concurrency, queue overload, scene copy and full-queue shutdown. Mixer engine allocations were absent. Music rings use **65536 bytes/stream, up to 8 streams**, excluding codec/worker state; static mixer state is about **2.16 MiB BSS**, independent of track duration. Short clips/events use decoded caches.

The generated 24-agent/two-floor/off-mesh example with 60-second streaming music ran 90 frames with actual GL/audio, opened in editor and passed packed Release-player launch/render/normal close. A local signed-overflow patch in DetourCrowd hashPos2 is documented in `third_party/recast/README.zephyra.md`; Zlib notices remain. Measured HRTF, middleware banks, live carving and full visual authoring were not claimed.

### Package 2.5

Vendored Unicode builds/export notices passed. `ui_runtime_unicode` covered shaping/fallback/Latin/Cyrillic/CJK/Arabic, bidi clusters/marks/wrap/newlines/caret/hit testing, empty/malformed UTF-8, flex freezing/shrink/wrap/scale/picking/cache, bindings/lifetimes/feedback, inheritance/cycles, navigation/transitions/invalidation, scenes, IME preedit/commit/scroll and localization/plural/format/transaction rollback. A warm 2000-update small CPU fixture allocated no engine memory and measured about **0.00062 ms/update**, without rendering; not game FPS or a large-UI benchmark.

`ui_unicode_gl` verified actual FBO glyph pixels and image stability after atlas growth. The 24-agent/streaming-music/animated-character/localized-menu demo was checked at 1280×720 and 800×720, Russian/Arabic, wrapping/scrolling, editor Inspector and reviewed screenshots. Menu CPU font cache was about **17.37 MB**, GPU atlas pages another **12 MiB**, and `sizeof(ZUI)` **1240 bytes** on this ABI. Arabic 800×720/120 frames measured approximately **0.416 ms update / 41.658 ms total frame**; 1280×720 during parallel checks **0.448 / 63.568 ms**. Mesa/SVGA3D VM, VSync and cold start make these unsuitable as clean FPS benchmarks; empty-game FPS was not measured.

ASAN found a zero-length libunibreak IME call; the adapter now skips empty arrays and validates UTF-32 code points without modifying upstream. Deterministic malformed/high-byte fixtures were added. Final **46/46 CTest with 8 real GL**, **38/38 CPU ASAN/UBSAN**, separate Unicode GL sanitizer and four external LeakSanitizer checks passed. Packed Unicode Release export/player and Russian/Arabic editor smoke passed. Native IME services, Windows/Switch and physical controllers remained explicit stage 4 gates.

### Windows test-build follow-up: online catalog and packing

Hub 0.2.1 discovers indexed GitHub prereleases, resolves package URLs against
uploaded assets and falls back to the Pages catalog. TEST ONLY status is visible;
failed refresh retains cached packages and reports the endpoint. Prebuilt
Linux/Windows/Switch export plugins are indexed for the appropriate hosts.
AOT compiler kits remain optional and separate from these prebuilt plugins.
Build Game's zpak checkbox now persists before export; the Windows Wine GUI
regression clicks it on/off, checks packed/loose outputs and verifies saved settings.
Package obfuscation is under Project Settings / Build; cryptographic encryption
is not implemented. Physical Windows confirmation remains a manual gate.


### Desktop UX follow-up — Hub 0.3.0 and Windows AOT

The 21-item desktop follow-up is implemented. [Usage and validation](docs/WINDOWS_UX21.md). Release still follows stage 5; these packages are TEST ONLY.

1. [x] Optional Windows-host/native-Windows AOT kit in Hub; Release/Debug × Mixed/2D/3D compile-and-run matrix with source graphs removed.
2. [x] Choose, display and persist the installation library path; retain discovery of earlier installations.
3. [x] Launch Editor without an empty project argument; test both empty and space-containing project arguments on Linux and Wine.
4. [x] Report installed Switch exporters and their locations in Offline Plugins.
5. [x] Branded title bars for editor, launcher, Hub and auxiliary documents, with minimize/maximize/restore/close and resizing.
6. [x] Persistent Console text-size control.
7. [x] Minimize Hub to the taskbar after launching the editor; keep it running and throttle the background loop.
8. [x] Concise public repository descriptions and topics for engine and Hub.
9. [x] Enable Move/Rename/Delete review with a Save All path for dirty documents; prevent the saved pending scene edit from becoming dirty again. Delete targets Content Browser assets.
10. [x] Package genuine Debug desktop players for Mixed/2D/3D. Keep Release GUI and Debug console PE subsystems.
11. [x] Render stat overlays in Game preview as well as Scene.
12. [x] Apply project VSync to main/auxiliary swap chains and expose `vsync on/off/1/0` in editor and Debug runtime.
13. [x] Case-insensitive Console filters/suggestions/command names and settings/Hub searches, with Unicode folding for text filters.
14. [x] Multi-select type-filter popup and an optional selected-type panel before the folder tree.
15. [x] Collision-free Duplicate default filename.
16. [x] Ctrl/Shift-click, mouse marquee and Ctrl+A asset selection; reference-aware multi-delete review.
17. [x] Per-account Windows .zproject registration during installation or from Editor Settings; accept a project file as the editor argument.
18. [x] Complete 5.8 immediate creation and inline rename, including collision/cancel, stable-ID and scene-reference GUI checks on Linux/Wine.
19. [x] Automatic startup release/asset refresh and update availability controls; preserve cached catalogs after failure.
20. [x] Minimize/maximize/restore controls in the auxiliary Actor/settings workspace, with retained tabs/context.
21. [x] Native OS file/folder pickers in Hub, with an internal fallback when unavailable.

Combined automated checks pass on Linux and Wine; final package/catalog installation, archive CRC/hash checks and TEST ONLY publication accompany this checkpoint. Physical Windows/Switch checks remain separate from Wine validation.
