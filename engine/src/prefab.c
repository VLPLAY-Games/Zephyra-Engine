/* Prefab instances: instantiation with nested prefabs, override tracking and refresh. */
#include <stdio.h>

#include "scene_internal.h"
#include "zephyra/tilemap.h"
#include "zephyra/audio.h"

#define MAX_NEST 8
#define MAX_KIDS 256

static int g_depth;

static const uint32_t k_groups[] = {Z_COMP_SPRITE, Z_COMP_CAMERA, Z_COMP_RIGIDBODY, Z_COMP_COLLIDER, Z_COMP_SCRIPT, Z_COMP_AUDIO,
                                    Z_COMP_ANIMATOR, Z_COMP_UI, Z_COMP_PARTICLES, Z_COMP_TILEMAP, Z_COMP_TIMELINE, Z_COMP_LIGHT, Z_COMP_JOINT, Z_COMP_MESH, Z_COMP_COLLIDER3D, Z_COMP_BODY3D, Z_COMP_TERRAIN, Z_COMP_NAVMESH, Z_COMP_LIGHT_PROBE, Z_COMP_AI, Z_COMP_LEVEL_SOURCE};
#define N_GROUPS ((int)(sizeof k_groups / sizeof k_groups[0]))
static const uint32_t k_all = Z_OVR_TRANSFORM | Z_OVR_NAME | Z_OVR_ACTIVE | Z_COMP_SPRITE | Z_COMP_CAMERA | Z_COMP_RIGIDBODY | Z_COMP_COLLIDER |
                              Z_COMP_SCRIPT | Z_COMP_AUDIO | Z_COMP_ANIMATOR | Z_COMP_UI | Z_COMP_PARTICLES | Z_COMP_TILEMAP | Z_COMP_TIMELINE | Z_COMP_LIGHT | Z_COMP_JOINT | Z_COMP_MESH | Z_COMP_COLLIDER3D | Z_COMP_BODY3D | Z_COMP_TERRAIN | Z_COMP_NAVMESH | Z_COMP_LIGHT_PROBE | Z_COMP_AI | Z_COMP_LEVEL_SOURCE;

ZEntity z_prefab_root_of(const ZScene *s, ZEntity e) {
    for (ZEntity c = e; c; ) {
        const ZEntityData *d = z_entity_get_const(s, c);
        if (!d) return Z_NULL_ENTITY;
        if (d->prefab[0]) return c;
        c = d->parent;
    }
    return Z_NULL_ENTITY;
}

/* The entity of the prefab file that corresponds to e (matched by child-index path below the instance root). */
static bool proto_of(const ZScene *s, ZEntity e, const ZScene **ps, ZEntity *pe) {
    ZEntity root = z_prefab_root_of(s, e);
    if (!root) return false;
    const ZEntityData *entity = z_entity_get_const(s, e);
    const ZScene *identified = z_prefab_scene(z_entity_get_const(s, root)->prefab);
    if (identified && entity->prefab_source_id) {
        ZEntity match = z_scene_find_id(identified, entity->prefab_source_id);
        if (!match) return false;
        *ps = identified; *pe = match; return true;
    }
    int idx[64], n = 0;
    for (ZEntity cur = e; cur != root;) {
        ZEntity p = z_entity_get_const(s, cur)->parent;
        int i = 0;
        for (ZEntity c = z_entity_get_const(s, p)->first_child; c && c != cur; c = z_entity_get_const(s, c)->next_sibling) i++;
        if (n >= 64) return false;
        idx[n++] = i;
        cur = p;
    }
    const ZScene *proto = z_prefab_scene(z_entity_get_const(s, root)->prefab);
    if (!proto || !proto->root_first) return false;
    ZEntity cur = proto->root_first;
    for (int k = n - 1; k >= 0; k--) {
        ZEntity c = z_entity_get_const(proto, cur)->first_child;
        for (int j = 0; j < idx[k] && c; j++) c = z_entity_get_const(proto, c)->next_sibling;
        if (!c) return false;
        cur = c;
    }
    *ps = proto;
    *pe = cur;
    return true;
}

