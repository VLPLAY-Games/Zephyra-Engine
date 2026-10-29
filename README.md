# Zephyra Engine

2D game engine for Linux and Windows. Core in pure C11, editor in C++17 on Dear ImGui (docking).

## Build

```bash
pip install --user cmake ninja   # if cmake is missing
cmake -S . -B build -G Ninja
cmake --build build
./build/editor/zephyra_editor            # opens the project hub (recent projects / new project)
./build/editor/zephyra_editor <project>  # open a project folder directly
```

Projects live outside the engine folder (default `~/ZephyraProjects/<name>`), each with a `<name>.zproject` file and an `Assets/` folder.

Linux needs X11 + OpenGL development headers. Windows (Win32/WGL) code is written but not yet tested.

## Layout

- `engine/` - C core: platform (X11/GLX, Win32/WGL), GL loader, 2D batch renderer, scene/entities, serialization
- `editor/` - editor: hierarchy, inspector, scene/game views with gizmos, content browser, console, undo/redo, play mode
- `third_party/` - Dear ImGui (docking), stb

## 3D

Scenes become 3D when the primary camera is **Perspective**. Same entities, hierarchy, prefabs, scripts and UI as in 2D: the transform
gained Z, X/Y rotation and Z scale (right-handed, Y up, cameras and lights look down -Z).

- **Meshes and models:** `Mesh Renderer` with primitives (cube, sphere, plane, cylinder, capsule, cone, quad), Wavefront `.obj` and
  **glTF 2.0** (`.gltf` / `.glb`, embedded or external buffers and textures). glTF brings node hierarchies, PBR material factors,
  base-colour and normal textures, **skins and keyframe animation** (translation / rotation / scale, linear and step; 64 joints per skin).
  Pick the clip in the Mesh Renderer, or script it with *Play Model Animation*.
- **Materials:** PBR metallic / roughness, albedo, normal map, emission, UV tiling, transparency (sorted), double-sided, unlit.
- **Lighting:** directional, point and spot lights plus ambient (Global light); soft 3x3 PCF **shadow maps**: one directional or spot
  light and one **point light with a cube shadow map**; procedural sky with reflections on metals; ACES tone mapping; post-processing.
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
- **Not in 3D yet:** mesh colliders and joints, sleeping and continuous collision for 3D bodies, cascaded / multiple shadows, image-based
  lighting, LODs and occlusion culling, IK and animation blending, terrain texture layers painted by hand, navmesh polygons / crowds /
  off-mesh links, 2D sprites inside 3D scenes.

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
pixel offset/size/pivot, nested inside each other. Text uses TrueType fonts (Latin + Cyrillic) from `Assets/Fonts/`
(`default.ttf` is installed into every project). Edit UI right in the Game view: click to select, drag to move.
Elements can arrange their children automatically (**vertical / horizontal / grid layouts**) and **scroll views** clip and scroll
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
(`ZLOC 1` / `languages en ru` / `"key" "text" "текст"`), `#key` in UI text, project settings *Localization* + start language,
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
