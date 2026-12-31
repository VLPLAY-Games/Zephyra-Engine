/* Zephyra Engine - graph-driven Forward+ PBR renderer with linear HDR,
 * directional / spot and point shadows, sky and transparency. Needs a GL context. */
#ifndef ZEPHYRA_RENDER3D_H
#define ZEPHYRA_RENDER3D_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZRenderView3D {
    ZMat4 view, proj;
    ZVec3 eye;
    ZVec3 detail_eye; /* stereo centre for shared LOD/impostor selection */
    bool stable_detail_eye;
    ZColor clear;           /* horizon colour of the sky */
    bool sky;               /* draw the gradient sky instead of a flat clear colour */
    bool wireframe;
    bool default_light;     /* editor view: a headlight-like sun and some ambient when the scene has no lights */
    float exposure;         /* linear multiplier; zero selects 1.0 */
    const ZRenderPipeline *pipeline; /* optional per-view policy and extension passes */
    float time;              /* material shader time; zero is a deterministic static frame */
    uint64_t history_id;     /* stable unique view ID; zero disables temporal accumulation */
    bool reset_history;      /* camera cut / teleport */
    float bloom_intensity, bloom_threshold; /* HDR bloom; intensity zero disables */
    int debug_view; /* 0 lit, 1 unlit, 2 world normals, 3 triangles per visible mesh */
} ZRenderView3D;

/* Forward+ graph: IBL/probes/lightmaps, CSM/multiple shadows, depth prepass,
 * SSAO/filter, tile lists, opaque, transparent,
 * optional SSR/fog/TAA/motion blur/DoF, HDR bloom, tone mapping, LUT and FXAA.
 * MSAA geometry resolves before screen effects. Output goes to the bound
 * single-sample framebuffer (depth24 required); caller viewport is preserved.
 * Internal RGBA16F/depth storage is reused and resized for each view. */
typedef struct ZRender3DStats {
    int scene_items, frustum_culled, distance_culled, occlusion_queries, occlusion_culled, lod_items, impostors, vegetation_items;
    size_t streamed_texture_bytes; int streamed_texture_uploads;
    int post_passes, msaa_samples; bool temporal_history_used;
    int passes, lights, dropped_lights, tiles, light_indices, max_lights_per_tile;
    uint64_t submitted_triangles; /* Includes repeated depth and shadow submissions. */
    int mesh_draw_calls, instance_draw_calls, instances, batched_meshes, batch_draw_calls, material_switches, shader_compiles, shader_errors, material_fallbacks;
    int shadow_lights, shadow_maps, dropped_shadow_lights, probes, dropped_probes, lightmapped_meshes, dropped_lightmaps;
} ZRender3DStats;
ZRender3DStats z_render3d_stats(void);
size_t z_render3d_target_bytes(void); /* allocation estimate, not GPU residency */
void z_render3d_scene(const ZScene *s, const ZRenderView3D *v, int w, int h);

/* View for a scene camera entity (perspective). */
ZRenderView3D z_render3d_view_from_camera(const ZScene *s, ZEntity cam, float aspect);

/* Camera entity helper used by the player and the Game view: renders the scene as 3D. */
void z_scene_render_3d(const ZScene *s, ZEntity cam, int w, int h);

/* Nearest mesh hit by a world-space ray: entity, distance. Returns Z_NULL_ENTITY when nothing is hit. */
ZEntity z_scene_pick_mesh(const ZScene *s, ZVec3 origin, ZVec3 dir, float *out_distance);
/* World-space bounds of an entity's mesh. false when it has no mesh. */
bool z_entity_mesh_bounds(const ZScene *s, ZEntity e, ZVec3 *bmin, ZVec3 *bmax);

/* Releases IBL and baked-lightmap caches after externally editing / baking assets. */
void z_render3d_invalidate_lighting(void);
const char *z_render3d_material_error(const char *material_path);
/* Invalidate temporal histories and retry the current LUT path after external edits. */
void z_render3d_reload_postfx(void);
/* Retry failed assets while retaining the last successfully linked programs. */
void z_render3d_reload_materials(void);
void z_render3d_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