static bool same_transform(const ZTransform *a, const ZTransform *b) {
    return a->position.x == b->position.x && a->position.y == b->position.y && a->rotation == b->rotation && a->scale.x == b->scale.x && a->scale.y == b->scale.y && a->z == b->z && a->rot_x == b->rot_x && a->rot_y == b->rot_y && a->scale_z == b->scale_z;
}

uint32_t z_prefab_diff(const ZScene *s, ZEntity e) {
    const ZScene *ps;
    ZEntity pe;
    const ZEntityData *d = z_entity_get_const(s, e);
    if (!d) return 0;
    if (!proto_of(s, e, &ps, &pe)) return k_all;   /* not part of the prefab (added by the user): keep everything */
    const ZEntityData *pd = z_entity_get_const(ps, pe);
    uint32_t m = 0;
    if (d->prefab[0] || !same_transform(&d->transform, &pd->transform)) m |= Z_OVR_TRANSFORM;   /* a placed instance always owns its transform */
    if (strcmp(d->name, pd->name) != 0) m |= Z_OVR_NAME;
    if (d->active != pd->active) m |= Z_OVR_ACTIVE;
    for (int i = 0; i < N_GROUPS; i++) {
        char *a = z_entity_group_text(d, k_groups[i]), *b = z_entity_group_text(pd, k_groups[i]);
        if (strcmp(a, b) != 0) m |= k_groups[i];
        z_free(a);
        z_free(b);
    }
    return m;
}

void z_scene_update_overrides(ZScene *s) {
    for (int i = 0; i < s->count; i++) {
        ZEntityData *d = &s->slots[i];
        if (!d->alive) continue;
        ZEntity e = z_entity_handle(d, i);
        uint32_t m = z_prefab_root_of(s, e) ? z_prefab_diff(s, e) : 0;
        s->slots[i].override_mask = m;
    }
}

/* ------------------------------------------------------------- part copying */

static void copy_part(ZEntityData *dst, const ZEntityData *src, uint32_t bit) {
    switch (bit) {
    case Z_OVR_TRANSFORM: dst->transform = src->transform; return;
    case Z_OVR_NAME: memcpy(dst->name, src->name, sizeof dst->name); return;
    case Z_OVR_ACTIVE: dst->active = src->active; return;
    default: break;
    }
    if (src->mask & bit) dst->mask |= bit; else dst->mask &= ~bit;
    switch (bit) {
    case Z_COMP_SPRITE: dst->sprite = src->sprite; break;
    case Z_COMP_CAMERA: dst->camera = src->camera; break;
    case Z_COMP_RIGIDBODY: dst->body = src->body; break;
    case Z_COMP_COLLIDER: dst->collider = src->collider; break;
    case Z_COMP_SCRIPT: dst->script = src->script; dst->script.started = false; dst->script.initialized=false; break;
    case Z_COMP_AUDIO: if(dst->audio.stream)z_audio_stream_close(dst->audio.stream);dst->audio = src->audio; dst->audio.started = false; dst->audio.voice = 0;dst->audio.stream=NULL;break;
    case Z_COMP_ANIMATOR: dst->animator = src->animator; break;
    case Z_COMP_UI: dst->ui = src->ui; dst->ui.hovered = dst->ui.pressed = dst->ui.focused = false;dst->ui.caret=0;dst->ui.text_scroll=0;dst->ui.preedit[0]=0; break;
    case Z_COMP_PARTICLES: dst->particles = src->particles; dst->particles.pending_burst = 0; break;
    case Z_COMP_LIGHT: dst->light = src->light; break;
    case Z_COMP_JOINT: dst->joint = src->joint; break;
    case Z_COMP_MESH: dst->mesh = src->mesh; break;
    case Z_COMP_LEVEL_SOURCE: memcpy(dst->level_source,src->level_source,sizeof dst->level_source);break;
    case Z_COMP_COLLIDER3D: dst->collider3d = src->collider3d; break;
    case Z_COMP_BODY3D: dst->body3d = src->body3d; break;
    case Z_COMP_TERRAIN: dst->terrain = src->terrain; break;
    case Z_COMP_LIGHT_PROBE: dst->light_probe = src->light_probe; break;
    case Z_COMP_AI: dst->ai=src->ai;break;
    case Z_COMP_NAVMESH: dst->navmesh = src->navmesh; break;
    case Z_COMP_TIMELINE: dst->timeline = src->timeline; dst->timeline.started = dst->timeline.playing = false; break;
    case Z_COMP_TILEMAP: {
        z_tilemap_free(&dst->tilemap);
        dst->tilemap = src->tilemap;
        dst->tilemap.tiles = NULL;
        if ((src->mask & bit) && src->tilemap.tiles) {
            size_t bytes = sizeof(int16_t) * (size_t)src->tilemap.width * (size_t)src->tilemap.height;
            dst->tilemap.tiles = z_alloc(bytes);
            memcpy(dst->tilemap.tiles, src->tilemap.tiles, bytes);
        }
        break;
    }
    default: break;
    }
}

