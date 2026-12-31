# Zephyra Engine

Zephyra is a 2D and 3D engine with a C11 runtime, C++ middleware and a C++17 Dear ImGui editor. Visual scripts can run in the interpreter or compile ahead of time to C11. The project is completing stages 4 and 5 of the [roadmap](ROADMAP.md). These are development builds.

[Zephyra Hub](https://github.com/VLPLAY-Games/zephyra-hub) · [Asset store](https://vlplay-games.github.io/zephyra-assets/) · [Demo project](tests/fixtures/v1) · [Build and hardware checks](docs/RELEASE_CANDIDATE.md) · [Apache 2.0](LICENSE)

## Quick start

1. Download the latest **TEST ONLY** [Zephyra Hub package](https://github.com/VLPLAY-Games/Zephyra-Engine/releases/tag/test-desktop-ux21) for your OS, extract it and start Hub. It checks the online test catalog automatically. Choose an installation location, an engine and optional export/AOT plugins before installation. Offline bundles also support **Open local catalog** with `index.json` beside their ZIP packages.
2. Open **Engines & Plugins** and select an engine and optional Beta build plugins. Review the download and disk sizes, then choose **Install / Update**. A patch such as 1.0.3 replaces 1.0.2 with one rollback copy. A new line such as 1.1.0 installs alongside 1.0.x. Keep projects outside the installation directory.
3. Choose **Launch editor** to create a project or browse recent projects. Hub’s **Library** shows the same recent projects and lets you search or add an existing `.zproject`. Select an engine and double-click a project to open it. For a standalone editor installation, extract the entire package and launch `zephyra_editor` or `zephyra_editor.exe`.
4. With the project closed, select it in Hub’s **Library**. Open **Assets** and choose **Install into project** or **Install local ZIP**. Hub checks the engine version, package size and SHA-256 before installing. For an open project use **Window → Asset Store** inside the editor. The editor includes a catalog snapshot and supports local ZIP installation. The Starter pack includes 26 files.
5. Choose **Play** to preview. In **Build Game**, select a target and run **Verify Toolchain** before building. Desktop games need their project settings, assets or `data.zpak`, and license notices. Switch builds embed game data in RomFS.

## Platforms and export

| Target | Current coverage |
| --- | --- |
| Linux x64 | Native editor, Release player, CPU tests and OpenGL 3.3 validation |
| Windows x64 | MinGW Release, native CI smoke tests and Wine export. Release games use the GUI subsystem. Manual DPI, IME and hardware checks remain open. |
| Nintendo Switch 1 homebrew | Experimental libnx/EGL player and NRO packaging from Linux and Windows (Wine). See the [hardware checklist](docs/RELEASE_CANDIDATE.md#switch-1-hardware-checklist). |

Portable Release export uses a prebuilt player with interpreted graphs by default. Optional Linux-host AOT kits compile generated C11 script code for Windows and Switch. See [local packages and compiler kits](docs/RELEASE_CANDIDATE.md#local-hub-catalog). Game size depends on target and linkage. The Linux-to-Windows AOT test with one graph produced a 3,817,984-byte executable before game data and notices.

The [native asset coordinator](docs/ASSET_PIPELINE.md) handles import and export. FBX uses an optional Assimp CLI. A native reader handles a subset of ASCII USDA. See the [AI and audio example](examples/ai_audio/README.md) for navigation, behavior trees, mixer and streaming coverage.

Content Browser includes category filters and case-insensitive type/extension search.
Console Fullscreen/Restore preserves its docking layout through window resizing,
with distinct import, build, warning and error colors. These editor checks run on
Linux and under Wine, alongside the native Release validation workflow.

Zephyra is licensed under [Apache 2.0](LICENSE). Third-party components retain their individual licenses.

## Desktop modules and Actor documents

Desktop builds provide thin `ZephyraEditor` / `ZephyraPlayer` launchers and separate
runtime/editor libraries. Versioned module contracts check public layouts,
compiler and Debug/Release configuration before entering the application.
Portable SDKs can select 2D, 3D or Mixed renderer archives/players. See
[desktop modules and SDK profiles](docs/DESKTOP_MODULES.md).

Actor documents and Project/Editor Settings share an owned native workspace.
Each Actor has Viewport and Event Graph tabs; new Actor graphs are stored inside
`.zactor` while existing external graphs remain supported. Scene Hierarchy has
persistent nested folders with cycle-safe reparenting and scene history.
See [workspace ownership and validation](docs/EDITOR_WORKSPACE.md).

These stage 5 additions are available as **TEST ONLY prereleases** on
[GitHub Releases](https://github.com/VLPLAY-Games/Zephyra-Engine/releases).
See [changes, checks and package instructions](docs/TEST_BUILD_54_56.md).
They are experimental builds, not release 1.0.0. Physical Windows/Switch and
multi-monitor validation gates stay listed in the [roadmap](ROADMAP.md).

## Scene scripts and asset properties

Scenes own Begin/Update/End visual scripts, independent additive-instance state
and generation-checked object references. Audio and Input Actions have property
documents with validation, Undo and Save All; other registered formats expose
dedicated editors or honest source/metadata inspection. See
[scene scripts, property capabilities and warning CI](docs/SCENE_SCRIPTS_AND_PROPERTIES.md).

## Console, Compile and protected packages

Scene/Game statistics include frame, draw, memory and available CPU/GPU timing
overlays. Console suggestions support selection and completion; structured logs
identify engine/editor/game context. Graphics graph nodes share validated quality
settings with the previews. Compile preserves the last successful C11 result and
tracks parent/source changes. Save All and close review preserve unchecked or
failed documents for retry.

Project Settings -> Build offers optional authenticated package encryption with
a local project key, separately from legacy obfuscation. Client-shipped keys and
temporary plaintext storage have explicit limits. Rebuild old SDKs for package
ABI 3. See [console, graph and package workflows](docs/CONSOLE_GRAPH_AND_PACKAGE_WORKFLOWS.md).

## Build

Install CMake, Ninja and a C/C++ toolchain. For an extracted Linux package, run `./install-desktop.sh` beside the executable to add a per-user application menu entry. Rerun it after moving the folder.

```bash
cmake -S . -B build -G Ninja
cmake --build build
./build/editor/zephyra_editor            # opens the editor project browser (recent projects / new project)
./build/editor/zephyra_editor <project>  # open a project folder directly
```

Projects live outside the engine folder (default `~/ZephyraProjects/<name>`), each with a `<name>.zproject` file and an `Assets/` folder.

Linux needs X11, libcurl and OpenGL development headers. Windows uses Win32/WGL.

## Layout

- `engine/` - C core: platform (X11/GLX, Win32/WGL), GL loader, 2D batch renderer, scene/entities, serialization
- `editor/` - editor: hierarchy, inspector, scene/game views with gizmos, content browser, console, undo/redo, play mode
- `third_party/` - Dear ImGui (docking), stb

## 2D sprites and skeletal meshes

Sprite Renderer supports named sprite atlases (including matching normal pages), atlas animation clips,
9-slice borders, native skeletal 2D rigs with weighted meshes/skins and crossfades, and custom GLSL
fragment effects with per-sprite parameters and last-good hot reload. Atlas regions and skinned triangles
use the ordered 2D batch renderer. The inspector exposes asset selection, slicing, pose scrubbing and
shader controls. Build `sprite_atlas_pack` to pack extruded PNG pages from source images.

See [the 2D example and format/API guide](examples/sprite2d/README.md) for the demo scene, commands,
asset formats and current limits (including no direct Spine import or visual rig authoring yet).

## 3D

Scenes become 3D when the primary camera is **Perspective**. Same entities, hierarchy, prefabs, scripts and UI as in 2D: the transform
gained Z, X/Y rotation and Z scale (right-handed, Y up, cameras and lights look down -Z).

- **Meshes and models:** `Mesh Renderer` with primitives (cube, sphere, plane, cylinder, capsule, cone, quad), Wavefront `.obj` and
  **glTF 2.0** (`.gltf` / `.glb`, embedded or external buffers and textures). glTF brings node hierarchies, PBR material factors,
  base-colour and normal textures, **skins and keyframe animation** (translation / rotation / scale, linear and step; 64 joints per skin).
  Pick the clip in the Mesh Renderer, or script it with *Play Model Animation*.
- **Materials:** shared `.zmat` assets, graph-generated or custom GLSL material shaders, 16 vec4 parameters, four graph textures,
  per-renderer property blocks, opaque / alpha-clip / sorted transparent modes, double-sided / unlit variants. The **Material /
  Shader Graph** editor has node wiring, undo/redo, source view and an engine-rendered live preview. Vertex deformation and alpha
  clipping use the same material code in color, depth and shadows; invalid shader edits retain the last successfully linked variant.
- **Draw submission:** GPU instancing streams transforms and per-instance tint for compatible opaque/cutout meshes; explicit static
  batching merges compatible geometry with UV2, normal and tangent preservation. Transparent and skinned geometry keeps its own
  draw path. Counters expose actual geometry draws, instance groups and static batches across all geometry passes.
- **Pipeline policy:** scene settings or `.zpipeline` assets control built-in passes, instancing/batching, batch size, exposure and
  ACES / Reinhard / linear tone mapping. The per-view API accepts graph-tracked custom passes at six injection stages, with HDR,
  depth, AO, shadows, caller output and a scratch target. See [material and pipeline examples](examples/materials/README.md).
- **Render pipeline:** OpenGL 3.3 **Forward+** with CPU culling into 32×32 pixel tile frusta, up to 256 directional / point /
  spot lights per view. A backend-independent **render graph** derives read/write dependencies, validates resource initialization
  and cycles, and tracks resource lifetimes. Passes: IBL / baked resources → shadows → depth prepass → SSAO / bilateral filter → light lists →
  sky / opaque → sorted transparent / particles → optional two-pass HDR bloom → post / present. Lighting and transparency accumulate in linear **RGBA16F**;
  exposure, ACES tone mapping and gamma run once at the end. Camera bloom settings operate before tone mapping; existing colour
  grading remains after it. Render targets are pooled for up to eight view sizes; light-list storage is reused.
  `z_render3d_stats()` reports pass count, tile occupancy, shadow/probe/lightmap usage and capacity overflow.
- **Lighting:** directional, point and spot lights plus ambient (Global light); 3×3 PCF **shadow maps** shared across up to eight lights / 32 depth-array layers.
  Every directional light gets four stable, texel-snapped cascades with practical splits, cascade blending and distance fade;
  point lights use six face projections, spots use one map. Resolution, distance, split lambda and depth/slope bias are configurable.
- **IBL:** linear Radiance `.hdr` equirectangular environments (LDR images also accepted), diffuse SH9 convolution,
  GGX-prefiltered specular cubemap mip chains and a split-sum BRDF LUT. Environment intensity / rotation affect sky, diffuse
  lighting and reflections consistently; an empty path uses the procedural sky. Environment resources are cached per view setup.
- **SSAO:** depth-reconstructed view-space normals, 24 hemisphere samples at half resolution and a depth-aware bilateral filter.
  AO affects opaque indirect light, preserving direct lights, emission and transparent objects.
- **Light probes:** add a **Light Probe (3D)** component; bake radiance SH9 from the scene through the CPU BVH tracer. Smooth spatial
  blending supplies local diffuse lighting for moving objects, with environment fallback outside probe volumes. Up to 32 probes per view.
- **Lightmaps:** static primitives, OBJ, static glTF parts and terrain can receive a linear irradiance atlas. The CPU baker traces
  visibility, bake-only direct lights, environment light and optionally one diffuse bounce, including emissive surfaces. Meshes get
  independent non-overlapping triangle UV2 charts with gutters; terrain reuses its unique heightfield UV domain. Multi-part models
  share one versioned `.zlm` asset / GPU atlas. Geometry hashes and world transforms reject stale data after edits. Skinned, animated,
  transparent and dynamic receivers are rejected. Bounced surface colour uses material factors; texture-driven colour bleeding and
  multi-bounce path tracing are not implemented.
- **3D physics** (`physics3d.h`): box / sphere / capsule / **terrain** colliders, `Rigidbody 3D` (static / dynamic / kinematic, rotation
  freeze for characters), impulse solver with friction and restitution, SAT box-box with face clipping, triggers and collision events
  (the same script events as 2D), layers, `z_physics3d_raycast` / `overlap_sphere` / `overlap_box` and frozen snapshots for many queries.
  Nodes: *Set Velocity 3D*, *Move 3D (keep Y)*, *Add Impulse 3D*, *Get Velocity Y 3D*, *Raycast 3D Hit / Distance*, *Is Grounded 3D*.
- **Terrain** component: heightfield from fractal noise or a `.zheight` / image heightmap, baked colour texture blended by height and slope
  (sand, grass, rock, snow, optional detail texture), collider and raycasts. Sculpt with the **Paint tool (T)** in the 3D view
  (LMB raise, Shift+LMB lower; heights are saved to `Assets/Terrain/<name>.zheight`).
- **3D particles:** tick *3D Emitter* in a particle system: cone emission around the entity's +Y axis, gravity in Z, camera-facing
  billboards depth-tested against meshes.
- **3D audio:** positional Audio Sources use the 3D distance to the primary camera and its right axis for panning.
- **Navigation mesh:** the *Navigation Mesh* component bakes a walkable surface inside its box from the scene's colliders and terrain
  (slope limit, step height, agent radius and height tested with physics queries), A* paths with string pulling
  (`z_navmesh_find_path`), node *Move Along Nav Mesh 3D*; *Bake Now* previews the cells in the 3D view.
- **Editor:** the **2D / 3D** toolbar button; RMB + WASD/QE fly, MMB pan, Alt+LMB orbit, wheel dolly, F focus; mesh / light / camera
  picking; move / rotate / scale gizmos; collider, terrain, light and camera helpers; *Entity > 3D Object* (primitives, lights, terrain,
  navigation mesh, physics objects, 3D particles); templates *3D Scene* and *3D Empty*.
- **Scripts:** *Get Position Z*, *Set Position / Translate / Rotate / Set Rotation / Set Scale 3D*, *Set Mesh Color*.
- **Not in 3D yet:** mesh colliders and joints, sleeping and continuous collision for 3D bodies, LODs and occlusion culling, IK and animation blending, terrain texture layers painted by hand, navmesh polygons / crowds /
  off-mesh links, 2D sprites inside 3D scenes.

The public entry points (`z_render3d_scene`, `z_scene_render_3d`, `z_scene_render_final`) use this pipeline automatically.
`ZRenderView3D.exposure` is a linear multiplier (zero means 1); `bloom_intensity` enables HDR bloom with `bloom_threshold`.
The output framebuffer must be single-sample with 24-bit depth, as created by `z_rt_set_depth`; rendering preserves its viewport
and copies scene depth back for overlays. Tile culling conservatively retains the full camera depth range, including transparent
surfaces; it does not read depth back to the CPU. Shadow storage grows to the required layer count, up to 32 layers and eight lights; excess shadow casters are reported
in stats and retain unshadowed direct lighting. Lightmap mesh instances are cached up to 64 per view; model parts share atlas storage.

Pipeline regression tests: `ctest --test-dir build -R render_pipeline --output-on-failure`. The GL test needs an accessible X11
or Win32 display; CTest marks it skipped when a context cannot be created. It checks HDR alpha blending and bloom by reading
pixels, depth transfer, viewport restoration, resizing, light-list overflow, lighting beyond eight lights, shadows and camera FX.

### Material authoring

Use **Window → Material / Shader Graph** or **Content Browser → + Add → Material / Shader Graph**. Open `.zmat` or
`.zshadergraph` assets by double-clicking them. Drag output pins onto inputs; Alt-click disconnects; MMB pans, the wheel zooms,
and **Frame All** fits the graph. The selected node exposes constants/parameters, texture slots and input connections. **Save All**
saves shader and material; **Assign to Selected Mesh** saves and assigns the material. The Mesh Renderer Inspector has material
selection, per-renderer parameters and **Static Batching**. **Project Settings → Render Pipeline (SRP)** edits scene policy or saves
an asset; asset edits take effect after saving. `render_pipeline.h` exposes custom callback passes and `material.h` the CPU graph API.

[Examples and shader ABI](examples/materials/README.md) document coordinate spaces, linear color, parameters, clipping, instancing
eligibility and custom-pass resource ownership. Shader time is supplied by `ZRenderView3D.time`; camera helpers and editor views
advance it automatically. Graphs are bounded to 128 nodes and reject cycles, invalid slots and fragment-only nodes in vertex output.
The CPU lightmap baker does not execute custom material GLSL; deformed receivers disable baked maps and need a static proxy for baking.

### Lighting tools and baking

**Project Settings → Scene Lighting 3D** edits the current scene's HDR environment, shadow/CSM and SSAO settings. These are saved
with the `.zscene`, independently of project settings. Add probes through the Inspector's **Add Component → Light Probe (3D)**;
**Bake All Probes** captures the static scene. The Mesh Renderer and Terrain inspectors expose **Bake Lightmap** / **Bake Terrain
Lightmap**, atlas size and sample count. Baking is synchronous offline work; dense scenes or large atlases can take time.
Use **Reload Environment / Lightmaps** after changing assets externally. Save the scene after baking to retain assignments/probes.

The API is in `lighting3d.h`: `z_lighting_bake_defaults`, `z_lighting_bake_probes`, `z_lighting_bake_lightmap` and
`z_render3d_invalidate_lighting`. CPU baking requires no GL context, including textured glTF and terrain geometry. Use power-of-two
atlases (32..2048), 16..4096 samples and a world-space ray bias suitable for the scene scale. General meshes need charts at least eight texels wide; an undersized atlas fails explicitly. Terrain atlas resolution is independent of terrain tessellation.
`Light.bake_only` removes that light's runtime direct contribution; rebake both lightmaps and probes so static and moving objects
receive its diffuse contribution. Other lights keep their runtime direct contribution while their bounced diffuse light may be baked.
Baked maps/probes require rebaking after changes to static geometry, lighting or environment. Local specular reflection captures are
not implemented; probes supply diffuse SH and specular reflections use the global environment.

Validation: `ctest --test-dir build --output-on-failure`. `lighting3d` checks SH, GGX, cascade splits / stability, probe visibility,
BVH shadowing, multi-part model and terrain lightmaps, stale assets and scene round trips. `lighting3d_gl` checks actual rendered
pixels for shadows, HDR IBL, SSAO, probes and lightmaps. GL tests return skip code 77 when no window/context is available.

## Physics 2D

`Rigidbody 2D` (static / dynamic / kinematic) + `Collider 2D` (box / circle, trigger, friction, bounciness). Fixed 60 Hz
step, sequential-impulse solver, enter/exit contact events, sweep-and-prune broad phase (600 bodies in well under a
second of CPU for 2 s of simulation). Runs in Play mode and in built games.

- **Layers and masks**: every collider has a layer (0-31) and a mask of layers it collides with.
- **One-way platforms**: a box collider flag; bodies pass from below and land from above.
- **Queries** (`physics.h`): `z_physics_raycast` (with layer mask and an ignored entity), `z_physics_overlap_circle`,
  `z_physics_overlap_box`. Nodes: *Raycast Hit*, *Raycast Distance* (from the entity, ignoring itself).
- **Tags**: `ZEntityData.tag`, searched with `z_scene_find_tag` / `z_scene_find_name`.

## Visual scripting

Blueprint-style graphs (`.zgraph`) attached to entities with the *Script (Visual)* component. Events (Start, Update,
Collision/Trigger Enter, Key Pressed), flow (Branch, Sequence, Repeat), variables, math/logic, input, transform,
physics and sprite nodes.

- In the editor graphs are interpreted, so edits apply on the next Play.
- **Build > Build Game** compiles every graph to C (`Build/generated/`), builds a standalone player with CMake and
  copies the assets: run `Build/game` from inside `Build/`. Headless: `zephyra_editor --build <project> [scene]`.
- *View C Code* in the graph panel shows the generated source.

## Audio and animation

- **Audio**: WAV and OGG Vorbis decoding, software mixer (volume, pitch, loop), ALSA output on Linux (loaded at runtime,
  no dev package needed) and winmm on Windows. `Audio Source` component plus *Play Sound* / *Stop All Sounds* nodes.
- **Animation**: sprite-sheet clips (`.zanim`) with the Animation Clip editor (grid, frame order, live preview),
  an `Animator` component and *Play Animation* / *Set Animation Speed* / *Set Flip X* nodes.

## In-game UI

Screen-space UI elements (`UI Element` component: Panel, Text, Image, Button) laid out by anchors (9 presets + stretch),
pixel offset/size/pivot, nested inside each other. Text uses Unicode OpenType shaping, bidi and fallback font assets from `Assets/Fonts/`
(`default.ttf` is installed into every project). Edit UI right in the Game view: click to select, drag to move.
Elements can arrange their children automatically (**vertical / horizontal / grid / flex layouts**) and **scroll views** clip and scroll
long lists (mouse wheel, scroll bar). Buttons raise *On UI Click*; nodes *Set UI Text*, *Set Active By Name*, *Load Scene*, *Quit Game*.

## Prefabs

Right-click an entity in the Hierarchy > *Create Prefab* (or drag it into the Content Browser) to save it as
`Assets/Prefabs/*.zprefab`. Drag prefabs into the Scene view or Hierarchy to instantiate; scripts spawn them at runtime with
the *Spawn Prefab* node.

- **Nesting**: prefabs may contain instances of other prefabs; they are rebuilt from their own files when the outer prefab is
  instantiated or refreshed.
- **Overrides**: every part of an instance (transform, name, active, each component) that differs from its prefab is
  remembered (orange dot in the Hierarchy, orange bar on the component header in the Inspector). Refreshing an instance
  keeps overridden parts and takes everything else from the prefab file; children added to an instance survive.
  Right-click an overridden component header > *Revert to Prefab*. Granularity is a whole component.
- **Apply** writes the instance to the prefab and refreshes every other instance; **Revert** drops all overrides
  (keeping the placement); **Unpack** removes the link. Scenes refresh their instances when opened
  (*Edit > Refresh All Prefab Instances* does it on demand).

## Tilemaps

`Tilemap` component: grid of tiles from a tileset image (cell (0,0) at the entity origin, y up), per-tile *solid* flags,
optional collision (solid cells are merged into few static box colliders), **auto-tiling terrains** (16-variant
neighbour-mask tile sets; the *Terrain* brush also fixes neighbours) and rendering that only submits cells inside the camera view. Paint in the Scene view with the **Tile Paint**
tool (T): Paint / Erase / Fill / Pick, pick tiles in the palette in the Inspector. Script nodes *Set Tile* / *Get Tile*.

## Particles

`Particle System` component: rate and bursts, lifetime, speed, cone direction/spread, spawn radius, gravity, size and colour
over life, spin, additive or alpha blending, world or local space, auto-destroy for one-shot effects. Presets: Fire, Smoke,
Sparks, Explosion, Snow, Magic. Emitters preview live in the editor; script nodes *Play/Stop Particles* and *Emit Burst*.

## Delay and timelines

*Delay* / *Cancel Delays* nodes pause a script chain without blocking the game (compiled graphs get generated continuation
functions; loop indices do not survive a delay). **Timelines** (`.ztimeline`, Timeline panel) animate entities by name with
keyframed position / rotation / scale / colour / active tracks and event tracks for sounds, particle bursts and animations
(step / linear / smooth). Attach one with the *Timeline Player* component or the *Play Timeline* node; scrub in the editor and
press Reset to roll the scene back.

## Lighting

`Light 2D` component: **Global** lights add up to the ambient colour, **Point** and **Spot** lights have colour, intensity,
radius, falloff exponent and (spot) direction / cone / edge softness. A scene is lit as soon as it contains any light.
Lights with *Casts Shadows* are blocked by colliders and tilemaps marked *Casts Shadow* (hard shadows from shadow volumes,
one scratch target per shadowed light, max 32 lights). Sprites and particles can be *Unlit* so they glow instead of being
darkened (they always draw on top of the lit picture). Toggle the preview with the sun button in the toolbar. Node
*Set Light Intensity*.

## Camera

The `Camera` component can **follow** an entity by name with smoothing, offset and a dead zone, stay inside **world bounds**,
ease its **zoom** and **shake** (trauma model with decay). Bounds and dead zone are drawn when the camera is selected; the
runtime applies the rig during play. Nodes: *Camera Shake*, *Set Camera Zoom*, *Set Camera Target*.

## Saves

A key/value store with numbered save slots (`z_save_*`, C API) persists game data as text (`save_<slot>.zsave`). Built games save
to the per-user data folder (`~/.local/share/<Product>` or `%APPDATA%\<Product>`); editor play sessions save to
`<project>/Saves`. Script nodes: *Set Saved Value*, *Get Saved Value* (with default), *Has Saved Value*, *Save To Disk*,
*Load Save Slot*, *Delete Save Slot*. *Save On Quit* writes automatically when the game (or a play session) ends. The
Project Settings panel lists the current slot's keys.

## Project settings

**Build > Project Settings** edits `<project>/<name>.zproject`: product / company / version, window icon, start scene, window
size, fullscreen, resizable, VSync, FPS cap, physics gravity / solver iterations / simulation rate, default save slot and
save-on-quit. Play mode applies the physics settings; **Build** names the executable after the product, copies the file to
`Build/game.zproject`, and the built game applies window, physics and save settings from it (Alt+Enter toggles fullscreen,
Shift+Esc quits). **Build and Run** builds and starts the game. Nodes: *Set Fullscreen*, *Set Master Volume*.

## Physics extras

Dynamic bodies at rest for half a second **fall asleep** (not simulated, woken by a moving contact, a script velocity or when their
support disappears); *Can Sleep* / *Continuous Collision* are on the Rigidbody (continuous bodies stop at the first solid thing on
their path instead of tunnelling). Pin joints have an angular **motor** and **angle limits**.

## Script extras

**Functions**: a *Function* node (name) holds a chain, *Call Function* runs it (interpreter and generated C; recursion is capped).
**Text variables**: named strings per script instance (*Set Text Variable*, *Text Variable From/To UI*, *To/From Save*,
*Text Equals*, *Text Length*). **Debugger**: during Play, nodes that just ran glow green in the Visual Script panel; **F9**
toggles a breakpoint on the selected node (red dot) and pauses play after the frame that hit it (interpreted graphs).

## Tools

**Profiler** (Window > Profiler): frame-time history and nested CPU scopes (`Z_PROF("name") { ... }` in your own C code too).
**Hot reload**: images, import settings, animation clips / controllers, graphs, sounds, prefabs, fonts, string tables and the
input map reload when their files change on disk, in the editor.

## Isometric and hex tilemaps

Tilemap *Projection*: orthogonal, isometric (2:1 diamonds, drawn far to near) or hexagonal (pointy-top, odd rows shifted).
Painting, picking and collision boxes follow the projection (`z_tilemap_cell_center`, `z_tilemap_local_to_cell`).

## Lighting extras

**Soft shadows**: *Shadow Softness* on a light samples the shadow from points on a disc around it. **Normal maps**: give a
sprite a *Normal Map*; lights shade the surface (rotation of the sprite is ignored).

## Particle extras

A *Sub-Emitter On Death* names another emitter that emits a burst at every dying particle's position; *Floor Bounce* makes
particles bounce off a horizontal line.

## Joints

`Joint 2D` component: **Distance / Spring** (rigid rod, or a spring with frequency and damping), **Rope** (maximum distance, pulls
only) and **Pin / hinge** (anchor points stay together). Connect to another entity by name or to a fixed world point; connected
bodies do not collide unless *Collide Connected* is set. Anchors and the link are drawn when the entity is selected.

## Audio mixing

Four buses (SFX, Music, UI, Voice) with volumes, equal-power **panning**, volume **fades**, and a **music** channel with crossfade
(`z_audio_music_play`). Audio Source components pick a bus and can be **positional**: volume and pan follow the distance to the
listener (the primary camera). Nodes: *Play Music* (with fade), *Stop Music*, *Set Bus Volume*.

## Extra camera views

Enable *Extra View* on a camera to draw it into a part of the screen: a **minimap**, a rear-view, or **split-screen** (give two
cameras their own halves). Each view has its own depth order, optional border and its own post-processing.

## Input actions

`Assets/input.zinput` maps named actions (Jump, Left, Fire...) to keyboard keys, mouse buttons and **gamepad** buttons / stick
directions (Linux joystick API, Xbox-style layout, dead zone). Edit them in **Project Settings > Input Actions** (click
*+ Bind* and press the key or pad input). Nodes: *Action Value*, *Action Down*, *Action Pressed*, *Action Axis*. C API:
`z_input_map_*` / `z_input_down(map, "Jump")`.

## UI widgets

Besides panels, text, images, buttons and scroll views: **Text Input** (click to focus, typing incl. non-Latin, Backspace, Enter submits; node *Save UI Text*), **Slider** (drag), **Toggle**, **Progress Bar**, text **word wrap** and
**9-slice** images / buttons (set an image and a border). Nodes: *Set UI Value*, *Get UI Value*. `On UI Click` also fires for
toggles and sliders. UI text that starts with `#` is a localization key.

## Animator controllers

A `.zctrl` asset (**+ Add > Animator Controller**, edited in the *Animator Controller* panel with a state diagram) holds
parameters, states (clip + speed) and transitions with conditions, exit time and "any state" sources. Assign it in the Animator
component; scripts set parameters with *Set Animator Parameter*.

## Post-processing

Enable it on the `Camera` component: **bloom**, vignette, saturation / contrast / brightness / tint, CRT scanlines, chromatic
aberration and pixelation. Applied in the Game view and in built games; the UI is drawn on top, unaffected.

## Path finding and localization

`pathfinding.h`: A* over grids built from a tilemap (solid tiles) or collider shapes, 8-way with no corner cutting and optional
smoothing. Node: *Move Along Path* (sets the body velocity towards the next waypoint). `localization.h`: `.zloc` string tables
(`ZLOC 1` / `languages en ru` / `"key" "text" "translated text"`), `#key` in UI text, project settings *Localization* + start language,
node *Set Language*.

## Packaging

**Project Settings > Build > Pack Assets** writes the assets into one `Build/data.zpak` instead of copying the Assets folder; the
game mounts it automatically (`z_pak_mount`, all `z_read_file` users and textures read through it).

## Editor extras

Multi-selection (Ctrl/Shift-click in the hierarchy, Shift-click in the scene), Select All, Cut / Copy / Paste / Duplicate of
whole selections, group move with the gizmo. Per-texture **import settings** (right-click an image in the Content Browser:
smooth filter, repeat, mipmaps; stored in `<image>.zimport`). Off-screen sprites are culled.

## Tests

```bash
ctest --test-dir build --output-on-failure   # physics (+ layers, one-way, raycasts, broad phase), interpreter-vs-generated-C (all node types), input actions, audio (+ mixer), joints, animation, animator controllers, UI layout/scroll/clicks/widgets, prefabs (nesting, overrides), tilemaps (auto-tiling), particles, timelines, delays, camera rig, shadow geometry, path finding, localization, post-processing data, asset archives, save slots, project settings
```

## Roadmap

3D still to do: see "Not in 3D yet" above. Other open items: Windows build verification (the Win32 window, audio and gamepad code is
untested), vector and array script variables, a script debugger for compiled builds, pathfinding on isometric / hex grids, particle
collisions with scene colliders, installers and icon embedding, web / mobile export, networking, ready-made dialogue / inventory /
quest systems.

### 3D postprocessing

The render pipeline supports **FXAA / jittered TAA / 2–8× MSAA**, camera/object/
skinned motion blur, depth of field, screen-space reflections, shadowed volumetric
height fog and `.cube` 3D LUT grading. Configure them in **Project Settings → Render
Pipeline (SRP)** or a `.zpipeline` asset; all effects are optional. TAA history is
isolated per view and resets on cuts/resizes. Custom views supply a stable
`ZRenderView3D.history_id` and can request `reset_history`.

See [postprocessing examples and limits](examples/postfx/README.md) for pass order,
settings, temporal/deformation behavior and sample assets.

### Scene optimization (3D)

Mesh renderers support conservative frustum and GPU occlusion culling, three
rigid-mesh LOD levels, distant RGBA impostors, deterministic grass/tree patches
using GPU instancing, and asynchronous texture residency with a memory budget.
Configure them in **Mesh Renderer → Scene Optimization** and inspect counters in
**Profiler → Last 3D View**. See the [forest example and implementation limits](examples/scene_optimization/README.md).

## Input and 3D animation

Unified input supports per-player devices, contexts, vector composites, runtime remapping,
mouse axes, deadzones and optional SDL2 controller hot-plug/rumble. The 3D animation runtime
adds blend trees, state transitions, masked/additive layers, IK, retargeting, root motion
and queued animation events over glTF skinning. See the [gameplay example and API guide](examples/gameplay/README.md).

The remaining work and stage order are tracked in [ROADMAP.md](ROADMAP.md).


Runtime UI now supports flex layout, themes/state transitions, typed data bindings,
keyboard/gamepad focus, Unicode text clusters/IME preedit and plural localization.
See the [combined stage-2 runtime UI example](examples/runtime_ui/README.md) for
formats, APIs, export instructions, dependency licenses and platform limitations.

Offline asset import, platform texture profiles, Library cache and static mesh LODs: [Asset pipeline guide](docs/ASSET_PIPELINE.md).

Asset search/tags/references, transactional moves/deletion, extensible creation menus and image/font/audio previews: [Content Browser guide](docs/CONTENT_BROWSER.md).

Windows native AOT, Debug portable players and the Hub 0.3.0 desktop UX checkpoint are described in [the desktop test guide](docs/WINDOWS_UX21.md). These remain TEST ONLY development packages.

Rich script data, function frames, interface translations and Hub recovery are described in [the workflow and compatibility notes](docs/RICH_SCRIPT_DATA_AND_INTERFACE.md).

## Optional OpenXR backend and interaction rig

The optional Windows/WGL and Linux/GLX C API now includes lifecycle, tracking,
controller actions, locomotion/grabs, world UI/audio and two-pass stereo
presentation. XR-enabled editor builds expose Project Settings → OpenXR and XR
Play; optional Release/Debug players and an editable desktop/VR example use the
same adapter. Ordinary players remain separate. Enable `ZEPHYRA_BUILD_XR` and
build `zephyra_xr_sdk` when preparing an XR-capable desktop SDK.

5.14/5.15 implementation is complete; 5.16/5.17 have the implementation described
above with remaining stereo-quality/AOT-matrix checks tracked in the roadmap.
Physical headset acceptance remains 5.18. See [contracts, limitations and checks](docs/OPENXR_BACKEND_AND_RIG.md)
and the [example](examples/xr/README.md).
