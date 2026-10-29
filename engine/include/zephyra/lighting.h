/* Zephyra Engine - 2D lighting: ambient + point/spot lights with optional shadows. */
#ifndef ZEPHYRA_LIGHTING_H
#define ZEPHYRA_LIGHTING_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

/* True when the scene has any active Light component (then it is rendered with lighting). */
bool z_scene_has_lights(const ZScene *s);

/* Renders the scene into the currently bound framebuffer (w x h pixels) with view_proj:
 *   1. lit items, 2. light map (ambient from Global lights + other lights, shadows cut out),
 *   3. light map multiplied onto the picture, 4. unlit / emissive items on top.
 * Without lights it is just begin / render / end. Needs the GL context. */
void z_scene_render_lit(const ZScene *s, ZMat4 view_proj, int w, int h);
void z_lighting_shutdown(void);

/* Shadow volume of a convex counter-clockwise polygon seen from `light`: one quad per edge facing
 * the light, extruded away by `reach`. out must hold n quads. Returns the number of quads. Pure maths. */
int z_shadow_volume(ZVec2 light, float reach, const ZVec2 *poly, int n, ZVec2 (*out)[4]);

#ifdef __cplusplus
}
#endif
#endif
