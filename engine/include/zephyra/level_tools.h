/* CPU level authoring. Generated meshes use the ordinary mesh/scene runtime. */
#ifndef ZEPHYRA_LEVEL_TOOLS_H
#define ZEPHYRA_LEVEL_TOOLS_H
#include "zephyra/scene.h"
#include "zephyra/mesh.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_SPLINE_MAX_POINTS 256
typedef struct ZSpline {
    int count;
    bool closed;
    float ribbon_width, uv_per_unit; /* zero = editor defaults */
    int subdivisions;
    ZVec3 points[Z_SPLINE_MAX_POINTS];
} ZSpline;
bool z_spline_load(ZSpline *s, const char *path);
bool z_spline_save(const ZSpline *s, const char *path);
bool z_spline_sample(const ZSpline *s, float t, ZVec3 *position, ZVec3 *tangent);
/* Uniform arc-distance samples from an adaptively sized polyline table; returns count. */
int z_spline_resample(const ZSpline *s, float spacing, ZVec3 *out, int capacity);
ZMesh *z_spline_ribbon(const ZSpline *s, float width, int subdivisions, float uv_per_unit);

typedef struct ZBrushMesh ZBrushMesh;
ZBrushMesh *z_brush_cube(void);
/* Position-welded triangle import. Hard edges/UVs regenerate on export. */
ZBrushMesh *z_brush_from_mesh(const ZMesh *mesh);
ZBrushMesh *z_brush_load(const char *path);
void z_brush_free(ZBrushMesh *mesh);
int z_brush_vertex_count(const ZBrushMesh *mesh);
int z_brush_face_count(const ZBrushMesh *mesh);
bool z_brush_vertex(const ZBrushMesh *mesh, int vertex, ZVec3 *position);
int z_brush_face(const ZBrushMesh *mesh, int face, uint32_t *vertices, int capacity);
bool z_brush_move_vertex(ZBrushMesh *mesh, int vertex, ZVec3 position);
bool z_brush_extrude(ZBrushMesh *mesh, int face, float distance);
bool z_brush_inset(ZBrushMesh *mesh, int face, float fraction);
bool z_brush_merge(ZBrushMesh *mesh, int keep, int remove);
bool z_brush_split_edge(ZBrushMesh *mesh, int a, int b);
ZMesh *z_brush_build(const ZBrushMesh *mesh, float uv_scale);
float z_brush_uv_scale(const ZBrushMesh *mesh);
bool z_brush_set_uv_scale(ZBrushMesh *mesh, float scale);
bool z_brush_save(const ZBrushMesh *mesh, const char *path);
bool z_level_save_obj(const ZMesh *mesh, const char *path);
/* Exact rigid mesh/terrain surface query; excludes an entire subtree. */
bool z_level_surface(const ZScene *scene, ZVec3 origin, ZVec3 direction, float distance, ZEntity exclude,
                     ZVec3 *position, ZVec3 *normal);
typedef struct ZScatterSettings {
    uint32_t seed;
    int attempts;
    ZVec3 center;
    ZVec2 area;
    float ray_height, ray_distance, max_slope, min_height, max_height;
    float min_scale, max_scale, min_spacing, density;
    /* Optional single-channel image mask, interpreted in the rectangular XZ region. */
    const unsigned char *mask;
    int mask_width, mask_height;
} ZScatterSettings;
typedef struct ZScatterAsset {
    ZScatterSettings settings; /* mask pointer is never serialized */
    char mesh[256], mask_path[256];
    int mode; /* 0 rectangle, 1 spline */
    float spline_spacing, corridor_width;
} ZScatterAsset;
bool z_scatter_asset_save(const ZScatterAsset *asset, const char *path);
bool z_scatter_asset_load(ZScatterAsset *asset, const char *path);
typedef struct ZScatterPoint {
    ZVec3 position, normal;
    float yaw, scale;
} ZScatterPoint;
int z_level_scatter(const ZScene *scene, const ZScatterSettings *settings, ZEntity exclude, ZScatterPoint *points,
                    int capacity);
#ifdef __cplusplus
}
#endif
#endif
