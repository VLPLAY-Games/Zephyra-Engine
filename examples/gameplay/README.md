# Input Actions and 3D animation

This is the stage 2.1–2.2 runtime example. The original test rigs and their
procedural generator are included; no external asset download is required.

From the engine checkout:

```sh
cmake --build build --target gameplay_example gameplay_scene
./build/gameplay_example       # interactive native game, no editor needed
./build/gameplay_example 90    # 90-frame smoke run, then clean shutdown
```

WASD / left stick moves, Shift / L3 runs, Space / south face button plays a
one-shot animation, R listens for a replacement Wave binding, Escape cancels
listening or exits. The example resolves a reported binding conflict by replacing
the competing binding. Bindings persist in `/tmp/zephyra-example-bindings.override`.
Footstep animation events update the title and request short controller rumble.
A separate virtual-controller test exercises real SDL hot-plug without hardware.

## Editor and exported player

Copy this folder into `<project>/Assets/Gameplay`, then generate a scene:

```sh
./build/gameplay_scene /path/to/project/Assets/Main.zscene
```

Select `Assets/Main.zscene` as the project's start scene. Open it in the editor,
select either rig, and inspect **3D Controller**, parameters, root motion and IK
settings. Both rigs play the same source animation; the taller rig uses an
explicit retarget map and retains its longer bones. `Speed` changes the 1D blend;
`Wave` triggers a transition. The inspector also exposes model-space IK targets,
poles and weights. Controller reload restarts its runtime state.

The exported player reads `.zanim3d` assets from `data.zpak` or loose assets.
The example scene uses in-place playback, keeping both rigs in the camera view.
The separate `gameplay_example` executable demonstrates action-driven movement.
Visual graph, timeline and weight-painting editors remain in roadmap stage 3.

## Input API and formats

`ZInputSystem` owns devices and backend lifetime; a map only borrows it. Update
one system once per frame, then update each player's maps. Up to four controllers
are supported. A connection ID changes on reconnect; GUID identifies a hardware
mapping and is not a serial number. `added`/`removed` are polling-frame edges.
Player assignment is explicit and preserved while a connection remains alive.
Keyboard/mouse are supplied by each map's `ZInput` pointer.

```c
ZInputSystem devices;
bool available = z_input_system_init(&devices, NULL);
ZInputMap actions;
z_input_map_init(&actions, input);
z_input_map_load(&actions, "Assets/input.zinput");
if (available) z_input_map_attach(&actions, &devices, 0);
/* Each frame: */
z_input_system_update(&devices);
z_input_map_update(&actions);
ZVec2 move = z_input_vector(&actions, "Move");
/* Shutdown maps before their borrowed system. */
z_input_map_free(&actions);
z_input_system_free(&devices);
```

