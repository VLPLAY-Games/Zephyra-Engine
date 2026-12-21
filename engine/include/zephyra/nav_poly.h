/* Polygon navigation backed by Recast/Detour 1.6.0. All objects are caller-owned,
 * single-threaded. Keep the mesh alive longer than queries/crowds. Y is up. */
#ifndef ZEPHYRA_NAV_POLY_H
#define ZEPHYRA_NAV_POLY_H
#include "zephyra/nav.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZPolyNav ZPolyNav;
typedef struct ZNavCrowd ZNavCrowd;
typedef struct ZNavBuild {
    float cell, cell_height, radius, height, climb, slope;
    int tile_cells; /* 16..256; zero = 64 */
} ZNavBuild;
typedef struct ZNavLink {
    ZVec3 start, end;
    float radius;
    unsigned short flags;
    unsigned char area;
    bool bidirectional;
    unsigned id; /* nonzero unique application ID */
} ZNavLink;
typedef struct ZNavFilter {
    unsigned short include, exclude;
    float costs[64];
} ZNavFilter;
typedef struct ZNavPoint {
    ZVec3 position;
    unsigned link;
    bool end;
} ZNavPoint;
ZNavBuild z_poly_nav_defaults(void);
ZNavFilter z_poly_nav_filter(void);
/* Indexed world-space triangles; optional area IDs 1..63 (0 = excluded).
 * Input winding must face upward on walkable floors. Build is tiled and multi-layer. */
ZPolyNav *z_poly_nav_build(const ZVec3 *vertices, int count, const int *triangles, int triangle_count,
                           const unsigned char *areas, const ZNavLink *links, int link_count, ZNavBuild config);
/* Collects active static mesh renderer geometry in world coordinates. */
ZPolyNav *z_poly_nav_build_scene(const ZScene *scene, ZNavBuild config);
/* New independent navmesh: only tiles intersecting dirty XZ bounds plus their raster border
 * are rasterized. Unchanged tiles are copied. Source must be an in-memory scene bake;
 * loaded meshes / off-mesh links are rejected. Grid/vertical bounds cannot expand.
 * Existing queries/crowds remain attached to the old mesh until the caller replaces them. */
ZPolyNav *z_poly_nav_rebuild_region(const ZPolyNav *previous, const ZScene *scene, ZVec3 dirty_min, ZVec3 dirty_max);
int z_poly_nav_rebuilt_tiles(const ZPolyNav *nav);
void z_poly_nav_free(ZPolyNav *nav);
bool z_poly_nav_nearest(ZPolyNav *, ZVec3 point, ZVec3 extent, const ZNavFilter *, ZVec3 *result);
/* 0 for unreachable/partial/truncated paths. Off-mesh entry points carry link IDs. */
int z_poly_nav_path(ZPolyNav *, ZVec3 from, ZVec3 to, ZVec3 extent, const ZNavFilter *, ZNavPoint *, int capacity);
bool z_poly_nav_link_enabled(ZPolyNav *, unsigned id, bool enabled);
/* Versioned, bounds-checked tile data. Same Detour ABI/endian; incompatible files rejected. */
bool z_poly_nav_save(const ZPolyNav *, const char *path);
ZPolyNav *z_poly_nav_load(const char *path);
int z_poly_nav_tiles(const ZPolyNav *);
size_t z_poly_nav_bytes(const ZPolyNav *);
/* Live Detour allocations across wrapper-owned navmeshes/queries/crowds. */
size_t z_poly_nav_allocated_bytes(void);
typedef struct ZCrowdParams {
    float radius, height, speed, acceleration, separation;
} ZCrowdParams;
typedef struct ZCrowdAgent {
    ZVec3 position, velocity;
    bool active, traversing_link;
    unsigned link;
} ZCrowdAgent;
ZNavCrowd *z_nav_crowd_create(ZPolyNav *, int capacity, float max_radius);
void z_nav_crowd_free(ZNavCrowd *);
int z_nav_crowd_add(ZNavCrowd *, ZVec3, ZCrowdParams);
void z_nav_crowd_remove(ZNavCrowd *, int agent);
bool z_nav_crowd_target(ZNavCrowd *, int agent, ZVec3 destination);
bool z_nav_crowd_filter(ZNavCrowd *, const ZNavFilter *);
bool z_nav_crowd_sync(ZNavCrowd *, int agent, ZVec3 physical_position);
void z_nav_crowd_stop(ZNavCrowd *, int agent);
void z_nav_crowd_update(ZNavCrowd *, float dt);
bool z_nav_crowd_agent(const ZNavCrowd *, int agent, ZCrowdAgent *);
/* Crowd owns position. Use returned velocity as a movement command for physics/root
 * motion instead of also assigning position. Off-mesh interpolation is Detour-owned;
 * for gameplay-controlled jumps use path link markers and a custom controller. */
#ifdef __cplusplus
}
#endif
#endif