bool z_prefab_revert_part(ZScene *s, ZEntity e, uint32_t bit) {
    const ZScene *ps;
    ZEntity pe;
    ZEntityData *d = z_entity_get(s, e);
    if (!d || !proto_of(s, e, &ps, &pe)) return false;
    if (bit == Z_OVR_TRANSFORM && d->prefab[0]) return false;   /* an instance root keeps its placement */
    copy_part(d, z_entity_get_const(ps, pe), bit);
    d->override_mask &= ~bit;
    return true;
}

void z_prefab_clear_overrides(ZScene *s, ZEntity root) {
    ZEntity stack[MAX_KIDS];
    int sp = 0;
    stack[sp++] = root;
    while (sp) {
        ZEntity e = stack[--sp];
        ZEntityData *d = z_entity_get(s, e);
        if (!d) continue;
        if (z_prefab_root_of(s, e) == root) d->override_mask = 0;
        for (ZEntity c = d->first_child; c && sp < MAX_KIDS; c = z_entity_get_const(s, c)->next_sibling) stack[sp++] = c;
    }
}

/* ------------------------------------------------------------ instantiation */

static const char *loading_paths[MAX_NEST];
static int loading_count;
static void source_ids(ZScene *dst, ZEntity e, const ZScene *src, ZEntity proto) {
    ZEntityData *d = z_entity_get(dst, e);
    const ZEntityData *p = z_entity_get_const(src, proto);
    d->prefab_source_id = p->persistent_id;
    ZEntity a = d->first_child, b = p->first_child;
    while (a && b) {
        source_ids(dst, a, src, b);
        a = z_entity_get(dst, a)->next_sibling; b = z_entity_get_const(src, b)->next_sibling;
    }
}
static ZEntity instantiate(ZScene *s, const char *path, ZEntity parent);

static void collect_nested(const ZScene *s, ZEntity e, ZEntity *out, int *n) {
    for (ZEntity c = z_entity_get_const(s, e)->first_child; c; c = z_entity_get_const(s, c)->next_sibling) {
        if (z_entity_get_const(s, c)->prefab[0]) { if (*n < MAX_KIDS) out[(*n)++] = c; }   /* its own refresh handles what is inside */
        else collect_nested(s, c, out, n);
    }
}

static ZEntity instantiate(ZScene *s, const char *path, ZEntity parent) {
    if (loading_count >= MAX_NEST) return Z_NULL_ENTITY;
    for (int i = 0; i < loading_count; ++i) if (!strcmp(loading_paths[i], path)) return Z_NULL_ENTITY;
    const ZScene *proto = z_prefab_scene(path);
    if (!proto || !proto->root_first) { Z_ERROR("Prefab '%s' cannot be loaded", path); return Z_NULL_ENTITY; }
    ZEntity e = z_entity_copy_tree(s, proto, proto->root_first, parent);
    source_ids(s, e, proto, proto->root_first);
    loading_paths[loading_count++] = path;
    ZEntityData *d = z_entity_get(s, e);
    snprintf(d->prefab, sizeof d->prefab, "%s", path);
    d->override_mask = 0;
    /* nested instances in the prefab file are rebuilt from their own prefabs, keeping the overrides stored in the file */
    ZEntity nested[MAX_KIDS];
    int n = 0;
    collect_nested(s, e, nested, &n);
    for (int i = 0; i < n; i++) z_prefab_refresh(s, nested[i], true);
    --loading_count;
    return e;
}

