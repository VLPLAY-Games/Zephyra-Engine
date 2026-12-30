# Scene scripts, asset properties and warning gate

These additions implement roadmap 5.5, 5.7 and 5.8. They remain development
features until the project release gates are complete.

## Scene-owned visual scripts

Save a scene under `Assets/`, open **Window → Scenes**, then expand **Scene visual
script**. **Create / Open Scene Script** creates a sibling `.scene.zgraph` with
Start, Update and Scene End events. An existing graph may instead be assigned in
**Graph asset**. Save the scene to persist that assignment. No entity is allocated
to host scene state. Scenes with no assigned graph keep their previous behavior.

`On Start` is Scene Begin for this owner; `On Update` is Scene Update; `On Scene
End` runs before Stop, scene replacement or additive unload destroys its objects.
Actor variables initialize first, scene Begin runs next, then Actor Start runs.
Each scene graph owns independent typed variables, arrays and delayed actions.
The same graph loaded into two additive instances does not share that state.
Scene Update runs before Actor Update. Event execution uses the same interpreter
and generated C11 script API as Actor graphs.

Use **Scene Object (persistent ID)** to obtain an Actor reference, then existing
Get/Set Actor Variable nodes to communicate with that Actor. The picker writes
the object's decimal persistent ID; that text preserves all 64 bits instead of
routing an ID through a floating-point wire. References resolve within the source
scene instance. Identical source IDs in two additive copies resolve to different
runtime objects. Reference tokens are generation checked and become invalid on
object deletion/unload; they are not save-game identifiers.

**Load Scene Additive** queues background preparation using the scene streaming
system. Activation mounts that source into the runtime world and starts its
scene program. **Scene Instance** returns its owner; **Unload Scene Instance**
defaults to `-1`, meaning this additive owner. Primary instance `0` cannot be
unloaded this way. Full scene replacement still uses Load Scene. There are at
most 63 additive owners alongside the primary, 4096 streaming requests per
runtime and 64 scene programs. Capacity failures are reported, without creating
partially initialized script owners. Nested runtime mounts are rejected.

The public C API provides `z_scene_mount`, `z_scene_resolve_object`,
`z_runtime_scene_request`, `z_runtime_scene_instance`, and
`z_runtime_scene_unmount`. Live runtimes must unload through the runtime wrapper
between updates so End executes before removal. Bare `z_scene_unmount` is for
non-running preview/data worlds. Hosts replacing a scene must call
`z_runtime_scene_will_change` before releasing the old world, then
`z_runtime_scene_changed` after installing the new world. `z_runtime_free` closes
remaining owners. End handlers cannot queue further loads/spawns/timers.

Unloading cancels that owner's timers and pending prefab spawns; spawned trees
inherit the creating scene owner. Objects from other layers temporarily parented
to the unloading layer are detached with their world transforms preserved.
Editor Play uses a composed copy of the edited scene and active additive layers;
Stop restores the authoring scene. Runtime mount metadata is never serialized as
ordinary authored entities. Saving a running composed world is not a persistence
mechanism: save the original scene assets and `.zscenes` configuration instead.

The optional `scenescript` field extends `ZSCENE 1`; existing files remain valid.
Generated script ABI is now **2**. Rebuild SDK/player/AOT packages together with
this engine; stale compiler kits are rejected through `script.abi`. Desktop
module layout versions were advanced as well. This changes binary SDK
compatibility, not project asset compatibility.

The later console/Compile/package checkpoint adds package ABI 3 and desktop
module ABI Linux 10 / Windows 11. See [current workflows and validation](CONSOLE_GRAPH_AND_PACKAGE_WORKFLOWS.md).

## Property documents

Content Browser **Properties**, or double-clicking a supported property asset,
opens a document tab in the associated native workspace. Reopening focuses the
same document. Each document keeps its own draft and participates in Undo/Redo,
Save All, close review and editor shutdown. Import/build/Play prevent writes.
Saving stages and validates the draft before atomically replacing the source;
external modifications require reload/conflict resolution. Reload does not discard
a dirty draft. Source editing is limited to 2 MiB. Linked paths are read-only.

For WAV, OGG, MP3 and FLAC, **Properties** exposes default volume, loop, pitch,
pan, bus, voice priority and streaming preference. Preview plays the draft through
the editor bus. **Move source and update references** uses the Content Browser
transaction, including reference rewrites, sidecar move and content Undo. Save
open drafts before moving their sources.

Defaults persist in `<clip>.zaudio` (`ZAUDIO 1`), an internal sidecar hidden from
the browser. Moving, duplicating and deleting the clip handles its sidecar in the
same transaction; cooking copies it alongside the clip and tracks it for cache
invalidation. Missing sidecars mean identity defaults. Invalid defaults reject
playback rather than silently using damaged settings. Streaming currently
requires pitch 1 and is validated accordingly.

