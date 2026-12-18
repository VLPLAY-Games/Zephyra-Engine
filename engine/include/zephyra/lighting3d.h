/* CPU lighting tools; no GL context is needed for SH, CSM, probes or baking. */
#ifndef ZEPHYRA_LIGHTING3D_H
#define ZEPHYRA_LIGHTING3D_H
#include "zephyra/scene.h"
#include "zephyra/mesh.h"
#ifdef __cplusplus
extern "C" {
#endif
void z_lighting3d_defaults(ZLighting3D *settings);
void z_entity_add_light_probe(ZEntityData *entity);
void z_sh_basis(ZVec3 direction, float basis[9]);
ZVec3 z_sh_irradiance(const ZVec3 sh[9], ZVec3 normal);
/* Practical splits in positive view-space depth. Stable spherical XY fit,
 * texel snapping in light space, scene caster bounds included in Z. */
bool z_csm_build(ZMat4 view, ZMat4 projection, ZVec3 direction, float distance, float lambda, int resolution,
                 ZVec3 caster_min, ZVec3 caster_max, ZMat4 matrices[4], float splits[4]);
typedef struct ZEnvironment3D {
    float *rgb; int width, height;
    ZVec3 sh[9];
} ZEnvironment3D;
bool z_environment_load(ZEnvironment3D *environment, const char *path);
void z_environment_sky(ZEnvironment3D *environment, ZColor horizon);
void z_environment_free(ZEnvironment3D *environment);
ZVec3 z_environment_sample(const ZEnvironment3D *environment, ZVec3 direction);
/* GGX importance sampling; used for CPU-generated specular cubemap mip chains. */
ZVec3 z_environment_prefilter(const ZEnvironment3D *environment, ZVec3 direction, float roughness, int samples);
ZVec2 z_environment_brdf(float ndotv, float roughness, int samples);
typedef struct ZLightingBakeOptions {
    int samples;             /* 16..4096, cosine-weighted rays per texel / sphere samples per probe */
    int atlas_size;          /* 32..2048, power of two */
    float ray_bias, max_distance;
    bool bounce;            /* one diffuse bounce, including emissive surfaces */
} ZLightingBakeOptions;
void z_lighting_bake_defaults(ZLightingBakeOptions *options);
/* Static primitives / OBJ, static glTF parts and terrain occlude baking. Skinned
 * and animated objects are excluded. Probes store radiance SH on their entities. */
bool z_lighting_bake_probes(ZScene *scene, const ZLightingBakeOptions *options);
/* Generates non-overlapping per-triangle UV2 charts with gutters, bakes linear
 * diffuse irradiance, writes a versioned .zlm and assigns it only after success.
 * Receiver: static primitive/OBJ/glTF Mesh Renderer or terrain. Other static geometry occludes.
 * Direct contribution from bake_only lights is baked; other direct lights remain dynamic. */
bool z_lighting_bake_lightmap(ZScene *scene, ZEntity entity, const char *path, const ZLightingBakeOptions *options);
typedef struct ZLightmap3D {
    ZMesh *mesh; float *rgb; int size;
    uint64_t geometry_hash;
    ZMat4 world;
} ZLightmap3D;
/* Rejects incompatible/truncated assets and stale geometry/transforms. */
bool z_lightmap_load(ZLightmap3D *lightmap, const char *path, const ZMesh *source, ZMat4 world);
void z_lightmap_free(ZLightmap3D *lightmap);
#ifdef __cplusplus
}
#endif
#endif
