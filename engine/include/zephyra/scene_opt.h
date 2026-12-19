/* Conservative visibility and deterministic vegetation placement. No GL needed. */
#ifndef ZEPHYRA_SCENE_OPT_H
#define ZEPHYRA_SCENE_OPT_H
#include "zephyra/core.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_SCENE_LODS 3
#define Z_VEGETATION_MAX 65536
/* Empty LOD paths are ignored. Distances are world units from the mesh centre.
 * Impostor is a pre-rendered RGBA image on an upright, camera-facing quad.
 * Vegetation repeats rigid OBJ/primitives in a local XZ rectangle. */
typedef struct ZSceneOptimization {
    char lod_mesh[Z_SCENE_LODS][256];
    float lod_distance[Z_SCENE_LODS];
    char impostor[256];
    float impostor_distance, impostor_width, impostor_height;
    float max_distance; /* zero = no distance cull */
    bool disable_frustum, occlusion, stream_textures;
    int vegetation_count; /* zero = ordinary single renderer */
    uint32_t vegetation_seed;
    ZVec2 vegetation_area;
    float vegetation_scale_min, vegetation_scale_max;
} ZSceneOptimization;
typedef struct ZFrustum { float plane[6][4]; } ZFrustum;
ZFrustum z_frustum_from_matrix(ZMat4 view_projection);
bool z_frustum_aabb(const ZFrustum *f,ZVec3 min,ZVec3 max);
void z_bounds_transform(ZMat4 model,ZVec3 min,ZVec3 max,float padding,ZVec3 *out_min,ZVec3 *out_max);
/* Returns -1 for the base mesh; otherwise the highest enabled distance level. */
int z_scene_lod(const ZSceneOptimization *settings,float distance);
ZMat4 z_vegetation_transform(const ZSceneOptimization *settings,int instance);
#ifdef __cplusplus
}
#endif
#endif
