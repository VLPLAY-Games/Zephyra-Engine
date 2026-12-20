# AI, polygon navigation and audio

Build `ai_audio_example`, then run it **from an empty directory**. It generates a
complete `AI-Audio.zproject` and `Assets/Main.zscene` in the current directory:

```sh
cmake --build build --target ai_audio_example
mkdir -p /tmp/zephyra-ai-audio
cd /tmp/zephyra-ai-audio
/path/to/Zephyra-Engine/build/ai_audio_example --generate
# Open AI-Audio.zproject in the editor, or run the example window:
/path/to/Zephyra-Engine/build/ai_audio_example
```

The scene contains overlapping lower/upper floors, an island connected by link
77, 24 agents, and a 60-second music WAV. The example creates the WAV in fixed
blocks on disk. Runtime decodes it through a worker and a 64 KiB PCM ring, not a
full-track clip. The standalone example additionally emits a layered audio event
and hearing noise when agents arrive. The standard exported player runs the same
scene AI and streaming components. All generated audio/geometry is original.
The upper floor intentionally has no connection to the lower floor: nearest
polygon queries distinguish them, rather than silently projecting between floors.

## Behavior trees and sensing

`zephyra/ai.h` provides an allocation-free tree evaluator and typed blackboard
values (number, entity handle and vector, with named slots). Build immutable
`ZBehaviorTree` data, validate it, initialize one `ZAIInstance` per agent, and call
`z_ai_tick` with a node budget. User action callbacks return running/success/failure;
`entering` distinguishes continuation. Abort callbacks release movement/resources.
`z_ai_reset` aborts all running actions. Do not mutate/free a tree while it is used.
Children must have greater indices than their parent, and have one owner; cycles
and shared subtrees are rejected. A child list uses `child` / `next`, terminated
with -1. Root is node 0. Action leaves have `child = -1`.

Sequence remembers its running child; selector is reactive and checks higher
priorities every tick, aborting displaced lower actions. Parallel requires all
successes and aborts other branches on any failure. Invert swaps terminal
results; repeat restarts its child once per update; guard rechecks its numeric
blackboard slot and aborts the subtree when false. Completed parallel branches
are not restarted until the parent resets. Budgets bound node visits, not the
work inside a user callback; give reactive trees enough budget to reach their
lowest-priority branch (otherwise it may be starved).

Text asset syntax, `.zbt` version 1:

```text
ZBEHAVIOR 1 4
2 1 -1 0 0
6 3 2 0 0
0 -1 -1 1 0
0 -1 -1 2 0
```

Each node is `kind child next action key`. Kinds are action=0, sequence=1,
selector=2, parallel=3, invert=4, repeat=5, guard=6. This example guards chase
(action 2) with visible/memory slot 0, otherwise moves to destination (action 1).
Save/load is transactional and validates structure. Unknown versions fail.

`z_ai_sense` accepts a caller-bounded list of spatial-query candidates and one
shared physics snapshot. It uses distance/cone checks and a line-of-sight ray,
ignores self, recognizes target hits, and stores seen/heard positions and times.
Hearing is distance/loudness/category based; it does not simulate acoustic
occlusion. Configure interval, memory and a staggered initial `next_check`.
The scene adapter checks the explicitly named target, reuses one snapshot for
all due agents, and retains 128 noise events for up to 60 seconds; overflow drops
oldest. `z_ai_runtime_noise(rt.ai, noise)` feeds game events. Arbitrary team/tag
candidate filters and callback budgets are the caller's responsibility in the
lower-level API. Entity generation checks in scene/runtime avoid reusing dead
agents; sensor raw candidate handles are caller-owned data.

## Scene AI and movement ownership

**Add Component > AI Agent** exposes behavior/navigation paths, destination,
target entity name, speed, radius/height, acceleration and sensing parameters.
Empty behavior defaults to move-to-destination. Empty navigation uses direct
arrive steering (only suitable for an open space). A nonempty invalid navmesh
never silently falls back to direct movement.

Built-in scene action IDs: 0 wait, 1 move destination, 2 chase remembered target,
3 seen condition, 4 heard condition. Blackboard slots 0 visible/memory, 1 heard,
2 destination vector, 3 desired speed. For domain-specific actions use the C tree
API. The scene adapter supports 256 agents and 16 distinct navmesh assets per
runtime, and rebuilds on path/agent dimension changes. Other settings update in
place. Restart the runtime after editing baked/behavior files at the same path;
asset hot reload/visual tree authoring is not implemented here.

