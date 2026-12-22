#include "zephyra/scene.h"
#include "zephyra/ui_runtime.h"
#include "zephyra/audio.h"
#include "zephyra/lighting3d.h"
#include "scene_internal.h"
#include "zephyra/animation.h"
#include "zephyra/animation3d.h"
#include "zephyra/tilemap.h"
#include "zephyra/particles.h"
#include "zephyra/physics3d.h"

#include <stdarg.h>
#include <stdio.h>
#include <inttypes.h>

#define INDEX_MASK 0xFFFFFu

static int slot_index(ZEntity e) { return (int)(e & INDEX_MASK) - 1; }

void z_scene_init(ZScene *s, const char *name) {
    memset(s, 0, sizeof *s);
    z_lighting3d_defaults(&s->lighting3d);
    z_render_pipeline_defaults(&s->render_settings);
    snprintf(s->name, sizeof s->name, "%s", name ? name : "Untitled");
}

void z_scene_free(ZScene *s) {
    z_ui_layout_cache_clear();
    z_anim3d_scene_free(s);
    for (int i = 0; i < s->count; i++) {
        if(s->slots[i].audio.stream)z_audio_stream_close(s->slots[i].audio.stream);
        if(s->slots[i].audio.voice)z_audio_stop(s->slots[i].audio.voice);
        z_free(s->slots[i].tilemap.tiles);
    }
    z_free(s->slots);
    z_free(s->free_list);
    memset(s, 0, sizeof *s);
}

void z_scene_clear(ZScene *s) {
    char name[64];
    snprintf(name, sizeof name, "%s", s->name);
    z_scene_free(s);
    z_scene_init(s, name);
}

void z_scene_copy(ZScene *dst, const ZScene *src) {
    z_scene_free(dst);
    *dst = *src;
    dst->animation3d_runtime = NULL;
    dst->slots = z_alloc(sizeof(ZEntityData) * (size_t)(src->capacity ? src->capacity : 1));
    if (src->count) memcpy(dst->slots, src->slots, sizeof(ZEntityData) * (size_t)src->count);
    for (int i = 0; i < src->count; i++) {   /* tile buffers are owned per scene */
        dst->slots[i].ui.focused=dst->slots[i].ui.hovered=dst->slots[i].ui.pressed=false;dst->slots[i].ui.preedit[0]=0;dst->slots[i].ui.caret=0;dst->slots[i].ui.text_scroll=0;
        dst->slots[i].audio.stream=NULL;dst->slots[i].audio.voice=0;dst->slots[i].audio.started=false;
        const ZTilemap *t = &src->slots[i].tilemap;
        if (!t->tiles) continue;
        size_t bytes = sizeof(int16_t) * (size_t)t->width * (size_t)t->height;
        dst->slots[i].tilemap.tiles = z_alloc(bytes);
        memcpy(dst->slots[i].tilemap.tiles, t->tiles, bytes);
    }
    dst->free_list = z_alloc(sizeof(int) * (size_t)(src->free_capacity ? src->free_capacity : 1));
    if (src->free_count) memcpy(dst->free_list, src->free_list, sizeof(int) * (size_t)src->free_count);
}

bool z_entity_valid(const ZScene *s, ZEntity e) {
    int i = slot_index(e);
    return e && i >= 0 && i < s->count && s->slots[i].alive && (s->slots[i].gen & 0xFFFu) == (e >> 20);
}

ZEntityData *z_entity_get(ZScene *s, ZEntity e) { return z_entity_valid(s, e) ? &s->slots[slot_index(e)] : NULL; }
const ZEntityData *z_entity_get_const(const ZScene *s, ZEntity e) { return z_entity_valid(s, e) ? &s->slots[slot_index(e)] : NULL; }

/* ---- sibling list helpers: children of `parent` (or roots when null) ---- */

static ZEntity *first_ref(ZScene *s, ZEntity parent) { return parent ? &z_entity_get(s, parent)->first_child : &s->root_first; }

static void link_before(ZScene *s, ZEntity e, ZEntity parent, ZEntity before) {
    ZEntityData *d = z_entity_get(s, e);
    d->parent = parent;
    d->next_sibling = d->prev_sibling = Z_NULL_ENTITY;
    ZEntity *first = first_ref(s, parent);
    if (before && z_entity_valid(s, before) && z_entity_get(s, before)->parent == parent) {
        ZEntityData *b = z_entity_get(s, before);
        d->next_sibling = before;
        d->prev_sibling = b->prev_sibling;
        if (b->prev_sibling) z_entity_get(s, b->prev_sibling)->next_sibling = e; else *first = e;
        b->prev_sibling = e;
        return;
    }
    /* append at the tail */
    ZEntity tail = *first;
    if (!tail) { *first = e; if (!parent) s->root_last = e; return; }
    while (z_entity_get(s, tail)->next_sibling) tail = z_entity_get(s, tail)->next_sibling;
    z_entity_get(s, tail)->next_sibling = e;
    d->prev_sibling = tail;
    if (!parent) s->root_last = e;
}

static void unlink_entity(ZScene *s, ZEntity e) {
    ZEntityData *d = z_entity_get(s, e);
    if (d->prev_sibling) z_entity_get(s, d->prev_sibling)->next_sibling = d->next_sibling;
    else *first_ref(s, d->parent) = d->next_sibling;
    if (d->next_sibling) z_entity_get(s, d->next_sibling)->prev_sibling = d->prev_sibling;
    else if (!d->parent) s->root_last = d->prev_sibling;
    d->parent = d->next_sibling = d->prev_sibling = Z_NULL_ENTITY;
}

ZEntity z_entity_create(ZScene *s, const char *name, ZEntity parent) {
    int idx;
    if (s->free_count) {
        idx = s->free_list[--s->free_count];
    } else {
        if (s->count == s->capacity) {
            s->capacity = s->capacity ? s->capacity * 2 : 64;
            s->slots = z_realloc(s->slots, sizeof(ZEntityData) * (size_t)s->capacity);
        }
        idx = s->count++;
        memset(&s->slots[idx], 0, sizeof(ZEntityData));
    }
    ZEntityData *d = &s->slots[idx];
    uint32_t gen = d->gen;
    memset(d, 0, sizeof *d);
    d->gen = gen;
    d->persistent_id = ++s->next_persistent_id;
    d->alive = d->active = true;
    snprintf(d->name, sizeof d->name, "%s", name ? name : "Entity");
    d->transform = (ZTransform){{0, 0}, 0, {1, 1}, 0, 0, 0, 1};
    ZEntity e = z_entity_handle(d, idx);
    link_before(s, e, z_entity_valid(s, parent) ? parent : Z_NULL_ENTITY, Z_NULL_ENTITY);
    return e;
}

static void destroy_recursive(ZScene *s, ZEntity e) {
    ZEntityData *d = z_entity_get(s, e);
    for (ZEntity c = d->first_child; c;) {
        ZEntity next = z_entity_get(s, c)->next_sibling;
        destroy_recursive(s, c);
        c = next;
    }
    unlink_entity(s, e);
    int idx = slot_index(e);
    d = &s->slots[idx];
    if(d->audio.stream){z_audio_stream_close(d->audio.stream);d->audio.stream=NULL;}
    if(d->audio.voice)z_audio_stop(d->audio.voice);
    z_tilemap_free(&d->tilemap);
    d->alive = false;
    d->gen = (d->gen + 1) & 0xFFFu;
    if (s->free_count == s->free_capacity) {
        s->free_capacity = s->free_capacity ? s->free_capacity * 2 : 32;
        s->free_list = z_realloc(s->free_list, sizeof(int) * (size_t)s->free_capacity);
    }
    s->free_list[s->free_count++] = idx;
}

void z_entity_destroy(ZScene *s, ZEntity e) {
    if (z_entity_valid(s, e)) destroy_recursive(s, e);
}

ZEntity z_entity_copy_tree(ZScene *dst, const ZScene *src, ZEntity src_root, ZEntity dst_parent) {
    const ZEntityData *sd = z_entity_get_const(src, src_root);
    if (!sd) return Z_NULL_ENTITY;
    ZEntityData copy = *sd;   /* dst slots may move while creating (dst can be src) */
    ZEntity e = z_entity_create(dst, copy.name, dst_parent);
    ZEntityData *d = z_entity_get(dst, e);
    d->prefab_source_id = copy.prefab_source_id;
    d->active = copy.active; d->mask = copy.mask; d->transform = copy.transform;
    d->sprite = copy.sprite; d->camera = copy.camera; d->body = copy.body; d->collider = copy.collider;
    d->script = copy.script; d->script.started = false; d->script.initialized=false;
    d->audio = copy.audio; d->audio.started = false; d->audio.voice = 0; d->audio.stream = NULL;
    d->animator = copy.animator; d->animator.ctrl_init = false; d->ui = copy.ui; d->ui.hovered = d->ui.pressed = d->ui.focused = false;d->ui.caret=0;d->ui.text_scroll=0;d->ui.preedit[0]=0;
    memcpy(d->prefab, copy.prefab, sizeof d->prefab);
    memcpy(d->tag, copy.tag, sizeof d->tag);
    d->override_mask = copy.override_mask;
    d->particles = copy.particles; d->particles.pending_burst = 0;
    d->light = copy.light;
    d->light_probe = copy.light_probe;
    d->joint = copy.joint;
    d->mesh = copy.mesh;
    memcpy(d->level_source,copy.level_source,sizeof d->level_source);
    d->collider3d = copy.collider3d;
    d->body3d = copy.body3d;
    d->terrain = copy.terrain;
    d->navmesh = copy.navmesh;
    d->ai = copy.ai;
    d->timeline = copy.timeline; d->timeline.started = d->timeline.playing = false; d->timeline.time = 0;
    d->tilemap = copy.tilemap;
    d->tilemap.tiles = NULL;
    if (copy.tilemap.tiles) {
        size_t bytes = sizeof(int16_t) * (size_t)copy.tilemap.width * (size_t)copy.tilemap.height;
        d->tilemap.tiles = z_alloc(bytes);
        memcpy(d->tilemap.tiles, copy.tilemap.tiles, bytes);
    }
    d->camera.primary = false;
    for (ZEntity c = copy.first_child; c; c = z_entity_get_const(src, c)->next_sibling)
        z_entity_copy_tree(dst, src, c, e);
    return e;
}

size_t z_scene_memory_usage(const ZScene *s) {
    size_t n = sizeof(*s) + sizeof(ZEntityData) * (size_t)s->capacity + sizeof(int) * (size_t)s->free_capacity;
    for (int i = 0; i < s->count; ++i) if (s->slots[i].tilemap.tiles)
        n += sizeof(int16_t) * (size_t)s->slots[i].tilemap.width * (size_t)s->slots[i].tilemap.height;
    return n;
}

ZEntity z_scene_find_id(const ZScene *s, uint64_t id) {
    if (!s || !id) return Z_NULL_ENTITY;
    for (int i = 0; i < s->count; ++i)
        if (s->slots[i].alive && s->slots[i].persistent_id == id) return z_entity_handle(&s->slots[i], i);
    return Z_NULL_ENTITY;
}

ZEntity z_scene_find_name(const ZScene *s, const char *name) {
    for (int i = 0; i < s->count; i++)
        if (s->slots[i].alive && strcmp(s->slots[i].name, name) == 0) return z_entity_handle(&s->slots[i], i);
    return Z_NULL_ENTITY;
}

int z_scene_find_tag(const ZScene *s, const char *tag, ZEntity *out, int max) {
    int n = 0;
    for (int i = 0; i < s->count; i++)
        if (s->slots[i].alive && strcmp(s->slots[i].tag, tag) == 0) {
            if (n < max) out[n] = z_entity_handle(&s->slots[i], i);
            n++;
        }
    return n;
}

ZEntity z_entity_duplicate(ZScene *s, ZEntity e) {
    if (!z_entity_valid(s, e)) return Z_NULL_ENTITY;
    ZEntity parent = z_entity_get(s, e)->parent;
    ZEntity dup = z_entity_copy_tree(s, s, e, parent);
    /* place the copy right after the original */
    ZEntity next = z_entity_get(s, e)->next_sibling;
    if (next && next != dup) z_entity_set_parent(s, dup, parent, next, false);
    return dup;
}

bool z_entity_is_descendant(const ZScene *s, ZEntity e, ZEntity ancestor) {
    for (const ZEntityData *d = z_entity_get_const(s, e); d; d = z_entity_get_const(s, d->parent))
        if (d->parent == ancestor) return true;
    return false;
}

bool z_entity_set_parent(ZScene *s, ZEntity e, ZEntity parent, ZEntity before, bool keep_world) {
    if (!z_entity_valid(s, e)) return false;
    if (parent && (!z_entity_valid(s, parent) || parent == e || z_entity_is_descendant(s, parent, e))) return false;
    ZMat4 world = z_entity_world_matrix(s, e);
    unlink_entity(s, e);
    link_before(s, e, parent, before);
    if (keep_world) {
        ZMat4 pw = parent ? z_entity_world_matrix(s, parent) : z_mat4_identity();
        ZMat4 local = z_mat4_mul(z_mat4_inverse_affine(pw), world);
        ZTransform *t = &z_entity_get(s, e)->transform;
        ZVec3 pos, eul, sc;
        z_mat4_decompose(local, &pos, &eul, &sc);
        t->position = z_v2(pos.x, pos.y); t->z = pos.z;
        t->scale = z_v2(sc.x, sc.y); t->scale_z = sc.z;
        t->rot_x = eul.x; t->rot_y = eul.y; t->rotation = eul.z;
    }
    return true;
}

static ZMat4 local_trs(const ZTransform *t) {
    if (t->z == 0 && t->rot_x == 0 && t->rot_y == 0 && (t->scale_z == 1 || t->scale_z == 0))
        return z_mat4_trs(t->position, t->rotation * Z_DEG2RAD, t->scale);   /* plain 2D, exactly as before */
    return z_mat4_trs3(z_v3(t->position.x, t->position.y, t->z), z_v3(t->rot_x, t->rot_y, t->rotation), z_v3(t->scale.x, t->scale.y, t->scale_z));
}

