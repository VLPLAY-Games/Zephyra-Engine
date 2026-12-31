#include "zephyra/assets.h"
#include "zephyra/function.h"
#include "zephyra/ui_runtime.h"
#include "zephyra/ai.h"
#include "zephyra/script.h"
#include "graph_validation.h"
#include "zephyra/scene_stream.h"
#include "zephyra/runtime_settings.h"
#include "zephyra/audio.h"
#include "zephyra/animation.h"
#include "zephyra/model.h"
#include "zephyra/nav.h"
#include "zephyra/profiler.h"
#include "zephyra/localization.h"
#include "zephyra/pathfinding.h"
#include "zephyra/ui.h"
#include "zephyra/particles.h"
#include "zephyra/timeline.h"
#include "zephyra/save.h"
#include "zephyra/project.h"
#include "zephyra/tilemap.h"

#include <stdio.h>

_Static_assert(Z_GRAPH_MAX_VARS == Z_SCRIPT_MAX_VARS, "graph and script variable limits must match");

/* ----------------------------------------------------------- script API */

static ZEntityData *self_data(ZGraphCtx *c) { return z_entity_get(c->scene, c->self); }

float z_sapi_pos_x(ZGraphCtx *c) { ZMat4 m = z_entity_world_matrix(c->scene, c->self); return m.m[12]; }
float z_sapi_pos_y(ZGraphCtx *c) { ZMat4 m = z_entity_world_matrix(c->scene, c->self); return m.m[13]; }
float z_sapi_pos_z(ZGraphCtx *c) { ZMat4 m = z_entity_world_matrix(c->scene, c->self); return m.m[14]; }
void z_sapi_set_position3(ZGraphCtx *c, float x, float y, float z) { z_entity_set_world_position3(c->scene, c->self, z_v3(x, y, z)); }
void z_sapi_translate3(ZGraphCtx *c, float dx, float dy, float dz) {
    ZVec3 p = z_entity_world_position3(c->scene, c->self);
    z_entity_set_world_position3(c->scene, c->self, z_v3(p.x + dx, p.y + dy, p.z + dz));
}
void z_sapi_rotate3(ZGraphCtx *c, float x, float y, float z) { ZEntityData *d = self_data(c); if (d) { d->transform.rot_x += x; d->transform.rot_y += y; d->transform.rotation += z; } }
void z_sapi_set_rotation3(ZGraphCtx *c, float x, float y, float z) { ZEntityData *d = self_data(c); if (d) { d->transform.rot_x = x; d->transform.rot_y = y; d->transform.rotation = z; } }
void z_sapi_set_scale3(ZGraphCtx *c, float x, float y, float z) { ZEntityData *d = self_data(c); if (d) { d->transform.scale = z_v2(x, y); d->transform.scale_z = z; } }
void z_sapi_set_mesh_color(ZGraphCtx *c, float r, float g, float b) { ZEntityData *d = self_data(c); if (d && (d->mask & Z_COMP_MESH)) { d->mesh.color.r = r; d->mesh.color.g = g; d->mesh.color.b = b; } }
static ZBody3D *body3_of(ZGraphCtx *c) { ZEntityData *d = self_data(c); return d && (d->mask & Z_COMP_BODY3D) ? &d->body3d : NULL; }
void z_sapi_set_velocity3(ZGraphCtx *c, float x, float y, float z) { ZBody3D *b = body3_of(c); if (b) b->velocity = z_v3(x, y, z); }
void z_sapi_move3(ZGraphCtx *c, float x, float z) { ZBody3D *b = body3_of(c); if (b) { b->velocity.x = x; b->velocity.z = z; } }
void z_sapi_add_impulse3(ZGraphCtx *c, float x, float y, float z) {
    ZBody3D *b = body3_of(c);
    if (b && b->type == Z_BODY_DYNAMIC && b->mass > 0) b->velocity = z_v3_add(b->velocity, z_v3(x / b->mass, y / b->mass, z / b->mass));
}
float z_sapi_vel_y3(ZGraphCtx *c) { ZBody3D *b = body3_of(c); return b ? b->velocity.y : 0; }
static bool ray3(ZGraphCtx *c, float dx, float dy, float dz, float dist, ZRayHit3D *hit) {
    return z_physics3d_raycast(c->scene, z_entity_world_position3(c->scene, c->self), z_v3(dx, dy, dz), dist, ~0u, c->self, hit);
}
float z_sapi_raycast3_hit(ZGraphCtx *c, float dx, float dy, float dz, float dist) { ZRayHit3D h; return ray3(c, dx, dy, dz, dist, &h) ? 1.0f : 0.0f; }
float z_sapi_raycast3_distance(ZGraphCtx *c, float dx, float dy, float dz, float dist) { ZRayHit3D h; return ray3(c, dx, dy, dz, dist, &h) ? h.distance : -1.0f; }
float z_sapi_is_grounded3(ZGraphCtx *c) {
    ZEntityData *d = self_data(c);
    if (!d || !(d->mask & Z_COMP_COLLIDER3D)) return 0.0f;
    const ZCollider3D *col = &d->collider3d;
    float sy = fabsf(z_entity_get_const(c->scene, c->self) ? hypotf(0, 1) : 1);
    ZMat4 w = z_entity_world_matrix(c->scene, c->self);
    float scale_y = z_v3_len(z_v3(w.m[4], w.m[5], w.m[6]));
    float half = (col->shape == Z_SHAPE3_BOX ? col->size.y * 0.5f : col->shape == Z_SHAPE3_SPHERE ? col->radius : col->height * 0.5f) * scale_y;
    (void)sy;
    ZRayHit3D h;
    return ray3(c, 0, -1, 0, half + 0.08f, &h) && h.normal.y > 0.5f ? 1.0f : 0.0f;
}
void z_sapi_nav_move3(ZGraphCtx *c, float tx, float ty, float tz, float speed) {
    ZBody3D *b = body3_of(c);
    if (!b) return;
    const ZNavMesh *nav = z_navmesh_for(c->scene, z_navmesh_first_entity(c->scene));
    ZVec3 pos = z_entity_world_position3(c->scene, c->self), pts[48];
    int n = nav ? z_navmesh_find_path(nav, pos, z_v3(tx, ty, tz), pts, 48) : 0;
    ZVec3 aim = n >= 2 ? pts[1] : z_v3(tx, ty, tz);
    ZVec3 d = z_v3(aim.x - pos.x, 0, aim.z - pos.z);
    float l = z_v3_len(d);
    if (n == 0 || l < 0.1f) { b->velocity.x = b->velocity.z = 0; return; }
    b->velocity.x = d.x / l * speed; b->velocity.z = d.z / l * speed;
}
void z_sapi_play_model_anim(ZGraphCtx *c, const char *name, float speed) {
    ZEntityData *d = self_data(c);
    if (!d || !(d->mask & Z_COMP_MESH)) return;
    if (!name || strlen(name) >= sizeof d->mesh.anim) { z_log_at(Z_LOG_WARN,"game","script",d->name,"Invalid model animation name"); return; }
    if (strcmp(d->mesh.anim, name) != 0) { snprintf(d->mesh.anim, sizeof d->mesh.anim, "%s", name); d->mesh.anim_time = 0; }
    d->mesh.anim_speed = speed; d->mesh.anim_playing = true; d->mesh.anim_loop = true;
}
void z_sapi_set_position(ZGraphCtx *c, float x, float y) { z_entity_set_world_position(c->scene, c->self, z_v2(x, y)); }
void z_sapi_translate(ZGraphCtx *c, float dx, float dy) {
    ZMat4 m = z_entity_world_matrix(c->scene, c->self);
    z_entity_set_world_position(c->scene, c->self, z_v2(m.m[12] + dx, m.m[13] + dy));
}
float z_sapi_rotation(ZGraphCtx *c) { ZEntityData *d = self_data(c); return d ? d->transform.rotation : 0; }
void z_sapi_set_rotation(ZGraphCtx *c, float deg) { ZEntityData *d = self_data(c); if (d) d->transform.rotation = deg; }
void z_sapi_rotate(ZGraphCtx *c, float deg) { ZEntityData *d = self_data(c); if (d) d->transform.rotation += deg; }
void z_sapi_set_scale(ZGraphCtx *c, float x, float y) { ZEntityData *d = self_data(c); if (d) d->transform.scale = z_v2(x, y); }

static void queue_destroy(ZRuntime *rt, ZEntity e) {
    if (!e) return;
    if (rt->destroy_count == rt->destroy_cap) {
        rt->destroy_cap = rt->destroy_cap ? rt->destroy_cap * 2 : 16;
        rt->destroy_list = z_realloc(rt->destroy_list, sizeof(ZEntity) * (size_t)rt->destroy_cap);
    }
    rt->destroy_list[rt->destroy_count++] = e;
}
void z_sapi_destroy_self(ZGraphCtx *c) { queue_destroy(c->rt, c->self); }
void z_sapi_destroy_other(ZGraphCtx *c) { queue_destroy(c->rt, c->other); }
void z_sapi_set_active(ZGraphCtx *c, float a) { ZEntityData *d = self_data(c); if (d) d->active = a != 0.0f; }

