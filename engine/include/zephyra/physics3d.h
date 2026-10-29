/* Zephyra Engine - 3D rigid body physics: box / sphere / capsule / terrain colliders, impulse solver with friction,
 * contact events, raycasts and overlap queries. Components: Collider 3D (+ optional Body 3D; without a body a collider is static). */
#ifndef ZEPHYRA_PHYSICS3D_H
#define ZEPHYRA_PHYSICS3D_H

#include "zephyra/physics.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZPhysics3DWorld {
    ZVec3 gravity;
    int iterations;
    float fixed_dt;
    float accumulator;
    ZContactEvent *events;      /* events of the last z_physics3d_update (same type as 2D) */
    int event_count, event_cap;
    ZPhysicsPair *pairs, *prev_pairs;
    int pair_count, pair_cap, prev_count, prev_cap;
} ZPhysics3DWorld;

void z_physics3d_init(ZPhysics3DWorld *w);
void z_physics3d_free(ZPhysics3DWorld *w);
void z_physics3d_reset(ZPhysics3DWorld *w);
void z_physics3d_update(ZPhysics3DWorld *w, ZScene *scene, float dt);

typedef struct ZRayHit3D { ZEntity entity; ZVec3 point, normal; float distance; } ZRayHit3D;
bool z_physics3d_raycast(ZScene *scene, ZVec3 origin, ZVec3 dir, float max_dist, uint32_t layer_mask, ZEntity ignore, ZRayHit3D *hit);
int  z_physics3d_overlap_sphere(ZScene *scene, ZVec3 center, float radius, uint32_t layer_mask, ZEntity *out, int max);
int  z_physics3d_overlap_box(ZScene *scene, ZVec3 center, ZVec3 half_extents, uint32_t layer_mask, ZEntity *out, int max);   /* axis-aligned */

#ifdef __cplusplus
}
#endif
#endif