ZMat4 z_entity_local_matrix(const ZScene *s, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(s, e);
    if (!d) return z_mat4_identity();
    return local_trs(&d->transform);
}

ZMat4 z_entity_world_matrix(const ZScene *s, ZEntity e) {
    ZMat4 m = z_mat4_identity();
    int guard = 0;
    for (const ZEntityData *d = z_entity_get_const(s, e); d && guard < 256; guard++) {
        m = z_mat4_mul(local_trs(&d->transform), m);
        d = z_entity_get_const(s, d->parent);
    }
    return m;
}

bool z_entity_active_in_hierarchy(const ZScene *s, ZEntity e) {
    for (const ZEntityData *d = z_entity_get_const(s, e); d; d = z_entity_get_const(s, d->parent))
        if (!d->active) return false;
    return z_entity_valid(s, e);
}

void z_entity_set_world_position(ZScene *s, ZEntity e, ZVec2 wp) {
    ZEntityData *d = z_entity_get(s, e);
    if (!d) return;
    ZMat4 pw = d->parent ? z_entity_world_matrix(s, d->parent) : z_mat4_identity();
    d->transform.position = z_mat4_point(z_mat4_inverse_affine(pw), wp);
}

ZVec3 z_entity_world_position3(const ZScene *s, ZEntity e) {
    ZMat4 m = z_entity_world_matrix(s, e);
    return z_v3(m.m[12], m.m[13], m.m[14]);
}

void z_entity_set_world_position3(ZScene *s, ZEntity e, ZVec3 wp) {
    ZEntityData *d = z_entity_get(s, e);
    if (!d) return;
    ZMat4 pw = d->parent ? z_entity_world_matrix(s, d->parent) : z_mat4_identity();
    ZVec3 l = z_mat4_point3(z_mat4_inverse_affine(pw), wp);
    d->transform.position = z_v2(l.x, l.y);
    d->transform.z = l.z;
}

bool z_scene_is_3d(const ZScene *s) {
    ZEntity cam = z_scene_primary_camera(s);
    const ZEntityData *d = z_entity_get_const(s, cam);
    return d && d->camera.perspective;
}

void z_entity_add_collider3d(ZEntityData *d, ZShape3D shape) {
    d->mask |= Z_COMP_COLLIDER3D;
    memset(&d->collider3d, 0, sizeof d->collider3d);
    d->collider3d.shape = shape;
    d->collider3d.size = (ZVec3){1, 1, 1};
    d->collider3d.radius = 0.5f; d->collider3d.height = shape == Z_SHAPE3_CAPSULE ? 2.0f : 1.0f;
    d->collider3d.friction = 0.5f; d->collider3d.restitution = 0.0f;
    d->collider3d.mask = 0xFFFFFFFFu;
}

void z_entity_add_ai(ZEntityData *d) {
    d->mask |= Z_COMP_AI;memset(&d->ai,0,sizeof d->ai);
    d->ai.speed=3;d->ai.radius=0.3f;d->ai.height=1.8f;d->ai.acceleration=8;
    d->ai.sight_range=20;d->ai.sight_half_angle=70;d->ai.sensor_interval=0.1f;d->ai.memory=3;d->ai.enabled=true;
}

void z_entity_add_navmesh(ZEntityData *d) {
    d->mask |= Z_COMP_NAVMESH;
    d->navmesh = (ZNavMeshSettings){{40, 12, 40}, 0.5f, 0.4f, 1.8f, 45.0f, 0.45f};
}

void z_entity_add_terrain(ZEntityData *d) {
    d->mask |= Z_COMP_TERRAIN;
    ZTerrain3D *t = &d->terrain;
    memset(t, 0, sizeof *t);
    t->res = 129; t->size = (ZVec2){60, 60}; t->height = 12;
    t->seed = 7; t->octaves = 5; t->noise_scale = 3.0f; t->persistence = 0.5f;
    t->color_sand = (ZColor){0.76f, 0.7f, 0.5f, 1}; t->color_grass = (ZColor){0.28f, 0.48f, 0.2f, 1};
    t->color_rock = (ZColor){0.42f, 0.4f, 0.38f, 1}; t->color_snow = (ZColor){0.95f, 0.96f, 1.0f, 1};
    t->sand_level = 0.18f; t->snow_level = 0.82f; t->rock_slope = 0.28f; t->tiling = 24; t->roughness = 0.9f;
}

void z_entity_add_body3d(ZEntityData *d) {
    d->mask |= Z_COMP_BODY3D;
    memset(&d->body3d, 0, sizeof d->body3d);
    d->body3d.type = Z_BODY_DYNAMIC;
    d->body3d.mass = 1.0f; d->body3d.gravity_scale = 1.0f; d->body3d.linear_drag = 0.02f; d->body3d.angular_drag = 0.1f;
}

void z_entity_add_mesh(ZEntityData *d, const char *mesh) {
    d->mask |= Z_COMP_MESH;
    memset(&d->mesh, 0, sizeof d->mesh);
    snprintf(d->mesh.mesh, sizeof d->mesh.mesh, "%s", mesh ? mesh : "primitive:cube");
    d->mesh.color = Z_COLOR_WHITE;
    d->mesh.metallic = 0.0f; d->mesh.roughness = 0.6f;
    d->mesh.uv_scale = (ZVec2){1, 1};
    d->mesh.cast_shadow = d->mesh.receive_shadow = true;
    d->mesh.anim_speed = 1.0f; d->mesh.anim_loop = true;
}

void z_entity_add_rigidbody(ZEntityData *d) {
    d->mask |= Z_COMP_RIGIDBODY;
    d->body = (ZRigidbody){Z_BODY_DYNAMIC, 1.0f, 1.0f, 0.0f, 0.05f, false, {0, 0}, 0, true, false, false, 0};
}

void z_entity_add_collider(ZEntityData *d) {
    d->mask |= Z_COMP_COLLIDER;
    d->collider = (ZCollider){Z_SHAPE_BOX, {1, 1}, 0.5f, {0, 0}, false, 0.4f, 0.0f, false, 0, 0xFFFFFFFFu, false};
}

void z_entity_add_joint(ZEntityData *d, ZJointType type) {
    d->mask |= Z_COMP_JOINT;
    memset(&d->joint, 0, sizeof d->joint);
    d->joint.type = type;
    d->joint.length = type == Z_JOINT_PIN ? 0.0f : 2.0f;
    d->joint.damping = 0.3f;
}

void z_entity_add_audio(ZEntityData *d) {
    d->mask |= Z_COMP_AUDIO;
    d->audio = (ZAudioSource){.volume=1,.play_on_start=true,.min_dist=2,.max_dist=20};
}

void z_entity_add_ui(ZEntityData *d, ZUIType type) {
    d->mask |= Z_COMP_UI;
    ZUI u = {0};
    u.type = type;
    u.anchor = Z_ANCHOR_CENTER;
    u.pivot = (ZVec2){0.5f, 0.5f};
    u.color = Z_COLOR_WHITE;
    u.font_size = 24;
    u.size = type == Z_UI_TEXT ? (ZVec2){240, 40} : type == Z_UI_BUTTON ? (ZVec2){180, 48} : (ZVec2){200, 120};
    if (type == Z_UI_PANEL) u.color = (ZColor){0.1f, 0.12f, 0.16f, 0.85f};
    if (type == Z_UI_BUTTON) {
        u.color = (ZColor){0.2f, 0.45f, 0.85f, 1};
        u.hover_color = (ZColor){0.3f, 0.55f, 0.95f, 1};
        u.pressed_color = (ZColor){0.12f, 0.3f, 0.65f, 1};
        u.interactable = true;
        u.align = 1;
        snprintf(u.text, sizeof u.text, "Button");
    }
    if (type == Z_UI_TEXT) snprintf(u.text, sizeof u.text, "Text");
    u.max_value = 1.0f;
    u.fill_color = (ZColor){0.25f, 0.6f, 1.0f, 1};
    if (type == Z_UI_SLIDER || type == Z_UI_PROGRESS) {
        u.size = type == Z_UI_SLIDER ? (ZVec2){240, 28} : (ZVec2){240, 22};
        u.color = (ZColor){0.12f, 0.14f, 0.19f, 1};
        u.value = 0.5f;
        u.interactable = type == Z_UI_SLIDER;
        u.hover_color = (ZColor){0.85f, 0.9f, 1.0f, 1};
        u.pressed_color = Z_COLOR_WHITE;
    }
    if (type == Z_UI_INPUT) {
        u.size = (ZVec2){260, 38};
        u.color = (ZColor){0.1f, 0.12f, 0.16f, 1};
        u.hover_color = (ZColor){0.16f, 0.19f, 0.25f, 1};
        u.interactable = true;
        u.align = 0;
        u.max_chars = 24;
        snprintf(u.hint, sizeof u.hint, "Type here...");
    }
    if (type == Z_UI_TOGGLE) {
        u.size = (ZVec2){200, 32};
        u.color = (ZColor){0.12f, 0.14f, 0.19f, 1};
        u.interactable = true;
        u.hover_color = (ZColor){0.2f, 0.24f, 0.32f, 1};
        u.pressed_color = (ZColor){0.08f, 0.1f, 0.14f, 1};
        snprintf(u.text, sizeof u.text, "Toggle");
        u.align = 0;
        u.checked = true;
    }
    u.spacing = 6; u.padding = (ZVec2){8, 8}; u.cell = (ZVec2){80, 80}; u.fit_children = true;
    if (type == Z_UI_SCROLL) {
        u.layout = Z_LAYOUT_VERTICAL;
        u.size = (ZVec2){260, 180};
        u.color = (ZColor){0.08f, 0.1f, 0.14f, 0.85f};
    }
    d->ui = u;
}

void z_entity_add_timeline(ZEntityData *d) {
    d->mask |= Z_COMP_TIMELINE;
    memset(&d->timeline, 0, sizeof d->timeline);
    d->timeline.speed = 1.0f;
    d->timeline.play_on_start = true;
}

void z_entity_add_light(ZEntityData *d, ZLightType type) {
    d->mask |= Z_COMP_LIGHT;
    d->light = (ZLight){type, {1, 0.95f, 0.8f, 1}, 1.0f, 5.0f, 1.4f, 0, 70, 12, false, 0, false};
    if (type == Z_LIGHT_GLOBAL) { d->light.color = (ZColor){0.32f, 0.36f, 0.5f, 1}; d->light.radius = 0; }
}

void z_entity_add_particles(ZEntityData *d) {
    d->mask |= Z_COMP_PARTICLES;
    memset(&d->particles, 0, sizeof d->particles);
    z_particles_apply_preset(&d->particles, Z_PARTICLES_FIRE);
}

void z_entity_add_tilemap(ZEntityData *d, int w, int h) {
    d->mask |= Z_COMP_TILEMAP;
    if(d->audio.stream){z_audio_stream_close(d->audio.stream);d->audio.stream=NULL;}
    if(d->audio.voice)z_audio_stop(d->audio.voice);
    z_tilemap_free(&d->tilemap);
    memset(&d->tilemap, 0, sizeof d->tilemap);
    d->tilemap.cell_size = 1.0f;
    d->tilemap.tile_w = d->tilemap.tile_h = 32;
    z_tilemap_init(&d->tilemap, w, h);
}

void z_entity_remove_tilemap(ZEntityData *d) {
    d->mask &= ~Z_COMP_TILEMAP;
    if(d->audio.stream){z_audio_stream_close(d->audio.stream);d->audio.stream=NULL;}
    if(d->audio.voice)z_audio_stop(d->audio.voice);
    z_tilemap_free(&d->tilemap);
}

void z_entity_add_animator(ZEntityData *d) {
    d->mask |= Z_COMP_ANIMATOR;
    memset(&d->animator, 0, sizeof d->animator);
    d->animator.speed = 1.0f; d->animator.playing = true;
}

/* ---------------------------------------------------------------- rendering */

static const char *sprite_normal(const ZSprite *sp) {
    if(sp->advanced.skeleton[0]){const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);return sk?sk->normal_map:"";}
    if(sp->normal_map[0])return sp->normal_map;
    const ZSpriteAtlas *a=z_sprite_atlas_get(sp->advanced.atlas);return a?a->normal_map:"";
}
static const char *entity_sprite_normal(const ZEntityData *d){
    if(!d->sprite.normal_map[0]&&!d->sprite.advanced.skeleton[0]&&(d->mask&Z_COMP_ANIMATOR)) {
        const ZAnimClip *c=z_anim_clip_get(d->animator.clip);
        const ZSpriteAtlas *a=c?z_sprite_atlas_get(c->atlas):NULL;if(a&&a->normal_map[0])return a->normal_map;
    }
    return sprite_normal(&d->sprite);
}
ZVec2 z_sprite_size(const ZSprite *sp) {
    if(sp->advanced.skeleton[0]){ZRect bounds;const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);if(z_skeleton2d_bounds(sk,&sp->advanced,&bounds))return z_v2(bounds.w,bounds.h);return z_v2(1,1);}
    if (sp->size.x > 0 && sp->size.y > 0) return sp->size;
    float ppu = sp->pixels_per_unit > 0 ? sp->pixels_per_unit : 100.0f;
    const ZSpriteAtlas *a=z_sprite_atlas_get(sp->advanced.atlas);const ZAtlasRegion *r=z_sprite_atlas_region(a,sp->advanced.region);
    if(r)return z_v2(r->pixels.w/ppu,r->pixels.h/ppu);
    const ZTexture *t = z_texture_cache_get(sp->texture);
    return t ? z_v2((float)t->width / ppu, (float)t->height / ppu) : z_v2(1, 1);
}

/* What actually gets drawn: the sprite texture, or the current frame of the animator's clip. */
typedef struct SpriteView { const ZTexture *tex; ZRect uv; ZVec2 size; } SpriteView;