float z_sapi_vel_x(ZGraphCtx *c) { ZEntityData *d = self_data(c); return d ? d->body.velocity.x : 0; }
float z_sapi_vel_y(ZGraphCtx *c) { ZEntityData *d = self_data(c); return d ? d->body.velocity.y : 0; }
static ZRigidbody *body_of(ZGraphCtx *c) {
    ZEntityData *d = self_data(c);
    return d && (d->mask & Z_COMP_RIGIDBODY) ? &d->body : NULL;
}
void z_sapi_set_velocity(ZGraphCtx *c, float x, float y) { ZRigidbody *b = body_of(c); if (b) b->velocity = z_v2(x, y); }
void z_sapi_set_vel_x(ZGraphCtx *c, float x) { ZRigidbody *b = body_of(c); if (b) b->velocity.x = x; }
void z_sapi_set_vel_y(ZGraphCtx *c, float y) { ZRigidbody *b = body_of(c); if (b) b->velocity.y = y; }
void z_sapi_add_impulse(ZGraphCtx *c, float x, float y) {
    ZRigidbody *b = body_of(c);
    if (b && b->type == Z_BODY_DYNAMIC && b->mass > 0) b->velocity = z_v2_add(b->velocity, z_v2(x / b->mass, y / b->mass));
}
void z_sapi_set_color(ZGraphCtx *c, float r, float g, float b, float a) {
    ZEntityData *d = self_data(c);
    if (d && (d->mask & Z_COMP_SPRITE)) d->sprite.color = (ZColor){r, g, b, a};
}

void z_sapi_play_sound(ZGraphCtx *c, const char *clip, float volume) { (void)c; z_audio_play_asset(clip, volume, -1); }
void z_sapi_play_music(ZGraphCtx *c, const char *clip, float volume, float fade) { (void)c; z_audio_music_play(z_audio_clip_get(clip), volume, fade); }
void z_sapi_stop_music(ZGraphCtx *c, float fade) { (void)c; z_audio_music_stop(fade); }
void z_sapi_set_bus_volume(ZGraphCtx *c, const char *bus, float volume) { (void)c; z_audio_set_bus_volume(z_audio_bus_from_name(bus), volume); }
void z_sapi_stop_sounds(ZGraphCtx *c) { (void)c; z_audio_stop_all(); }
void z_sapi_play_animation(ZGraphCtx *c, const char *clip) {
    ZEntityData *d = self_data(c);
    if (!d) return;
    if (!(d->mask & Z_COMP_ANIMATOR)) z_entity_add_animator(d);
    if (strcmp(d->animator.clip, clip) != 0) { snprintf(d->animator.clip, sizeof d->animator.clip, "%s", clip); d->animator.time = 0; }
    else if (!d->animator.playing) d->animator.time = 0;   /* restart a finished clip */
    d->animator.playing = true;
}
void z_sapi_stop_animation(ZGraphCtx *c) { ZEntityData *d = self_data(c); if (d && (d->mask & Z_COMP_ANIMATOR)) d->animator.playing = false; }
void z_sapi_set_anim_speed(ZGraphCtx *c, float s) { ZEntityData *d = self_data(c); if (d && (d->mask & Z_COMP_ANIMATOR)) d->animator.speed = s; }
void z_sapi_set_flip_x(ZGraphCtx *c, float f) { ZEntityData *d = self_data(c); if (d && (d->mask & Z_COMP_SPRITE)) d->sprite.flip_x = f != 0.0f; }

static ZEntity find_by_name(const ZScene *s, const char *name) {
    for (int i = 0; i < s->count; i++)
        if (s->slots[i].alive && !strcmp(s->slots[i].name, name)) return z_entity_handle(&s->slots[i], i);
    return Z_NULL_ENTITY;
}

void z_sapi_set_ui_text(ZGraphCtx *c, const char *target, const char *prefix, float value) {
    ZEntity e = target[0] ? find_by_name(c->scene, target) : c->self;
    ZEntityData *d = z_entity_get(c->scene, e);
    if (d && (d->mask & Z_COMP_UI)) snprintf(d->ui.text, sizeof d->ui.text, "%s%g", prefix, value);
}
void z_sapi_set_language(ZGraphCtx *c, const char *language) { (void)c; z_loc_set_language(language); }
void z_sapi_move_along_path(ZGraphCtx *c, const char *tilemap, float tx, float ty, float speed) {
    ZRigidbody *b = body_of(c);
    if (!b) return;
    ZPathGrid g;
    if (!z_path_grid_from_tilemap(&g, c->scene, find_by_name(c->scene, tilemap))) return;
    ZMat4 m = z_entity_world_matrix(c->scene, c->self);
    ZVec2 pos = z_v2(m.m[12], m.m[13]), pts[64];
    int n = z_path_find(&g, pos, z_v2(tx, ty), true, true, pts, 64);
    z_path_grid_free(&g);
    ZVec2 aim = z_v2(tx, ty);
    if (n >= 2) aim = pts[1];
    ZVec2 d = z_v2_sub(aim, pos);
    float len = z_v2_len(d);
    if (n == 0 || len < 0.05f) { b->velocity = z_v2(0, 0); return; }
    b->velocity = z_v2_mul(d, speed / len);
}
void z_sapi_set_anim_param(ZGraphCtx *c, const char *target, const char *param, float value) {
    ZEntityData *d = target[0] ? z_entity_get(c->scene, find_by_name(c->scene, target)) : self_data(c);
    if (d && (d->mask & Z_COMP_ANIMATOR)) z_animator_set_param(&d->animator, param, value);
}
static char *text_var(ZGraphCtx *c, const char *name, bool create) {
    ZScript *sc = c->script;
    for (int i = 0; i < Z_SCRIPT_MAX_TEXTS; i++) if (sc->texts[i].name[0] && !strcmp(sc->texts[i].name, name)) return sc->texts[i].value;
    if (!create) return NULL;
    for (int i = 0; i < Z_SCRIPT_MAX_TEXTS; i++)
        if (!sc->texts[i].name[0]) { snprintf(sc->texts[i].name, sizeof sc->texts[i].name, "%s", name); sc->texts[i].value[0] = 0; return sc->texts[i].value; }
    return NULL;
}
void z_sapi_text_set(ZGraphCtx *c, const char *var, const char *value) { char *v = text_var(c, var, true); if (v) snprintf(v, 64, "%.63s", value); }
void z_sapi_text_from_ui(ZGraphCtx *c, const char *var, const char *target) {
    const ZEntityData *d = z_entity_get_const(c->scene, target[0] ? find_by_name(c->scene, target) : c->self);
    char *v = text_var(c, var, true);
    if (v && d && (d->mask & Z_COMP_UI)) snprintf(v, 64, "%.63s", d->ui.text);
}
void z_sapi_text_to_ui(ZGraphCtx *c, const char *var, const char *target) {
    ZEntityData *d = z_entity_get(c->scene, target[0] ? find_by_name(c->scene, target) : c->self);
    char *v = text_var(c, var, false);
    if (d && (d->mask & Z_COMP_UI)) snprintf(d->ui.text, sizeof d->ui.text, "%s", v ? v : "");
}
void z_sapi_text_to_save(ZGraphCtx *c, const char *var, const char *key) { char *v = text_var(c, var, false); z_save_set_string(key, v ? v : ""); }
void z_sapi_text_from_save(ZGraphCtx *c, const char *var, const char *key) {
    char *v = text_var(c, var, true);
    if (v) snprintf(v, 64, "%.63s", z_save_get_string(key, ""));
}
float z_sapi_text_equals(ZGraphCtx *c, const char *var, const char *value) { char *v = text_var(c, var, false); return strcmp(v ? v : "", value) == 0 ? 1.0f : 0.0f; }
float z_sapi_text_length(ZGraphCtx *c, const char *var) { char *v = text_var(c, var, false); return v ? (float)strlen(v) : 0.0f; }
float z_sapi_integer(float v){return isfinite(v)?truncf(z_clamp(v,-16777216.f,16777216.f)):0;}
static int array_index(float f,int max){return isfinite(f)&&f>=0&&f<max&&floorf(f)==f?(int)f:-1;}
float z_sapi_array_get(ZGraphCtx*c,float a,float i){int x=array_index(a,4),y=array_index(i,32);return x>=0&&y>=0?c->script->arrays[x][y]:0;}
void z_sapi_array_set(ZGraphCtx*c,float a,float i,float v){int x=array_index(a,4),y=array_index(i,32);if(x>=0&&y>=0&&isfinite(v))c->script->arrays[x][y]=v;}
void z_sapi_array_clear(ZGraphCtx*c,float a){int x=array_index(a,4);if(x>=0)memset(c->script->arrays[x],0,sizeof c->script->arrays[x]);}
void z_sapi_render_save(ZGraphCtx*c,const char*p){if(z_script_quality_save(c->scene,p))z_save_flush();}
void z_sapi_render_load(ZGraphCtx*c,const char*p){z_script_quality_load(c->scene,p);}
void z_sapi_render_set(ZGraphCtx*c,const char*k,float v){z_runtime_render_set(c->scene,k,v);}
float z_sapi_render_get(ZGraphCtx*c,const char*k,float v){return z_runtime_render_get(c->scene,k,v);}
void z_sapi_lut_set(ZGraphCtx*c,const char*p,float v){z_runtime_lut_set(c->scene,p,v);}
void z_sapi_file_read_project(ZGraphCtx*c,const char*p,const char*v){char text[64];if(z_script_file_read(false,p,text,sizeof text))z_sapi_text_set(c,v,text);}
void z_sapi_file_read_user(ZGraphCtx*c,const char*p,const char*v){char text[64];if(z_script_file_read(true,p,text,sizeof text))z_sapi_text_set(c,v,text);}
void z_sapi_file_write_user(ZGraphCtx*c,const char*p,const char*v){char*t=text_var(c,v,false);if(t)z_script_file_write(p,t);}
void z_sapi_set_resolution(ZGraphCtx*c,float w,float h){if(isfinite(w)&&isfinite(h)&&w>=320&&w<=7680&&h>=200&&h<=4320){c->rt->resolution_w=(int)w;c->rt->resolution_h=(int)h;z_save_set_float("__graphics.width",w);z_save_set_float("__graphics.height",h);}}