`ZRuntime` owns its AI instances; standard `z_runtime_update` updates sensing,
behavior and crowd before animation/physics. It sets an existing animator's
`Speed` parameter. With no Body3D, crowd positions own movement (including Detour's
interpolated off-mesh traversal). Dynamic bodies receive horizontal velocity;
the next update reconciles the crowd corridor to the physical position. Static
and kinematic bodies require a custom movement controller and are skipped.
Root-motion mode 2 (apply) is also skipped to prevent two movement owners. Use
mode 1 (extract) with a custom controller if animation drives displacement.
Crowd navigation is not a dynamic rigid-body character controller and does not
perform gameplay jumps with gravity. Consume off-mesh path markers in a custom
controller for doors/ladders/jumps; disable links as availability changes.

## Recast/Detour

`zephyra/nav_poly.h` is a C API over pinned Recast/Detour/DetourCrowd 1.6.0 (Zlib).
The core includes an isolated C++ implementation; C callers keep using C11.
CMake propagates the C++ runtime when linking. Manual archive users must also
link their platform's C++ standard runtime (e.g. `-lstdc++` on GNU Linux).
The original grid `nav.h` and existing visual navigation node remain compatible.
They do not automatically become polygon queries.

Bake indexed world-space geometry with `z_poly_nav_build`. Recast rasterizes
solid spans, tests clearance/climb/slope, erodes by radius, builds regions,
contours, polygon/detail meshes, then connects tiles. Upward floor winding is
required. Multiple spans support floors/bridges. Triangle areas 1..63 select
walkable zones, 0 excludes geometry. Filters provide per-area costs (>=1) and
polygon/link flag masks. Ground flags are 1; off-mesh flags are caller-specified.
Flag 0x8000 is reserved for disabled links and excluded even by custom filters.
Disabling/re-enabling preserves the other link flags, including across saves.

Nearest queries use explicit extents. Paths use A* corridors plus Detour funnel,
return off-mesh application IDs at entry corners, and fail for partial,
unreachable, node-budget-exhausted or truncated paths. Link start/end direction,
area, cost/filter and bidirectionality are honored. Crowd queries use a queued
path-request manager, acceleration/speed limits, separation and local obstacle
avoidance. Static obstacles must exist in the baked geometry; moving agents
avoid each other, but arbitrary moving physics colliders are not tile-cache
obstacles. Re-bake/recreate the navmesh for geometry changes. There is no live
carving, automatic stairs/jumps generation or background tile streaming yet.

`z_poly_nav_build_scene` collects active static OBJ/procedural meshes, unskinned
glTF bind-pose parts and terrain, with world transforms/mirrored winding. AI
agents and non-static bodies are excluded. Collider-only geometry is not
collected by this helper; supply triangles yourself. The Navigation Mesh
inspector offers **Bake Polygon Asset** to an editable `.znav` output path.
This bakes the whole static world; legacy box settings only provide agent/cell
parameters. Off-mesh links currently use the bake C API, not an editor gizmo.

Mesh/query/crowd objects are caller-owned and single-threaded; free crowds before
their navmesh. Bake limits: 4096 tiles, 4M input vertices/triangles, 65535 links;
queries use 8192 search nodes, 2048 corridor polygons, <=4096 output corners.
Oversized or nonfinite configuration fails instead of producing an invalid mesh.
`.znav` version 1 stores bounded tile data with endian/ref-size markers and
Detour's tile version. It is an engine-generated cache tied to this Detour ABI,
not a portable interchange format or a parser for untrusted third-party blobs.
Different-endian/ABI migration is a later compatibility task, not promised here.

## Audio architecture and limits

Initialize on the host/control thread. All play/set/cache/stream/event calls use
**one control producer**; marshal other threads' commands to it. Only one mixer
consumer is allowed: device callback, or `z_audio_mix` in offline mode. Never
call offline mix concurrently with a live device. Shutdown stops the device,
joins all decoders, releases caches and resets state. Offline sample-rate changes
are initialization-time operations: do not change rate with loaded clips/streams.

The callback consumes a 1024-command SPSC ring with acquire/release atomics;
there are no mutex calls, filesystem I/O, decoder calls or heap allocations in
mixing. Queue overflow is reported in stats; new play returns 0. Void setters
may be dropped on overload: batch changes and inspect `commands_dropped`.
`z_audio_flush` is a control-thread fence, with a timeout for a stalled device.
Caller-owned clips must outlive playing voices and the fence after stop. Cache
invalidation stops/fences voices before replacing samples. Do not clear the clip
cache while retaining an event asset containing those clip pointers: reload it.