static SpriteView sprite_view(const ZEntityData *d) {
    const ZSprite *sp = &d->sprite;
    SpriteView v = {NULL, {0, 0, 1, 1}, {1, 1}};
    const ZAnimClip *clip = (d->mask & Z_COMP_ANIMATOR) ? z_anim_clip_get(d->animator.clip) : NULL;
    if (clip) {
        v.tex = z_texture_cache_get(z_anim_clip_texture(clip)[0] ? z_anim_clip_texture(clip) : sp->texture);
        v.uv = z_anim_cell_uv(clip, z_anim_sheet_cell_at(clip, d->animator.time));
    } else {
        const ZSpriteAtlas *a=z_sprite_atlas_get(sp->advanced.atlas);
        const ZAtlasRegion *r=z_sprite_atlas_region(a,sp->advanced.region);
        if(a&&r){v.tex=z_texture_cache_get(a->texture);v.uv=z_sprite_atlas_uv(a,r);
            if(v.tex&&(v.tex->width!=a->width||v.tex->height!=a->height))v.tex=NULL;
        }else v.tex = z_texture_cache_get(sp->texture);
    }
    if(sp->advanced.skeleton[0]){v.size=z_sprite_size(sp);return v;}
    float ppu = sp->pixels_per_unit > 0 ? sp->pixels_per_unit : 100.0f;
    if (sp->size.x > 0 && sp->size.y > 0) v.size = sp->size;
    else if (v.tex) v.size = z_v2((float)v.tex->width * v.uv.w / ppu, (float)v.tex->height * v.uv.h / ppu);
    return v;
}

ZVec2 z_entity_sprite_size(const ZScene *s, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(s, e);
    return d ? sprite_view(d).size : z_v2(1, 1);
}

bool z_entity_sprite_bounds(const ZScene *s,ZEntity e,ZRect *bounds){
    const ZEntityData *d=z_entity_get_const(s,e);if(!d||!(d->mask&Z_COMP_SPRITE)||!bounds)return false;
    const ZSprite *sp=&d->sprite;const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);
    if(sk&&z_skeleton2d_bounds(sk,&sp->advanced,bounds)){
        if(sp->flip_x)bounds->x=-bounds->x-bounds->w;
        if(sp->flip_y)bounds->y=-bounds->y-bounds->h;
        return true;
    }
    ZVec2 size=z_entity_sprite_size(s,e);*bounds=(ZRect){-size.x*.5f,-size.y*.5f,size.x,size.y};return true;
}

typedef enum DrawKind { DRAW_TILEMAP, DRAW_SPRITE, DRAW_PARTICLES } DrawKind;
typedef struct DrawItem { ZEntity e; int layer; int order; DrawKind kind; } DrawItem;

static int cmp_items(const void *a, const void *b) {
    const DrawItem *x = a, *y = b;
    if (x->layer != y->layer) return x->layer - y->layer;
    return x->order - y->order;
}

static DrawItem *gather(const ZScene *s, int *out_n, bool sprites_only) {
    DrawItem *items = z_alloc(sizeof(DrawItem) * (size_t)(s->count ? s->count * 3 : 1));
    int n = 0;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & (Z_COMP_SPRITE | Z_COMP_TILEMAP | Z_COMP_PARTICLES))) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        if (d->mask & Z_COMP_TILEMAP) items[n++] = (DrawItem){e, d->tilemap.layer, i, DRAW_TILEMAP};
        if (d->mask & Z_COMP_SPRITE) items[n++] = (DrawItem){e, d->sprite.layer, i, DRAW_SPRITE};
        if ((d->mask & Z_COMP_PARTICLES) && !sprites_only) items[n++] = (DrawItem){e, d->particles.layer, i, DRAW_PARTICLES};
    }
    qsort(items, (size_t)n, sizeof *items, cmp_items);
    *out_n = n;
    return items;
}

void z_scene_render(const ZScene *s) { z_scene_render_pass(s, Z_PASS_ALL); }

bool z_scene_has_normal_maps(const ZScene *s) {
    for (int i = 0; i < s->count; i++)
        if (s->slots[i].alive && (s->slots[i].mask & Z_COMP_SPRITE) && entity_sprite_normal(&s->slots[i])[0] && !s->slots[i].sprite.unlit) return true;
    return false;
}

void z_scene_render_pass(const ZScene *s, int pass) {
    int n;
    DrawItem *items = gather(s, &n, false);
    ZRect view;
    bool cull = z_renderer_view_bounds(&view);
    for (int i = 0; i < n; i++) {
        const ZEntityData *d = z_entity_get_const(s, items[i].e);
        bool unlit = items[i].kind == DRAW_SPRITE ? d->sprite.unlit : items[i].kind == DRAW_PARTICLES ? d->particles.unlit : false;
        if ((pass == Z_PASS_LIT && unlit) || (pass == Z_PASS_UNLIT && !unlit)) continue;
        if (pass == Z_PASS_NORMALS && (items[i].kind != DRAW_SPRITE || unlit || !entity_sprite_normal(d)[0])) continue;
        if (items[i].kind == DRAW_TILEMAP) { z_draw_set_sprite_effect(NULL,(ZRect){0,0,1,1}); z_tilemap_render(s, items[i].e); continue; }
        if (items[i].kind == DRAW_PARTICLES) { z_draw_set_sprite_effect(NULL,(ZRect){0,0,1,1}); z_particles_render(s, items[i].e); continue; }
        const ZSprite *sp=&d->sprite;
        SpriteView v = sprite_view(d);
        ZMat4 model = z_entity_world_matrix(s, items[i].e);
        const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);
        if(sk){
            ZRect bounds;if(z_skeleton2d_bounds(sk,&sp->advanced,&bounds)&&cull){
                ZVec2 center=z_v2(bounds.x+bounds.w*.5f,bounds.y+bounds.h*.5f);
                if(sp->flip_x)center.x=-center.x;
                if(sp->flip_y)center.y=-center.y;
                center=z_mat4_point(model,center);
                float r=.5f*(bounds.w*hypotf(model.m[0],model.m[1])+bounds.h*hypotf(model.m[4],model.m[5]));
                if(center.x+r<view.x||center.x-r>view.x+view.w||center.y+r<view.y||center.y-r>view.y+view.h)continue;
            }
            z_draw_set_sprite_effect(&sp->advanced.effect,(ZRect){0,0,1,1});
            z_draw_skeleton2d(sk,&sp->advanced,model,sp->color,pass==Z_PASS_NORMALS,sp->flip_x,sp->flip_y);
            continue;
        }
        if (cull) {   /* sum of transformed half-axis lengths also covers sheared parents */
            float r = 0.5f * (v.size.x * hypotf(model.m[0], model.m[1])+v.size.y * hypotf(model.m[4], model.m[5]));
            if (model.m[12] + r < view.x || model.m[12] - r > view.x + view.w || model.m[13] + r < view.y || model.m[13] - r > view.y + view.h) continue;
        }
        const ZTexture *albedo=v.tex;
        if(pass==Z_PASS_NORMALS){v.tex=z_texture_cache_get(entity_sprite_normal(d));if(!v.tex)continue;z_draw_set_sprite_normal_source(albedo);}
        z_draw_set_sprite_effect(&sp->advanced.effect,v.uv);
        ZSliceBorders borders=sp->advanced.slice;
        if(borders.left>0||borders.right>0||borders.top>0||borders.bottom>0)
            z_draw_nine_slice(v.tex,model,v.size,sp->color,v.uv,borders,sp->pixels_per_unit>0?sp->pixels_per_unit:100,sp->flip_x,sp->flip_y);
        else z_draw_sprite(v.tex,model,v.size,sp->color,v.uv,sp->flip_x,sp->flip_y);
        z_draw_set_sprite_normal_source(NULL);
    }
    z_draw_set_sprite_effect(NULL,(ZRect){0,0,1,1});
    z_free(items);
}

ZEntity z_scene_pick(const ZScene *s, ZVec2 p) {
    int n;
    DrawItem *items = gather(s, &n, true);
    ZEntity hit = Z_NULL_ENTITY;
    for (int i = n - 1; i >= 0 && !hit; i--) {
        if (items[i].kind == DRAW_TILEMAP) {   /* only painted cells are pickable */
            int cx, cy;
            const ZTilemap *t = &z_entity_get_const(s, items[i].e)->tilemap;
            if (z_tilemap_cell_at(s, items[i].e, p, &cx, &cy) && z_tilemap_get(t, cx, cy) >= 0) hit = items[i].e;
            continue;
        }
        ZVec2 local = z_mat4_point(z_mat4_inverse_affine(z_entity_world_matrix(s, items[i].e)), p);
        const ZSprite *sp=&z_entity_get_const(s,items[i].e)->sprite;
        const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);
        if(sk){if(sp->flip_x)local.x=-local.x;if(sp->flip_y)local.y=-local.y;if(z_skeleton2d_hit(sk,&sp->advanced,local))hit=items[i].e;continue;}
        ZVec2 half = z_v2_mul(z_entity_sprite_size(s, items[i].e), 0.5f);
        if (fabsf(local.x) <= half.x && fabsf(local.y) <= half.y) hit = items[i].e;
    }
    z_free(items);
    return hit;
}

ZEntity z_scene_primary_camera(const ZScene *s) {
    ZEntity first = Z_NULL_ENTITY;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_CAMERA)) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        if (d->camera.primary) return e;
        if (!first) first = e;
    }
    return first;
}

void z_postfx_defaults(ZPostFX *f) {
    memset(f, 0, sizeof *f);
    f->bloom_threshold = 0.7f; f->bloom_intensity = 0.6f;
    f->saturation = 1.0f; f->contrast = 1.0f;
    f->tint = Z_COLOR_WHITE;
}

void z_camera_defaults(ZCamera *c) {
    c->fov = 60; c->near_clip = 0.1f; c->far_clip = 500;
    z_postfx_defaults(&c->fx);
    c->viewport = (ZRect){0, 0, 1, 1};
    c->follow_speed = 6.0f;
    c->shake_max = 0.35f;
    c->shake_decay = 1.6f;
    c->zoom_speed = 4.0f;
}

ZMat4 z_camera_view_proj(const ZScene *s, ZEntity cam, float aspect) {
    const ZEntityData *d = z_entity_get_const(s, cam);
    if (d && d->camera.perspective) {
        const ZCamera *c = &d->camera;
        ZMat4 proj = z_mat4_perspective(z_clamp(c->fov, 5, 170) * Z_DEG2RAD, aspect, c->near_clip > 0 ? c->near_clip : 0.1f, c->far_clip > c->near_clip ? c->far_clip : 500.0f);
        return z_mat4_mul(proj, z_mat4_inverse_affine(z_entity_world_matrix(s, cam)));
    }
    float h = d ? d->camera.ortho_size : 5.0f, w = h * aspect;
    ZMat4 proj = z_mat4_ortho(-w, w, -h, h, -1, 1);
    ZMat4 world = z_entity_world_matrix(s, cam);
    if (d) { world.m[12] += d->camera.shake_x; world.m[13] += d->camera.shake_y; }
    ZMat4 view = z_mat4_inverse_affine(world);
    return z_mat4_mul(proj, view);
}

/* ------------------------------------------------------------ serialization */

/* Format (one record per line, entities are listed parents-first and refer to
 * their parent by file index):
 *   ZSCENE 1
 *   scene <name>
 *   entity <id> <parent|-1> <active> "<name>"
 *   transform <px> <py> <rot> <sx> <sy>
 *   sprite <r> <g> <b> <a> <w> <h> <ppu> <layer> <flipx> <flipy> "<texture>"
 *   camera <ortho> <cr> <cg> <cb> <ca> <primary>
 */

/* ---- text writer that targets a file or a memory buffer (the latter is used to compare components) ---- */
typedef struct Out { FILE *f; char *buf; size_t n, cap; } Out;

static void out_printf(Out *o, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    if (o->f) { vfprintf(o->f, fmt, ap); va_end(ap); return; }
    for (;;) {
        va_list cp;
        va_copy(cp, ap);
        int w = vsnprintf(o->buf ? o->buf + o->n : NULL, o->cap - o->n, fmt, cp);
        va_end(cp);
        if (w >= 0 && o->n + (size_t)w < o->cap) { o->n += (size_t)w; break; }
        o->cap = o->cap ? o->cap * 2 : 512;
        while (o->cap - o->n <= (size_t)(w > 0 ? w : 0)) o->cap *= 2;
        o->buf = z_realloc(o->buf, o->cap);
    }
    va_end(ap);
}

