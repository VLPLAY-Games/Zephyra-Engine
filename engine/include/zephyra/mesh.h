/* Zephyra Engine - triangle meshes: procedural primitives and Wavefront OBJ models. */
#ifndef ZEPHYRA_MESH_H
#define ZEPHYRA_MESH_H

#include "zephyra/core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZVertex3 {
    float pos[3];
    float normal[3];
    float uv[2];
    float light_uv[2];      /* independent UV2 for baked irradiance; zero for unbaked meshes */
    float tangent[4];       /* xyz + handedness, for normal mapping */
} ZVertex3;

typedef struct ZMesh {
    uint64_t content_hash;
    char path[256];
    ZVertex3 *verts;
    uint32_t *indices;
    int vertex_count, index_count;
    ZVec3 bounds_min, bounds_max;
    float *skin_joints, *skin_weights;   /* optional, 4 per vertex (joint indices stored as floats) */
    uint32_t instance_vbo;
    uint32_t vao, vbo, ibo, svbo;        /* GL objects, created on first draw */
} ZMesh;

/* "primitive:cube" (1x1x1), "primitive:sphere" (diameter 1), "primitive:plane" (1x1 on XZ, facing +Y),
 * "primitive:quad" (1x1 on XY, facing +Z), "primitive:cylinder" (diameter 1, height 1), "primitive:capsule"
 * (diameter 1, height 2), "primitive:cone" (diameter 1, height 1), or an .obj path. Cached; NULL when missing. */
const ZMesh *z_mesh_get(const char *path_or_primitive);
void z_mesh_cache_clear(void);                     /* also frees GL objects */
void z_mesh_invalidate(const char *path);
int  z_mesh_primitive_count(void);
const char *z_mesh_primitive_name(int index);      /* "cube", "sphere", ... */

/* Builds a mesh from raw triangles (normals and tangents are computed when `normals` is NULL / always for tangents). */
ZMesh *z_mesh_create(const float *positions, const float *normals, const float *uvs, int vertex_count, const uint32_t *indices, int index_count);
void   z_mesh_free(ZMesh *m);
bool   z_mesh_load_obj(ZMesh *m, const char *path);
void   z_mesh_draw(const ZMesh *m);                /* needs the GL context */

typedef struct ZMeshInstance { ZMat4 model; ZColor color; } ZMeshInstance;
void z_mesh_draw_instanced(const ZMesh *mesh,const ZMeshInstance *instances,int count);
/* Builds a world-space static batch, with inverse-transpose normals, tangent
 * handedness and independent lightmap UVs preserved. No GL context needed. */
ZMesh *z_mesh_merge(const ZMesh *const *meshes,const ZMat4 *models,int count);

/* Ray (in the mesh's local space) against the triangles. Returns the distance along dir or -1. */
float  z_mesh_raycast(const ZMesh *m, ZVec3 origin, ZVec3 dir);

#ifdef __cplusplus
}
#endif
#endif
