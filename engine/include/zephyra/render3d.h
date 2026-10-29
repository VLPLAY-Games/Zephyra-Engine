/* Zephyra Engine - 3D renderer: PBR (metallic / roughness) materials, directional / point / spot lights,
 * one shadow map (directional or spot), procedural sky, transparent meshes. Needs the GL context. */
#ifndef ZEPHYRA_RENDER3D_H
#define ZEPHYRA_RENDER3D_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZRenderView3D {
    ZMat4 view, proj;
    ZVec3 eye;
    ZColor clear;           /* horizon colour of the sky */
    bool sky;               /* draw the gradient sky instead of a flat clear colour */
    bool wireframe;
    bool default_light;     /* editor view: a headlight-like sun and some ambient when the scene has no lights */
} ZRenderView3D;

/* Renders every Mesh component into the bound framebuffer (w x h pixels, must have a depth buffer): clears colour and
 * depth, draws the sky, shadow pass, opaque meshes, then transparent ones back to front. */
void z_render3d_scene(const ZScene *s, const ZRenderView3D *v, int w, int h);

/* View for a scene camera entity (perspective). */
ZRenderView3D z_render3d_view_from_camera(const ZScene *s, ZEntity cam, float aspect);

/* Camera entity helper used by the player and the Game view: renders the scene as 3D. */
void z_scene_render_3d(const ZScene *s, ZEntity cam, int w, int h);

/* Nearest mesh hit by a world-space ray: entity, distance. Returns Z_NULL_ENTITY when nothing is hit. */
ZEntity z_scene_pick_mesh(const ZScene *s, ZVec3 origin, ZVec3 dir, float *out_distance);
/* World-space bounds of an entity's mesh. false when it has no mesh. */
bool z_entity_mesh_bounds(const ZScene *s, ZEntity e, ZVec3 *bmin, ZVec3 *bmax);

void z_render3d_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
