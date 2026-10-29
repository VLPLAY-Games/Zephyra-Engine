/* Zephyra Engine - 2D rigid body physics (boxes and circles, impulse solver). */
#ifndef ZEPHYRA_PHYSICS_H
#define ZEPHYRA_PHYSICS_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum ZContactType { Z_CONTACT_ENTER, Z_CONTACT_EXIT } ZContactType;

typedef struct ZContactEvent {
    ZContactType type;
    ZEntity a, b;
    bool trigger;   /* at least one of the colliders is a trigger */
} ZContactEvent;

typedef struct ZPhysicsPair { uint64_t key; bool trigger; } ZPhysicsPair;

typedef struct ZPhysicsWorld {
    ZVec2 gravity;
    int iterations;          /* solver iterations per step */
    float fixed_dt;          /* simulation step, default 1/60 */
    float accumulator;
    ZContactEvent *events;   /* events produced by the last z_physics_update */
    int event_count, event_cap;
    ZPhysicsPair *pairs, *prev_pairs;
    int pair_count, pair_cap, prev_count, prev_cap;
} ZPhysicsWorld;

void z_physics_init(ZPhysicsWorld *w);
void z_physics_free(ZPhysicsWorld *w);
void z_physics_reset(ZPhysicsWorld *w);                  /* forget contacts and time */
/* Advances the simulation by dt seconds using fixed steps and writes the
 * results back to the entities' transforms and rigidbody velocities. */
void z_physics_update(ZPhysicsWorld *w, ZScene *scene, float dt);

typedef struct ZRayHit { ZEntity entity; ZVec2 point, normal; float distance; } ZRayHit;
/* First solid (non-trigger) collider hit by the ray; layer_mask selects collision layers (bit per layer); `ignore` is skipped (use the caster). */
bool z_physics_raycast(ZScene *scene, ZVec2 origin, ZVec2 dir, float max_dist, uint32_t layer_mask, ZEntity ignore, ZRayHit *hit);
/* Entities whose colliders overlap the shape. Returns the total count (may exceed max). */
int z_physics_overlap_circle(ZScene *scene, ZVec2 center, float radius, uint32_t layer_mask, ZEntity *out, int max);
int z_physics_overlap_box(ZScene *scene, ZVec2 center, ZVec2 half_extents, float angle_deg, uint32_t layer_mask, ZEntity *out, int max);

/* True when world point p is inside the collider of entity e. */
bool z_collider_contains(const ZScene *scene, ZEntity e, ZVec2 p);

#ifdef __cplusplus
}
#endif
#endif
