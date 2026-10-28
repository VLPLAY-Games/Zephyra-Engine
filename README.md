# Zephyra Engine

2D game engine for Linux and Windows. Core in pure C11, editor in C++17 on Dear ImGui (docking).

## Build

```bash
pip install --user cmake ninja   # if cmake is missing
cmake -S . -B build -G Ninja
cmake --build build
./build/editor/zephyra_editor [project_dir]   # default project: ./Sandbox
```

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

## Tests

```bash
ctest --test-dir build --output-on-failure   # physics + interpreter-vs-generated-C comparison
```

## Roadmap

Audio, animation, tilemaps, particles, UI system, prefabs, delay/timeline nodes, asset import settings, Windows build verification.