/* Component lines of an entity; `only` = one Z_COMP_* bit, or 0 for all of them. */
static void write_comps(Out *o, const ZEntityData *d, uint32_t only) {
    if ((d->mask & Z_COMP_LIGHT_PROBE) && (!only || only == Z_COMP_LIGHT_PROBE)) {
        out_printf(o, "lightprobe %g %g %d\n", d->light_probe.radius, d->light_probe.intensity, d->light_probe.baked);
        for (int i = 0; i < 9; i++) out_printf(o, "probesh %d %.9g %.9g %.9g\n", i, d->light_probe.sh[i].x, d->light_probe.sh[i].y, d->light_probe.sh[i].z);
    }
    if ((d->mask & Z_COMP_SPRITE) && (!only || only == Z_COMP_SPRITE)) {
        const ZSprite *sp = &d->sprite;
        out_printf(o, "sprite %g %g %g %g %g %g %g %d %d %d %d \"%s\"%s%s%s\n", sp->color.r, sp->color.g, sp->color.b, sp->color.a,
                sp->size.x, sp->size.y, sp->pixels_per_unit, sp->layer, sp->flip_x, sp->flip_y, sp->unlit, sp->texture,
                sp->normal_map[0] ? " \"" : "", sp->normal_map, sp->normal_map[0] ? "\"" : "");
        const ZSprite2D *a=&sp->advanced;
        if(a->atlas[0])out_printf(o,"spriteatlas \"%s\" \"%s\"\n",a->atlas,a->region);
        if(a->slice.left||a->slice.right||a->slice.top||a->slice.bottom)out_printf(o,"spriteslice %g %g %g %g\n",a->slice.left,a->slice.right,a->slice.top,a->slice.bottom);
        if(a->skeleton[0])out_printf(o,"spriteskeleton %g %g %d \"%s\" \"%s\" \"%s\"\n",a->time,a->speed,a->paused,a->skeleton,a->clip,a->skin);
        if(a->effect.shader[0])out_printf(o,"spriteeffect %g %g %g %g %g \"%s\"\n",a->effect.time,a->effect.params[0],a->effect.params[1],a->effect.params[2],a->effect.params[3],a->effect.shader);

    }
    if ((d->mask & Z_COMP_CAMERA) && (!only || only == Z_COMP_CAMERA)) {
        const ZCamera *c = &d->camera;
        out_printf(o, "camera %g %g %g %g %g %d\n", c->ortho_size, c->clear_color.r, c->clear_color.g, c->clear_color.b, c->clear_color.a, c->primary);
        if(c->look_at[0] || c->follow_z || c->look_speed || c->collision_radius)
            out_printf(o,"camrig3 %g %g %g \"%s\"\n",c->follow_z,c->look_speed,c->collision_radius,c->look_at);
        if (c->perspective) out_printf(o, "cam3d %g %g %g\n", c->fov, c->near_clip, c->far_clip);
        if (c->fx.enabled || c->fx.bloom)
            out_printf(o, "postfx %d %d %g %g %g %g %g %g %g %g %g %g %g %g %g\n", c->fx.enabled, c->fx.bloom, c->fx.bloom_threshold, c->fx.bloom_intensity,
                       c->fx.vignette, c->fx.saturation, c->fx.contrast, c->fx.brightness, c->fx.tint.r, c->fx.tint.g, c->fx.tint.b, c->fx.tint.a,
                       c->fx.scanlines, c->fx.aberration, c->fx.pixelate);
        if (c->viewport_enabled)
            out_printf(o, "camview %g %g %g %g %d %d\n", c->viewport.x, c->viewport.y, c->viewport.w, c->viewport.h, c->depth, c->border);
        out_printf(o, "camrig %g %g %g %g %g %d %g %g %g %g %g %g %g \"%s\"\n", c->follow_offset.x, c->follow_offset.y, c->follow_speed, c->dead_zone.x,
                   c->dead_zone.y, c->use_bounds, c->bounds.x, c->bounds.y, c->bounds.w, c->bounds.h, c->zoom_speed, c->shake_max, c->shake_decay, c->follow);
    }
    if ((d->mask & Z_COMP_RIGIDBODY) && (!only || only == Z_COMP_RIGIDBODY))
        out_printf(o, "rigidbody %d %g %g %g %g %d %d %d\n", d->body.type, d->body.mass, d->body.gravity_scale, d->body.linear_drag,
                d->body.angular_drag, d->body.fixed_rotation, d->body.can_sleep, d->body.continuous);
    if ((d->mask & Z_COMP_COLLIDER) && (!only || only == Z_COMP_COLLIDER))
        out_printf(o, "collider %d %g %g %g %g %g %d %g %g %d\n", d->collider.shape, d->collider.size.x, d->collider.size.y,
                d->collider.radius, d->collider.offset.x, d->collider.offset.y, d->collider.is_trigger,
                d->collider.friction, d->collider.restitution, d->collider.casts_shadow);
    if ((d->mask & Z_COMP_COLLIDER) && (!only || only == Z_COMP_COLLIDER) &&
        (d->collider.layer != 0 || d->collider.mask != 0xFFFFFFFFu || d->collider.one_way))
        out_printf(o, "collayer %d %u %d\n", d->collider.layer, d->collider.mask, d->collider.one_way);
    if ((d->mask & Z_COMP_PARTICLES) && (!only || only == Z_COMP_PARTICLES)) {
        const ZParticles *q = &d->particles;
        out_printf(o, "particles %d %d %d %d %d %d %g %d %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %d \"%s\"\n",
                q->playing, q->loop, q->world_space, q->additive, q->auto_destroy, q->max_particles, q->rate, q->burst, q->duration,
                q->life_min, q->life_max, q->speed_min, q->speed_max, q->angle, q->spread, q->radius, q->gravity.x, q->gravity.y,
                q->size_start, q->size_end, q->color_start.r, q->color_start.g, q->color_start.b, q->color_start.a, q->color_end.r,
                q->color_end.g, q->color_end.b, q->color_end.a, q->rot_speed, q->unlit ? 1.0f : 0.0f, 0.0f, 0.0f, q->layer, q->texture);
    }
    if ((d->mask & Z_COMP_TILEMAP) && (!only || only == Z_COMP_TILEMAP) && d->tilemap.tiles) {
        const ZTilemap *t = &d->tilemap;
        out_printf(o, "tilemap %d %d %g %d %d %d %d %d \"%s\"\n", t->width, t->height, t->cell_size, t->tile_w, t->tile_h, t->collide, t->layer, t->casts_shadow, t->tileset);
        if (t->projection) out_printf(o, "tilemapproj %d\n", t->projection);
        for (int k = 0; k < Z_TERRAIN_COUNT; k++) {
            if (!t->terrains[k].enabled) continue;
            out_printf(o, "terrain %d \"%s\"", k, t->terrains[k].name);
            for (int i = 0; i < 16; i++) out_printf(o, " %d", t->terrains[k].tiles[i]);
            out_printf(o, "\n");
        }
        out_printf(o, "tsolid");
        for (int i = 0; i < Z_TILE_SOLID_BYTES * 8; i++) if (z_tilemap_is_solid(t, i)) out_printf(o, " %d", i);
        out_printf(o, "\n");
        for (int y = t->height - 1; y >= 0; y--) {   /* top row first, like the picture */
            out_printf(o, "trow");
            for (int x = 0; x < t->width; x++) out_printf(o, " %d", t->tiles[y * t->width + x]);
            out_printf(o, "\n");
        }
    }
    if ((d->mask & Z_COMP_PARTICLES) && (!only || only == Z_COMP_PARTICLES) && (d->particles.sub_emitter[0] || d->particles.floor_enabled || d->particles.mode3d))
        out_printf(o, "particlesx %d %g %g %d %d %g \"%s\"\n", d->particles.floor_enabled, d->particles.floor_y, d->particles.bounce, d->particles.sub_count, d->particles.mode3d, d->particles.gravity_z, d->particles.sub_emitter);
    if ((d->mask & Z_COMP_LIGHT) && (!only || only == Z_COMP_LIGHT))
        out_printf(o, "light %d %g %g %g %g %g %g %g %g %g %g %d %g\n", d->light.type, d->light.color.r, d->light.color.g, d->light.color.b, d->light.color.a,
                   d->light.intensity, d->light.radius, d->light.falloff, d->light.angle, d->light.cone, d->light.cone_soft, d->light.shadows, d->light.softness);
    if ((d->mask & Z_COMP_LIGHT) && (!only || only == Z_COMP_LIGHT)) out_printf(o, "lightbaked %d\n", d->light.bake_only);
    if ((d->mask & Z_COMP_COLLIDER3D) && (!only || only == Z_COMP_COLLIDER3D)) {
        const ZCollider3D *c = &d->collider3d;
        out_printf(o, "collider3d %d %g %g %g %g %g %g %g %g %d %g %g %d %u\n", c->shape, c->size.x, c->size.y, c->size.z, c->radius, c->height, c->offset.x, c->offset.y,
                   c->offset.z, c->is_trigger, c->friction, c->restitution, c->layer, c->mask);
    }
    if ((d->mask & Z_COMP_LEVEL_SOURCE) && (!only || only == Z_COMP_LEVEL_SOURCE)) out_printf(o, "levelsource \"%s\"\n", d->level_source);
    if ((d->mask & Z_COMP_TERRAIN) && (!only || only == Z_COMP_TERRAIN)) {
        const ZTerrain3D *t = &d->terrain;
        out_printf(o, "terrain3d %d %g %g %g %d %d %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g \"%s\" \"%s\"\n", t->res, t->size.x, t->size.y, t->height, t->seed, t->octaves,
                   t->noise_scale, t->persistence, t->sand_level, t->snow_level, t->rock_slope, t->tiling, t->roughness, t->color_sand.r, t->color_sand.g, t->color_sand.b,
                   t->color_grass.r, t->color_grass.g, t->color_grass.b, t->color_rock.r, t->color_rock.g, t->color_rock.b, t->color_snow.r, t->color_snow.g, t->color_snow.b, 1.0f, 1.0f, 1.0f,
                   t->heightmap, t->texture);
    }
    if ((d->mask & Z_COMP_TERRAIN) && (!only || only == Z_COMP_TERRAIN)) {
        if (d->terrain.layer_weights[0]) out_printf(o, "terrainweights \"%s\"\n", d->terrain.layer_weights);
        for (int i=0;i<4;i++) if (d->terrain.layer_textures[i][0])
            out_printf(o, "terrainlayer %d %g \"%s\"\n", i, d->terrain.layer_tiling[i], d->terrain.layer_textures[i]);
    }
    if ((d->mask & Z_COMP_AI) && (!only || only==Z_COMP_AI)) {
        const ZAISettings *a=&d->ai;
        out_printf(o,"ai %d %g %g %g %g %g %g %g %g %g %g %g \"%s\" \"%s\" \"%s\"\n",a->enabled,
            a->destination.x,a->destination.y,a->destination.z,a->speed,a->radius,a->height,a->acceleration,a->sight_range,
            a->sight_half_angle,a->sensor_interval,a->memory,a->behavior,a->navigation,a->target);
    }
    if ((d->mask & Z_COMP_NAVMESH) && (!only || only == Z_COMP_NAVMESH))
        out_printf(o, "navmesh %g %g %g %g %g %g %g %g\n", d->navmesh.size.x, d->navmesh.size.y, d->navmesh.size.z, d->navmesh.cell, d->navmesh.agent_radius,
                   d->navmesh.agent_height, d->navmesh.max_slope, d->navmesh.step_height);
    if ((d->mask & Z_COMP_BODY3D) && (!only || only == Z_COMP_BODY3D)) {
        const ZBody3D *b = &d->body3d;
        out_printf(o, "body3d %d %g %g %g %g %d %d %d\n", b->type, b->mass, b->gravity_scale, b->linear_drag, b->angular_drag, b->freeze_rot[0], b->freeze_rot[1], b->freeze_rot[2]);
    }
    if ((d->mask & Z_COMP_TERRAIN) && d->terrain.lightmap[0] && (!only || only == Z_COMP_TERRAIN)) out_printf(o, "terrainlightmap \"%s\"\n", d->terrain.lightmap);
    if ((d->mask & Z_COMP_MESH) && (!only || only == Z_COMP_MESH)) {
        const ZMeshRenderer *m = &d->mesh;
        out_printf(o, "mesh %g %g %g %g %g %g %g %g %g %g %g %g %d %d %d %d \"%s\" \"%s\" \"%s\"\n", m->color.r, m->color.g, m->color.b, m->color.a,
                   m->metallic, m->roughness, m->emissive.r, m->emissive.g, m->emissive.b, m->uv_scale.x, m->uv_scale.y, m->emissive.a,
                   m->cast_shadow, m->receive_shadow, m->double_sided, m->unlit, m->mesh, m->texture, m->normal_map);
        if (m->material[0]) out_printf(o, "material \"%s\"\n", m->material);
        out_printf(o, "meshbatch %d\n", m->static_batch);
        const ZSceneOptimization *opt=&m->optimization;
        out_printf(o,"meshopt %d %d %d %.9g\n",opt->disable_frustum,opt->occlusion,opt->stream_textures,opt->max_distance);
        for(int l=0;l<Z_SCENE_LODS;l++) if(opt->lod_mesh[l][0])out_printf(o,"meshlod %d %.9g \"%s\"\n",l,opt->lod_distance[l],opt->lod_mesh[l]);
        if(opt->impostor[0])out_printf(o,"meshimpostor %.9g %.9g %.9g \"%s\"\n",opt->impostor_distance,opt->impostor_width,opt->impostor_height,opt->impostor);
        if(opt->vegetation_count>0)out_printf(o,"meshvegetation %d %u %.9g %.9g %.9g %.9g\n",opt->vegetation_count,opt->vegetation_seed,opt->vegetation_area.x,opt->vegetation_area.y,opt->vegetation_scale_min,opt->vegetation_scale_max);

        for(int i=0;i<16;i++) if(m->material_overrides&(1u<<i)) out_printf(o, "materialparam %d %.9g %.9g %.9g %.9g\n",i,m->material_parameters[i][0],m->material_parameters[i][1],m->material_parameters[i][2],m->material_parameters[i][3]);
        if (m->lightmap[0]) out_printf(o, "lightmap \"%s\"\n", m->lightmap);
        if (m->anim[0]) out_printf(o, "meshanim %g %d %d \"%s\"\n", m->anim_speed, m->anim_playing, m->anim_loop, m->anim);
        const ZAnimator3D *a=&m->animator3d;
        if(a->controller[0]) {
            out_printf(o,"animator3d %d %d \"%s\"\n",a->paused,a->root_mode,a->controller);
            for(int p=0;p<Z_ANIM3D_PARAMS;p++)if(a->parameter_overrides&(1u<<p))out_printf(o,"animator3dparam %d %.9g\n",p,a->parameters[p]);
            for(int k=0;k<Z_ANIM3D_IK;k++)out_printf(o,"animator3dik %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n",k,a->ik_weights[k],a->ik_targets[k].x,a->ik_targets[k].y,a->ik_targets[k].z,a->ik_poles[k].x,a->ik_poles[k].y,a->ik_poles[k].z);
        }
    }
    if ((d->mask & Z_COMP_JOINT) && (!only || only == Z_COMP_JOINT))
        out_printf(o, "joint %d %g %g %g %g %g %g %g %d %d %g %g %d %g %g \"%s\"\n", d->joint.type, d->joint.anchor.x, d->joint.anchor.y, d->joint.target_anchor.x,
                   d->joint.target_anchor.y, d->joint.length, d->joint.frequency, d->joint.damping, d->joint.collide_connected, d->joint.motor,
                   d->joint.motor_speed, d->joint.max_torque, d->joint.limit, d->joint.lower, d->joint.upper, d->joint.target);
    if ((d->mask & Z_COMP_TIMELINE) && (!only || only == Z_COMP_TIMELINE)) out_printf(o, "timeline %g %d \"%s\"\n", d->timeline.speed, d->timeline.play_on_start, d->timeline.asset);
    if ((d->mask & Z_COMP_UI) && (!only || only == Z_COMP_UI)) {
        const ZUI *u = &d->ui;
        char text[128], font[256], image[256];
        snprintf(text, sizeof text, "%s", u->text);
        for (char *c = text; *c; c++) if (*c == '"' || *c == '\n') *c = '\'';
        snprintf(font, sizeof font, "%s", u->font);
        snprintf(image, sizeof image, "%s", u->image);
        out_printf(o, "ui %d %d %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %d %d \"%s\" \"%s\" \"%s\"\n", u->type, u->anchor,
                u->offset.x, u->offset.y, u->size.x, u->size.y, u->pivot.x, u->pivot.y, u->color.r, u->color.g, u->color.b, u->color.a,
                u->hover_color.r, u->hover_color.g, u->hover_color.b, u->hover_color.a, u->pressed_color.r, u->pressed_color.g,
                u->pressed_color.b, u->pressed_color.a, u->font_size, u->align, u->interactable, text, font, image);
        if (u->type == Z_UI_INPUT) {
            char hint[48];
            snprintf(hint, sizeof hint, "%s", u->hint);
            for (char *c = hint; *c; c++) if (*c == '"' || *c == '\n') *c = '\'';
            out_printf(o, "uiinput %d \"%s\"\n", u->max_chars, hint);
        }
        if (u->type >= Z_UI_SLIDER || u->wrap || u->border > 0)
            out_printf(o, "uiw %g %g %g %d %d %g %g %g %g %g\n", u->value, u->min_value, u->max_value, u->checked, u->wrap, u->border,
                       u->fill_color.r, u->fill_color.g, u->fill_color.b, u->fill_color.a);
        out_printf(o,"uistyle %u \"%s\"\n",u->style_overrides,u->style_name);
        out_printf(o, "uiflex %g %g %g %g %g %g %g %g %g %d %d %d %d\n", u->flex_grow,u->flex_shrink,u->flex_basis,
                   u->min_size.x,u->min_size.y,u->max_size.x,u->max_size.y,u->margin.x,u->margin.y,u->flex_wrap,u->justify,u->cross_align,u->align_self);
        out_printf(o, "uilayout %d %g %g %g %g %g %d %d\n", u->layout, u->spacing, u->padding.x, u->padding.y, u->cell.x, u->cell.y, u->columns, u->fit_children);
    }
    if ((d->mask & Z_COMP_AUDIO) && (!only || only == Z_COMP_AUDIO))
        out_printf(o, "audio %g %d %d %d %d %g %g \"%s\"\n", d->audio.volume, d->audio.loop, d->audio.play_on_start, d->audio.bus, d->audio.spatial,
                   d->audio.min_dist, d->audio.max_dist, d->audio.clip);
    if ((d->mask & Z_COMP_AUDIO) && (!only || only==Z_COMP_AUDIO)) out_printf(o, "audioadvanced %d %d\n", d->audio.streaming, d->audio.hrtf);
    if ((d->mask & Z_COMP_ANIMATOR) && (!only || only == Z_COMP_ANIMATOR))
        out_printf(o, "animator %g %d \"%s\" \"%s\"\n", d->animator.speed, d->animator.playing, d->animator.clip, d->animator.controller);
    if ((d->mask & Z_COMP_SCRIPT) && (!only || only == Z_COMP_SCRIPT)) {
        out_printf(o,"script \"%s\"\n",d->script.graph);
        for(int i=0;i<d->script.exposed_count&&i<Z_SCRIPT_MAX_VARS;i++)out_printf(o,"exposed \"%s\" %g\n",d->script.exposed[i].name,d->script.exposed[i].value);
        for(int i=0;i<d->script.exposed_count&&i<Z_SCRIPT_MAX_VARS;i++)if(d->script.exposed[i].typed){char encoded[5000];if(z_value_encode(&d->script.exposed[i].data,encoded,sizeof encoded))out_printf(o,"override_value %d %s\n",i,encoded);}
    }
}

