#include "zephyra/ai.h"
#include "zephyra/nav_poly.h"
#include "zephyra/animation3d.h"
#include <stdio.h>
#define AI_LIMIT 256
#define NAV_LIMIT 16
typedef struct Navigation {
    char path[256];
    ZPolyNav *mesh;
    ZNavCrowd *crowd;
} Navigation;
typedef struct Agent {
    ZEntity entity;
    ZBehaviorTree tree;
    ZAIInstance behavior;
    ZAISensor sensor;
    char tree_path[256], nav_path[256];
    Navigation *nav;
    int crowd;
    ZScene *scene;
    ZAISettings settings;
    ZVec3 goal;
    bool moving, was_used;
    float retry;
} Agent;
struct ZAIRuntime {
    Agent *agents[AI_LIMIT];
    Navigation navs[NAV_LIMIT];
    ZAINoise noises[128];
    int noise_count;
};
static void abort_action(void *user, int action, ZBlackboard *b) {
    (void)action;
    (void)b;
    Agent *a = user;
    a->moving = false;
    if (a->nav)
        z_nav_crowd_stop(a->nav->crowd, a->crowd);
}
static ZBTStatus run_action(void *user, int action, ZBlackboard *b, float dt, bool entering) {
    (void)dt;
    (void)entering;
    Agent *a = user;
    if (action == 0) {
        if (a->nav)
            z_nav_crowd_stop(a->nav->crowd, a->crowd);
        a->moving = false;
        return Z_BT_RUNNING;
    }
    if (action == 3)
        return b->values[0].number != 0 ? Z_BT_SUCCESS : Z_BT_FAILURE;
    if (action == 4)
        return b->values[1].number != 0 ? Z_BT_SUCCESS : Z_BT_FAILURE;
    if (action != 1 && action != 2)
        return Z_BT_FAILURE;
    if (action == 2 && !a->sensor.seen) {
        abort_action(a, action, b);
        return Z_BT_FAILURE;
    }
    ZVec3 goal = action == 2 ? a->sensor.seen_position : b->values[2].vector;
    ZVec3 pos = z_entity_world_position3(a->scene, a->entity);
    if (z_v3_len(z_v3_sub(goal, pos)) < fmaxf(a->settings.radius, 0.15f)) {
        a->moving = false;
        if (a->nav)
            z_nav_crowd_stop(a->nav->crowd, a->crowd);
        return Z_BT_SUCCESS;
    }
    if (a->nav && (!a->moving || z_v3_len(z_v3_sub(goal, a->goal)) > 0.25f || a->retry <= 0)) {
        if (!z_nav_crowd_target(a->nav->crowd, a->crowd, goal)) {
            a->moving = false;
            return Z_BT_FAILURE;
        }
        a->retry = 1;
    }
    a->goal = goal;
    a->moving = true;
    return Z_BT_RUNNING;
}
ZAIRuntime *z_ai_runtime_create(void) { return z_alloc(sizeof(ZAIRuntime)); }
static void agent_free(Agent *a) {
    if (!a)
        return;
    z_ai_reset(&a->behavior);
    if (a->nav)
        z_nav_crowd_remove(a->nav->crowd, a->crowd);
    z_free(a);
}
void z_ai_runtime_free(ZAIRuntime *r) {
    if (!r)
        return;
    for (int i = 0; i < AI_LIMIT; i++)
        agent_free(r->agents[i]);
    for (int i = 0; i < NAV_LIMIT; i++) {
        z_nav_crowd_free(r->navs[i].crowd);
        z_poly_nav_free(r->navs[i].mesh);
    }
    z_free(r);
}
void z_ai_runtime_noise(ZAIRuntime *r, ZAINoise n) {
    if (!r)
        return;
    if (r->noise_count == 128) {
        memmove(r->noises, r->noises + 1, 127 * sizeof(ZAINoise));
        r->noise_count--;
    }
    r->noises[r->noise_count++] = n;
}
static Navigation *navigation(ZAIRuntime *r, const char *path) {
    if (!path[0])
        return NULL;
    for (int i = 0; i < NAV_LIMIT; i++)
        if (!strcmp(r->navs[i].path, path))
            return &r->navs[i];
    for (int i = 0; i < NAV_LIMIT; i++)
        if (!r->navs[i].path[0]) {
            Navigation *n = &r->navs[i];
            snprintf(n->path, sizeof n->path, "%s", path);
            n->mesh = z_poly_nav_load(path);
            if (n->mesh)
                n->crowd = z_nav_crowd_create(n->mesh, AI_LIMIT, 4);
            return n;
        }
    return NULL;
}
static Agent *agent_create(ZAIRuntime *r, ZScene *s, ZEntity e, const ZAISettings *cfg) {
    Agent *a = z_alloc(sizeof *a);
    a->entity = e;
    a->scene = s;
    a->settings = *cfg;
    a->crowd = -1;
    snprintf(a->tree_path, sizeof a->tree_path, "%s", cfg->behavior);
    snprintf(a->nav_path, sizeof a->nav_path, "%s", cfg->navigation);
    if (cfg->behavior[0]) {
        if (!z_ai_tree_load(&a->tree, cfg->behavior)) {
            Z_WARN("AI: invalid behavior %s", cfg->behavior);
            z_free(a);
            return NULL;
        }
    } else {
        a->tree.count = 1;
        a->tree.nodes[0] = (ZBTNode){Z_BT_ACTION, -1, -1, 1, 0};
    }
    z_ai_init(&a->behavior, &a->tree, run_action, abort_action, a);
    z_ai_key(&a->behavior.blackboard, "visible", true);
    z_ai_key(&a->behavior.blackboard, "heard", true);
    z_ai_key(&a->behavior.blackboard, "destination", true);
    z_ai_key(&a->behavior.blackboard, "speed", true);
    a->sensor.next_check = (e % 10) * 0.01;
    a->nav = navigation(r, cfg->navigation);
    if (cfg->navigation[0]) {
        if (!a->nav || !a->nav->crowd) {
            z_free(a);
            return NULL;
        }
        a->crowd = z_nav_crowd_add(a->nav->crowd, z_entity_world_position3(s, e),
                                   (ZCrowdParams){cfg->radius, cfg->height, cfg->speed, cfg->acceleration, 2});
        if (a->crowd < 0) {
            z_free(a);
            return NULL;
        }
    }
    return a;
}
void z_ai_runtime_update(ZAIRuntime *r, ZScene *s, float dt, double now) {
    if (!r || !s || !isfinite(dt) || dt < 0 || dt > 1 || !isfinite(now))
        return;
    for (int i = 0; i < AI_LIMIT; i++)
        if (r->agents[i])
            r->agents[i]->was_used = false;
    ZPhysics3DSnapshot *snapshot = NULL;
    for (int i = 0; i < s->count; i++) {
        ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_AI) || !d->ai.enabled)
            continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e))
            continue;
        if ((d->mask & Z_COMP_BODY3D) && d->body3d.type != Z_BODY_DYNAMIC)
            continue;
        if ((d->mask & Z_COMP_MESH) && d->mesh.animator3d.root_mode == 2)
            continue;
        int slot = -1, free_slot = -1;
        for (int j = 0; j < AI_LIMIT; j++) {
            if (r->agents[j] && r->agents[j]->entity == e) {
                slot = j;
                break;
            }
            if (!r->agents[j] && free_slot < 0)
                free_slot = j;
        }
        if (slot >= 0) {
            Agent *a = r->agents[slot];
            if (strcmp(a->settings.behavior, d->ai.behavior) || strcmp(a->settings.navigation, d->ai.navigation) ||
                a->settings.radius != d->ai.radius || a->settings.height != d->ai.height ||
                a->settings.speed != d->ai.speed || a->settings.acceleration != d->ai.acceleration) {
                agent_free(a);
                r->agents[slot] = NULL;
            }
        }
        if (slot < 0)
            slot = free_slot;
        if (slot < 0)
            continue;
        if (!r->agents[slot])
            r->agents[slot] = agent_create(r, s, e, &d->ai);
        Agent *a = r->agents[slot];
        if (!a)
            continue;
        a->settings = d->ai;
        a->was_used = true;
        a->retry -= dt;
        if (a->nav && (d->mask & Z_COMP_BODY3D))
            z_nav_crowd_sync(a->nav->crowd, a->crowd, z_entity_world_position3(s, e));
        a->sensor.range = d->ai.sight_range;
        a->sensor.half_angle = d->ai.sight_half_angle;
        a->sensor.interval = d->ai.sensor_interval;
        a->sensor.memory_seconds = d->ai.memory;
        a->sensor.layers = ~0u;
        a->sensor.categories = ~0u;
        if (now >= a->sensor.next_check) {
            if (!snapshot)
                snapshot = z_physics3d_snapshot(s);
            ZEntity target = z_scene_find_name(s, d->ai.target);
            ZVec3 pos = z_entity_world_position3(s, e);
            pos.y += d->ai.height * 0.8f;
            ZVec3 tpos = target ? z_entity_world_position3(s, target) : pos;
            if (target)
                tpos.y += d->ai.height * 0.5f;
            ZVec3 forward = z_mat4_dir3(z_entity_world_matrix(s, e), z_v3(0, 0, -1));
            z_ai_sense(&a->sensor, snapshot, e, pos, forward, &target, &tpos, target ? 1 : 0, r->noises, r->noise_count,
                       now);
        }
        ZBlackboard *b = &a->behavior.blackboard;
        b->values[0].number = a->sensor.seen != 0;
        b->values[0].entity = a->sensor.seen;
        b->values[1].number = a->sensor.heard != 0;
        b->values[1].entity = a->sensor.heard;
        b->values[2].vector = d->ai.destination;
        b->values[3].number = d->ai.speed;
        z_ai_tick(&a->behavior, dt, 128);
    }
    z_physics3d_snapshot_free(snapshot);
    // Remove disabled/dead agents before stepping the crowd, including stale entity generations.
    for (int i = 0; i < AI_LIMIT; i++)
        if (r->agents[i] && !r->agents[i]->was_used) {
            agent_free(r->agents[i]);
            r->agents[i] = NULL;
        }
    for (int i = 0; i < NAV_LIMIT; i++)
        if (r->navs[i].crowd)
            z_nav_crowd_update(r->navs[i].crowd, dt);
    for (int i = 0; i < AI_LIMIT; i++) {
        Agent *a = r->agents[i];
        if (!a)
            continue;
        ZVec3 v = z_v3(0, 0, 0);
        if (a->moving) {
            if (a->nav) {
                ZCrowdAgent ag = {0};
                if (!z_nav_crowd_agent(a->nav->crowd, a->crowd, &ag))
                    continue;
                v = ag.velocity;
                const ZEntityData *d = z_entity_get_const(s, a->entity);
                if (d && !(d->mask & Z_COMP_BODY3D)) {
                    z_anim3d_set_parameter(s, a->entity, "Speed", z_v3_len(v));
                    z_entity_set_world_position3(s, a->entity, ag.position);
                    continue;
                }
            } else
                v = z_ai_arrive(z_entity_world_position3(s, a->entity), a->goal, a->settings.speed, 1);
        }
        z_ai_move(s, a->entity, v, dt);
        z_anim3d_set_parameter(s, a->entity, "Speed", z_v3_len(v));
    }
    int kept = 0;
    for (int i = 0; i < r->noise_count; i++)
        if (now - r->noises[i].time <= 60)
            r->noises[kept++] = r->noises[i];
    r->noise_count = kept;
}