void z_sapi_save_ui_text(ZGraphCtx *c, const char *target, const char *key) {
    const ZEntityData *d = z_entity_get_const(c->scene, target[0] ? find_by_name(c->scene, target) : c->self);
    if (d && (d->mask & Z_COMP_UI)) z_save_set_string(key, d->ui.text);
}
void z_sapi_set_ui_value(ZGraphCtx *c, const char *target, float value) {
    ZEntityData *d = z_entity_get(c->scene, target[0] ? find_by_name(c->scene, target) : c->self);
    if (!d || !(d->mask & Z_COMP_UI)) return;
    if (d->ui.type == Z_UI_TOGGLE) d->ui.checked = value != 0.0f;
    else d->ui.value = z_clamp(value, d->ui.min_value, d->ui.max_value);
}
float z_sapi_get_ui_value(ZGraphCtx *c, const char *target) {
    const ZEntityData *d = z_entity_get_const(c->scene, target[0] ? find_by_name(c->scene, target) : c->self);
    if (!d || !(d->mask & Z_COMP_UI)) return 0.0f;
    return d->ui.type == Z_UI_TOGGLE ? (d->ui.checked ? 1.0f : 0.0f) : d->ui.value;
}
void z_sapi_set_active_by_name(ZGraphCtx *c, const char *target, float active) {
    ZEntityData *d = z_entity_get(c->scene, find_by_name(c->scene, target));
    if (d) d->active = active != 0.0f;
}
void z_sapi_spawn_prefab(ZGraphCtx *c, const char *prefab, float x, float y) {
    ZRuntime *rt = c->rt;
    if(rt->scene_closing)return;
    if (rt->spawn_count == rt->spawn_cap) {
        rt->spawn_cap = rt->spawn_cap ? rt->spawn_cap * 2 : 8;
        rt->spawn_list = z_realloc(rt->spawn_list, sizeof(ZSpawnRequest) * (size_t)rt->spawn_cap);
    }
    ZSpawnRequest *r = &rt->spawn_list[rt->spawn_count++];
    snprintf(r->path, sizeof r->path, "%s", prefab);
    r->pos = z_v2(x, y);
    r->scene_instance=z_sapi_scene_instance(c);
}
void z_sapi_load_scene(ZGraphCtx *c, const char *scene) { if(c->rt->scene_closing)return; snprintf(c->rt->pending_scene, sizeof c->rt->pending_scene, "%s", scene); }
void z_sapi_quit_game(ZGraphCtx *c) { c->rt->quit_requested = true; }

static ZEntity target_or_self(ZGraphCtx *c, const char *name) { return name[0] ? find_by_name(c->scene, name) : c->self; }

void z_sapi_play_particles(ZGraphCtx *c, const char *target) {
    ZEntity e = target_or_self(c, target);
    ZEntityData *d = z_entity_get(c->scene, e);
    if (d && (d->mask & Z_COMP_PARTICLES) && !d->particles.playing) z_particles_restart(c->scene, e);
}
void z_sapi_stop_particles(ZGraphCtx *c, const char *target) {
    ZEntityData *d = z_entity_get(c->scene, target_or_self(c, target));
    if (d && (d->mask & Z_COMP_PARTICLES)) d->particles.playing = false;
}
void z_sapi_emit_burst(ZGraphCtx *c, const char *target, float count) { z_particles_burst(c->scene, target_or_self(c, target), (int)count); }
void z_sapi_set_tile(ZGraphCtx *c, const char *target, float x, float y, float tile) {
    ZEntityData *d = z_entity_get(c->scene, target_or_self(c, target));
    if (d && (d->mask & Z_COMP_TILEMAP)) z_tilemap_set(&d->tilemap, (int)floorf(x), (int)floorf(y), (int)tile);
}
float z_sapi_get_tile(ZGraphCtx *c, const char *target, float x, float y) {
    const ZEntityData *d = z_entity_get_const(c->scene, target_or_self(c, target));
    return d && (d->mask & Z_COMP_TILEMAP) ? (float)z_tilemap_get(&d->tilemap, (int)floorf(x), (int)floorf(y)) : -1.0f;
}

void z_sapi_delay(ZGraphCtx *c, float seconds, int node_id) {
    ZRuntime *rt = c->rt;
    if(rt->scene_closing)return;
    if (rt->timer_count == rt->timer_cap) {
        rt->timer_cap = rt->timer_cap ? rt->timer_cap * 2 : 16;
        rt->timers = z_realloc(rt->timers, sizeof(ZTimer) * (size_t)rt->timer_cap);
    }
    rt->timers[rt->timer_count++] = (ZTimer){c->self, node_id, seconds > 0 ? seconds : 0,z_sapi_scene_instance(c)};
}
void z_sapi_cancel_delays(ZGraphCtx *c) {
    ZRuntime *rt = c->rt;
    int k = 0;
    for (int i = 0; i < rt->timer_count; i++) if (rt->timers[i].e != c->self || (!c->self && rt->timers[i].scene_instance != z_sapi_scene_instance(c))) rt->timers[k++] = rt->timers[i];
    rt->timer_count = k;
}
void z_sapi_play_timeline(ZGraphCtx *c, const char *target) {
    ZEntityData *d = z_entity_get(c->scene, target_or_self(c, target));
    if (d && (d->mask & Z_COMP_TIMELINE)) { d->timeline.time = 0; d->timeline.playing = true; d->timeline.started = true; }
}
void z_sapi_stop_timeline(ZGraphCtx *c, const char *target) {
    ZEntityData *d = z_entity_get(c->scene, target_or_self(c, target));
    if (d && (d->mask & Z_COMP_TIMELINE)) d->timeline.playing = false;
}

void z_sapi_camera_shake(ZGraphCtx *c, float amount) { z_camera_shake(c->scene, z_scene_primary_camera(c->scene), amount); }
void z_sapi_set_camera_zoom(ZGraphCtx *c, float size) {
    ZEntityData *d = z_entity_get(c->scene, z_scene_primary_camera(c->scene));
    if (d && size > 0.05f) d->camera.zoom_target = size;
}
void z_sapi_set_camera_target(ZGraphCtx *c, const char *name) {
    ZEntityData *d = z_entity_get(c->scene, z_scene_primary_camera(c->scene));
    if (!name || strlen(name) >= sizeof d->camera.follow) { z_log_at(Z_LOG_WARN,"game","script",d->name,"Invalid camera target name"); return; }
    if (d) snprintf(d->camera.follow, sizeof d->camera.follow, "%s", name);
}
void z_sapi_set_light_intensity(ZGraphCtx *c, const char *target, float v) {
    ZEntityData *d = z_entity_get(c->scene, target_or_self(c, target));
    if (d && (d->mask & Z_COMP_LIGHT)) d->light.intensity = v < 0 ? 0 : v;
}

void z_sapi_set_saved(ZGraphCtx *c, const char *key, float v) { (void)c; z_save_set_float(key, v); }
float z_sapi_get_saved(ZGraphCtx *c, const char *key, float fallback) { (void)c; return z_save_get_float(key, fallback); }
float z_sapi_has_saved(ZGraphCtx *c, const char *key) { (void)c; return z_save_has(key) ? 1.0f : 0.0f; }
void z_sapi_save_to_disk(ZGraphCtx *c) { (void)c; z_save_flush(); }
void z_sapi_load_slot(ZGraphCtx *c, float slot) { (void)c; z_save_select_slot((int)slot); }
void z_sapi_delete_save(ZGraphCtx *c, float slot) { (void)c; z_save_delete_slot((int)slot); }
void z_sapi_set_fullscreen(ZGraphCtx *c, float on) { c->rt->fullscreen_request = on != 0.0f ? 1 : 0; }
void z_sapi_set_volume(ZGraphCtx *c, float v) { (void)c; z_audio_set_master_volume(v); }