static void write_entity(Out *o, const ZScene *s, ZEntity e, int parent_id, int *next_id) {
    const ZEntityData *d = z_entity_get_const(s, e);
    int id = (*next_id)++;
    out_printf(o, "entity %d %d %d \"%s\"\n", id, parent_id, d->active, d->name);
    out_printf(o, "identity %" PRIu64 " %" PRIu64 "\n", d->persistent_id, d->prefab_source_id);
    if (d->tag[0]) out_printf(o, "tag \"%s\"\n", d->tag);
    if (d->transform.z != 0 || d->transform.rot_x != 0 || d->transform.rot_y != 0 || (d->transform.scale_z != 1 && d->transform.scale_z != 0))
        out_printf(o, "transform3 %g %g %g %g\n", d->transform.z, d->transform.rot_x, d->transform.rot_y, d->transform.scale_z);
    out_printf(o, "transform %g %g %g %g %g\n", d->transform.position.x, d->transform.position.y,
               d->transform.rotation, d->transform.scale.x, d->transform.scale.y);
    write_comps(o, d, 0);
    if (d->prefab[0]) out_printf(o, "prefab \"%s\"\n", d->prefab);
    if (d->override_mask) out_printf(o, "override %u\n", d->override_mask);
    for (ZEntity c = d->first_child; c; c = z_entity_get_const(s, c)->next_sibling) write_entity(o, s, c, id, next_id);
}

/* Text of one component group, for comparisons; free with z_free. */
char *z_entity_group_text(const ZEntityData *d, uint32_t bit) {
    Out o = {0};
    write_comps(&o, d, bit);
    if (!o.buf) { o.buf = z_alloc(1); }
    return o.buf;
}

bool z_scene_save(const ZScene *s, const char *path) {
    char post_policy[1024];
    if(!s||!z_post3d_encode(&s->render_settings.post,post_policy,sizeof post_policy)) return false;
    FILE *f = fopen(path, "wb");
    if (!f) { Z_ERROR("Cannot write scene '%s'", path); return false; }
    fprintf(f, "ZSCENE 1\nscene \"%s\"\n", s->name);
    fprintf(f,"sceneidentity %" PRIu64 "\n",s->next_persistent_id);
    const ZLighting3D *l = &s->lighting3d;
    fprintf(f, "lighting3d %.9g %.9g %d %d %.9g %.9g %.9g %d %.9g %.9g %.9g %.9g \"%s\"\n",
            l->environment_intensity, l->environment_rotation, l->environment_sky, l->ssao, l->ssao_radius, l->ssao_bias, l->ssao_strength,
            l->shadow_resolution, l->shadow_distance, l->cascade_lambda, l->shadow_bias, l->shadow_normal_bias, l->environment);
    const ZRenderPipelineSettings *p = &s->render_settings;
    fprintf(f, "renderpolicy %d %d %d %d %d %d %d %d %d %d %.9g\n", p->shadows,p->depth_prepass,p->ssao,p->sky,p->transparent,p->bloom,p->instancing,p->static_batching,p->batch_limit,p->tone_mapping,p->exposure);
    fprintf(f,"post3d %s\n",post_policy);
    fprintf(f, "renderpipeline \"%s\"\n", s->render_pipeline);
    int next = 0;
    Out o = {f, NULL, 0, 0};
    for (ZEntity e = s->root_first; e; e = z_entity_get_const(s, e)->next_sibling) write_entity(&o, s, e, -1, &next);
    fclose(f);
    return true;
}

/* n-th double-quoted string of a line (0-based). */
static bool read_quoted_n(const char *line, int n, char *out, size_t cap) {
    const char *p = line;
    for (int i = 0;; i++) {
        const char *a = strchr(p, '"');
        if (!a) { if (cap) out[0] = 0; return false; }
        const char *b = strchr(a + 1, '"');
        if (!b) { if (cap) out[0] = 0; return false; }
        if (i == n) {
            size_t len = (size_t)(b - a - 1);
            if (len >= cap) len = cap - 1;
            memcpy(out, a + 1, len);
            out[len] = 0;
            return true;
        }
        p = b + 1;
    }
}

static bool read_quoted(const char *line, char *out, size_t cap) {
    const char *a = strchr(line, '"'), *b = strrchr(line, '"');
    if (!a || b <= a) return false;
    size_t n = (size_t)(b - a - 1);
    if (n >= cap) n = cap - 1;
    memcpy(out, a + 1, n);
    out[n] = 0;
    return true;
}

void z_scene_prepared_free(ZScene *s) {
    /* Prepared scenes own only CPU entity/tile buffers; no runtime caches or voices. */
    for (int i = 0; i < s->count; ++i) z_free(s->slots[i].tilemap.tiles);
    z_free(s->slots); z_free(s->free_list); memset(s, 0, sizeof *s);
}