New Audio Sources enable **Inherit clip defaults**. Their Volume is a gain
multiplier; bus, loop and streaming come from the clip. Disable inheritance for
explicit per-instance playback settings. Existing scene files without the
optional `audiodefaults` field retain their explicit behavior. Script Play Sound
uses the clip defaults and its Volume input as a multiplier. Low-level mixer
calls and Audio Event layer parameters are explicit overrides. Script Play Music
retains its explicit music-stream behavior.

Input property documents edit their own `.zinput`, including contexts,
priorities/consumption, action names/types, binding kinds/codes/scales, thresholds
and stick dead zone. They do not replace a different project's global map.
Saving the project's default `Assets/input.zinput` reloads that map; conflicting
unsaved Project Settings edits must be resolved first. A validated Source tab is
available for all serialized fields.

### Capability audit

| Extensions | Property workflow |
| --- | --- |
| `.wav .ogg .mp3 .flac` | Structured playback defaults, draft preview, importer and reference-aware move |
| `.zinput` | Structured contexts/actions/bindings and validated source |
| `.zpipeline` | Common structured quality settings and validated complete source |
| `.zaudioevent .zbt .zloc .zatlas .zspline .zscatter` | Source editing with the native format loader as validator |
| `.zfont` | Validated face/fallback source and font preview |
| `.cube` | Validated 3D LUT dimensions, domains and RGB sample count |
| `.json .txt .glsl .vert .frag .zshader` | JSON validation or text editing; GPU shader compilation belongs to the renderer |
| `.zactor .zgraph .zscene .zprefab` | Dedicated Actor/Graph/Scene/Inspector workflows; read-only source inspection here |
| `.zmat .zshadergraph .zanim .zctrl .ztimeline .zanim3d .zskel2d` | Dedicated material, animation and skeleton editors |
| `.zscenes` | Read-only source inspection; Scenes panel owns streaming configuration |
| `.znav .zheight .zbrush` | Read-only binary metadata; Level Tools owns baking/modeling |
| `.png .jpg .jpeg .ico .bmp .tga .hdr .psd .ase .aseprite` | Image preview where supported; native import properties otherwise |
| `.ttf .otf` | Font preview and import properties |
| `.obj .gltf .glb .fbx .usd .usda .usdc .usdz` | Mesh/import properties, including simplification and LOD |
| Unregistered extensions | Explicit read-only metadata/source inspection, no invented editable schema |

`.zproject` is owned by Project Settings. `.zmeta`, `.zimport`, `.zaudio` and
`.zassets` are service files, not standalone content types. Binary formats are
never presented as an empty editable form. Native loaders remain authoritative
for their supported schemas; source editors do not add unsupported format
features.

## Warning regression gate

Configure with `-DZEPHYRA_WARNINGS_AS_ERRORS=ON` to make the existing warning
levels fatal. This adds `-Werror` on GCC/Clang or `/WX` on MSVC without suppressing
warnings or removing features. Clean warning CI builds the default engine,
editor, tools and examples in Debug and Release on Linux GCC and Windows UCRT64
GCC; the Switch workflow covers both configurations with devkitA64. Renderer
profile CI also enables the gate. MSVC is not an established supported desktop
module toolchain and is not claimed as tested by this matrix.

HarfBuzz retains Debug symbols in Debug and omits them in non-Debug builds. The
graph-inheritance ancestor prefix now uses its existing checked length for the
copy, avoiding a false truncation diagnostic without hiding compiler warnings.
The key-name ring buffer now fits a complete signed numeric key code; this also
resolves the devkitA64 Debug truncation diagnostic.

## Combined validation

| Configuration | Result |
| --- | --- |
| Linux GCC 13.3 Release | Full default build with fatal warnings; 70/70 CPU/OpenGL tests, no skips |
| Linux GCC 13.3 Debug | Clean full default build with fatal warnings; 65/65 CPU/OpenGL tests, no skips |
| Windows cross-GCC 13-posix Release | Full default build with fatal warnings; 58/58 CPU tests under Wine |
| Windows cross-GCC 13-posix Debug | Clean full default build with fatal warnings; 6/6 affected script/input/audio/property tests under Wine |
| Switch devkitA64 15.2 Release and Debug | Clean builds with fatal warnings; both NROs pass the host structure/content checker |
| Native document UI | Linux and Wine: tab reuse, property Undo/Redo, Save All, persisted clip defaults and an independent input map pass |

Final build logs contain zero compiler warnings at the established warning level.
The Windows Debug test setup needs the matching GCC runtime DLLs on its search
path; the local run stages those DLLs beside the test executables. Native CI gets
them from its UCRT64 toolchain environment. Wine tests do not establish native
Windows driver/IME/DPI behavior. Switch checks validate compilation and NRO
structure, not physical console execution. Those hardware gates remain in 5.18.
No new binary release was published for this change.
