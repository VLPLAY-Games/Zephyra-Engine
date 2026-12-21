/* Zephyra Engine - heightfield terrain: heights (file or fractal noise), mesh + colour texture, height / ray queries. */
#ifndef ZEPHYRA_TERRAIN_H
#define ZEPHYRA_TERRAIN_H

#include "zephyra/mesh.h"
#include "zephyra/renderer.h"
#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Normalised heights (res * res, row = z, column = x). Cached per heightmap path / generator settings. NULL on failure. */
float *z_terrain_heights(const ZTerrain3D *t);
int z_terrain_resolution(const ZTerrain3D *t);
/* mode 0 raise/lower, 1 smooth, 2 flatten (target in local world units). */
bool z_terrain_sculpt(const ZTerrain3D *t, float x, float z, float radius, float strength, int mode, float target);
/* Paint normalized RGBA weights in caller-owned square pixels. */
bool z_terrain_paint_weights(unsigned char *rgba, int resolution, ZVec2 size, float x, float z, float radius, float opacity, int layer);
void   z_terrain_mark_dirty(const ZTerrain3D *t);                 /* heights were edited: rebuild mesh / texture */
bool   z_terrain_save_heights(const ZTerrain3D *t, const char *path);   /* writes a .zheight */
void   z_terrain_cache_clear(void);

/* Surface height (local space, in world units) and normal at a local x / z. false outside the terrain. */
bool z_terrain_height_local(const ZTerrain3D *t, float lx, float lz, float *h, ZVec3 *normal);
/* World-space versions: `world` is the entity matrix, `inv` its inverse. height = world Y of the surface above p. */
bool z_terrain_sample(const ZTerrain3D *t, ZMat4 world, ZMat4 inv, ZVec3 p, float *height, ZVec3 *normal);
bool z_terrain_raycast(const ZTerrain3D *t, ZMat4 world, ZMat4 inv, ZVec3 origin, ZVec3 dir, float max_dist, float *dist, ZVec3 *normal);
/* Raises (strength > 0) or lowers a soft round brush at local x / z (radius in world units). */
void z_terrain_brush(const ZTerrain3D *t, float lx, float lz, float radius, float strength);

/* Independent geometry for offline baking, without GL; release with z_mesh_free. */
ZMesh *z_terrain_build_mesh(const ZTerrain3D *t);

/* Render data (cached): mesh in local space and the baked colour texture. */
const ZMesh *z_terrain_mesh(const ZTerrain3D *t);
const ZTexture *z_terrain_color_texture(const ZTerrain3D *t);

#ifdef __cplusplus
}
#endif
#endif