static int compare_identity(const void *a,const void *b) {
    uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b; return x<y ? -1 : x>y;
}
bool z_scene_prepare_text_budget(ZScene *s, char *text, size_t budget) {
    if (!s || !text || s->slots) return false;
    ZScene fresh;
    z_scene_init(&fresh, "Untitled");
    ZEntity *by_id = NULL;
    int ids = 0, cap = 0, tile_row = -1;
    ZEntity cur = Z_NULL_ENTITY;
    bool header = false;
    uint64_t file_next_id=0;
    char *save = NULL;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        char name[256];
        if (!header) {
            if (strcmp(line, "ZSCENE 1") != 0) { z_scene_prepared_free(&fresh);  return false; }
            header = true;
        } else if (strncmp(line, "scene ", 6) == 0) {
            if (read_quoted(line, name, sizeof name)) snprintf(fresh.name, sizeof fresh.name, "%.63s", name);
        } else if (strncmp(line,"sceneidentity ",14)==0) {
            sscanf(line+14,"%" SCNu64,&file_next_id);
            if(file_next_id>UINT64_MAX-1048576)goto invalid_scene;
        } else if (strncmp(line, "lighting3d ", 11) == 0) {
            ZLighting3D *l = &fresh.lighting3d; int sky = 1, ao = 1;
            sscanf(line + 11, "%f %f %d %d %f %f %f %d %f %f %f %f", &l->environment_intensity, &l->environment_rotation, &sky, &ao,
                   &l->ssao_radius, &l->ssao_bias, &l->ssao_strength, &l->shadow_resolution, &l->shadow_distance, &l->cascade_lambda, &l->shadow_bias, &l->shadow_normal_bias);
            l->environment_sky = sky != 0; l->ssao = ao != 0; read_quoted(line, l->environment, sizeof l->environment);
        } else if (strncmp(line, "renderpipeline ", 15) == 0) {
            read_quoted(line, fresh.render_pipeline, sizeof fresh.render_pipeline);
        } else if (strncmp(line, "post3d ", 7) == 0) {
            z_post3d_decode(&fresh.render_settings.post,line+7);
        } else if (strncmp(line, "renderpolicy ", 13) == 0) {
            ZRenderPipelineSettings p; int flags[8],limit,tone; float exposure;
            if(sscanf(line+13,"%d %d %d %d %d %d %d %d %d %d %f",&flags[0],&flags[1],&flags[2],&flags[3],&flags[4],&flags[5],&flags[6],&flags[7],&limit,&tone,&exposure)==11) {
                p=(ZRenderPipelineSettings){flags[0]!=0,flags[1]!=0,flags[2]!=0,flags[3]!=0,flags[4]!=0,flags[5]!=0,flags[6]!=0,flags[7]!=0,limit,(ZToneMapping)tone,exposure,{0}};
                z_post3d_defaults(&p.post); if(z_render_pipeline_validate(&p)) fresh.render_settings=p;
            }
        } else if (strncmp(line, "entity ", 7) == 0) {
            int id, parent, active;
            if (sscanf(line + 7, "%d %d %d", &id, &parent, &active) != 3 || id < 0 || id > 1048575 || parent >= id || !read_quoted(line, name, sizeof name)) continue;
            ZEntity par = (parent >= 0 && parent < ids) ? by_id[parent] : Z_NULL_ENTITY;
            size_t next_capacity=(size_t)fresh.capacity;
            if(fresh.count==fresh.capacity)next_capacity=fresh.capacity ? (size_t)fresh.capacity*2 : 64;
            size_t slots_growth=(next_capacity-(size_t)fresh.capacity)*sizeof(ZEntityData);
            if(z_scene_memory_usage(&fresh)>budget || slots_growth>budget-z_scene_memory_usage(&fresh) || (size_t)(id+16)>budget/sizeof(ZEntity)) goto invalid_scene;
            cur = z_entity_create(&fresh, name, par);
            z_entity_get(&fresh, cur)->active = active != 0;
            if (id >= cap) { int oldcap=cap; cap=id+16; by_id=z_realloc(by_id,sizeof(ZEntity)*(size_t)cap); memset(by_id+oldcap,0,sizeof(ZEntity)*(size_t)(cap-oldcap)); }
            by_id[id] = cur;
            if (id >= ids) ids = id + 1;
        } else if (cur) {
            ZEntityData *d = z_entity_get(&fresh, cur);
            if (strncmp(line, "identity ", 9) == 0) {
                uint64_t id = 0, source = 0;
                if (sscanf(line + 9, "%" SCNu64 " %" SCNu64, &id, &source) >= 1 && id) {
                    if(id>UINT64_MAX-1048576)goto invalid_scene;
                    d->persistent_id = id; d->prefab_source_id = source;
                    if (id > fresh.next_persistent_id) fresh.next_persistent_id = id;
                }
            } else if (strncmp(line, "lightprobe ", 11) == 0) {
                z_entity_add_light_probe(d); int baked = 0;
                sscanf(line + 11, "%f %f %d", &d->light_probe.radius, &d->light_probe.intensity, &baked); d->light_probe.baked = baked != 0;
            } else if (strncmp(line, "probesh ", 8) == 0) {
                int index; ZVec3 c;
                if (sscanf(line + 8, "%d %f %f %f", &index, &c.x, &c.y, &c.z) == 4 && index >= 0 && index < 9) d->light_probe.sh[index] = c;
            } else if (strncmp(line, "levelsource ", 12) == 0) {
                d->mask |= Z_COMP_LEVEL_SOURCE;
                read_quoted(line, d->level_source, sizeof d->level_source);
            } else if (strncmp(line, "terrainweights ", 15) == 0) {
                read_quoted(line, d->terrain.layer_weights, sizeof d->terrain.layer_weights);
            } else if (strncmp(line, "terrainlayer ", 13) == 0) {
                int index; float tiling;
                if (sscanf(line+13, "%d %f", &index, &tiling)==2 && index>=0 && index<4 && isfinite(tiling) && tiling>=0 && tiling<=100000) {
                    d->terrain.layer_tiling[index]=tiling;
                    read_quoted(line, d->terrain.layer_textures[index], sizeof d->terrain.layer_textures[index]);
                }
            } else if (strncmp(line, "terrainlightmap ", 16) == 0) {
                read_quoted(line, d->terrain.lightmap, sizeof d->terrain.lightmap);
            } else if (strncmp(line, "material ", 9) == 0) {
                read_quoted(line, d->mesh.material, sizeof d->mesh.material);
            } else if (strncmp(line, "materialparam ", 14) == 0) {
                int slot; float v[4]; if(sscanf(line+14,"%d %f %f %f %f",&slot,&v[0],&v[1],&v[2],&v[3])==5&&slot>=0&&slot<16) { d->mesh.material_overrides|=1u<<slot; memcpy(d->mesh.material_parameters[slot],v,sizeof v); }
            } else if (strncmp(line,"meshopt ",8)==0) {
                int no=0,occ=0,stream=0;float distance=0;
                if(sscanf(line+8,"%d %d %d %f",&no,&occ,&stream,&distance)==4&&isfinite(distance)&&distance>=0){ZSceneOptimization *o=&d->mesh.optimization;o->disable_frustum=no!=0;o->occlusion=occ!=0;o->stream_textures=stream!=0;o->max_distance=distance;}
            } else if (strncmp(line,"meshlod ",8)==0) {
                int level;float distance;
                if(sscanf(line+8,"%d %f",&level,&distance)==2&&level>=0&&level<Z_SCENE_LODS&&isfinite(distance)&&distance>0){d->mesh.optimization.lod_distance[level]=distance;read_quoted(line,d->mesh.optimization.lod_mesh[level],256);}
            } else if (strncmp(line,"meshimpostor ",13)==0) {
                float distance,width,height;
                if(sscanf(line+13,"%f %f %f",&distance,&width,&height)==3&&isfinite(distance)&&distance>0&&isfinite(width)&&width>=0&&isfinite(height)&&height>=0){ZSceneOptimization *o=&d->mesh.optimization;o->impostor_distance=distance;o->impostor_width=width;o->impostor_height=height;read_quoted(line,o->impostor,256);}
            } else if (strncmp(line,"meshvegetation ",15)==0) {
                int count;unsigned seed;float x,y,lo,hi;
                if(sscanf(line+15,"%d %u %f %f %f %f",&count,&seed,&x,&y,&lo,&hi)==6&&count>=0&&isfinite(x)&&x>=0&&isfinite(y)&&y>=0&&isfinite(lo)&&lo>=0&&isfinite(hi)&&hi>=lo){ZSceneOptimization *o=&d->mesh.optimization;o->vegetation_count=count>Z_VEGETATION_MAX?Z_VEGETATION_MAX:count;o->vegetation_seed=seed;o->vegetation_area=z_v2(x,y);o->vegetation_scale_min=lo;o->vegetation_scale_max=hi;}
            } else if (strncmp(line, "meshbatch ", 10) == 0) {
                int value=0; sscanf(line+10,"%d",&value); d->mesh.static_batch=value!=0;
            } else if (strncmp(line, "lightmap ", 9) == 0) {
                read_quoted(line, d->mesh.lightmap, sizeof d->mesh.lightmap);
            } else if (strncmp(line, "lightbaked ", 11) == 0) {
                int baked = 0; sscanf(line + 11, "%d", &baked); d->light.bake_only = baked != 0;
            } else if (strncmp(line, "transform3 ", 11) == 0) {
                sscanf(line + 11, "%f %f %f %f", &d->transform.z, &d->transform.rot_x, &d->transform.rot_y, &d->transform.scale_z);
            } else if (strncmp(line, "transform ", 10) == 0) {
                sscanf(line + 10, "%f %f %f %f %f", &d->transform.position.x, &d->transform.position.y,
                       &d->transform.rotation, &d->transform.scale.x, &d->transform.scale.y);
            } else if (strncmp(line, "sprite ", 7) == 0) {
                ZSprite *sp = &d->sprite;
                int fx = 0, fy = 0, ul = 0;
                sscanf(line + 7, "%f %f %f %f %f %f %f %d %d %d %d", &sp->color.r, &sp->color.g, &sp->color.b, &sp->color.a,
                       &sp->size.x, &sp->size.y, &sp->pixels_per_unit, &sp->layer, &fx, &fy, &ul);
                sp->flip_x = fx; sp->flip_y = fy; sp->unlit = ul != 0;
                sp->texture[0] = 0;
                read_quoted_n(line, 0, sp->texture, sizeof sp->texture);
                sp->normal_map[0] = 0;
                read_quoted_n(line, 1, sp->normal_map, sizeof sp->normal_map);
                d->mask |= Z_COMP_SPRITE;
            } else if (strncmp(line,"spriteatlas ",12)==0) {
                read_quoted_n(line,0,d->sprite.advanced.atlas,sizeof d->sprite.advanced.atlas);
                read_quoted_n(line,1,d->sprite.advanced.region,sizeof d->sprite.advanced.region);
            } else if (strncmp(line,"spriteslice ",12)==0) {
                ZSliceBorders b={0};
                if(sscanf(line+12,"%f %f %f %f",&b.left,&b.right,&b.top,&b.bottom)==4&&isfinite(b.left)&&isfinite(b.right)&&isfinite(b.top)&&isfinite(b.bottom)&&b.left>=0&&b.right>=0&&b.top>=0&&b.bottom>=0)d->sprite.advanced.slice=b;
            } else if (strncmp(line,"spriteskeleton ",15)==0) {
                ZSprite2D *a=&d->sprite.advanced;int paused=0;float time=0,speed=0;
                if(sscanf(line+15,"%f %f %d",&time,&speed,&paused)==3&&isfinite(time)&&isfinite(speed)){a->time=time;a->speed=speed;a->paused=paused!=0;}
                read_quoted_n(line,0,a->skeleton,sizeof a->skeleton);read_quoted_n(line,1,a->clip,sizeof a->clip);read_quoted_n(line,2,a->skin,sizeof a->skin);
            } else if (strncmp(line,"spriteeffect ",13)==0) {
                ZSpriteEffect e={0};
                if(sscanf(line+13,"%f %f %f %f %f",&e.time,&e.params[0],&e.params[1],&e.params[2],&e.params[3])==5&&isfinite(e.time)&&isfinite(e.params[0])&&isfinite(e.params[1])&&isfinite(e.params[2])&&isfinite(e.params[3])){
                    read_quoted_n(line,0,e.shader,sizeof e.shader);d->sprite.advanced.effect=e;
                }
            } else if (strncmp(line, "rigidbody ", 10) == 0) {
                int type = 1, fixed = 0, cs = 1, cont = 0;
                z_entity_add_rigidbody(d);
                sscanf(line + 10, "%d %f %f %f %f %d %d %d", &type, &d->body.mass, &d->body.gravity_scale, &d->body.linear_drag,
                       &d->body.angular_drag, &fixed, &cs, &cont);
                d->body.can_sleep = cs != 0; d->body.continuous = cont != 0;
                d->body.type = (ZBodyType)type; d->body.fixed_rotation = fixed != 0;
            } else if (strncmp(line, "collider ", 9) == 0) {
                int shape = 0, trig = 0, sh = 0;
                z_entity_add_collider(d);
                sscanf(line + 9, "%d %f %f %f %f %f %d %f %f %d", &shape, &d->collider.size.x, &d->collider.size.y, &d->collider.radius,
                       &d->collider.offset.x, &d->collider.offset.y, &trig, &d->collider.friction, &d->collider.restitution, &sh);
                d->collider.shape = (ZShapeType)shape; d->collider.is_trigger = trig != 0; d->collider.casts_shadow = sh != 0;
            } else if (strncmp(line,"animator3d ",11)==0) {
                int paused=0,mode=0;sscanf(line+11,"%d %d",&paused,&mode);
                d->mesh.animator3d.paused=paused!=0;d->mesh.animator3d.root_mode=mode>=0&&mode<=2?mode:0;
                read_quoted(line,d->mesh.animator3d.controller,sizeof d->mesh.animator3d.controller);
            } else if (strncmp(line,"animator3dparam ",16)==0) {
                int p;float v;if(sscanf(line+16,"%d %f",&p,&v)==2&&p>=0&&p<Z_ANIM3D_PARAMS&&isfinite(v)){
                    d->mesh.animator3d.parameters[p]=v;d->mesh.animator3d.parameter_overrides|=1u<<p;}
            } else if (strncmp(line,"animator3dik ",13)==0) {
                int k;float w,x,y,z,px,py,pz;
                if(sscanf(line+13,"%d %f %f %f %f %f %f %f",&k,&w,&x,&y,&z,&px,&py,&pz)==8&&k>=0&&k<Z_ANIM3D_IK&&isfinite(w)&&isfinite(x)&&isfinite(y)&&isfinite(z)&&isfinite(px)&&isfinite(py)&&isfinite(pz)){
                    d->mesh.animator3d.ik_weights[k]=z_clamp(w,0,1);d->mesh.animator3d.ik_targets[k]=z_v3(x,y,z);d->mesh.animator3d.ik_poles[k]=z_v3(px,py,pz);}
            } else if (strncmp(line, "meshanim ", 9) == 0) {
                int pl = 0, lp = 1;
                sscanf(line + 9, "%f %d %d", &d->mesh.anim_speed, &pl, &lp);
                d->mesh.anim_playing = pl != 0; d->mesh.anim_loop = lp != 0;
                read_quoted(line, d->mesh.anim, sizeof d->mesh.anim);
            } else if (strncmp(line, "collider3d ", 11) == 0) {
                ZCollider3D *c = &d->collider3d;
                int tr = 0;
                z_entity_add_collider3d(d, Z_SHAPE3_BOX);
                sscanf(line + 11, "%d %f %f %f %f %f %f %f %f %d %f %f %d %u", &c->shape, &c->size.x, &c->size.y, &c->size.z, &c->radius, &c->height, &c->offset.x,
                       &c->offset.y, &c->offset.z, &tr, &c->friction, &c->restitution, &c->layer, &c->mask);
                c->is_trigger = tr != 0;
            } else if (strncmp(line, "terrain3d ", 10) == 0) {
                ZTerrain3D *t = &d->terrain;
                float dummy[3];
                z_entity_add_terrain(d);
                sscanf(line + 10, "%d %f %f %f %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f", &t->res, &t->size.x, &t->size.y, &t->height, &t->seed, &t->octaves,
                       &t->noise_scale, &t->persistence, &t->sand_level, &t->snow_level, &t->rock_slope, &t->tiling, &t->roughness, &t->color_sand.r, &t->color_sand.g, &t->color_sand.b,
                       &t->color_grass.r, &t->color_grass.g, &t->color_grass.b, &t->color_rock.r, &t->color_rock.g, &t->color_rock.b, &t->color_snow.r, &t->color_snow.g, &t->color_snow.b,
                       &dummy[0], &dummy[1], &dummy[2]);
                read_quoted_n(line, 0, t->heightmap, sizeof t->heightmap);
                read_quoted_n(line, 1, t->texture, sizeof t->texture);
            } else if (strncmp(line, "ai ", 3) == 0) {
                z_entity_add_ai(d);ZAISettings *a=&d->ai;int enabled=1;
                sscanf(line+3,"%d %f %f %f %f %f %f %f %f %f %f %f",&enabled,&a->destination.x,&a->destination.y,&a->destination.z,
                    &a->speed,&a->radius,&a->height,&a->acceleration,&a->sight_range,&a->sight_half_angle,&a->sensor_interval,&a->memory);
                a->enabled=enabled!=0;read_quoted_n(line,0,a->behavior,sizeof a->behavior);read_quoted_n(line,1,a->navigation,sizeof a->navigation);read_quoted_n(line,2,a->target,sizeof a->target);
            } else if (strncmp(line, "navmesh ", 8) == 0) {
                ZNavMeshSettings *nm = &d->navmesh;
                z_entity_add_navmesh(d);
                sscanf(line + 8, "%f %f %f %f %f %f %f %f", &nm->size.x, &nm->size.y, &nm->size.z, &nm->cell, &nm->agent_radius, &nm->agent_height, &nm->max_slope, &nm->step_height);
            } else if (strncmp(line, "body3d ", 7) == 0) {
                ZBody3D *b = &d->body3d;
                int t = 1, f0 = 0, f1 = 0, f2 = 0;
                z_entity_add_body3d(d);
                sscanf(line + 7, "%d %f %f %f %f %d %d %d", &t, &b->mass, &b->gravity_scale, &b->linear_drag, &b->angular_drag, &f0, &f1, &f2);
                b->type = (ZBodyType)t; b->freeze_rot[0] = f0; b->freeze_rot[1] = f1; b->freeze_rot[2] = f2;
            } else if (strncmp(line, "mesh ", 5) == 0) {
                ZMeshRenderer *m = &d->mesh;
                int cs = 1, rs = 1, ds = 0, ul = 0;
                z_entity_add_mesh(d, "primitive:cube");
                sscanf(line + 5, "%f %f %f %f %f %f %f %f %f %f %f %f %d %d %d %d", &m->color.r, &m->color.g, &m->color.b, &m->color.a, &m->metallic,
                       &m->roughness, &m->emissive.r, &m->emissive.g, &m->emissive.b, &m->uv_scale.x, &m->uv_scale.y, &m->emissive.a, &cs, &rs, &ds, &ul);
                m->cast_shadow = cs != 0; m->receive_shadow = rs != 0; m->double_sided = ds != 0; m->unlit = ul != 0;
                read_quoted_n(line, 0, m->mesh, sizeof m->mesh);
                read_quoted_n(line, 1, m->texture, sizeof m->texture);
                read_quoted_n(line, 2, m->normal_map, sizeof m->normal_map);
            } else if (strncmp(line, "joint ", 6) == 0) {
                int type = 0, cc = 0, mo = 0, li = 0;
                z_entity_add_joint(d, Z_JOINT_DISTANCE);
                ZJoint *j = &d->joint;
                sscanf(line + 6, "%d %f %f %f %f %f %f %f %d %d %f %f %d %f %f", &type, &j->anchor.x, &j->anchor.y, &j->target_anchor.x, &j->target_anchor.y, &j->length,
                       &j->frequency, &j->damping, &cc, &mo, &j->motor_speed, &j->max_torque, &li, &j->lower, &j->upper);
                j->type = type; j->collide_connected = cc != 0; j->motor = mo != 0; j->limit = li != 0;
                read_quoted(line, j->target, sizeof j->target);
            } else if (strncmp(line, "collayer ", 9) == 0) {
                int ow = 0;
                sscanf(line + 9, "%d %u %d", &d->collider.layer, &d->collider.mask, &ow);
                d->collider.one_way = ow != 0;
            } else if (strncmp(line, "tag ", 4) == 0) {
                read_quoted(line, d->tag, sizeof d->tag);
            } else if (strncmp(line, "particlesx ", 11) == 0) {
                int fe = 0, m3 = 0;
                sscanf(line + 11, "%d %f %f %d %d %f", &fe, &d->particles.floor_y, &d->particles.bounce, &d->particles.sub_count, &m3, &d->particles.gravity_z);
                d->particles.floor_enabled = fe != 0; d->particles.mode3d = m3 != 0;
                read_quoted(line, d->particles.sub_emitter, sizeof d->particles.sub_emitter);
            } else if (strncmp(line, "particles ", 10) == 0) {
                ZParticles *q = &d->particles;
                int pl, lp, ws, ad, ac, mp, bu, lay;
                float dummy[3];
                z_entity_add_particles(d);
                int got = sscanf(line + 10, "%d %d %d %d %d %d %f %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %d",
                                 &pl, &lp, &ws, &ad, &ac, &mp, &q->rate, &bu, &q->duration, &q->life_min, &q->life_max, &q->speed_min,
                                 &q->speed_max, &q->angle, &q->spread, &q->radius, &q->gravity.x, &q->gravity.y, &q->size_start, &q->size_end,
                                 &q->color_start.r, &q->color_start.g, &q->color_start.b, &q->color_start.a, &q->color_end.r, &q->color_end.g,
                                 &q->color_end.b, &q->color_end.a, &q->rot_speed, &dummy[0], &dummy[1], &dummy[2], &lay);
                if (got >= 33) {
                    q->playing = pl; q->loop = lp; q->world_space = ws; q->additive = ad; q->auto_destroy = ac;
                    q->max_particles = mp; q->burst = bu; q->layer = lay; q->unlit = dummy[0] != 0.0f;
                }
                read_quoted(line, q->texture, sizeof q->texture);
            } else if (strncmp(line, "tilemap ", 8) == 0) {
                int w = 1, h = 1, collide = 0, shadow = 0;
                float cs = 1;
                ZTilemap *t = &d->tilemap;
                z_entity_add_tilemap(d, 1, 1);
                sscanf(line + 8, "%d %d %f %d %d %d %d %d", &w, &h, &cs, &t->tile_w, &t->tile_h, &collide, &t->layer, &shadow);
                if (w < 1 || h < 1 || w > 1024 || h > 1024) { w = 1; h = 1; }
                if (w < 1 || h < 1 || w > 32768 || h > 32768 || (size_t)w * (size_t)h > budget / sizeof(int16_t)) goto invalid_scene;
                z_tilemap_init(t, w, h);
                if (z_scene_memory_usage(&fresh) > budget) goto invalid_scene;
                t->cell_size = cs; t->collide = collide != 0; t->casts_shadow = shadow != 0;
                read_quoted(line, t->tileset, sizeof t->tileset);
                tile_row = h - 1;
            } else if (strncmp(line, "tilemapproj ", 12) == 0) {
                sscanf(line + 12, "%d", &d->tilemap.projection);
            } else if (strncmp(line, "terrain ", 8) == 0) {
                int k, used;
                if (sscanf(line + 8, "%d", &k) == 1 && k >= 0 && k < Z_TERRAIN_COUNT) {
                    ZTerrain *tr = &d->tilemap.terrains[k];
                    tr->enabled = true;
                    read_quoted(line, tr->name, sizeof tr->name);
                    const char *p = strrchr(line, '"') + 1;
                    for (int i = 0; i < 16 && sscanf(p, "%d%n", &k, &used) == 1; i++) { tr->tiles[i] = (int16_t)k; p += used; }
                }
            } else if (strncmp(line, "tsolid", 6) == 0) {
                const char *p = line + 6;
                int v, used;
                while (sscanf(p, "%d%n", &v, &used) == 1) { z_tilemap_set_solid(&d->tilemap, v, true); p += used; }
            } else if (strncmp(line, "trow", 4) == 0) {
                const char *p = line + 4;
                int v, used, x = 0;
                while (tile_row >= 0 && sscanf(p, "%d%n", &v, &used) == 1) { z_tilemap_set(&d->tilemap, x++, tile_row, v); p += used; }
                tile_row--;
            } else if (strncmp(line, "light ", 6) == 0) {
                ZLight *l = &d->light;
                int type = 0, sh = 0;
                z_entity_add_light(d, Z_LIGHT_POINT);
                sscanf(line + 6, "%d %f %f %f %f %f %f %f %f %f %f %d %f", &type, &l->color.r, &l->color.g, &l->color.b, &l->color.a, &l->intensity,
                       &l->radius, &l->falloff, &l->angle, &l->cone, &l->cone_soft, &sh, &l->softness);
                l->type = type; l->shadows = sh != 0;
            } else if (strncmp(line, "postfx ", 7) == 0) {
                ZPostFX *f = &d->camera.fx;
                int en = 0, bl = 0;
                sscanf(line + 7, "%d %d %f %f %f %f %f %f %f %f %f %f %f %f %f", &en, &bl, &f->bloom_threshold, &f->bloom_intensity, &f->vignette,
                       &f->saturation, &f->contrast, &f->brightness, &f->tint.r, &f->tint.g, &f->tint.b, &f->tint.a, &f->scanlines, &f->aberration, &f->pixelate);
                f->enabled = en != 0; f->bloom = bl != 0;
            } else if (strncmp(line, "camrig3 ", 8) == 0) {
                sscanf(line+8,"%f %f %f",&d->camera.follow_z,&d->camera.look_speed,&d->camera.collision_radius);
                const char *q=strchr(line,'"');if(q)sscanf(q,"\"%63[^\"]\"",d->camera.look_at);
            } else if (strncmp(line, "cam3d ", 6) == 0) {
                d->camera.perspective = true;
                sscanf(line + 6, "%f %f %f", &d->camera.fov, &d->camera.near_clip, &d->camera.far_clip);
            } else if (strncmp(line, "camview ", 8) == 0) {
                ZCamera *c = &d->camera;
                int bd = 0;
                sscanf(line + 8, "%f %f %f %f %d %d", &c->viewport.x, &c->viewport.y, &c->viewport.w, &c->viewport.h, &c->depth, &bd);
                c->viewport_enabled = true; c->border = bd != 0;
            } else if (strncmp(line, "camrig ", 7) == 0) {
                ZCamera *c = &d->camera;
                int ub = 0;
                sscanf(line + 7, "%f %f %f %f %f %d %f %f %f %f %f %f %f", &c->follow_offset.x, &c->follow_offset.y, &c->follow_speed, &c->dead_zone.x,
                       &c->dead_zone.y, &ub, &c->bounds.x, &c->bounds.y, &c->bounds.w, &c->bounds.h, &c->zoom_speed, &c->shake_max, &c->shake_decay);
                c->use_bounds = ub != 0;
                read_quoted(line, c->follow, sizeof c->follow);
            } else if (strncmp(line, "timeline ", 9) == 0) {
                int pos = 1;
                z_entity_add_timeline(d);
                sscanf(line + 9, "%f %d", &d->timeline.speed, &pos);
                d->timeline.play_on_start = pos != 0;
                read_quoted(line, d->timeline.asset, sizeof d->timeline.asset);
            } else if (strncmp(line, "override ", 9) == 0) {
                unsigned m = 0;
                sscanf(line + 9, "%u", &m);
                d->override_mask = m;
            } else if (strncmp(line, "prefab ", 7) == 0) {
                read_quoted(line, d->prefab, sizeof d->prefab);
            } else if (strncmp(line, "ui ", 3) == 0) {
                ZUI *u = &d->ui;
                int type = 0, interactable = 0;
                z_entity_add_ui(d, Z_UI_PANEL);
                sscanf(line + 3, "%d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %d %d", &type, &u->anchor, &u->offset.x, &u->offset.y,
                       &u->size.x, &u->size.y, &u->pivot.x, &u->pivot.y, &u->color.r, &u->color.g, &u->color.b, &u->color.a, &u->hover_color.r,
                       &u->hover_color.g, &u->hover_color.b, &u->hover_color.a, &u->pressed_color.r, &u->pressed_color.g, &u->pressed_color.b,
                       &u->pressed_color.a, &u->font_size, &u->align, &interactable);
                u->type = (ZUIType)type; u->interactable = interactable != 0;
                read_quoted_n(line, 0, u->text, sizeof u->text);
                read_quoted_n(line, 1, u->font, sizeof u->font);
                read_quoted_n(line, 2, u->image, sizeof u->image);
            } else if (strncmp(line, "uiinput ", 8) == 0) {
                sscanf(line + 8, "%d", &d->ui.max_chars);
                read_quoted(line, d->ui.hint, sizeof d->ui.hint);
            } else if (strncmp(line, "uiw ", 4) == 0) {
                ZUI *u = &d->ui;
                int ck = 0, wr = 0;
                sscanf(line + 4, "%f %f %f %d %d %f %f %f %f %f", &u->value, &u->min_value, &u->max_value, &ck, &wr, &u->border,
                       &u->fill_color.r, &u->fill_color.g, &u->fill_color.b, &u->fill_color.a);
                u->checked = ck != 0; u->wrap = wr != 0;
            } else if (strncmp(line,"uistyle ",8)==0) {
                sscanf(line+8,"%u",&d->ui.style_overrides);read_quoted(line,d->ui.style_name,sizeof d->ui.style_name);
            } else if (strncmp(line, "uiflex ", 7) == 0) {
                ZUI *u=&d->ui;int wrap=0;
                sscanf(line+7,"%f %f %f %f %f %f %f %f %f %d %d %d %d", &u->flex_grow,&u->flex_shrink,&u->flex_basis,
                    &u->min_size.x,&u->min_size.y,&u->max_size.x,&u->max_size.y,&u->margin.x,&u->margin.y,&wrap,&u->justify,&u->cross_align,&u->align_self);
                u->flex_wrap=wrap!=0;
            } else if (strncmp(line, "uilayout ", 9) == 0) {
                ZUI *u = &d->ui;
                int fit = 1;
                sscanf(line + 9, "%d %f %f %f %f %f %d %d", &u->layout, &u->spacing, &u->padding.x, &u->padding.y, &u->cell.x, &u->cell.y, &u->columns, &fit);
                u->fit_children = fit != 0;
            } else if (strncmp(line, "audioadvanced ", 14) == 0) {
                int stream=0,hrtf=0;sscanf(line+14,"%d %d",&stream,&hrtf);d->audio.streaming=stream!=0;d->audio.hrtf=hrtf!=0;
            } else if (strncmp(line, "audio ", 6) == 0) {
                int lp = 0, pos = 1;
                z_entity_add_audio(d);
                int sp = 0;
                sscanf(line + 6, "%f %d %d %d %d %f %f", &d->audio.volume, &lp, &pos, &d->audio.bus, &sp, &d->audio.min_dist, &d->audio.max_dist);
                d->audio.loop = lp != 0; d->audio.play_on_start = pos != 0; d->audio.spatial = sp != 0;
                read_quoted(line, d->audio.clip, sizeof d->audio.clip);
            } else if (strncmp(line, "animator ", 9) == 0) {
                int pl = 1;
                z_entity_add_animator(d);
                sscanf(line + 9, "%f %d", &d->animator.speed, &pl);
                d->animator.playing = pl != 0;
                read_quoted_n(line, 0, d->animator.clip, sizeof d->animator.clip);
                read_quoted_n(line, 1, d->animator.controller, sizeof d->animator.controller);
            } else if(strncmp(line,"override_value ",15)==0){int i,used=0;if(sscanf(line+15,"%d %n",&i,&used)==1&&i>=0&&i<d->script.exposed_count&&z_value_decode(&d->script.exposed[i].data,line+15+used))d->script.exposed[i].typed=true;
            } else if (strncmp(line,"exposed ",8)==0) {
                if(d->script.exposed_count<Z_SCRIPT_MAX_VARS){int i=d->script.exposed_count;float v;char name[32];if(sscanf(line+8,"\"%31[^\"]\" %f",name,&v)==2&&isfinite(v)){snprintf(d->script.exposed[i].name,32,"%s",name);d->script.exposed[i].value=v;d->script.exposed_count++;}}
            } else if (strncmp(line, "script ", 7) == 0) {
                d->mask |= Z_COMP_SCRIPT;
                d->script.graph[0] = 0;
                read_quoted(line, d->script.graph, sizeof d->script.graph);
            } else if (strncmp(line, "camera ", 7) == 0) {
                int primary = 0;
                sscanf(line + 7, "%f %f %f %f %f %d", &d->camera.ortho_size, &d->camera.clear_color.r, &d->camera.clear_color.g,
                       &d->camera.clear_color.b, &d->camera.clear_color.a, &primary);
                d->camera.primary = primary != 0;
                d->mask |= Z_COMP_CAMERA;
                z_camera_defaults(&d->camera);
            }
        }
    }
    z_free(by_id);

    if (!header) { z_scene_prepared_free(&fresh); return false; }
    uint64_t *identities=z_alloc(sizeof(uint64_t)*(size_t)(fresh.count ? fresh.count : 1));
    for(int i=0;i<fresh.count;++i)identities[i]=fresh.slots[i].persistent_id;
    qsort(identities,(size_t)fresh.count,sizeof(uint64_t),compare_identity);
    for(int i=1;i<fresh.count;++i)if(identities[i]==identities[i-1]) { z_free(identities); z_scene_prepared_free(&fresh); return false; }
    z_free(identities);
    if(file_next_id>fresh.next_persistent_id)fresh.next_persistent_id=file_next_id;
    *s = fresh;
    return true;