ZEntity z_prefab_instantiate(ZScene *dst, const char *path, ZEntity parent) {
    g_depth = 0;
    return instantiate(dst, path, parent);
}

/* Carries the overridden parts of the old tree over to the new one; children are matched by index. */
static void merge(ZScene *s, ZEntity old, ZEntity nw, bool keep, bool is_root) {
    ZEntityData od = *z_entity_get(s, old);   /* by value: creating entities below may move the slot array */
    uint32_t m = od.override_mask;
    ZEntityData *nd = z_entity_get(s, nw);
    nd->persistent_id = od.persistent_id;
    if (is_root) nd->transform = od.transform;
    if (keep) {
        uint32_t bits[3 + N_GROUPS] = {Z_OVR_TRANSFORM, Z_OVR_NAME, Z_OVR_ACTIVE};
        for (int i = 0; i < N_GROUPS; i++) bits[3 + i] = k_groups[i];
        for (int i = 0; i < 3 + N_GROUPS; i++)
            if ((m & bits[i]) && !(is_root && bits[i] == Z_OVR_TRANSFORM)) copy_part(nd, &od, bits[i]);
    }
    nd->override_mask = keep ? m : 0;
    ZEntity oc[MAX_KIDS], nc[MAX_KIDS];
    int no = 0, nn = 0;
    for (ZEntity c = od.first_child; c && no < MAX_KIDS; c = z_entity_get_const(s, c)->next_sibling) oc[no++] = c;
    for (ZEntity c = z_entity_get_const(s, nw)->first_child; c && nn < MAX_KIDS; c = z_entity_get_const(s, c)->next_sibling) nc[nn++] = c;
    for (int i = 0; i < no; ++i) {
        const ZEntityData *old_child = z_entity_get_const(s, oc[i]);
        ZEntity match = Z_NULL_ENTITY;
        if (old_child->prefab_source_id) {
            for (int j = 0; j < nn; ++j)
                if (z_entity_get_const(s, nc[j])->prefab_source_id == old_child->prefab_source_id) { match = nc[j]; break; }
        } else if (i < nn) match = nc[i]; /* legacy scenes without source IDs */
        if (match) merge(s, oc[i], match, keep, false);
        else if (keep && !old_child->prefab_source_id) z_entity_copy_tree(s, s, oc[i], nw);
    }   /* children the user added to the instance */
}

ZEntity z_prefab_refresh(ZScene *s, ZEntity root, bool keep) {
    ZEntityData *d = z_entity_get(s, root);
    if (!d || !d->prefab[0] || g_depth >= MAX_NEST) return root;
    char path[256];
    snprintf(path, sizeof path, "%s", d->prefab);
    ZEntity parent = d->parent, next = d->next_sibling;
    if (!z_prefab_scene(path)) return root;
    g_depth++;
    ZEntity nr = instantiate(s, path, parent);
    g_depth--;
    if (!nr) return root;
    merge(s, root, nr, keep, true);
    z_entity_destroy(s, root);
    if (next && z_entity_valid(s, next)) z_entity_set_parent(s, nr, parent, next, false);
    return nr;
}

int z_scene_refresh_prefabs(ZScene *s) {
    ZEntity roots[MAX_KIDS];
    int n = 0;
    for (int i = 0; i < s->count && n < MAX_KIDS; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !d->prefab[0]) continue;
        ZEntity e = z_entity_handle(d, i);
        if (z_prefab_root_of(s, d->parent) == Z_NULL_ENTITY) roots[n++] = e;   /* top-level instances only */
    }
    for (int i = 0; i < n; i++) z_prefab_refresh(s, roots[i], true);
    z_scene_update_overrides(s);
    return n;
}
