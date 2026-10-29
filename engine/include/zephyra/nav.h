/* Zephyra Engine - 3D navigation: a navigation mesh baked from the scene's 3D colliders / terrain. The walkable surface is sampled
 * on a grid (height per cell, slope and agent clearance tested with the physics queries); paths are A* over the walkable cells with
 * step-height limits and string pulling. Component: Navigation Mesh (the baking volume). */
#ifndef ZEPHYRA_NAV_H
#define ZEPHYRA_NAV_H

#include "zephyra/physics3d.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZNavParams {
    ZVec3 origin;               /* minimum corner of the baked volume */
    ZVec3 size;                 /* extents; y = vertical range searched for ground */
    float cell;                 /* grid resolution */
    float agent_radius, agent_height;
    float max_slope;            /* degrees */
    float step_height;          /* highest ledge an agent climbs */
} ZNavParams;

typedef struct ZNavMesh {
    ZNavParams p;
    int w, h;
    float *height;              /* walkable surface height per cell */
    unsigned char *walk;        /* 1 = walkable */
    int walkable;
} ZNavMesh;

/* Bakes the navigation mesh of the volume `p` against the colliders / terrain currently in the scene. */
ZNavMesh *z_navmesh_bake(ZScene *scene, const ZNavParams *p);
void z_navmesh_free(ZNavMesh *n);
bool z_navmesh_cell_at(const ZNavMesh *n, ZVec3 p, int *x, int *z);
bool z_navmesh_walkable_at(const ZNavMesh *n, ZVec3 p);
/* Nearest walkable position to p (within `radius` cells); false when none. */
bool z_navmesh_nearest(const ZNavMesh *n, ZVec3 p, int radius, ZVec3 *out);
/* Shortest walkable path; waypoints on the surface. Returns the number written (0 = no path). */
int  z_navmesh_find_path(const ZNavMesh *n, ZVec3 from, ZVec3 to, ZVec3 *out, int max);

/* Scene integration: parameters of a Navigation Mesh component and the baked mesh cached per entity (rebaked after
 * z_navmesh_invalidate or when the parameters change). */
ZNavParams z_navmesh_params_of(const ZScene *scene, ZEntity e);
const ZNavMesh *z_navmesh_for(ZScene *scene, ZEntity e);
void z_navmesh_invalidate(void);
ZEntity z_navmesh_first_entity(const ZScene *scene);

#ifdef __cplusplus
}
#endif
#endif