invalid_scene:
    z_free(by_id); z_scene_prepared_free(&fresh); return false;
}
bool z_scene_prepare_text(ZScene *s, char *text) {
    return z_scene_prepare_text_budget(s, text, (size_t)512 * 1024 * 1024);
}

bool z_scene_load(ZScene *s, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text) return false;
    ZScene prepared = {0};
    bool ok = z_scene_prepare_text(&prepared, text);
    z_free(text);
    if (!ok) return false;
    z_scene_free(s); *s = prepared; return true;
}


/* ----------------------------------------------------------------- prefabs */

static void saved_prefab_ids(ZScene *dst, ZEntity to, const ZScene *src, ZEntity from) {
    ZEntityData *d = z_entity_get(dst, to); const ZEntityData *original = z_entity_get_const(src, from);
    d->persistent_id = original->prefab_source_id ? original->prefab_source_id : original->persistent_id;
    if (d->persistent_id > dst->next_persistent_id) dst->next_persistent_id = d->persistent_id;
    ZEntity a = d->first_child, b = original->first_child;
    while (a && b) { saved_prefab_ids(dst, a, src, b); a = z_entity_get(dst,a)->next_sibling; b = z_entity_get_const(src,b)->next_sibling; }
}

bool z_prefab_save(const ZScene *s, ZEntity root, const char *path) {
    if (!z_entity_valid(s, root)) return false;
    ZScene tmp;
    z_scene_init(&tmp, z_entity_get_const(s, root)->name);
    ZEntity copy = z_entity_copy_tree(&tmp, s, root, Z_NULL_ENTITY);
    z_entity_get(&tmp, copy)->prefab[0] = 0;
    saved_prefab_ids(&tmp, copy, s, root);
    for (int i=0;i<tmp.count;++i) if (z_scene_find_id(&tmp,tmp.slots[i].persistent_id)!=z_entity_handle(&tmp.slots[i],i))
        tmp.slots[i].persistent_id=++tmp.next_persistent_id;
    z_entity_get(&tmp, copy)->camera.primary = z_entity_get_const(s, root)->camera.primary;
    for (int i = 0; i < tmp.count; i++) {   /* the file IS the prefab: only nested instances keep (their own) overrides */
        ZEntityData *td = &tmp.slots[i];
        if (td->alive && !z_prefab_root_of(&tmp, z_entity_handle(td, i))) td->override_mask = 0;
    }
    bool ok = z_scene_save(&tmp, path);
    z_scene_free(&tmp);
    z_prefab_cache_clear();
    return ok;
}