float z_sapi_key_down(ZGraphCtx *c, int key) {
    return c->rt->input && key > 0 && key < Z_KEY_COUNT && c->rt->input->key_down[key] ? 1.0f : 0.0f;
}
float z_sapi_key_axis(ZGraphCtx *c, int neg, int pos) { return z_sapi_key_down(c, pos) - z_sapi_key_down(c, neg); }
float z_sapi_action_value(ZGraphCtx *c, const char *a) { return c->rt->actions ? z_input_value(c->rt->actions, a) : 0.0f; }
float z_sapi_action_down(ZGraphCtx *c, const char *a) { return c->rt->actions && z_input_down(c->rt->actions, a) ? 1.0f : 0.0f; }
float z_sapi_action_pressed(ZGraphCtx *c, const char *a) { return c->rt->actions && z_input_pressed(c->rt->actions, a) ? 1.0f : 0.0f; }
float z_sapi_action_axis(ZGraphCtx *c, const char *neg, const char *pos) { return c->rt->actions ? z_input_axis(c->rt->actions, neg, pos) : 0.0f; }
static bool sapi_ray(ZGraphCtx *c, float dx, float dy, float dist, ZRayHit *hit) {
    ZMat4 m = z_entity_world_matrix(c->scene, c->self);
    return z_physics_raycast(c->scene, z_v2(m.m[12], m.m[13]), z_v2(dx, dy), dist, ~0u, c->self, hit);
}
float z_sapi_raycast_hit(ZGraphCtx *c, float dx, float dy, float dist) { ZRayHit h; return sapi_ray(c, dx, dy, dist, &h) ? 1.0f : 0.0f; }
float z_sapi_raycast_distance(ZGraphCtx *c, float dx, float dy, float dist) { ZRayHit h; return sapi_ray(c, dx, dy, dist, &h) ? h.distance : -1.0f; }
float z_sapi_other_name_is(ZGraphCtx *c, const char *name) {
    const ZEntityData *o = z_entity_get_const(c->scene, c->other);
    return o && strcmp(o->name, name) == 0 ? 1.0f : 0.0f;
}
float z_sapi_random(ZGraphCtx *c, float lo, float hi) {
    uint32_t *s = &c->rt->rng;
    *s = *s * 1664525u + 1013904223u;
    return lo + (hi - lo) * ((float)(*s >> 8) / 16777216.0f);
}
float z_sapi_divide(float a, float b) { return b != 0.0f ? a / b : 0.0f; }
float z_sapi_sqrt(float v) { return v > 0 ? sqrtf(v) : 0; }
void z_sapi_print(ZGraphCtx *c, const char *label, float value) {
    const ZEntityData *d = self_data(c);
    z_log_at(Z_LOG_INFO,"game","script",d ? d->name : "Scene", "%s%s%g",label,label[0] ? ": " : "",value);
}

/* ---------------------------------------------------------- interpreter */

typedef struct Interp {
    const ZGraph *g;
    ZGraphCtx *c;
    float loop_idx[Z_GRAPH_MAX_NODES];
    int steps;
    ZFunctionResult function_results[Z_GRAPH_MAX_NODES];
} Interp;

static float eval_out(Interp *I, const ZGraphNode *n, int pin, int depth);
static void run_from(Interp*,const ZGraphNode*,int,int);
static ZFunctionResult interpret_function(Interp *I,const char *name,const float args[4],int depth) {
    ZFunctionResult failure={{0,0},false};
    for(int i=0;i<I->g->node_count;i++)if(I->g->nodes[i].type==ZN_FUNCTION&&!strcmp(I->g->nodes[i].text,name)) {
        ZFunctionFrame *f=z_function_enter(I->c,I->g->vars,I->g->var_count,name,args);if(!f)return failure;
        run_from(I,&I->g->nodes[i],0,depth+1);return z_function_leave(I->c,f);
    }
    return failure;
}


static float eval_in(Interp *I, const ZGraphNode *n, int pin, int depth) {
    const ZGraphLink *l = z_graph_link_into(I->g, n->id, pin);
    if (l && depth < 64) {
        const ZGraphNode *src = z_graph_find_node(I->g, l->from_node);
        if (src) return eval_out(I, src, l->from_pin, depth + 1);
    }
    if(n->type==ZN_CALL_FUNCTION||n->type==ZN_PURE_CALL){ZPinType type=z_graph_pin_type(I->g,n,false,pin);if(type==Z_PIN_ENTITY||type==Z_PIN_WIDGET||type==Z_PIN_STRING||type==Z_PIN_ARRAY||type==Z_PIN_VEC3||type==Z_PIN_DOUBLE||type==Z_PIN_INT64||type==Z_PIN_ACTOR_CLASS||type==Z_PIN_STRUCT||type==Z_PIN_ENUM)return Z_FUNCTION_DEFAULT_WIRE;}
    return n->defaults[pin];
}

static float eval_out(Interp *I, const ZGraphNode *n, int pin, int depth) {
    ZGraphCtx *c = I->c;
#define IN(i) eval_in(I, n, i, depth)
    switch (n->type) {
    case ZN_TYPED_ARRAY_GET:return z_sapi_typed_array_get(c,IN(0),IN(1));
    case ZN_TYPED_ARRAY_WITH:return z_sapi_typed_array_with(c,IN(0),IN(1),IN(2));
    case ZN_TYPED_ARRAY_LENGTH:return z_sapi_typed_array_length(c,IN(0));
    case ZN_REFERENCE_GET:return z_sapi_reference_get(c,IN(0),n->text);
    case ZN_ACTOR_REFERENCE:return z_sapi_actor_find(c,n->text,IN(0),IN(1));
    case ZN_CLASS_LITERAL:return z_sapi_class_literal(c,n->text);
    case ZN_CLASS_MATCH:return z_sapi_class_match(c,IN(0),IN(1));
    case ZN_STRUCT_GET:{char field[32];snprintf(field,sizeof field,"#%d",n->ivalue);return z_sapi_struct_get(c,IN(0),n->ivalue>0?field:n->text);}
    case ZN_STRUCT_WITH:{char field[32];snprintf(field,sizeof field,"#%d",n->ivalue);return z_sapi_struct_with(c,IN(0),n->ivalue>0?field:n->text,IN(1));}
    case ZN_ENUM_EQUAL:return z_sapi_enum_equal(c,IN(0),IN(1));
    case ZN_PURE_CALL:{float args[4];for(int i=0;i<4;i++)args[i]=eval_in(I,n,i,depth);return interpret_function(I,n->text,args,depth).value[pin];}
    case ZN_CALL_FUNCTION:return I->function_results[n-I->g->nodes].value[pin-1];
    case ZN_OBJECT_VALID:return z_sapi_object_valid(c,IN(0),false);
    case ZN_WIDGET_VALID:return z_sapi_object_valid(c,IN(0),true);
    case ZN_ACTOR_IS_A:return z_sapi_actor_is_a(c,IN(0),n->text);
    case ZN_WIDGET_CREATE:return I->loop_idx[n-I->g->nodes]-1;
    case ZN_ACTOR_FIND:return z_sapi_actor_find(c,n->text,IN(0),IN(1));
    case ZN_ACTOR_COUNT:return z_sapi_actor_count(c,n->text,IN(0));
    case ZN_ACTOR_GET:return z_sapi_actor_get(c,IN(0),n->text,IN(1));
    case ZN_ON_UPDATE: return c->dt;
    case ZN_REPEAT: return I->loop_idx[n - I->g->nodes];
    case ZN_VALUE_LENGTH:return z_sapi_value_length(c,IN(0),n->text);
    case ZN_GET_VAR: return z_sapi_var_get(c,(unsigned)n->ivalue % Z_SCRIPT_MAX_VARS);
    case ZN_ADD: return IN(0) + IN(1);
    case ZN_SUB: return IN(0) - IN(1);
    case ZN_MUL: return IN(0) * IN(1);
    case ZN_DIV: return z_sapi_divide(IN(0), IN(1));
    case ZN_MIN: return fminf(IN(0), IN(1));
    case ZN_MAX: return fmaxf(IN(0), IN(1));
    case ZN_ABS: return fabsf(IN(0));
    case ZN_SIN: return sinf(IN(0));
    case ZN_COS: return cosf(IN(0));
    case ZN_SQRT: return z_sapi_sqrt(IN(0));
    case ZN_CLAMP: return z_clamp(IN(0), IN(1), IN(2));
    case ZN_LERP: return z_lerp(IN(0), IN(1), IN(2));
    case ZN_RANDOM: return z_sapi_random(c, IN(0), IN(1));
    case ZN_GREATER: return IN(0) > IN(1) ? 1.0f : 0.0f;
    case ZN_LESS: return IN(0) < IN(1) ? 1.0f : 0.0f;
    case ZN_EQUAL: return fabsf(IN(0) - IN(1)) < 0.0001f ? 1.0f : 0.0f;
    case ZN_AND: return (IN(0) != 0.0f && IN(1) != 0.0f) ? 1.0f : 0.0f;
    case ZN_OR: return (IN(0) != 0.0f || IN(1) != 0.0f) ? 1.0f : 0.0f;
    case ZN_NOT: return IN(0) != 0.0f ? 0.0f : 1.0f;
    case ZN_KEY_DOWN: return z_sapi_key_down(c, n->ivalue);
    case ZN_GET_UI_VALUE: return z_sapi_get_ui_value(c, n->text);
    case ZN_TEXT_EQUALS: return z_sapi_text_equals(c, n->text, n->text2);
    case ZN_SCENE_OBJECT:return z_sapi_scene_object(c,n->text);
    case ZN_SCENE_INSTANCE:return (float)z_sapi_scene_instance(c);
    case ZN_EVENT_VALUE: return c->event_value;
    case ZN_TO_INT: return z_sapi_integer(IN(0));
    case ZN_ARRAY_GET: return z_sapi_array_get(c,IN(0),IN(1));
    case ZN_RENDER_GET: return z_sapi_render_get(c,n->text,IN(0));
    case ZN_FLOOR: return floorf(IN(0));
    case ZN_CEIL: return ceilf(IN(0));
    case ZN_ATAN2: return atan2f(IN(0),IN(1));
    case ZN_MOD: {float b=IN(1);return b!=0?fmodf(IN(0),b):0;}
    case ZN_TEXT_LENGTH: return z_sapi_text_length(c, n->text);
    case ZN_ACTION_VALUE: return z_sapi_action_value(c, n->text);
    case ZN_ACTION_DOWN: return z_sapi_action_down(c, n->text);
    case ZN_ACTION_PRESSED: return z_sapi_action_pressed(c, n->text);
    case ZN_ACTION_AXIS: return z_sapi_action_axis(c, n->text, n->text2);
    case ZN_RAYCAST_HIT: return z_sapi_raycast_hit(c, IN(0), IN(1), IN(2));
    case ZN_RAYCAST_DISTANCE: return z_sapi_raycast_distance(c, IN(0), IN(1), IN(2));
    case ZN_KEY_AXIS: return z_sapi_key_axis(c, n->ivalue, n->ivalue2);
    case ZN_DELTA_TIME: return c->dt;
    case ZN_TIME: return (float)c->time;
    case ZN_GET_VEL_Y3: return z_sapi_vel_y3(c);
    case ZN_IS_GROUNDED3: return z_sapi_is_grounded3(c);
    case ZN_RAYCAST3_HIT: return z_sapi_raycast3_hit(c, IN(0), IN(1), IN(2), IN(3));
    case ZN_RAYCAST3_DISTANCE: return z_sapi_raycast3_distance(c, IN(0), IN(1), IN(2), IN(3));
    case ZN_GET_POS_Z: return z_sapi_pos_z(c);
    case ZN_GET_POS_X: return z_sapi_pos_x(c);
    case ZN_GET_POS_Y: return z_sapi_pos_y(c);
    case ZN_GET_ROTATION: return z_sapi_rotation(c);
    case ZN_GET_VEL_X: return z_sapi_vel_x(c);
    case ZN_GET_VEL_Y: return z_sapi_vel_y(c);
    case ZN_OTHER_NAME_IS: return z_sapi_other_name_is(c, n->text);
    case ZN_GET_SAVED: return z_sapi_get_saved(c, n->text, IN(0));
    case ZN_HAS_SAVED: return z_sapi_has_saved(c, n->text);
    case ZN_GET_TILE: return z_sapi_get_tile(c, n->text, IN(0), IN(1));
    default: (void)pin; return 0.0f;
    }
#undef IN
}

