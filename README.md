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

## Physics 2D

`Rigidbody 2D` (static / dynamic / kinematic) + `Collider 2D` (box / circle, trigger, friction, bounciness). Fixed 60 Hz
step, sequential-impulse solver, enter/exit contact events. Runs in Play mode and in built games.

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

## Tests

```bash
ctest --test-dir build --output-on-failure   # physics, interpreter-vs-generated-C (all node types), audio, animation, UI layout/scroll/clicks, prefabs (nesting, overrides), tilemaps (auto-tiling), particles, timelines, delays, camera rig, shadow geometry, save slots, project settings
```

## Roadmap

Normal-mapped lights, soft shadows, camera cinematics on timelines, sprite culling, per-property (finer than per-component) prefab overrides, particle sub-emitters and collisions, timeline curves and camera tracks, UI animation and text wrapping, MP3 import, positional audio, asset import settings, Windows build verification.
