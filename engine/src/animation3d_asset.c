#include "zephyra/animation3d.h"
#include "text_asset.h"
#include <stdio.h>
static bool string_valid(const char *s, size_t cap) { return memchr(s, 0, cap) && !strpbrk(s, "\"\r\n"); }
void z_anim3d_asset_default(ZAnim3DAsset *a) {
    memset(a, 0, sizeof *a);
    a->root_node = -1;
}
bool z_anim3d_asset_validate(const ZAnim3DAsset *a) {
    if (!a || a->parameter_count < 0 || a->parameter_count > Z_ANIM3D_PARAMS || a->node_count < 1 ||
        a->node_count > Z_ANIM3D_NODES || a->state_count < 1 || a->state_count > Z_ANIM3D_STATES ||
        a->transition_count < 0 || a->transition_count > Z_ANIM3D_TRANSITIONS || a->event_count < 0 ||
        a->event_count > Z_ANIM3D_EVENTS || a->layer_count < 0 || a->layer_count > Z_ANIM3D_LAYERS || a->ik_count < 0 ||
        a->ik_count > Z_ANIM3D_IK || a->initial_state < 0 || a->initial_state >= a->state_count || a->root_node < -1 ||
        a->root_node >= Z_ANIM3D_BONES)
        return false;
    for (int i = 0; i < a->parameter_count; i++) {
        if (!a->parameters[i][0] || !string_valid(a->parameters[i], 32) || !isfinite(a->defaults[i]))
            return false;
        for (int j = 0; j < i; j++)
            if (!strcmp(a->parameters[j], a->parameters[i]))
                return false;
    }
    for (int i = 0; i < a->node_count; i++) {
        const ZAnim3DNode *n = &a->nodes[i];
        if (n->type < 0 || n->type > Z_ANIM3D_BLEND2D || !isfinite(n->speed) || n->count < 0 || n->count > 8 ||
            !string_valid(n->clip, 48) || !string_valid(n->source, 256) || !string_valid(n->retarget, 256))
            return false;
        if (n->type == Z_ANIM3D_CLIP) {
            if (!n->clip[0] || n->count)
                return false;
        } else {
            if (n->count < 1 || n->param_x < 0 || n->param_x >= a->parameter_count ||
                (n->type == Z_ANIM3D_BLEND2D && (n->param_y < 0 || n->param_y >= a->parameter_count)))
                return false;
            for (int j = 0; j < n->count; j++) {
                if (n->children[j] < 0 || n->children[j] >= i || !isfinite(n->points[j].x) || !isfinite(n->points[j].y))
                    return false;
                for (int k = 0; k < j; k++)
                    if (n->points[j].x == n->points[k].x &&
                        (n->type == Z_ANIM3D_BLEND1D || n->points[j].y == n->points[k].y))
                        return false;
            }
        }
    }
    for (int i = 0; i < a->state_count; i++) {
        const ZAnim3DState *s = &a->states[i];
        if (!s->name[0] || !string_valid(s->name, 48) || s->node < 0 || s->node >= a->node_count)
            return false;
        for (int j = 0; j < i; j++)
            if (!strcmp(a->states[j].name, s->name))
                return false;
    }
    for (int i = 0; i < a->transition_count; i++) {
        const ZAnim3DTransition *t = &a->transitions[i];
        if (t->from < -1 || t->from >= a->state_count || t->to < 0 || t->to >= a->state_count || t->count < 0 ||
            t->count > 4 || !isfinite(t->duration) || t->duration < 0 || !isfinite(t->exit_time) || t->exit_time < -1)
            return false;
        for (int j = 0; j < t->count; j++)
            if (t->conditions[j].param < 0 || t->conditions[j].param >= a->parameter_count || t->conditions[j].op < 0 ||
                t->conditions[j].op > 5 || !isfinite(t->conditions[j].value))
                return false;
    }
    for (int i = 0; i < a->event_count; i++) {
        const ZAnim3DEvent *e = &a->events[i];
        if (!e->name[0] || !string_valid(e->name, 48) || !string_valid(e->clip, 48) || !isfinite(e->time) ||
            e->time < 0 || !isfinite(e->value))
            return false;
    }
    for (int i = 0; i < a->layer_count; i++) {
        const ZAnim3DLayer *l = &a->layers[i];
        if (l->node < 0 || l->node >= a->node_count || l->weight_param < -1 || l->weight_param >= a->parameter_count ||
            !isfinite(l->weight) || l->weight < 0 || l->weight > 1)
            return false;
        for (int j = 0; j < Z_ANIM3D_BONES; j++)
            if (!isfinite(l->mask[j]) || l->mask[j] < 0 || l->mask[j] > 1)
                return false;
    }
    for (int i = 0; i < a->ik_count; i++) {
        const ZAnim3DIK *ik = &a->ik[i];
        if (ik->type < 0 || ik->type > 1 || ik->count < 2 || ik->count > 32 || (ik->type == 0 && ik->count != 3) ||
            ik->iterations < 1 || ik->iterations > 128 || !isfinite(ik->tolerance) || ik->tolerance < 0)
            return false;
        for (int j = 0; j < ik->count; j++)
            if (ik->chain[j] < 0 || ik->chain[j] >= Z_ANIM3D_BONES || !isfinite(ik->max_swing[j]) ||
                !isfinite(ik->max_twist[j]) || ik->max_swing[j] < 0 || ik->max_swing[j] > 180 || ik->max_twist[j] < 0 ||
                ik->max_twist[j] > 180)
                return false;
    }
    return true;
}
static const char *word(const char *s) { return s[0] ? s : "-"; }
bool z_anim3d_asset_save(const ZAnim3DAsset *a, const char *path) {
    if (!z_anim3d_asset_validate(a))
        return false;
    size_t cap = 131072, n = 0;
    char *text = z_alloc(cap);
#define PUT(...)                                                                                                       \
    do {                                                                                                               \
        int wrote = snprintf(text + n, cap - n, __VA_ARGS__);                                                          \
        if (wrote < 0 || (size_t)wrote >= cap - n) {                                                                   \
            z_free(text);                                                                                              \
            return false;                                                                                              \
        }                                                                                                              \
        n += (size_t)wrote;                                                                                            \
    } while (0)
    PUT("ZANIM3D 1\nsettings %d %d\n", a->initial_state, a->root_node);
    for (int i = 0; i < a->parameter_count; i++)
        PUT("param \"%s\" %.9g %d\n", a->parameters[i], a->defaults[i], (a->triggers >> i) & 1);
    for (int i = 0; i < a->node_count; i++) {
        const ZAnim3DNode *v = &a->nodes[i];
        PUT("node %d %d %d %.9g %d \"%s\" \"%s\" \"%s\"\n", v->type, v->param_x, v->param_y, v->speed, v->loop,
            word(v->clip), word(v->source), word(v->retarget));
        for (int j = 0; j < v->count; j++)
            PUT("sample %d %.9g %.9g\n", v->children[j], v->points[j].x, v->points[j].y);
    }
    for (int i = 0; i < a->state_count; i++)
        PUT("state \"%s\" %d %d\n", a->states[i].name, a->states[i].node, a->states[i].sync);
    for (int i = 0; i < a->transition_count; i++) {
        const ZAnim3DTransition *t = &a->transitions[i];
        PUT("transition %d %d %.9g %.9g %d\n", t->from, t->to, t->duration, t->exit_time, t->interrupt);
        for (int j = 0; j < t->count; j++)
            PUT("condition %d %d %.9g\n", t->conditions[j].param, t->conditions[j].op, t->conditions[j].value);
    }
    for (int i = 0; i < a->event_count; i++)
        PUT("event \"%s\" %.9g \"%s\" %.9g\n", a->events[i].clip, a->events[i].time, a->events[i].name,
            a->events[i].value);
    for (int i = 0; i < a->layer_count; i++) {
        const ZAnim3DLayer *l = &a->layers[i];
        PUT("layer %d %d %.9g %d\n", l->node, l->weight_param, l->weight, l->additive);
        for (int j = 0; j < Z_ANIM3D_BONES; j++)
            if (l->mask[j] != 1)
                PUT("mask %d %.9g\n", j, l->mask[j]);
    }
    for (int i = 0; i < a->ik_count; i++) {
        const ZAnim3DIK *ik = &a->ik[i];
        PUT("ik %d %d %.9g\n", ik->type, ik->iterations, ik->tolerance);
        for (int j = 0; j < ik->count; j++)
            PUT("chain %d\n", ik->chain[j]);
        for (int j = 0; j < ik->count; j++)
            if (ik->max_swing[j] > 0 || ik->max_twist[j] > 0)
                PUT("limit %d %.9g %.9g\n", j, ik->max_swing[j], ik->max_twist[j]);
    }
#undef PUT
    bool ok = z_write_file(path, text, n);
    z_free(text);
    return ok;
}
bool z_anim3d_asset_load(ZAnim3DAsset *out, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text)
        return false;
    ZAnim3DAsset *a = z_alloc(sizeof *a);
    z_anim3d_asset_default(a);
    char *save = NULL, *line = strtok_r(text, "\r\n", &save);
    bool ok = line && !strcmp(line, "ZANIM3D 1");
    while (ok && (line = strtok_r(NULL, "\r\n", &save))) {
        if (!z_asset_quotes_valid(line, !strncmp(line, "param ", 6) ? 31 : 47, !strncmp(line, "node ", 5) ? 255 : 47)) {
            ok = false;
            break;
        }
        int i, j, k, b;
        float x, y;
        char p[256], q[256], r[256], extra;
        if (line[0] == '#')
            continue;
        if (sscanf(line, "settings %d %d %c", &i, &j, &extra) == 2) {
            a->initial_state = i;
            a->root_node = j;
        } else if (sscanf(line, "param \"%31[^\"]\" %f %d %c", p, &x, &i, &extra) == 3 &&
                   a->parameter_count < Z_ANIM3D_PARAMS) {
            j = a->parameter_count++;
            snprintf(a->parameters[j], 32, "%.31s", p);
            a->defaults[j] = x;
            if (i)
                a->triggers |= 1u << j;
        } else if (sscanf(line, "node %d %d %d %f %d \"%47[^\"]\" \"%255[^\"]\" \"%255[^\"]\" %c", &i, &j, &k, &x, &b,
                          p, q, r, &extra) == 8 &&
                   a->node_count < Z_ANIM3D_NODES) {
            ZAnim3DNode *v = &a->nodes[a->node_count++];
            v->type = i;
            v->param_x = j;
            v->param_y = k;
            v->speed = x;
            v->loop = b != 0;
            snprintf(v->clip, 48, "%.47s", strcmp(p, "-") ? p : "");
            snprintf(v->source, 256, "%s", strcmp(q, "-") ? q : "");
            snprintf(v->retarget, 256, "%s", strcmp(r, "-") ? r : "");
        } else if (sscanf(line, "sample %d %f %f %c", &i, &x, &y, &extra) == 3 && a->node_count) {
            ZAnim3DNode *v = &a->nodes[a->node_count - 1];
            if (v->count >= 8) {
                ok = false;
                break;
            }
            v->children[v->count] = i;
            v->points[v->count++] = z_v2(x, y);
        } else if (sscanf(line, "state \"%47[^\"]\" %d %d %c", p, &i, &j, &extra) == 3 &&
                   a->state_count < Z_ANIM3D_STATES) {
            ZAnim3DState *s = &a->states[a->state_count++];
            snprintf(s->name, 48, "%.47s", p);
            s->node = i;
            s->sync = j != 0;
        } else if (sscanf(line, "transition %d %d %f %f %d %c", &i, &j, &x, &y, &k, &extra) == 5 &&
                   a->transition_count < Z_ANIM3D_TRANSITIONS) {
            ZAnim3DTransition *t = &a->transitions[a->transition_count++];
            t->from = i;
            t->to = j;
            t->duration = x;
            t->exit_time = y;
            t->interrupt = k != 0;
        } else if (sscanf(line, "condition %d %d %f %c", &i, &j, &x, &extra) == 3 && a->transition_count) {
            ZAnim3DTransition *t = &a->transitions[a->transition_count - 1];
            if (t->count >= 4) {
                ok = false;
                break;
            }
            t->conditions[t->count++] = (ZAnim3DCondition){i, j, x};
        } else if (sscanf(line, "event \"%47[^\"]\" %f \"%47[^\"]\" %f %c", p, &x, q, &y, &extra) == 4 &&
                   a->event_count < Z_ANIM3D_EVENTS) {
            ZAnim3DEvent *e = &a->events[a->event_count++];
            snprintf(e->clip, 48, "%.47s", p);
            snprintf(e->name, 48, "%.47s", q);
            e->time = x;
            e->value = y;
        } else if (sscanf(line, "layer %d %d %f %d %c", &i, &j, &x, &k, &extra) == 4 &&
                   a->layer_count < Z_ANIM3D_LAYERS) {
            ZAnim3DLayer *l = &a->layers[a->layer_count++];
            l->node = i;
            l->weight_param = j;
            l->weight = x;
            l->additive = k != 0;
            for (int b = 0; b < Z_ANIM3D_BONES; b++)
                l->mask[b] = 1;
        } else if (sscanf(line, "mask %d %f %c", &i, &x, &extra) == 2 && a->layer_count && i >= 0 && i < Z_ANIM3D_BONES)
            a->layers[a->layer_count - 1].mask[i] = x;
        else if (sscanf(line, "ik %d %d %f %c", &i, &j, &x, &extra) == 3 && a->ik_count < Z_ANIM3D_IK) {
            ZAnim3DIK *ik = &a->ik[a->ik_count++];
            ik->type = i;
            ik->iterations = j;
            ik->tolerance = x;
        } else if (sscanf(line, "chain %d %c", &i, &extra) == 1 && a->ik_count) {
            ZAnim3DIK *ik = &a->ik[a->ik_count - 1];
            if (ik->count >= 32) {
                ok = false;
                break;
            }
            ik->chain[ik->count++] = i;
        } else if (sscanf(line, "limit %d %f %f %c", &i, &x, &y, &extra) == 3 && a->ik_count && i >= 0 && i < 32) {
            a->ik[a->ik_count - 1].max_swing[i] = x;
            a->ik[a->ik_count - 1].max_twist[i] = y;
        } else
            ok = false;
    }
    ok = ok && z_anim3d_asset_validate(a);
    if (ok)
        *out = *a;
    z_free(a);
    z_free(text);
    return ok;
}
static struct {
    char path[256];
    ZAnim3DAsset *asset;
} cache[64];
static int count;
static unsigned generation = 1;
unsigned z_anim3d_generation(void) { return generation; }
const ZAnim3DAsset *z_anim3d_asset_get(const char *path) {
    if (!path || !path[0])
        return NULL;
    for (int i = 0; i < count; i++)
        if (!strcmp(path, cache[i].path))
            return cache[i].asset;
    if (count >= 64)
        return NULL;
    int i = count++;
    snprintf(cache[i].path, 256, "%s", path);
    ZAnim3DAsset *a = z_alloc(sizeof *a);
    if (!z_anim3d_asset_load(a, path)) {
        Z_ERROR("Cannot load 3D controller %s", path);
        z_free(a);
        return NULL;
    }
    return cache[i].asset = a;
}
void z_anim3d_cache_clear(void) {
    for (int i = 0; i < count; i++)
        z_free(cache[i].asset);
    memset(cache, 0, sizeof cache);
    count = 0;
    generation++;
}