static void exec_node(Interp *I, int id, int depth);

static void run_from(Interp *I, const ZGraphNode *n, int out_pin, int depth) {
    const ZGraphLink *l = z_graph_link_from(I->g, n->id, out_pin);
    if (l) exec_node(I, l->to_node, depth + 1);
}

static ZScriptDebugHook g_debug;
static void *g_debug_user;
void z_script_set_debug_hook(ZScriptDebugHook hook, void *user) { g_debug = hook; g_debug_user = user; }

static void exec_node(Interp *I, int id, int depth) {
    const ZGraphNode *n = z_graph_find_node(I->g, id);
    if (!n || depth > Z_GRAPH_MAX_NODES || !z_function_step(I->c) || ++I->steps > 200000) return;
    if (g_debug) g_debug(g_debug_user, I->g->path, n->id);
    ZGraphCtx *c = I->c;
#define IN(i) eval_in(I, n, i, 0)
    switch (n->type) {
    case ZN_REFERENCE_SET:z_sapi_reference_set(c,IN(1),n->text,IN(2));break;
    case ZN_WIDGET_CREATE:I->loop_idx[n-I->g->nodes]=z_sapi_widget_create(c,n->text,IN(1))+1;break;
    case ZN_WIDGET_ATTACH:z_sapi_widget_attach(c,IN(1),IN(2));break;
    case ZN_WIDGET_REMOVE:z_sapi_widget_remove(c,IN(1));break;
    case ZN_BRANCH: run_from(I, n, IN(1) != 0.0f ? 0 : 1, depth); return;
    case ZN_SEQUENCE: for (int i = 0; i < 3; i++) run_from(I, n, i, depth); return;
    case ZN_REPEAT: {
        int count = z_sapi_repeat_count(IN(1));
        for (int i = 0; i < count && i < 100000 && I->c->rt->function_steps<=200000; i++) { I->loop_idx[n - I->g->nodes] = (float)i; run_from(I, n, 0, depth); }
        run_from(I, n, 1, depth);
        return;
    }
    case ZN_ARRAY_SET: z_sapi_array_set(c,IN(1),IN(2),IN(3)); break;
    case ZN_ARRAY_CLEAR: z_sapi_array_clear(c,IN(1)); break;
    case ZN_RENDER_SAVE: z_sapi_render_save(c,n->text);break;
    case ZN_RENDER_LOAD: z_sapi_render_load(c,n->text);break;
    case ZN_RENDER_SET: z_sapi_render_set(c,n->text,IN(1)); break;
    case ZN_LUT_SET: z_sapi_lut_set(c,n->text,IN(1)); break;
    case ZN_FILE_READ_PROJECT: z_sapi_file_read_project(c,n->text,n->text2);break;
    case ZN_FILE_READ_USER: z_sapi_file_read_user(c,n->text,n->text2);break;
    case ZN_FILE_WRITE_USER: z_sapi_file_write_user(c,n->text,n->text2);break;
    case ZN_SET_RESOLUTION: z_sapi_set_resolution(c,IN(1),IN(2));break;
    case ZN_TEXT_SET: z_sapi_text_set(c, n->text, n->text2); break;
    case ZN_TEXT_FROM_UI: z_sapi_text_from_ui(c, n->text, n->text2); break;
    case ZN_TEXT_TO_UI: z_sapi_text_to_ui(c, n->text, n->text2); break;
    case ZN_TEXT_TO_SAVE: z_sapi_text_to_save(c, n->text, n->text2); break;
    case ZN_TEXT_FROM_SAVE: z_sapi_text_from_save(c, n->text, n->text2); break;
    case ZN_CALL_FUNCTION: {float args[4];for(int i=0;i<4;i++)args[i]=eval_in(I,n,i+1,0);I->function_results[n-I->g->nodes]=interpret_function(I,n->text,args,depth);break;}
    case ZN_ACTOR_SET:z_sapi_actor_set(c,IN(1),n->text,IN(2),IN(3));break;
    case ZN_VALUE_TEXT_GET:case ZN_VALUE_TEXT_SET:z_sapi_value_text(c,IN(1),n->text,n->text2,IN(2),n->type==ZN_VALUE_TEXT_SET);break;
    case ZN_VALUE_COPY:z_sapi_value_copy(c,IN(1),n->text,n->text2);break;
    case ZN_SCENE_ADDITIVE:z_sapi_scene_additive(c,n->text);break;
    case ZN_SCENE_UNLOAD:z_sapi_scene_unload(c,IN(1));break;
    case ZN_VALUE_RESIZE:z_sapi_value_resize(c,IN(1),n->text,IN(2));break;
    case ZN_SET_VAR: z_sapi_var_set(c,(unsigned)n->ivalue % Z_SCRIPT_MAX_VARS, IN(1)); break;
    case ZN_SET_VELOCITY3: z_sapi_set_velocity3(c, IN(1), IN(2), IN(3)); break;
    case ZN_MOVE3: z_sapi_move3(c, IN(1), IN(2)); break;
    case ZN_ADD_IMPULSE3: z_sapi_add_impulse3(c, IN(1), IN(2), IN(3)); break;
    case ZN_NAV_MOVE3: z_sapi_nav_move3(c, IN(1), IN(2), IN(3), IN(4)); break;
    case ZN_PLAY_MODEL_ANIM: z_sapi_play_model_anim(c, n->text, IN(1)); break;
    case ZN_SET_POSITION3: z_sapi_set_position3(c, IN(1), IN(2), IN(3)); break;
    case ZN_TRANSLATE3: z_sapi_translate3(c, IN(1), IN(2), IN(3)); break;
    case ZN_ROTATE3: z_sapi_rotate3(c, IN(1), IN(2), IN(3)); break;
    case ZN_SET_ROTATION3: z_sapi_set_rotation3(c, IN(1), IN(2), IN(3)); break;
    case ZN_SET_SCALE3: z_sapi_set_scale3(c, IN(1), IN(2), IN(3)); break;
    case ZN_SET_MESH_COLOR: z_sapi_set_mesh_color(c, IN(1), IN(2), IN(3)); break;
    case ZN_SET_POSITION: z_sapi_set_position(c, IN(1), IN(2)); break;
    case ZN_TRANSLATE: z_sapi_translate(c, IN(1), IN(2)); break;
    case ZN_SET_ROTATION: z_sapi_set_rotation(c, IN(1)); break;
    case ZN_ROTATE: z_sapi_rotate(c, IN(1)); break;
    case ZN_SET_SCALE: z_sapi_set_scale(c, IN(1), IN(2)); break;
    case ZN_DESTROY_SELF: z_sapi_destroy_self(c); return;
    case ZN_DESTROY_OTHER: z_sapi_destroy_other(c); break;
    case ZN_SET_ACTIVE: z_sapi_set_active(c, IN(1)); break;
    case ZN_SET_VELOCITY: z_sapi_set_velocity(c, IN(1), IN(2)); break;
    case ZN_SET_VEL_X: z_sapi_set_vel_x(c, IN(1)); break;
    case ZN_SET_VEL_Y: z_sapi_set_vel_y(c, IN(1)); break;
    case ZN_ADD_IMPULSE: z_sapi_add_impulse(c, IN(1), IN(2)); break;
    case ZN_SET_COLOR: z_sapi_set_color(c, IN(1), IN(2), IN(3), IN(4)); break;
    case ZN_PLAY_MUSIC: z_sapi_play_music(c, n->text, IN(1), IN(2)); break;
    case ZN_STOP_MUSIC: z_sapi_stop_music(c, IN(1)); break;
    case ZN_SET_BUS_VOLUME: z_sapi_set_bus_volume(c, n->text, IN(1)); break;
    case ZN_PLAY_SOUND: z_sapi_play_sound(c, n->text, IN(1)); break;
    case ZN_STOP_SOUNDS: z_sapi_stop_sounds(c); break;
    case ZN_PLAY_ANIMATION: z_sapi_play_animation(c, n->text); break;
    case ZN_STOP_ANIMATION: z_sapi_stop_animation(c); break;
    case ZN_SET_ANIM_SPEED: z_sapi_set_anim_speed(c, IN(1)); break;
    case ZN_SET_FLIP_X: z_sapi_set_flip_x(c, IN(1)); break;
    case ZN_SET_UI_TEXT: z_sapi_set_ui_text(c, n->text, n->text2, IN(1)); break;
    case ZN_SET_LANGUAGE: z_sapi_set_language(c, n->text); break;
    case ZN_MOVE_ALONG_PATH: z_sapi_move_along_path(c, n->text, IN(1), IN(2), IN(3)); break;
    case ZN_SET_ANIM_PARAM: z_sapi_set_anim_param(c, n->text2, n->text, IN(1)); break;
    case ZN_SAVE_UI_TEXT: z_sapi_save_ui_text(c, n->text, n->text2); break;
    case ZN_SET_UI_VALUE: z_sapi_set_ui_value(c, n->text, IN(1)); break;
    case ZN_SET_ACTIVE_BY_NAME: z_sapi_set_active_by_name(c, n->text, IN(1)); break;
    case ZN_SPAWN_PREFAB: z_sapi_spawn_prefab(c, n->text, IN(1), IN(2)); break;
    case ZN_LOAD_SCENE: z_sapi_load_scene(c, n->text); return;
    case ZN_QUIT_GAME: z_sapi_quit_game(c); return;
    case ZN_PLAY_PARTICLES: z_sapi_play_particles(c, n->text); break;
    case ZN_STOP_PARTICLES: z_sapi_stop_particles(c, n->text); break;
    case ZN_EMIT_BURST: z_sapi_emit_burst(c, n->text, IN(1)); break;
    case ZN_SET_TILE: z_sapi_set_tile(c, n->text, IN(1), IN(2), IN(3)); break;
    case ZN_DELAY: z_sapi_delay(c, IN(1), n->id); return;
    case ZN_CANCEL_DELAYS: z_sapi_cancel_delays(c); break;
    case ZN_PLAY_TIMELINE: z_sapi_play_timeline(c, n->text); break;
    case ZN_STOP_TIMELINE: z_sapi_stop_timeline(c, n->text); break;
    case ZN_CAMERA_SHAKE: z_sapi_camera_shake(c, IN(1)); break;
    case ZN_SET_CAMERA_ZOOM: z_sapi_set_camera_zoom(c, IN(1)); break;
    case ZN_SET_CAMERA_TARGET: z_sapi_set_camera_target(c, n->text); break;
    case ZN_SET_LIGHT_INTENSITY: z_sapi_set_light_intensity(c, n->text, IN(1)); break;
    case ZN_SET_SAVED: z_sapi_set_saved(c, n->text, IN(1)); break;
    case ZN_SAVE_TO_DISK: z_sapi_save_to_disk(c); break;
    case ZN_LOAD_SLOT: z_sapi_load_slot(c, IN(1)); break;
    case ZN_DELETE_SAVE: z_sapi_delete_save(c, IN(1)); break;
    case ZN_SET_FULLSCREEN: z_sapi_set_fullscreen(c, IN(1)); break;
    case ZN_SET_VOLUME: z_sapi_set_volume(c, IN(1)); break;
    case ZN_PRINT: z_sapi_print(c, n->text, IN(1)); break;
    default: break;
    }
    run_from(I, n, 0, depth);
#undef IN
}

