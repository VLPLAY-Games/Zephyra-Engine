#ifndef ZEPHYRA_XR_RIG_H
#define ZEPHYRA_XR_RIG_H
#include "zephyra/xr.h"
#include "zephyra/input.h"
#include "zephyra/nav_poly.h"
#include "zephyra/physics3d.h"
#include "zephyra/ui.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZXrComfort {
    bool snap_turn;
    float snap_degrees, smooth_degrees_per_second, deadzone, move_speed;
    float teleport_distance, teleport_tolerance, fade_seconds;
} ZXrComfort;
typedef struct ZXrRig {
    ZVec3 origin;
    float yaw; /* radians, world up */
    ZXrPose head, grip[2], aim[2];
    ZXrComfort comfort;
    bool focused, turn_latched;
    float fade;
    ZEntity grabbed[2];
    ZMat4 grab_transform[2];
    int saved_body_type[2];
    bool had_body[2];
    ZScene *grab_scene[2];
    ZXrFrame frame;
    ZScene *ui_scene[2];
    ZEntity ui_capture[2];
    bool ui_down[2];
} ZXrRig;
void z_xr_rig_init(ZXrRig *);
/* Release borrowed scene/UI ownership before scene reset/destruction or XR stop. */
void z_xr_rig_detach(ZXrRig *);
/* Runtime tracking remains distinct from Actor/physics/root motion. No actor is
 * moved implicitly. Losing focus/tracking releases held objects immediately. */
void z_xr_rig_update(ZXrRig *, const ZXrFrame *, float dt);
bool z_xr_rig_recenter(ZXrRig *, ZVec3 head_floor, float world_yaw);
void z_xr_rig_turn(ZXrRig *, float axis, float dt);
/* Returns desired movement; caller resolves collision then changes origin. */
ZVec3 z_xr_rig_movement(const ZXrRig *, ZVec2 axis, float dt);
bool z_xr_rig_teleport(ZXrRig *, ZPolyNav *, ZVec3 target, const ZNavFilter *);
bool z_xr_rig_raycast(const ZXrRig *, unsigned hand, ZScene *, float distance, uint32_t layers, ZRayHit3D *);
/* Direct grab is opt-in for application-approved entities. Uses kinematic body
 * ownership while held; releases restore it. Delete/reset scene only after release. */
bool z_xr_rig_grab(ZXrRig *, unsigned hand, ZScene *, ZEntity);
void z_xr_rig_release(ZXrRig *, unsigned hand);
/* Controller rays and rendering use the same world-space Canvas plane:
 * right/down unit axes, top-left world origin, meters per pixel. */
typedef struct ZXrCanvas {
    ZVec3 origin, right, down;
    float meters_per_pixel;
    int width, height;
} ZXrCanvas;
typedef struct ZXrCanvasRenderer ZXrCanvasRenderer;
/* GL owner thread; renderer initialized, outside a 2D begin/end batch. */
ZXrCanvasRenderer *z_xr_canvas_create(char *error, size_t capacity);
void z_xr_canvas_destroy(ZXrCanvasRenderer *);
bool z_xr_canvas_update(ZXrCanvasRenderer *, const ZXrCanvas *, const ZScene *);
/* Unlit premultiplied Canvas, depth-tested, no depth writes. Host supplies
 * per-view matrix/target/color space; restores the engine's affected GL state. */
bool z_xr_canvas_draw(ZXrCanvasRenderer *, const ZXrCanvas *, ZMat4 view_projection);
bool z_xr_ui_pointer(const ZXrRig *, unsigned hand, const ZXrCanvas *, ZVec2 *pixel, float *distance);
int z_xr_ui_update(ZXrRig *, unsigned hand, const ZXrCanvas *, ZScene *, ZEntity *clicked, int capacity);
/* Apply source direction once in head-local coordinates; returns distance.
 * Feed direction to z_audio_voice_direction; do not rotate/HRTF it again. */
bool z_xr_audio_direction(const ZXrRig *, ZVec3 source, ZVec3 *direction, float *distance);
typedef struct ZXrInputAdapter {
    ZXr *xr;
    ZXrFrame frame;
    uint64_t generation[2];
    bool connected[2];
    char profile[2][256];
} ZXrInputAdapter;
/* Borrowed adapter: separate input system with left/right mapped to players 0/1.
 * Standard pad bindings allow existing .zinput rebinding/deadzones/haptics.
 * Pose data always stays in ZXrFrame/rig. Desktop maps remain independent. */
ZInputBackend z_xr_input_backend(ZXrInputAdapter *);
/* Populate missing select/grab/recenter and signed XY move bindings. */
bool z_xr_input_default_actions(ZInputMap *);
void z_xr_input_update(ZXrInputAdapter *, ZInputSystem *, const ZXrFrame *);
void z_xr_input_frame(ZXrInputAdapter *, const ZXrFrame *);
#ifdef __cplusplus
}
#endif
#endif