Desktop backend dynamically loads SDL2 (`libSDL2-2.0.so.0` on Linux, `SDL2.dll`
on Windows). It uses SDL's standardized controller mapping, including SDL's
available native drivers, rather than polling SDL and XInput simultaneously.
Rumble is capability-checked. Without SDL, system initialization returns false;
keyboard/mouse remain usable and the old map retains its legacy joystick backend.
Include the SDL2 runtime and its license when distributing that backend. API:
[SDL controller open](https://wiki.libsdl.org/SDL2/SDL_GameControllerOpen),
[rumble](https://wiki.libsdl.org/SDL2/SDL_GameControllerRumble).
No browser/web Gamepad target is claimed.

The guarded libnx adapter supports the standard Pro/Joy-Con/handheld style set,
per-player polling, vibration handles, frequency/amplitude HD-rumble values and
timed stop. It has been compiled against installed libnx with devkitA64. Physical
Switch, Joy-Con orientation/pairing UX and HD-rumble behaviour await stage 4 and
hardware validation. Reference: [libnx PadState](https://switchbrew.github.io/libnx/pad_8h.html).

`.zinput` version 1 still loads; version 2 saves contexts, types and composites:

```text
ZINPUT 2
deadzone 0.2
context 0 1 0 "Gameplay"
context 100 0 1 "UI"
action "Move"
config 2 0 0.5
bind 0 87 0 1
bind 0 83 0 -1
bind 0 65 -1 0
bind 0 68 1 0
```

Context fields: priority, enabled, consume, name. Config: action type, context
index, threshold. Types: button=0, signed value=1, vector2=2. Binding: type,
code, X scale, Y scale. Binding types are the `ZBindType` enum, preserving old
numeric values: key=0, mouse button=1, pad button=2, positive/negative pad axis=3/4,
mouse delta X/Y=5/6, wheel X/Y=7/8 (mouse axes use code 0). Zero/zero scale means
legacy +X. Vector composites sum and normalize diagonals; values clamp to [-1,1].
Mouse deltas are pixel differences; use scales for sensitivity and ignore the
initial absolute position. Relative cursor capture is a separate platform concern.
Higher-priority consuming contexts block matching lower-priority bindings.

`z_input_deadzone` supports radial/axial inner/outer deadzones and exponent curves.
The device system processes sticks once; attached maps do not apply the deadzone
again. Trigger deadzone is separate. Hosts can set system calibration directly;
the editor/player use the loaded map's deadzone for their shared device system.

Use `z_input_defaults_capture`, `z_input_rebind_begin`, poll map status, then
accept/replace or cancel a conflict. Held inputs at capture start are ignored;
Escape cancels. The captured binding is suppressed until release, preventing an
accidental gameplay action. Mouse movement bindings can be assigned through the
API; automatic capture listens for keys, mouse buttons and controller inputs.
`ZOVERRIDES 1` saves bindings by action name independently of project defaults;
loading invalid files leaves the current bindings intact. Defaults can be restored.

## Animation API

`ZPose3` is local translation/quaternion/scale. Sampled glTF LINEAR rotation uses
shortest-arc slerp; STEP and CUBICSPLINE are supported. Negative looping time wraps;
non-looping time clamps. Pose/world/blend/additive/skinning helpers accept
caller-owned buffers. Unchanged graph evaluation performs no heap allocations.
Resource load/reload and the existing renderer's item collection can allocate.

```c
snprintf(mesh->animator3d.controller, 256, "Assets/Gameplay/Locomotion.zanim3d");
z_anim3d_set_parameter(scene, actor, "Speed", 1.5f);
z_anim3d_trigger(scene, actor, "Wave");
z_models_update(scene, dt); /* also advances legacy model clips */
ZVec3 delta;
float rotation[4];
z_anim3d_root_delta(scene, actor, &delta, rotation);
ZAnim3DEmitted events[16];
int count = z_anim3d_events(scene, events, 16, &dropped);
```

The normal `ZRuntime` already calls `z_models_update`. Do not also advance the
same scene manually. Poll events after runtime update; callbacks are not invoked
while graph evaluation is in progress. Consume events regularly: the per-scene
queue holds 256 entries and reports dropped entries. A large time step aggregates
repeated crossings in `occurrences`; it does not loop once per occurrence. The
same event record reached through multiple graph/fade/layer paths is coalesced
within an update. Event time intervals exclude the old time and include the new
time (reversed for negative playback); initial time-zero events fire on wrapping,
not at initial creation. Pausing emits no crossings. Update dt must be finite,
nonnegative and no greater than a day.

Root motion uses accumulated rigid transforms across clip loops, including
rotation; the selected root must be a model root. The root pose is restored to
bind pose for in-place rendering. Modes: 0 in place, 1 extract for a custom
controller, 2 apply to an entity without a body or drive a dynamic body's velocity
before physics. Mode 2 never teleports a physics body. Kinematic/custom character
controllers should consume mode-1 deltas in their own fixed-step movement code.
The engine's existing fixed-step physics remains the collision authority; there
is no new character-controller or render-pose interpolation subsystem here.

IK targets/poles are model-space values. Two-bone and FABRIK preserve local bone
lengths, handle unreachable targets, and use per-chain weights. Optional swing
and twist limits clamp relative to bind pose; zero means unrestricted. Clamping
may leave a target unreached. FABRIK has bounded iterations and tolerance; a
straight chain with a collinear target can require a non-collinear initial pose.
Uniform rig scale is the supported IK authoring convention; arbitrary nonuniform
scales/shear and automatic foot placement are not claimed.

Retargeting uses a bone-name map (or explicit `.zretarget`), reference-world
rotation corrections and target bone lengths. Root translation uses an explicit
scale; unmatched bones retain target bind transforms. This is explicit rig
retargeting, not automatic humanoid recognition or full-body retarget IK.

## `.zanim3d` records

See `Locomotion.zanim3d` for a complete asset. Text is versioned, one record per
line, with unescaped quoted strings. `-` denotes an empty optional string.
Node IDs and all other indices are zero-based insertion order.

- `settings initial_state root_bone` (`root_bone=-1` disables extraction).
- `param "name" default trigger` (trigger values are consumed when used by a taken transition).
- `node type param_x param_y speed loop "clip" "source_model" "retarget_map"`.
  Clip=0, blend1D=1, blend2D=2. Source/map are optional for clip nodes.
- `sample child x y` appends to the last blend node. Children must precede their
  parent, making graphs acyclic. 1D brackets neighbours and clamps outside the
  range; 2D uses normalized inverse-square-distance weights with exact-point
  selection. This is a 2D scattered-sample blend, not triangulated directional blending.
- `state "name" node sync` selects a graph root; sync preserves normalized phase
  on entry. Mixed clips share phase and use weighted clip duration.
- `transition from to fade_seconds exit_phase interrupt` (`from=-1` any state,
  `exit_phase=-1` no exit gate); followed by up to four
  `condition parameter op value` records. Ops: `>`=0, `<`=1, `>=`=2, `<=`=3,
  `==`=4, `!=`=5. First matching transition wins; at most one per update.
  Exit gates observe phase at the beginning of the update.
- `event "clip" time "name" payload`.
- `layer node weight_parameter weight additive`, then optional `mask bone weight`.
  Weight parameter -1 means constant. Masks default to 1. Additive reference is
  target bind pose. Layers affect pose, not extracted root motion.
- `ik type iterations tolerance`, then `chain bone` records (two-bone type=0,
  FABRIK type=1); optional `limit chain_index max_swing max_twist` in degrees.

Ordinary crossfades advance both states; interruption captures the composed base
pose and fades into the new state without reevaluating the old transition chain.
IK runs after base/layers and root extraction. Scene copies own independent
runtime caches; controller/model invalidation recreates them, avoiding stale poses.

Limits: 256 model nodes, existing 64 GPU joints per skin, 64 graph nodes, eight
samples per blend, 32 states, 64 transitions, 16 parameters, four layers and four
IK chains of up to 32 bones. Legacy models outside the graph node limit retain
their old clip path. Resource caches and formats have explicit capacities; this
runtime does not yet include graph LOD/jobs, animation compression, morph targets,
network replication, IK contacts, a humanoid auto-mapper or visual authoring tools.

## Validation

`input_system` tests actions, contexts, curves, remap/conflicts/defaults,
transactional persistence and fake-backend lifecycle. `input_sdl` uses SDL virtual
controllers through the actual dynamic adapter. `animation3d` tests sampling,
blending/layers, retargeting onto another rig, IK/limits, events, state transitions,
root motion, physics integration, scene round-trip/copy/cache invalidation and
allocator-free steady evaluation. `animation3d_gl` compares actual rendered GPU
skinning against a CPU-skinned OBJ reference. Existing 2D/model/render tests stay
in the regression suite. Physical controller rumble and Windows/Switch runtime
checks are explicitly separate from virtual-controller and compile coverage.
