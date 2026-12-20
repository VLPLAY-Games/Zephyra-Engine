#include "zephyra/ai.h"
#include <stdio.h>
ZBBValue *z_ai_key(ZBlackboard *b, const char *name, bool create) {
    if (!b || !name || !name[0] || strlen(name) >= 48 || b->count < 0 || b->count > Z_AI_KEYS)
        return NULL;
    for (int i = 0; i < b->count; i++)
        if (!strcmp(b->values[i].name, name))
            return &b->values[i];
    if (!create || b->count == Z_AI_KEYS)
        return NULL;
    ZBBValue *v = &b->values[b->count++];
    memset(v, 0, sizeof *v);
    strcpy(v->name, name);
    return v;
}
bool z_ai_tree_valid(const ZBehaviorTree *t) {
    if (!t || t->count < 1 || t->count > Z_AI_NODES)
        return false;
    int parents[Z_AI_NODES] = {0};
    for (int i = 0; i < t->count; i++) {
        const ZBTNode *n = &t->nodes[i];
        if (n->kind < Z_BT_ACTION || n->kind > Z_BT_GUARD || n->next >= t->count || n->next < -1 ||
            n->child >= t->count || n->child < -1)
            return false;
        if (n->kind == Z_BT_ACTION) {
            if (n->child != -1)
                return false;
            continue;
        }
        if (n->child <= i)
            return false;
        int children = 0;
        for (int c = n->child; c != -1; c = t->nodes[c].next) {
            if (c <= i || ++children > t->count || ++parents[c] != 1)
                return false;
        }
        if ((n->kind == Z_BT_GUARD || n->kind == Z_BT_INVERT || n->kind == Z_BT_REPEAT) && children != 1)
            return false;
        if (n->kind == Z_BT_GUARD && (n->key < 0 || n->key >= Z_AI_KEYS))
            return false;
    }
    if (t->nodes[0].next != -1)
        return false;
    for (int i = 1; i < t->count; i++)
        if (parents[i] != 1)
            return false;
    return true;
}
static void cancel(ZAIInstance *a, int i) {
    const ZBTNode *n = &a->tree->nodes[i];
    if (a->status[i] == Z_BT_RUNNING && n->kind == Z_BT_ACTION && a->abort)
        a->abort(a->user, n->action, &a->blackboard);
    a->status[i] = Z_BT_IDLE;
    a->cursor[i] = -1;
    for (int c = n->child; c != -1; c = a->tree->nodes[c].next)
        cancel(a, c);
}
bool z_ai_init(ZAIInstance *a, const ZBehaviorTree *t, ZAIAction f, ZAIAbort abort, void *user) {
    if (!a || !f || !z_ai_tree_valid(t))
        return false;
    memset(a, 0, sizeof *a);
    a->tree = t;
    a->action = f;
    a->abort = abort;
    a->user = user;
    for (int i = 0; i < Z_AI_NODES; i++)
        a->cursor[i] = -1;
    return true;
}
void z_ai_reset(ZAIInstance *a) {
    if (a && a->tree)
        cancel(a, 0);
}
static ZBTStatus tick(ZAIInstance *a, int i, float dt, unsigned *budget) {
    if (!*budget)
        return Z_BT_RUNNING;
    --*budget;
    ++a->budget_used;
    const ZBTNode *n = &a->tree->nodes[i];
    ZBTStatus result = Z_BT_FAILURE;
    if (n->kind == Z_BT_ACTION) {
        result = a->action(a->user, n->action, &a->blackboard, dt, a->status[i] != Z_BT_RUNNING);
        if (result < Z_BT_RUNNING || result > Z_BT_FAILURE)
            result = Z_BT_FAILURE;
    } else if (n->kind == Z_BT_GUARD) {
        if (n->key >= a->blackboard.count || a->blackboard.values[n->key].number == 0) {
            cancel(a, n->child);
            result = Z_BT_FAILURE;
        } else
            result = tick(a, n->child, dt, budget);
    } else if (n->kind == Z_BT_INVERT) {
        result = tick(a, n->child, dt, budget);
        if (result == Z_BT_SUCCESS)
            result = Z_BT_FAILURE;
        else if (result == Z_BT_FAILURE)
            result = Z_BT_SUCCESS;
    } else if (n->kind == Z_BT_REPEAT) {
        result = tick(a, n->child, dt, budget);
        if (result != Z_BT_RUNNING)
            cancel(a, n->child);
        result = Z_BT_RUNNING;
    } else {
        bool sequence = n->kind == Z_BT_SEQUENCE, parallel = n->kind == Z_BT_PARALLEL;
        int start = sequence && a->cursor[i] >= 0 ? a->cursor[i] : n->child;
        result = sequence || parallel ? Z_BT_SUCCESS : Z_BT_FAILURE;
        for (int c = start; c != -1; c = a->tree->nodes[c].next) {
            if (!*budget) {
                if (sequence)
                    a->cursor[i] = c;
                result = Z_BT_RUNNING;
                break;
            }
            ZBTStatus r = parallel && a->status[c] == Z_BT_SUCCESS ? Z_BT_SUCCESS : tick(a, c, dt, budget);
            if (parallel) {
                if (r == Z_BT_FAILURE) {
                    result = r;
                    for (int k = n->child; k != -1; k = a->tree->nodes[k].next)
                        if (k != c)
                            cancel(a, k);
                    break;
                }
                if (r == Z_BT_RUNNING)
                    result = r;
            } else if ((sequence && r != Z_BT_SUCCESS) || (!sequence && r != Z_BT_FAILURE)) {
                if (!sequence)
                    for (int k = a->tree->nodes[c].next; k != -1; k = a->tree->nodes[k].next)
                        cancel(a, k);
                a->cursor[i] = c;
                result = r;
                break;
            }
        }
    }
    a->status[i] = result;
    if (result != Z_BT_RUNNING) {
        a->cursor[i] = -1;
        for (int c = n->child; c != -1; c = a->tree->nodes[c].next)
            cancel(a, c);
    }
    return result;
}
ZBTStatus z_ai_tick(ZAIInstance *a, float dt, unsigned budget) {
    if (!a || !a->tree || !isfinite(dt) || dt < 0 || !budget)
        return Z_BT_FAILURE;
    a->budget_used = 0;
    a->ticks++;
    return tick(a, 0, dt, &budget);
}
bool z_ai_tree_save(const ZBehaviorTree *t, const char *path) {
    if (!path || !z_ai_tree_valid(t))
        return false;
    char text[16384];
    int used = snprintf(text, sizeof text, "ZBEHAVIOR 1 %d\n", t->count);
    for (int i = 0; i < t->count; i++) {
        const ZBTNode *n = &t->nodes[i];
        used += snprintf(text + used, sizeof text - (size_t)used, "%d %d %d %d %d\n", n->kind, n->child, n->next,
                         n->action, n->key);
    }
    return z_write_file(path, text, (size_t)used);
}
bool z_ai_tree_load(ZBehaviorTree *out, const char *path) {
    if (!out || !path)
        return false;
    size_t size;
    char *text = z_read_file(path, &size);
    if (!text)
        return false;
    ZBehaviorTree t = {0};
    int version = 0, used = 0;
    bool ok = size < 16384 && sscanf(text, "ZBEHAVIOR %d %d%n", &version, &t.count, &used) == 2 && version == 1 &&
              t.count > 0 && t.count <= Z_AI_NODES;
    char *p = text + used;
    for (int i = 0; i < t.count && ok; i++) {
        ZBTNode *n = &t.nodes[i];
        int kind = 0;
        used = 0;
        ok = sscanf(p, " %d %d %d %d %d%n", &kind, &n->child, &n->next, &n->action, &n->key, &used) == 5;
        n->kind = (ZBTKind)kind;
        p += used;
    }
    while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')
        p++;
    ok = ok && !*p && z_ai_tree_valid(&t);
    z_free(text);
    if (ok)
        *out = t;
    return ok;
}
void z_ai_sense(ZAISensor *s, const ZPhysics3DSnapshot *world, ZEntity self, ZVec3 eye, ZVec3 forward,
                const ZEntity *entities, const ZVec3 *positions, int count, const ZAINoise *noises, int nc,
                double now) {
    if (!s || !isfinite(now) || !isfinite(s->range) || s->range <= 0 || !isfinite(s->half_angle) ||
        !isfinite(s->interval) || s->interval < 0 || !isfinite(s->memory_seconds) || s->memory_seconds < 0 ||
        count < 0 || nc < 0 || (count && (!entities || !positions)) || (nc && !noises))
        return;
    if (s->seen && now - s->last_seen > s->memory_seconds)
        s->seen = 0;
    if (s->heard && now - s->last_heard > s->memory_seconds)
        s->heard = 0;
    if (now < s->next_check)
        return;
    s->next_check = now + fmaxf(s->interval, 0.001f);
    float fl = z_v3_len(forward), best = s->range;
    float cone = cosf(z_clamp(s->half_angle, 0, 180) * Z_DEG2RAD);
    for (int i = 0; i < count; i++) {
        if (!entities[i] || entities[i] == self)
            continue;
        ZVec3 d = z_v3_sub(positions[i], eye);
        float dist = z_v3_len(d);
        if (!isfinite(dist) || dist > best ||
            (dist > 0.001f && (fl < 0.001f || z_v3_dot(d, forward) / (dist * fl) < cone)))
            continue;
        ZRayHit3D hit;
        bool blocked = world && dist > 0.001f &&
                       z_physics3d_snapshot_raycast(world, eye, z_v3_mul(d, 1 / dist), dist, s->layers, self, &hit) &&
                       hit.entity != entities[i];
        if (!blocked) {
            s->seen = entities[i];
            s->seen_position = positions[i];
            s->last_seen = now;
            best = dist;
        }
    }
    float loudest = 0;
    double previous_heard = s->last_heard;
    for (int i = 0; i < nc; i++) {
        const ZAINoise *n = &noises[i];
        if (n->source == self || !(n->category & s->categories) || n->time > now || n->time <= previous_heard ||
            now - n->time > s->memory_seconds || !isfinite(n->radius) || n->radius <= 0 || !isfinite(n->loudness))
            continue;
        float dist = z_v3_len(z_v3_sub(n->position, eye));
        float gain = n->loudness * (1 - dist / n->radius);
        if (dist <= n->radius && gain > loudest) {
            s->heard = n->source;
            s->heard_position = n->position;
            s->last_heard = n->time;
            loudest = gain;
        }
    }
}
ZVec3 z_ai_arrive(ZVec3 p, ZVec3 goal, float speed, float radius) {
    ZVec3 d = z_v3_sub(goal, p);
    float len = z_v3_len(d);
    if (!isfinite(len) || !isfinite(speed) || !isfinite(radius) || len < 0.0001f || speed <= 0)
        return z_v3(0, 0, 0);
    return z_v3_mul(d, speed * fminf(1, len / fmaxf(radius, 0.0001f)) / len);
}
ZVec3 z_ai_separation(ZVec3 p, const ZVec3 *neighbors, int count, float radius, float strength) {
    ZVec3 v = z_v3(0, 0, 0);
    if (!neighbors || !isfinite(radius) || !isfinite(strength) || radius <= 0)
        return v;
    for (int i = 0; i < count; i++) {
        ZVec3 d = z_v3_sub(p, neighbors[i]);
        float len = z_v3_len(d);
        if (len > 0.0001f && len < radius)
            v = z_v3_add(v, z_v3_mul(d, strength * (1 - len / radius) / len));
    }
    return v;
}
bool z_ai_move(ZScene *s, ZEntity e, ZVec3 v, float dt) {
    ZEntityData *d = z_entity_get(s, e);
    if (!d || !isfinite(dt) || dt < 0 || !isfinite(v.x) || !isfinite(v.y) || !isfinite(v.z) || d->parent)
        return false;
    if ((d->mask & Z_COMP_MESH) && d->mesh.animator3d.root_mode == 2)
        return false;
    if (d->mask & Z_COMP_BODY3D) {
        if (d->body3d.type != Z_BODY_DYNAMIC)
            return false;
        d->body3d.velocity.x = v.x;
        d->body3d.velocity.z = v.z;
    } else
        z_entity_set_world_position3(s, e, z_v3_add(z_entity_world_position3(s, e), z_v3_mul(v, dt)));
    return true;
}
