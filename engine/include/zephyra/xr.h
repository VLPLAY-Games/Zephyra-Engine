/* Optional desktop OpenXR application backend. No OpenXR types leak into the C API.
 * Owner thread only; current GL context must belong to the supplied window.
 * Poses use meters, right handed Y up, forward -Z; quaternion xyzw. */
#ifndef ZEPHYRA_XR_H
#define ZEPHYRA_XR_H
#include "zephyra/platform.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZXr ZXr;
typedef struct ZXrPose {
    ZVec3 position;
    float rotation[4];
    bool position_valid, orientation_valid, tracked;
} ZXrPose;
typedef struct ZXrView {
    ZXrPose pose;
    float left, right, up, down;
    unsigned width, height;
} ZXrView;
typedef struct ZXrHand {
    ZXrPose grip, aim;
    float trigger, squeeze;
    ZVec2 stick;
    bool select, select_pressed, select_released, menu, active;
    char profile[256];
} ZXrHand;
typedef struct ZXrFrame {
    int64_t predicted_time, period;
    bool running, focused, visible, should_render, views_valid, stage_available;
    bool reference_changed, loss_pending, exit_requested;
    ZXrPose head;
    /* New reference origin expressed in previous coordinates, when valid. */
    ZXrPose reference_delta;
    ZXrView views[2];
    ZXrHand hands[2];
} ZXrFrame;
typedef struct ZXrImage {
    unsigned texture, width, height, index;
} ZXrImage;
/* Loader is resolved at runtime. Failure leaves out NULL with a human-readable
 * error. Does not change desktop context version or own the window. */
bool z_xr_create(ZWindow *window, ZXr **out, char *error, size_t capacity);
void z_xr_destroy(ZXr *xr);
const char *z_xr_error(const ZXr *xr);
const char *z_xr_runtime(const ZXr *xr);
unsigned z_xr_extension_count(const ZXr *xr);
const char *z_xr_extension_name(const ZXr *xr, unsigned index);
/* Available does not imply enabled; only the GL binding is enabled initially. */
bool z_xr_extension_available(const ZXr *xr, const char *name);
/* Poll state and, when running, wait/begin/sync/locate. Call end once when begin succeeds and frame.running is true,
 * even if should_render is false. No frame exists while running is false. */
bool z_xr_begin(ZXr *, ZXrFrame *);
/* End without projection layers; stereo layer submission belongs to 5.16. */
bool z_xr_end(ZXr *);
/* Submit completed runtime eye textures. Poses/FOV stay in reference space,
 * independent of gameplay origin. All acquired images must be released first. */
bool z_xr_end_projection(ZXr *, const ZXrFrame *);
bool z_xr_acquire(ZXr *, unsigned eye, ZXrImage *);
bool z_xr_release(ZXr *, unsigned eye);
bool z_xr_haptic(ZXr *, unsigned hand, float amplitude, float seconds, float frequency);
/* Applies on next frame. Native runtime origin is never modified. */
bool z_xr_use_stage(ZXr *, bool stage);
#ifdef __cplusplus
}
#endif
#endif
