#ifndef ZEPHYRA_AI_H
#define ZEPHYRA_AI_H
#include "zephyra/physics3d.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_AI_NODES 128
#define Z_AI_KEYS 32
typedef enum ZBTStatus { Z_BT_IDLE, Z_BT_RUNNING, Z_BT_SUCCESS, Z_BT_FAILURE } ZBTStatus;
typedef enum ZBTKind {
    Z_BT_ACTION,
    Z_BT_SEQUENCE,
    Z_BT_SELECTOR,
    Z_BT_PARALLEL,
    Z_BT_INVERT,
    Z_BT_REPEAT,
    Z_BT_GUARD
} ZBTKind;
typedef struct ZBBValue {
    char name[48];
    ZVec3 vector;
    float number;
    ZEntity entity;
} ZBBValue;
typedef struct ZBlackboard {
    ZBBValue values[Z_AI_KEYS];
    int count;
} ZBlackboard;
ZBBValue *z_ai_key(ZBlackboard *, const char *name, bool create);
/* Children have larger indices than their parent, each has exactly one parent.
 * Guard checks number != 0 every tick, aborting its running subtree on false.
 * Parallel succeeds when all children succeed, aborts siblings on failure.
 * Selector is reactive: rechecks higher priorities and aborts displaced actions. */
typedef struct ZBTNode {
    ZBTKind kind;
    int child, next, action, key;
} ZBTNode;
typedef struct ZBehaviorTree {
    int count;
    ZBTNode nodes[Z_AI_NODES];
} ZBehaviorTree;
typedef ZBTStatus (*ZAIAction)(void *user, int action, ZBlackboard *, float dt, bool entering);
typedef void (*ZAIAbort)(void *user, int action, ZBlackboard *);
typedef struct ZAIInstance {
    const ZBehaviorTree *tree;
    ZBlackboard blackboard;
    ZBTStatus status[Z_AI_NODES];
    int cursor[Z_AI_NODES];
    ZAIAction action;
    ZAIAbort abort;
    void *user;
    unsigned ticks, budget_used;
} ZAIInstance;
bool z_ai_tree_valid(const ZBehaviorTree *);
bool z_ai_init(ZAIInstance *, const ZBehaviorTree *, ZAIAction, ZAIAbort, void *);
void z_ai_reset(ZAIInstance *);
/* Budget counts node visits. Exhaustion preserves running state, no unbounded loop. */
ZBTStatus z_ai_tick(ZAIInstance *, float dt, unsigned budget);
bool z_ai_tree_save(const ZBehaviorTree *, const char *path);
bool z_ai_tree_load(ZBehaviorTree *, const char *path);
typedef struct ZAINoise {
    ZVec3 position;
    ZEntity source;
    float radius, loudness;
    unsigned category;
    double time;
} ZAINoise;
typedef struct ZAISensor {
    float range, half_angle, interval, memory_seconds;
    uint32_t layers;
    unsigned categories;
    double next_check, last_seen, last_heard;
    ZEntity seen, heard;
    ZVec3 seen_position, heard_position;
} ZAISensor;
/* Reuse one snapshot for a sensing batch. Initial next_check may be staggered by agent.
 * Caller bounds candidate count and shares its noise event ring across listeners. */
void z_ai_sense(ZAISensor *, const ZPhysics3DSnapshot *, ZEntity self, ZVec3 eye, ZVec3 forward,
                const ZEntity *candidates, const ZVec3 *positions, int count, const ZAINoise *noises, int noise_count,
                double now);
ZVec3 z_ai_arrive(ZVec3 position, ZVec3 goal, float speed, float slow_radius);
ZVec3 z_ai_separation(ZVec3 position, const ZVec3 *neighbors, int count, float radius, float strength);
/* One movement owner per entity: reject root-motion apply and return false for
 * kinematic bodies (custom controller required); dynamic bodies get horizontal velocity. */
bool z_ai_move(ZScene *, ZEntity, ZVec3 velocity, float dt);
/* Scene AI component runtime. Built-in action IDs: 0 wait, 1 move to destination,
 * 2 chase remembered target, 3 visible condition, 4 heard condition.
 * Blackboard slots: 0 visible, 1 heard, 2 destination, 3 desired speed.
 * Changes to asset paths rebuild that instance; free on scene replacement. */
typedef struct ZAIRuntime ZAIRuntime;
ZAIRuntime *z_ai_runtime_create(void);
void z_ai_runtime_free(ZAIRuntime *);
void z_ai_runtime_noise(ZAIRuntime *, ZAINoise);
void z_ai_runtime_update(ZAIRuntime *, ZScene *, float dt, double time);
#ifdef __cplusplus
}
#endif
#endif
