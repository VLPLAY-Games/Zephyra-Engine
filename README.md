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
Buttons raise *On UI Click*; nodes *Set UI Text*, *Set Active By Name*, *Load Scene*, *Quit Game*.

## Prefabs

Right-click an entity in the Hierarchy > *Create Prefab* (or drag it into the Content Browser) to save it as
`Assets/Prefabs/*.zprefab`. Drag prefabs into the Scene view or Hierarchy to instantiate; scripts spawn them at runtime with
the *Spawn Prefab* node. Instances are linked: **Apply** writes the instance back to the prefab and refreshes all other
instances (keeping their transforms), **Revert** reloads it, **Unpack** removes the link. Per-property overrides are not
tracked yet.

## Tilemaps

`Tilemap` component: grid of tiles from a tileset image (cell (0,0) at the entity origin, y up), per-tile *solid* flags,
optional collision (solid cells are merged into few static box colliders). Paint in the Scene view with the **Tile Paint**
tool (T): Paint / Erase / Fill / Pick, pick tiles in the palette in the Inspector. Script nodes *Set Tile* / *Get Tile*.

## Particles

`Particle System` component: rate and bursts, lifetime, speed, cone direction/spread, spawn radius, gravity, size and colour
over life, spin, additive or alpha blending, world or local space, auto-destroy for one-shot effects. Presets: Fire, Smoke,
Sparks, Explosion, Snow, Magic. Emitters preview live in the editor; script nodes *Play/Stop Particles* and *Emit Burst*.

## Tests

```bash
ctest --test-dir build --output-on-failure   # physics, interpreter-vs-generated-C (all node types), audio, animation, UI layout/clicks, prefabs, tilemaps, particles
```

## Roadmap

Tilemap auto-tiling and culling for huge maps, particle sub-emitters and collisions, prefab overrides and nested prefabs, UI layout groups / scroll views, delay/timeline nodes, MP3 import, positional audio, asset import settings, Windows build verification.
