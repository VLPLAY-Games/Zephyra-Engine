/* Zephyra Engine - post-processing: bloom, vignette, colour grading, CRT lines, chromatic aberration, pixelation. */
#ifndef ZEPHYRA_POSTFX_H
#define ZEPHYRA_POSTFX_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Renders the scene as seen by `cam` (lighting included) into the currently bound framebuffer (w x h pixels).
 * When the camera has post-processing enabled the picture goes through an off-screen target first.
 * Draw the UI afterwards so it stays crisp. Needs the GL context. */
void z_scene_render_final(const ZScene *s, ZEntity cam, int w, int h);

/* Renders every camera view into the current framebuffer (w x h): the primary camera first (full screen, or into its
 * viewport when enabled), then every other active camera that has viewport_enabled, ordered by depth, each through
 * its own off-screen target (so each can have its own post-processing). Use this instead of z_scene_render_final
 * to get minimaps and split-screen. */
void z_scene_render_cameras(const ZScene *s, int w, int h);

/* Pixel rectangle (origin bottom-left) of a camera's viewport in a w x h target. */
ZRect z_camera_viewport_pixels(const ZCamera *c, int w, int h);

/* The grading maths of the composite shader, for tests and previews (colour in, colour out, no vignette / lines). */
ZColor z_postfx_grade(const ZPostFX *fx, ZColor c);

void z_postfx_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
