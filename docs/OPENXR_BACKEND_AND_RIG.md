# OpenXR backend, rig and interactions

Roadmap 5.14 and 5.15 implement an optional, owner-thread C API module,
`zephyra_xr`. Ordinary editor/player builds do not depend on it, load an XR
loader, alter their OpenGL context or require a headset. Existing projects and
serialized formats are unchanged. This is an application backend, with no
runtime implementation or OpenXR conformance claim.

## Dependencies and supported bindings

The [OpenXR loader contract](https://registry.khronos.org/OpenXR/specs/1.1/loader.html)
and [reference-space contract](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrEventDataReferenceSpaceChangePending.html)
define discovery and coordinate changes. Unmodified official **1.1.54** headers
are pinned with their Apache license and hashes in
[third_party/openxr](../third_party/openxr/README.md). The application requests
core **1.0** with `XR_KHR_opengl_enable`; installed runtimes need not implement 1.1.

| Host | Graphics binding | Checked here | Device/runtime acceptance |
| --- | --- | --- | --- |
| Linux x64 | Xlib / GLX | Native build, dispatch/stereo/Canvas fixtures, export and editor smoke | No active runtime/headset available; 5.18 |
| Windows x64 | Win32 / WGL | MinGW build; Wine acceptance is reported below | Native Windows/headset checks: 5.18 |
| Nintendo Switch | None | Enabling the module is rejected | Unsupported |
| Android / standalone XR | None | Outside this backend | Separate task |

The system loader is resolved dynamically as `libopenxr_loader.so.1` or
`openxr_loader.dll`; no loader/runtime/vendor driver is redistributed. Windows
uses explicit safe DLL search flags. Instance extension discovery is public,
while only the OpenGL extension is enabled. Hand tracking, eye tracking,
passthrough, additional haptic extensions and vendor-specific features remain
outside this controller baseline. The simple-controller profile is always
suggested as a fallback.

## Build and lifecycle

```sh
cmake -S . -B build-xr -DZEPHYRA_BUILD_XR=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-xr --target zephyra_xr -j4
```

Link `zephyra_xr` explicitly. It carries the normal `zephyra` dependency and
platform GL/dynamic-loader libraries through CMake. The public headers are
`zephyra/xr.h` and `zephyra/xr_rig.h`; OpenXR/native platform types stay private.
The optional archive, headers and OpenXR notice have install rules.

`z_xr_create(window, &xr, error, capacity)` discovers the loader/extensions,
creates an instance and HMD system, obtains OpenGL requirements, binds the
window context and compares its **actual version** with the runtime's range.
A runtime requiring newer GL than the existing context gets a readable error
and the application retains its desktop window. The backend never silently
upgrades ordinary games to another graphics API.

Creation also checks primary stereo views, opaque composition, sRGB RGBA8
swapchain format and bounded counts. It creates LOCAL/VIEW spaces, optional
STAGE, two single-sample eye swapchains, actions and grip/aim spaces. Partial
construction is cleaned up. Runtime-owned textures are never deleted by the
application. All calls, including destruction, use the owner thread; keep the
window/current context alive until destruction.

```c
ZXr *xr = NULL;
char error[512];
if (!z_xr_create(window, &xr, error, sizeof error)) {
    /* Report error and continue the existing desktop path. */
}
/* For each application tick while xr exists: */
ZXrFrame frame;
if (xr && z_xr_begin(xr, &frame)) {
    /* Update rig/input from frame, including while not running. */
    if (frame.running) {
        /* A successful running begin always needs end, even when hidden.
           This lifecycle baseline submits zero composition layers. */
        z_xr_end(xr);
    }
    /* On loss_pending: detach rig/input, destroy xr and recreate on retry.
       On exit_requested: detach and stop XR, preserving desktop controls. */
}
```

The state machine handles READY, SYNCHRONIZED, VISIBLE, FOCUSED, STOPPING,
EXITING, session loss and instance loss. It waits/begins exactly once per running
frame, locates views/head/hands at predicted display time, and publishes
position/orientation validity separately from actively tracked state. Focus or
tracking loss clears buttons/axes and emits select release edges, stops haptics
and releases gameplay interaction ownership. Errors after begin close the
unfinished frame when possible. Callers should clear their input/rig and stop
or recreate XR after a frame failure.

`z_xr_acquire` / `z_xr_release` enforce image ownership. A failed wait can be
retried through acquire without acquiring a second image. End rejects owned
images; destruction makes a final wait/release attempt before destroying the
session. Rendering is permitted only on a begun renderable frame.

The low-level zero-layer loop above only exercises lifecycle. The new
`z_xr_stereo_render` path renders runtime images and submits a projection layer.
`ZXrApp` combines that path with the interaction rig; editor XR Play and the
optional XR player use the same app adapter. Remaining validation is recorded
in roadmap 5.16/5.17 and physical-device acceptance in 5.18.

## Rig and comfort

Poses use meters, a right-handed Y-up basis and -Z forward, matching engine 3D.
Quaternions are xyzw. Rig origin/yaw are independent of tracked poses, physics,
Actor transforms and animation root motion. The host explicitly applies resolved
locomotion rather than moving an Actor twice.

`z_xr_rig_init` sets conservative defaults: snap turn 30 degrees, smooth turn
90 degrees/second, deadzone 0.25, speed 1.5 m/s, teleport range 10 m, target
tolerance 0.25 m and a 0.15 s fade request. Snap turning latches until the stick
returns to the deadzone and pivots around the head. Smooth turn/movement are
bounded by a 0.1 s tick cap; movement returns a desired collision-resolved delta.
The host renders the requested fade in its presentation pass.

Recenter maps the current head's floor position and heading to the chosen world
position/yaw, preserving runtime head height. LOCAL keeps the runtime's seated
origin; STAGE can be selected only when available. No artificial standing head
height is added. Scheduled reference-space changes are applied at their OpenXR
change time, with up to eight pending events. Valid origin deltas preserve world
continuity; unknown/coalesced changes preserve the previous valid world head
pose. Origin changes cancel grabs/UI captures rather than dragging objects.

Teleport projects the candidate and current floor onto Recast/Detour, validates
target tolerance, maximum range and a complete reachable path, and rejects
partial/unreachable paths, truncated paths and off-mesh traversal. It releases
grabs, offsets the origin under the head and raises the fade request. The host
can perform additional capsule-clearance/gameplay checks before requesting it.

## Actions, remapping and haptics

The runtime action set contains grip/aim poses, select/menu, trigger/squeeze,
stick and vibration, with left/right subaction paths. Suggested profiles cover
Khronos simple controller, Oculus Touch, HTC Vive, Valve Index and Microsoft
motion controllers. Unsupported profiles are optional; binding errors are
reported. Current profiles are queried after action sync, so runtime-driven
profile/device changes are visible without rebuilding project actions.

`ZXrInputAdapter` exposes standard input devices through `ZInputBackend`.
Use `z_xr_input_update` to feed each frame, update the input system and keep
left/right assigned to players 0/1, including a single right-hand controller.
An attachment/profile change creates a new connection ID; focus/tracking loss
removes it. Existing `.zinput` binding, remap, deadzone/context and rumble APIs
continue to operate. Keep the desktop map/system independent for fallback.

| Existing pad binding | XR action |
| --- | --- |
| A | Select |
| Start | Menu where available |
| RB | Squeeze threshold |
| Left stick | Thumbstick or Vive trackpad |
| RT / LT | Trigger / squeeze |
| Rumble | Basic OpenXR vibration on that hand |

Tracked poses never masquerade as stick axes or Actor references. Vibration
validates finite values, clamps amplitude, caps duration at 10 seconds and is
available only with focused tracked input. Zero duration stops it. Basic
vibration is not advertised as HD Rumble or hand tracking.

## Grab, rays, world-space UI and audio

The application chooses which entities may be grabbed. A grab within 0.5 m
stores a hand-relative full transform, supports parented objects, temporarily
uses a kinematic body and follows the grip in six degrees of freedom. Another
hand cannot take ownership of the same entity. Release restores the previous
body type and clears velocities; automatic throwing is intentionally not
inferred. Entity deletion, inactive hierarchy, focus/tracking loss and origin
changes cancel ownership. Ray interaction uses the tracked aim pose and the
existing physics raycast/layer filter.

`ZXrCanvas` defines a world plane in meters using a top-left origin and
orthonormal right/down axes. `z_xr_ui_pointer` maps its front-facing ray hit to
pixel coordinates; `z_xr_ui_update` gives each hand an independent capture,
button/toggle/slider behavior and text-input focus. Loss/leaving the panel
cancels without producing an accidental click. Call it once for each chosen
hand/Canvas per tick; a hand owns one Canvas interaction at a time.

`ZXrCanvasRenderer` renders the existing localized Canvas into an RGBA target,
then draws it as an unlit world-space plane using a supplied view-projection.
The plane is depth-tested, has no depth writes and uses premultiplied blending.
It restores affected framebuffer, viewport, scissor, texture, buffer, shader,
blend, cull, depth, stencil, clear and color-mask state. Use it outside an active
2D renderer batch; initialize the normal renderer first. Canvas targets are
bounded to 4096 by 4096. The stereo adapter supplies per-eye matrices/targets and draws the Canvas after
scene HDR/post; the plane also renders in an ordinary 3D view.

`z_xr_audio_direction` uses the world head pose as the sole listener and returns
source distance plus a head-local unit direction. Feed this once to
`z_audio_voice_direction` with the existing HRTF option, and apply distance gain
once. Do not also use a desktop-camera listener or rotate the result again.

The rig borrows scene pointers while holding objects or UI captures. Call
`z_xr_rig_detach` **before scene reset/free, XR stop or reinitializing the rig**;
then release the input adapter/system, destroy Canvas GL resources, destroy XR
and finally destroy the window. No project formats or scene ownership rules
are changed by this module.

## Validation and limits

`xr_lifecycle` executes the production state machine with a test dispatch:
extension discovery, partial creation cleanup, missing loader/GL diagnostics,
start/pause/resume/loss, frame ordering, predicted times, scheduled origin
changes, tracking/focus release, haptics and swapchain wait retry/ownership.
It does not impersonate a certified runtime or prove device compatibility.

`xr_rig` checks recenter/origin continuity, snap/smooth turn, movement, navmesh
teleport rejection, grab restoration/deleted entities, independent UI capture,
head-local audio and input-profile/reconnect/one-hand assignment.

`xr_canvas_gl` uses a real GL context to check visible world-space UI, depth
occlusion, resource bounds and state restoration. The dedicated optional-XR CI
builds Linux and Windows with warnings treated as errors; Linux runs Canvas
under Xvfb, and Windows runs the CPU fixtures. Native Windows VR, installed
runtime behavior, actual headset/controller profiles, real haptic feel, seated/
standing setup, hot-plug and long-session acceptance remain **5.18** hardware
gates. The tested device matrix currently contains **no physical HMD**.

## Stereo presentation and quality

`zephyra/xr_render.h` supplies a two-pass baseline. Each eye has its runtime FOV
projection, world pose, stable framebuffer, depth24 texture, temporal history ID
and renderer occlusion-query storage. LOD/impostor selection uses the shared
head centre, while each eye retains its own frustum and shading view. Lighting
and shadows are prepared independently; no unsafe cross-eye preparation or
single desktop TAA history is reused. Acquired images are waited, rendered,
detached and released before submitting two projection views in reference-space
coordinates. The runtime owns reprojection and lens distortion.

The existing graph supplies HDR, depth/shadows, opaque/transparency, MSAA resolve,
AO/SSR/fog/TAA/blur/DoF, tone mapping and LUT. The XR defaults use MSAA4 and disable
motion blur, DoF and SSR; these are conservative software defaults rather than
measured headset comfort guarantees. Comfort fade is composited into both eyes.
An optional left-eye mirror is copied before release. The graph already encodes
display RGB, so the backend avoids a second framebuffer sRGB conversion.

Non-blocking GPU timestamp pairs report render GPU time; CPU time, predicted
refresh budget, budget overruns and predicted-display gaps are exposed. The app
adapter includes work between frame begin and render in its CPU figure. These
are application diagnostics, not compositor-reported missed-frame/latency
measurements, and monitor FPS does not prove headset refresh.

The stereo GL fixture uses the production renderer with a fake compositor. It
checks distinct eye images, independent temporal accumulation, per-eye effects,
MSAA/FXAA/TAA, raw projection-layer poses, image ownership, mirror and timing.
A complete stereo image/comfort matrix including explicit LUT/camera-cut cases
and measured headset performance remains unfinished in 5.16/5.18. Multiview,
foveation and vendor extensions are not silently enabled.

## Editor, project and builds

`Assets/XR.zxr` is optional versioned **ZXR 1** JSON. Settings cover enable/required
runtime, LOCAL/STAGE, origin/yaw, clips, comfort, two action maps, Canvas and XR
render policy. Invalid/future versions are rejected without modifying either the
destination struct or original file. Writes use the engine's atomic replace
helper. The editor disables edits to unsupported files. Existing projects with
no XR asset keep their desktop behavior and original formats.

In an XR-enabled editor, Project Settings → OpenXR saves valid edits immediately,
shows runtime preflight/controller profiles/session/CPU/GPU diagnostics and
provides an XR Play toolbar button. Game View displays the mirror. Stop, Play
Stop, scene replacement, shutdown, tracking/focus loss and render failure detach
borrowed objects/UI/audio/input and restore desktop state. Vsync stays disabled
for the active XR mirror so desktop refresh does not pace the headset. Core GL
dispatch variables use their own native symbol namespace to avoid interposing
real GL entry points used by an XR loader/runtime.

`ZXrApp` drives tracked controller proxy meshes, named/remappable input actions,
navmesh movement/teleport, grabs, world UI graph events and the single head audio
listener. `z_xr_app_actions` exposes maps for custom remap menus. Signed stick
bindings cover both directions, and comfort deadzone filtering occurs once.
User control overrides and XR quality preferences are saved separately; scene
render settings are restored on detach.

Build `zephyra_xr_sdk` for ordinary and optional XR Release/Debug SDK players.
Ordinary games select the normal executable. Enabled XR projects select the
`xr/` SDK with **ZXRSDK 1**, validate its player manifest and reject missing XR,
2D-only, dependency-filtered or Switch exports. Packed and loose asset handling
use the existing pipeline; `Assets/XR.zxr` also loads from `data.zpak`.
OpenXR notices follow XR exports. Source exports include the reusable optional
library definition only for enabled XR projects. Compiler-kit generators stage
separate XR entry objects/archive and hash them in the normal manifest; link
adapters select them only for XR. **Actual XR AOT kit installation/link/run
acceptance across the host/target matrix remains unfinished in 5.17.**

Desktop module ABI is now **11 (Linux) / 12 (MinGW)** for the stereo view/API and
GL symbol changes; use matching module sets and freshly rebuilt SDKs. Script ABI
3 and package ABI 3 are unchanged. Source projects and old file readers remain
compatible; new XR settings are an optional separate asset.

Window creation still follows the existing GL 3.3 request. A runtime requiring a
newer version works only if the actual context satisfies its declared range;
otherwise preflight clearly rejects XR and optional projects use desktop
fallback. An explicit configurable higher-version context creation path has not
been implemented. No runtime/headset is advertised as accepted yet.

Generate the editable [desktop/VR example](../examples/xr/README.md) with
`xr_example` in an empty folder. Its canonical 3D start scene, visual graphs,
localized UI, original click beacon, licensed fonts and project settings are
ordinary project assets. The generator refuses to overwrite an existing project.

## Verification at the stop boundary

The native Linux Release suite passed **80/80** and the Windows/Wine suite
passed **78/78**. The seven XR tests cover lifecycle, rig, Canvas GL, stereo GL,
settings, actual packed Release/Debug exports/fallback and editor XR Play/Stop.
Final example/scene-restoration corrections were followed by the affected XR
checks again: **7/7 on Linux and 7/7 under Wine**.

Local logs: `build/xr-1417-linux-final-tests.log`,
`build/xr-1417-wine-final-tests.log`, `build/xr-final-boundary-tests.log` and
`build/xr-final-wine-boundary-tests.log`. Builds treat XR warnings as errors and
both final build logs contain no compiler/linker warnings.
No physical HMD/runtime was available, so native headset bindings, haptics,
seated/standing behavior, long sessions, reconnect and comfort/performance
acceptance remain 5.18. The optional archive is not linked into ordinary players.