typedef enum Event { EV_START, EV_UPDATE, EV_COLLISION_ENTER, EV_COLLISION_EXIT, EV_TRIGGER_ENTER, EV_KEY, EV_UI_CLICK, EV_TIMER, EV_SCENE_END } Event;

static void interpret_timer(const ZGraph *g, ZGraphCtx *c, int node_id) {
    z_function_budget_reset(c);
    const ZGraphNode *n = z_graph_find_node(g, node_id);
    if (!n) return;
    Interp *I = z_alloc(sizeof *I);
    I->g = g; I->c = c;
    run_from(I, n, 0, 0);
    z_free(I);
}

static void interpret(const ZGraph *g, ZGraphCtx *c, Event ev, int key) {
    z_function_budget_reset(c);
    static const ZNodeType type_of[] = {ZN_ON_START, ZN_ON_UPDATE, ZN_ON_COLLISION_ENTER, ZN_ON_COLLISION_EXIT, ZN_ON_TRIGGER_ENTER, ZN_ON_KEY_PRESSED, ZN_ON_UI_CLICK, ZN_COUNT, ZN_ON_SCENE_END};
    Interp *I = z_alloc(sizeof *I);
    I->g = g; I->c = c;
    for (int i = 0; i < g->node_count; i++) {
        const ZGraphNode *n = &g->nodes[i];
        if (n->type != type_of[ev] || (ev == EV_KEY && n->ivalue != key)) continue;
        run_from(I, n, 0, 0);
    }
    z_free(I);
}

/* ------------------------------------------------ registry and graph cache */

static const ZScriptVTable *g_compiled[256];
static int g_compiled_count;

typedef struct CacheEntry { char path[256]; ZGraph graph; bool ok; } CacheEntry;
static CacheEntry *g_cache[128];
static int g_cache_count;
static bool g_cache_overflow;

void z_script_register(const ZScriptVTable *vt) {
    if (g_compiled_count < (int)Z_ARRAY_LEN(g_compiled)) g_compiled[g_compiled_count++] = vt;
}

void z_script_cache_clear(void) {
    z_prefab_cache_clear();
    for (int i = 0; i < g_cache_count; i++) { z_graph_free(&g_cache[i]->graph); z_free(g_cache[i]); }
    g_cache_count = 0;
    g_cache_overflow=false;
}

static const ZScriptVTable *find_compiled(const char *path) {
    path=z_asset_source(path);
    if(!path)return NULL;
    for (int i = 0; i < g_compiled_count; i++) if (strcmp(g_compiled[i]->path, path) == 0) return g_compiled[i];
    return NULL;
}

static const ZGraph *find_graph(const char *path) {
    if(!path||!*path)return NULL;
    for (int i = 0; i < g_cache_count; i++) if (strcmp(g_cache[i]->path, path) == 0) return g_cache[i]->ok ? &g_cache[i]->graph : NULL;
    if (g_cache_count >= (int)Z_ARRAY_LEN(g_cache)) {
        if(!g_cache_overflow){z_log_at(Z_LOG_ERROR,"game","script",path,"Graph cache capacity (128) reached; reduce live graph variants or use compiled scripts.");g_cache_overflow=true;}
        return NULL;
    }
    CacheEntry *e = z_alloc(sizeof *e);
    snprintf(e->path, sizeof e->path, "%s", path);
    z_graph_init(&e->graph, "");
    ZGraph local;z_graph_init(&local,"");
    char diagnostic[512]={0};int problem=-1;
    e->ok = z_graph_load(&local, path) && z_graph_resolve_checked(&local,&e->graph,&problem,diagnostic,sizeof diagnostic);
    z_graph_free(&local);
    g_cache[g_cache_count++] = e;
    if(!e->ok)z_log_at(Z_LOG_ERROR,"game","script",path,"Cannot load/validate graph (node %d): %s. Check Compile diagnostics; failure is cached until reload.",problem,*diagnostic?diagnostic:"missing or malformed graph");
    return e->ok ? &e->graph : NULL;
}