There are 256 logical voices and a configurable 1..64 real mix budget.
Priority and gain choose real voices; virtual sources continue transport/fades,
so returning to the real budget resumes at the correct time. Full logical
capacity steals the lowest-priority slot; lower-priority new requests can fail.
Voice IDs do not alias reused slots and are never wrapped; exhausted IDs require
shutdown/reinitialization. A stopped handle immediately stops reporting playing,
while the queued audio stop is applied at the next callback boundary.

Four legacy buses remain SFX/Music/UI/Voice. A bus may route into a lower-index
bus or master, preventing cycles. Per-bus gain, complementary 200 Hz/4 kHz
three-band EQ and reverb sends feed a stereo parallel-comb reverb. Snapshots ramp
bus volumes, voice fades/crossfades ramp gain; immediate setters remain immediate.
Final output clamps finite samples to [-1,1] as overload protection. This is a
small algorithmic reverb and three-band EQ, not convolution reverb or a full
parametric equalizer. Bus FX automation currently changes at command boundaries.

Positional sources retain inexpensive equal-power pan. Enabling HRTF uses a
128-tap FIR per ear over mono source input, spherical-head ITD/head shadow and a
synthetic elevation/front-back pinna reflection. Direction is listener-local
(+X right, +Y up, -Z forward), normalized before synthesis. No external HRIR
recordings or separately licensed data are shipped. This is an analytical model,
not a personalized/measured HRTF dataset; localization quality varies by listener
and headphones. It can be disabled per voice/platform. FIR updates currently
switch at block boundaries; rapidly changing directions may require additional
interpolation in an application with demanding binaural automation.

Streaming supports PCM16 mono/stereo WAV and mono/stereo Vorbis OGG, 8..192 kHz,
linear resampling to the mixer rate. Up to 8 decoders each have a fixed 8192-frame
stereo output ring (64 KiB), codec state and worker stack. A worker does all
read/seek/decode work through its independent file cursor, including zpak entry
sections. Loops, seek, prebuffer, underrun counters and EOF are supported. Under
underrun, output is silence and transport waits; no blocking callback. Seek
stops/fences/rebuffers on the control thread, resumes at the original gain with
a short fade and returns a new voice ID. Use `stream_play`'s returned ID before
seek only; the stream owns its updated ID. One voice may consume each stream.
Create a second stream and fade the old voice out to crossfade music. MP3 remains
available as a fully decoded clip, not streaming. Stop/close sources before
unmounting archives or switching projects. ALSA unrecoverable device errors mark
the device unavailable and throttle retries; reopen with shutdown/init. Native
Windows device loss and hardware/headphone quality still need platform testing.

## Audio events and gameplay wiring

`.zaudioevent` version 1 is a text event asset, preloaded on the control thread:

```text
ZAUDIOEVENT 1 1 8 0.08 42
layer 0 20 0.5 0.9 1.1 2
clip "step_a.wav"
clip "step_b.wav"
```

Header: version, layer count (1..4), concurrency (1..16 instances per emitter),
cooldown seconds, random seed. Each layer: bus, priority, volume, min/max pitch,
variant count (1..8), then quoted clip paths relative to the event asset.
No escaped quotes. Variants are deterministic pseudo-random, with gain/pitch
parameters supplied at emit time. Each `ZAudioEventState` owns one emitter's
concurrency/cooldown bookkeeping. Layers are independent voices, not middleware
bank compatibility. Share preloaded event assets, keep per-emitter state, and
stop/fence before invalidating their clips. Streaming layers are not event assets.

After `z_runtime_update`, drain `z_anim3d_events` once and map event names to
preloaded audio events. For example:

```c
ZAnim3DEmitted events[32];
int count = z_anim3d_events(scene, events, 32, NULL);
for (int i = 0; i < count; ++i)
    if (!strcmp(events[i].name, "Footstep"))
        z_audio_event_emit(&footstep, &emitter, rt.time, 1, 1);
```

For AI, emit the same audio event from an action/arrival and send `ZAINoise` to
`rt.ai` separately. Audio loudness and hearing event range are gameplay choices;
there is no automatic conversion from all mixer output to hearing stimuli.
Event dispatch/consumer ownership is explicit; draining animations is not hidden
inside the mixer. The example demonstrates arrival sound and hearing wiring.