bool z_prefab_variant_save(ZScene *s, ZEntity root, const char *path) {
    ZEntityData *d = z_entity_get(s, root);
    if (!d || !d->prefab[0] || !strcmp(d->prefab, path)) return false;
    z_scene_update_overrides(s);
    ZScene tmp = {0}; z_scene_init(&tmp, d->name);
    z_entity_copy_tree(&tmp, s, root, Z_NULL_ENTITY);
    bool ok = z_scene_save(&tmp, path);
    z_scene_free(&tmp); z_prefab_cache_clear(); return ok;
}

typedef struct PrefabCache { char path[256]; ZScene scene; bool ok; } PrefabCache;
static PrefabCache *g_prefabs[64];
static int g_prefab_count;

void z_prefab_cache_clear(void) {
    for (int i = 0; i < g_prefab_count; i++) { z_scene_free(&g_prefabs[i]->scene); z_free(g_prefabs[i]); }
    g_prefab_count = 0;
}

static PrefabCache *prefab_get(const char *path) {
    for (int i = 0; i < g_prefab_count; i++) if (!strcmp(g_prefabs[i]->path, path)) return g_prefabs[i];
    if (g_prefab_count >= (int)Z_ARRAY_LEN(g_prefabs)) return NULL;
    PrefabCache *c = z_alloc(sizeof *c);
    snprintf(c->path, sizeof c->path, "%s", path);
    z_scene_init(&c->scene, "prefab");
    g_prefabs[g_prefab_count++] = c; /* publish loading entry: recursion observes ok=false */
    bool loaded = z_scene_load(&c->scene, path) && c->scene.root_first;
    if (loaded) {
        ZEntityData *root = z_entity_get(&c->scene, c->scene.root_first);
        if (root->prefab[0]) {
            if (!z_prefab_scene(root->prefab)) loaded = false;
            else z_prefab_refresh(&c->scene, c->scene.root_first, true);
        }
    }
    c->ok=loaded;
    return c;
}

const ZScene *z_prefab_scene(const char *path) {
    PrefabCache *c = prefab_get(path);
    return c && c->ok ? &c->scene : NULL;
}


/* ------------------------------------------------------------------ cameras */

static ZEntity find_named(const ZScene *s, const char *name) {
    for (int i = 0; i < s->count; i++)
        if (s->slots[i].alive && !strcmp(s->slots[i].name, name)) return z_entity_handle(&s->slots[i], i);
    return Z_NULL_ENTITY;
}

void z_camera_shake(ZScene *s, ZEntity cam, float amount) {
    ZEntityData *d = z_entity_get(s, cam);
    if (d && (d->mask & Z_COMP_CAMERA)) d->camera.trauma = z_clamp(d->camera.trauma + amount, 0, 1);
}

bool z_camera_blend(ZScene*s,ZEntity output,ZEntity from,ZEntity to,float t){
    ZEntityData*out=z_entity_get(s,output);const ZEntityData*a=z_entity_get_const(s,from),*b=z_entity_get_const(s,to);
    if(!out||!a||!b||!(out->mask&Z_COMP_CAMERA)||!(a->mask&Z_COMP_CAMERA)||!(b->mask&Z_COMP_CAMERA)||!isfinite(t))return false;
    t=z_clamp(t,0,1);ZVec3 ap,ar,as,bp,br,bs;z_mat4_decompose(z_entity_world_matrix(s,from),&ap,&ar,&as);z_mat4_decompose(z_entity_world_matrix(s,to),&bp,&br,&bs);
    ZVec3 pos=z_v3_add(ap,z_v3_mul(z_v3_sub(bp,ap),t)),rot=z_v3(ar.x+remainderf(br.x-ar.x,360)*t,ar.y+remainderf(br.y-ar.y,360)*t,ar.z+remainderf(br.z-ar.z,360)*t);
    ZMat4 world=z_mat4_trs3(pos,rot,z_v3(1,1,1));if(out->parent)world=z_mat4_mul(z_mat4_inverse_affine(z_entity_world_matrix(s,out->parent)),world);
    ZVec3 local,angles,scale;z_mat4_decompose(world,&local,&angles,&scale);out->transform.position=z_v2(local.x,local.y);out->transform.z=local.z;out->transform.rot_x=angles.x;out->transform.rot_y=angles.y;out->transform.rotation=angles.z;
    out->camera.fov=z_lerp(a->camera.fov,b->camera.fov,t);out->camera.ortho_size=z_lerp(a->camera.ortho_size,b->camera.ortho_size,t);out->camera.near_clip=z_lerp(a->camera.near_clip,b->camera.near_clip,t);out->camera.far_clip=z_lerp(a->camera.far_clip,b->camera.far_clip,t);out->camera.perspective=t<.5f?a->camera.perspective:b->camera.perspective;return true;
}
void z_cameras_update(ZScene *s, float dt, float aspect) {
    for (int i = 0; i < s->count; i++) {
        ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_CAMERA)) continue;
        ZEntity e = z_entity_handle(d, i);
        ZCamera *c = &d->camera;
        ZMat4 m = z_entity_world_matrix(s, e);
        ZVec2 pos = z_v2(m.m[12], m.m[13]);

        if(c->perspective){
            ZVec3 world=z_v3(m.m[12],m.m[13],m.m[14]);
            ZEntity target=c->follow[0]?find_named(s,c->follow):Z_NULL_ENTITY;
            if(target){ZMat4 tm=z_entity_world_matrix(s,target);ZVec3 aim=z_v3(tm.m[12],tm.m[13],tm.m[14]);
                ZVec3 desired=z_v3(aim.x+c->follow_offset.x,aim.y+c->follow_offset.y,aim.z+c->follow_z);
                ZVec3 delta=z_v3_sub(desired,aim);float len=z_v3_len(delta);ZRayHit3D hit;
                if(c->collision_radius>0&&len>1e-5f&&z_physics3d_raycast(s,aim,z_v3_mul(delta,1/len),len,~0u,target,&hit))desired=z_v3_add(aim,z_v3_mul(delta,fmaxf(0,hit.distance-c->collision_radius)/len));
                float k=c->follow_speed>0?1-expf(-c->follow_speed*fmaxf(0,dt)):1;world=z_v3_add(world,z_v3_mul(z_v3_sub(desired,world),k));
                ZMat4 parent=z_mat4_identity();if(d->parent)parent=z_entity_world_matrix(s,d->parent);ZVec3 local=z_mat4_point3(z_mat4_inverse_affine(parent),world);
                d->transform.position=z_v2(local.x,local.y);d->transform.z=local.z;
            }
            ZEntity look=c->look_at[0]?find_named(s,c->look_at):Z_NULL_ENTITY;
            if(look){ZMat4 tm=z_entity_world_matrix(s,look);ZVec3 dir=z_v3_sub(z_v3(tm.m[12],tm.m[13],tm.m[14]),world);if(z_v3_len(dir)>1e-5f){
                float yaw=atan2f(-dir.x,-dir.z)/Z_DEG2RAD,pitch=atan2f(dir.y,sqrtf(dir.x*dir.x+dir.z*dir.z))/Z_DEG2RAD;
                float k=c->look_speed>0?1-expf(-c->look_speed*fmaxf(0,dt)):1;
                d->transform.rot_y+=remainderf(yaw-d->transform.rot_y,360)*k;d->transform.rot_x+=remainderf(pitch-d->transform.rot_x,360)*k;
            }}
            continue;
        }
        if (c->zoom_target > 0.01f) {
            float k = c->zoom_speed > 0 ? 1.0f - expf(-c->zoom_speed * dt) : 1.0f;
            c->ortho_size += (c->zoom_target - c->ortho_size) * k;
            if (fabsf(c->zoom_target - c->ortho_size) < 0.001f) { c->ortho_size = c->zoom_target; c->zoom_target = 0; }
        }
        if (c->follow[0]) {
            ZEntity t = find_named(s, c->follow);
            if (t) {
                ZMat4 tm = z_entity_world_matrix(s, t);
                ZVec2 want = z_v2(tm.m[12] + c->follow_offset.x, tm.m[13] + c->follow_offset.y);
                float dx = want.x - pos.x, dy = want.y - pos.y;
                dx = fabsf(dx) <= c->dead_zone.x ? 0 : dx - (dx > 0 ? c->dead_zone.x : -c->dead_zone.x);
                dy = fabsf(dy) <= c->dead_zone.y ? 0 : dy - (dy > 0 ? c->dead_zone.y : -c->dead_zone.y);
                float k = c->follow_speed > 0 ? 1.0f - expf(-c->follow_speed * dt) : 1.0f;
                pos.x += dx * k;
                pos.y += dy * k;
            }
        }
        if (c->use_bounds && c->bounds.w > 0 && c->bounds.h > 0) {   /* keep the whole view inside the rectangle */
            float hh = c->ortho_size, hw = hh * aspect;
            pos.x = c->bounds.w <= 2 * hw ? c->bounds.x + c->bounds.w * 0.5f : z_clamp(pos.x, c->bounds.x + hw, c->bounds.x + c->bounds.w - hw);
            pos.y = c->bounds.h <= 2 * hh ? c->bounds.y + c->bounds.h * 0.5f : z_clamp(pos.y, c->bounds.y + hh, c->bounds.y + c->bounds.h - hh);
        }
        if (pos.x != m.m[12] || pos.y != m.m[13]) z_entity_set_world_position(s, e, pos);

        c->trauma = fmaxf(0.0f, c->trauma - c->shake_decay * dt);
        c->shake_clock += dt;
        float amt = c->trauma * c->trauma * c->shake_max;
        c->shake_x = amt * sinf(c->shake_clock * 53.1f) * cosf(c->shake_clock * 31.7f);
        c->shake_y = amt * sinf(c->shake_clock * 47.3f + 1.3f) * cosf(c->shake_clock * 29.9f);
    }
}