/* ------------------------------------------------------------- dispatch */

static void dispatch(ZRuntime *rt, ZEntity e, Event ev, ZEntity other, int key) {
    ZEntityData *d = z_entity_get(rt->scene, e);
    if (!d || !(d->mask & Z_COMP_SCRIPT) || !d->script.graph[0]) return;
    z_script_temporaries_clear(rt);
    ZGraphCtx c = {rt, rt->scene, e, other, &d->script, rt->dt, rt->time, 0};
    const ZScriptVTable *vt = find_compiled(d->script.graph);
    if (vt) {
        switch (ev) {
        case EV_START: if (vt->on_start) vt->on_start(&c); break;
        case EV_UPDATE: if (vt->on_update) vt->on_update(&c); break;
        case EV_COLLISION_ENTER: if (vt->on_collision_enter) vt->on_collision_enter(&c); break;
        case EV_COLLISION_EXIT: if (vt->on_collision_exit) vt->on_collision_exit(&c); break;
        case EV_TRIGGER_ENTER: if (vt->on_trigger_enter) vt->on_trigger_enter(&c); break;
        case EV_KEY: if (vt->on_key_pressed) vt->on_key_pressed(&c, key); break;
        case EV_UI_CLICK: if (vt->on_ui_click) vt->on_ui_click(&c); break;
        case EV_TIMER: if (vt->on_timer) vt->on_timer(&c, key); break;
        case EV_SCENE_END: break; /* Scene lifecycle is dispatched by scene_program_event. */
        }
        return;
    }
    const ZGraph *g = find_graph(d->script.graph);
    if (!g) return;
    if (ev == EV_TIMER) interpret_timer(g, &c, key); else interpret(g, &c, ev, key);
}

static void timeline_named(ZScene*s,ZEntity e,const char*name,float value,void*user){
    ZRuntime*rt=user;ZEntityData*d=z_entity_get(s,e);if(!d||!(d->mask&Z_COMP_SCRIPT))return;
    ZGraphCtx c={rt,s,e,Z_NULL_ENTITY,&d->script,rt->dt,rt->time,value};
    const ZScriptVTable*vt=find_compiled(d->script.graph);if(vt&&vt->on_named){vt->on_named(&c,name);return;}
    const ZGraph*g=find_graph(d->script.graph);if(!g)return;
    Interp interpreter={0};interpreter.g=g;interpreter.c=&c;
    z_function_budget_reset(&c);float args[4]={0};(void)interpret_function(&interpreter,name,args,0);
}
static void init_state(ZRuntime *rt, ZScript *state) {
    memset(state->values,0,sizeof state->values);
    memset(state->value_names,0,sizeof state->value_names);
    memset(state->texts,0,sizeof state->texts);
    state->value_count=0;
    memset((*state).vars,0,sizeof (*state).vars);
    memset((*state).arrays,0,sizeof (*state).arrays);
    const ZScriptVTable *vt=find_compiled((*state).graph);
    const ZGraph *g=vt && vt->init ? NULL : find_graph((*state).graph);
    if(vt&&vt->init)vt->init(&(*state));
    else if(g)for(int i=0;i<g->var_count;i++){char encoded[5000];ZValue v=g->vars[i].value;if(v.type==Z_VALUE_FLOAT)v.number[0]=g->vars[i].def;if(z_value_encode(&v,encoded,sizeof encoded))z_script_value_init(&(*state),i,g->vars[i].role?"":g->vars[i].name,encoded);}
    for(int i=0;i<(*state).exposed_count&&i<Z_SCRIPT_MAX_VARS;i++)for(int j=0;j<(*state).value_count;j++)if(!strcmp((*state).exposed[i].name,(*state).value_names[j])){if((*state).exposed[i].typed&&(*state).exposed[i].data.type==(*state).values[j].type)(*state).values[j]=(*state).exposed[i].data;else z_value_number(&(*state).values[j],(*state).exposed[i].value,0);(*state).vars[j]=(*state).values[j].type==Z_VALUE_INT64?(float)(*state).values[j].integer[0]:(float)(*state).values[j].number[0];}
    (void)rt;
}

#include "scene_programs.inc"

void z_runtime_init(ZRuntime *rt, ZScene *scene, const ZInput *input) {
    memset(rt, 0, sizeof *rt);
    rt->scene = scene;
    rt->ui=z_ui_runtime_create(scene);
    rt->ai=z_ai_runtime_create();
    rt->input = input;
    rt->rng = 0x2545F491u;
    rt->fullscreen_request = -1;
    z_physics_init(&rt->physics);
    z_physics3d_init(&rt->physics3d);
}

void z_runtime_apply_settings(ZRuntime *rt, const ZProjectSettings *st) {
    rt->physics.gravity = st->gravity;
    rt->physics.iterations = st->physics_iterations;
    rt->physics.fixed_dt = st->physics_step > 0.001f ? st->physics_step : 1.0f / 60.0f;
}

void z_runtime_free(ZRuntime *rt) {
    z_runtime_scene_will_change(rt);
    z_ui_runtime_free(rt->ui);
    z_ai_runtime_free(rt->ai);
    for(int i=0;i<rt->scene->count;i++){ZEntityData *d=&rt->scene->slots[i];if(d->audio.stream){z_audio_stream_close(d->audio.stream);d->audio.stream=NULL;}}
    z_audio_stop_all();
    z_particles_reset();
    z_physics_free(&rt->physics);
    z_physics3d_free(&rt->physics3d);
    z_free(rt->destroy_list);
    z_free(rt->spawn_list);
    z_free(rt->timers);
    z_free(rt->temporary_values);
    memset(rt, 0, sizeof *rt);
}

static void flush_destroys(ZRuntime *rt) {
    for (int i = 0; i < rt->destroy_count; i++) z_entity_destroy(rt->scene, rt->destroy_list[i]);
    rt->destroy_count = 0;
    /* spawns are deferred too: creating entities may move the scene's slot array */
    for (int i = 0; i < rt->spawn_count; i++) {
        ZEntity e = z_prefab_instantiate(rt->scene, rt->spawn_list[i].path, Z_NULL_ENTITY);
        if (e) {
            z_entity_set_world_position(rt->scene, e, rt->spawn_list[i].pos);
            scene_programs_spawn_scope(rt->scene,e,rt->spawn_list[i].scene_instance);
        }
    }
    rt->spawn_count = 0;
}

void z_runtime_scene_changed(ZRuntime *rt) {
    scene_programs_dispose(rt);
    rt->scene_closing=false;
    memset(rt->actor_handles,0,sizeof rt->actor_handles);
    memset(rt->actor_tokens,0,sizeof rt->actor_tokens);
    memset(rt->actor_identities,0,sizeof rt->actor_identities);
    for(int i=0;i<rt->scene->count;i++){rt->scene->slots[i].script.started=false;rt->scene->slots[i].script.initialized=false;}
    z_ui_runtime_free(rt->ui);rt->ui=z_ui_runtime_create(rt->scene);z_ui_layout_invalidate();
    z_ai_runtime_free(rt->ai);rt->ai=z_ai_runtime_create();
    rt->timer_count = 0;
    rt->destroy_count = 0;
    rt->spawn_count = 0;
    z_physics_reset(&rt->physics);
    z_physics3d_reset(&rt->physics3d);
    z_particles_reset();
}

static void run_timers(ZRuntime *rt, float dt) {
    ZTimer due[64];
    int nd = 0, k = 0;
    for (int i = 0; i < rt->timer_count; i++) {
        ZTimer t = rt->timers[i];
        t.remaining -= dt;
        if (t.remaining <= 0 && nd < 64) due[nd++] = t; else rt->timers[k++] = t;
    }
    rt->timer_count = k;
    for (int i = 0; i < nd; i++) {
        if(due[i].e) dispatch(rt, due[i].e, EV_TIMER, Z_NULL_ENTITY, due[i].id);
        else scene_programs_timer(rt,due[i].scene_instance,due[i].id);
    }   /* may schedule new timers */
}

void z_runtime_update(ZRuntime *rt, float dt) {
    ZScene *s = rt->scene;
    rt->dt = dt;
    rt->time += dt;
    scene_programs_sync(rt);

    for (int i = 0; i < s->count; i++) {
        ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_SCRIPT) || d->script.initialized || !d->active) continue;
        d->script.initialized = true;
        init_state(rt, &d->script);
    }
    scene_programs_begin(rt);
    for(int i=0;i<s->count;i++) { ZEntityData*d=&s->slots[i];
        if(!d->alive||!d->active||!(d->mask&Z_COMP_SCRIPT)||!d->script.initialized||d->script.started)continue;
        d->script.started=true;
        dispatch(rt, z_entity_handle(d, i), EV_START, Z_NULL_ENTITY, 0);
    }
    for (int i = 0; i < s->count; i++) {   /* audio sources that start with the scene */
        ZEntityData *d = &s->slots[i];
        if (!d->alive || !d->active || !(d->mask & Z_COMP_AUDIO) || d->audio.started) continue;
        d->audio.started = true;
        if (d->audio.play_on_start) {
            ZAudioPlay pl = z_audio_play_defaults();
            pl.volume = d->audio.volume; pl.loop = d->audio.loop; pl.bus = d->audio.bus;
            bool streaming=d->audio.streaming;d->audio.asset_gain=1;
            ZAudioAssetSettings defaults;z_audio_asset_defaults(&defaults);
            if(d->audio.use_asset_defaults) {
                if(!z_audio_asset_settings_load(&defaults,d->audio.clip)){Z_WARN("[Audio] Invalid source defaults: %s",d->audio.clip);continue;}
                d->audio.asset_gain=defaults.volume;
                pl.volume*=defaults.volume;pl.pitch=defaults.pitch;pl.pan=defaults.pan;pl.loop=defaults.loop;pl.bus=defaults.bus;streaming=defaults.streaming;
            }
            if(streaming){d->audio.stream=z_audio_stream_open(d->audio.clip,pl.loop);d->audio.voice=z_audio_stream_play_ex(d->audio.stream,pl,0);}
            else d->audio.voice = z_audio_play_ex(z_audio_clip_get(d->audio.clip), pl);
            if(d->audio.voice&&d->audio.use_asset_defaults)z_audio_voice_priority(d->audio.voice,defaults.priority);
        }
    }
    {   /* positional sources follow the listener (primary camera) */
        ZEntity cam = z_scene_primary_camera(s);
        ZVec3 override_pos,override_right,override_up;
        bool overridden=z_audio_listener_get(s,&override_pos,&override_right,&override_up);
        if (cam||overridden) {
            ZMat4 cm = cam?z_entity_world_matrix(s, cam):z_mat4_identity();
            bool three_d = overridden||z_scene_is_3d(s);
            ZVec3 lpos = overridden?override_pos:z_v3(cm.m[12], cm.m[13], cm.m[14]), lright = overridden?override_right:z_v3_norm(z_mat4_dir3(cm, z_v3(1, 0, 0)));
            for (int i = 0; i < s->count; i++) {
                ZEntityData *d = &s->slots[i];
                if (!d->alive || !(d->mask & Z_COMP_AUDIO) || !d->audio.spatial || !d->audio.voice) continue;
                ZMat4 sm = z_entity_world_matrix(s, z_entity_handle(d, i));
                float vol, pan;
                if (three_d) z_audio_spatial3(lpos, lright, z_v3(sm.m[12], sm.m[13], sm.m[14]), d->audio.min_dist, d->audio.max_dist, &vol, &pan);
                else z_audio_spatial(z_v2(cm.m[12], cm.m[13]), z_v2(sm.m[12], sm.m[13]), d->audio.min_dist, d->audio.max_dist, &vol, &pan);
                z_audio_voice_set_volume(d->audio.voice, d->audio.volume * d->audio.asset_gain * vol);
                z_audio_voice_set_pan(d->audio.voice, pan);
                if(three_d&&d->audio.hrtf){ZVec3 delta=z_v3_sub(z_v3(sm.m[12],sm.m[13],sm.m[14]),lpos);ZVec3 up=overridden?override_up:z_v3_norm(z_mat4_dir3(cm,z_v3(0,1,0))),back=overridden?z_v3_cross(lright,up):z_v3_norm(z_mat4_dir3(cm,z_v3(0,0,1)));
                    z_audio_voice_direction(d->audio.voice,z_v3(z_v3_dot(delta,lright),z_v3_dot(delta,up),z_v3_dot(delta,back)),true); }
            }
        }
    }
    if (rt->input) {
        for (int k = 1; k < Z_KEY_COUNT; k++) {
            if (!rt->input->key_pressed[k]) continue;
            for (int i = 0; i < s->count; i++) {
                ZEntityData *d = &s->slots[i];
                if (d->alive && d->active && (d->mask & Z_COMP_SCRIPT)) dispatch(rt, z_entity_handle(d, i), EV_KEY, Z_NULL_ENTITY, k);
            }
        }
    }
    scene_programs_update(rt);
    Z_PROF("scripts") for (int i = 0; i < s->count; i++) {
        ZEntityData *d = &s->slots[i];
        if (d->alive && d->active && (d->mask & Z_COMP_SCRIPT) && d->script.started) dispatch(rt, z_entity_handle(d, i), EV_UPDATE, Z_NULL_ENTITY, 0);
    }
    z_ui_runtime_update(rt->ui,dt,rt->view_w,rt->view_h);
    if (rt->view_w > 0 && rt->view_h > 0) {   // UI buttons -> "On UI Click"
        if (rt->mouse_wheel != 0) z_ui_scroll(s, rt->view_w, rt->view_h, rt->mouse, rt->mouse_wheel);
        ZEntity clicked[16];
        int n = z_ui_update(s, rt->view_w, rt->view_h, rt->mouse, rt->mouse_down, clicked, 16);
        for (int i = 0; i < n; i++) dispatch(rt, clicked[i], EV_UI_CLICK, Z_NULL_ENTITY, 0);
        bool press_edge = rt->mouse_down && !rt->prev_mouse_down;
        ZEntity sub = z_ui_text_input(s, rt->view_w, rt->view_h, rt->mouse, press_edge, rt->input);
        if (sub) dispatch(rt, sub, EV_UI_CLICK, Z_NULL_ENTITY, 0);   /* Enter in a text input counts as a click on it */
        ZUINavigation nav={0};
        if(rt->input && !rt->input->composing && !rt->input->composition_changed){
            nav.next=rt->input->key_pressed[Z_KEY_TAB]&&!(rt->input->mods&Z_MOD_SHIFT);
            nav.previous=rt->input->key_pressed[Z_KEY_TAB]&&(rt->input->mods&Z_MOD_SHIFT);
            nav.submit=!sub&&rt->input->key_pressed[Z_KEY_ENTER];nav.cancel=rt->input->key_pressed[Z_KEY_ESCAPE];
        }
        if(rt->actions){const char *names[]={"UI.Next","UI.Previous","UI.Left","UI.Right","UI.Up","UI.Down","UI.Submit","UI.Cancel"};
            bool *fields[]={&nav.next,&nav.previous,&nav.left,&nav.right,&nav.up,&nav.down,&nav.submit,&nav.cancel};
            for(int i=0;i<8;i++){ZInputAction *a=z_input_action_find(rt->actions,names[i]);if(a&&a->pressed)*fields[i]=true;}}
        if(sub)nav.submit=false;
        if(rt->input&&(rt->input->composing||rt->input->composition_changed))memset(&nav,0,sizeof nav);
        if(press_edge)z_ui_focus_set(rt->ui,z_ui_pick(s,rt->view_w,rt->view_h,rt->mouse));
        ZEntity activated=z_ui_navigate(rt->ui,nav,rt->view_w,rt->view_h);
        if(activated)dispatch(rt,activated,EV_UI_CLICK,Z_NULL_ENTITY,0);
        z_ui_runtime_feedback(rt->ui);
        rt->prev_mouse_down = rt->mouse_down;
    }
    run_timers(rt, dt);
    z_cameras_update(s, dt, rt->view_h > 0 ? (float)rt->view_w / (float)rt->view_h : 16.0f / 9.0f);
    Z_PROF("timelines") z_timelines_update_events(s, dt,timeline_named,rt);
    flush_destroys(rt);
    Z_PROF("AI") z_ai_runtime_update(rt->ai,s,dt,rt->time);
    Z_PROF("animation") { z_animators_update(s, dt); z_models_update(s, dt); }
    Z_PROF("particles") z_particles_update(s, dt, true);

    Z_PROF("physics") z_physics_update(&rt->physics, s, dt);
    Z_PROF("physics 3d") z_physics3d_update(&rt->physics3d, s, dt);
    for (int pass = 0; pass < 2; pass++) {   /* enter events first, then exits; 2D and 3D worlds alike */
        for (int world = 0; world < 2; world++) {
            const ZContactEvent *evs = world ? rt->physics3d.events : rt->physics.events;
            int count = world ? rt->physics3d.event_count : rt->physics.event_count;
            for (int i = 0; i < count; i++) {
                const ZContactEvent *ev = &evs[i];
                if (pass == 0) {
                    if (ev->type != Z_CONTACT_ENTER) continue;
                    Event kind = ev->trigger ? EV_TRIGGER_ENTER : EV_COLLISION_ENTER;
                    dispatch(rt, ev->a, kind, ev->b, 0);
                    dispatch(rt, ev->b, kind, ev->a, 0);
                } else {
                    if (ev->type != Z_CONTACT_EXIT || ev->trigger) continue;
                    dispatch(rt, ev->a, EV_COLLISION_EXIT, ev->b, 0);
                    dispatch(rt, ev->b, EV_COLLISION_EXIT, ev->a, 0);
                }
            }
        }
    }
    flush_destroys(rt);
    scene_programs_unloads(rt);
}

void z_runtime_ui_activate(ZRuntime *rt,ZEntity entity){if(rt&&rt->scene&&z_entity_valid(rt->scene,entity))dispatch(rt,entity,EV_UI_CLICK,Z_NULL_ENTITY,0);}
