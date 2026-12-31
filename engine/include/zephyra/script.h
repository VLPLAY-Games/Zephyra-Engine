/* Zephyra Engine - script runtime: graph interpreter, compiled script
 * registry and the API both of them call into. */
#ifndef ZEPHYRA_SCRIPT_H
#define ZEPHYRA_SCRIPT_H
#define ZEPHYRA_SCRIPT_ABI 3

#include "zephyra/graph.h"
#include "zephyra/input.h"
#include "zephyra/physics.h"
#include "zephyra/physics3d.h"
#include "zephyra/platform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZRuntime {
    ZScene *scene;
    struct ZScenePrograms *scene_programs;
    bool scene_closing;
    struct ZAIRuntime *ai;
    struct ZUIRuntime *ui;
    ZPhysicsWorld physics;
    ZPhysics3DWorld physics3d;
    const ZInput *input;
    double time;
    float dt;
    uint32_t rng;
    ZValue *temporary_values;
    int temporary_count,temporary_capacity,function_depth,function_steps;
    ZEntity actor_handles[4096];
    uint32_t actor_tokens[4096];
    uint64_t actor_identities[4096];
    ZEntity *destroy_list;
    int destroy_count, destroy_cap;
    struct ZSpawnRequest *spawn_list;
    int spawn_count, spawn_cap;
    /* host -> runtime: size of the game view and the mouse in it (pixels, top-left origin) */
    int view_w, view_h;
    ZVec2 mouse;
    bool mouse_down, prev_mouse_down;
    struct ZTimer *timers;   /* pending Delay nodes */
    int timer_count, timer_cap;
    struct ZInputMap *actions;  /* optional host-owned action map used by action nodes */
    float mouse_wheel;      /* wheel steps this frame (positive = up) */
    /* runtime -> host */
    char pending_scene[256];
    bool quit_requested;
    int resolution_w, resolution_h; /* pending window client size; zero means no request */
    int fullscreen_request;     /* -1 none, 0 windowed, 1 fullscreen */
} ZRuntime;

typedef struct ZTimer { ZEntity e; int id; float remaining; uint64_t scene_instance; } ZTimer;

typedef struct ZSpawnRequest { char path[256]; ZVec2 pos; uint64_t scene_instance; } ZSpawnRequest;

/* What a running script event can see. */
typedef struct ZGraphCtx {
    ZRuntime *rt;
    ZScene *scene;
    ZEntity self, other;
    ZScript *script;
    float dt;
    double time;
    float event_value;
} ZGraphCtx;

/* Compiled form of a graph, produced by z_graph_to_c(). */
typedef struct ZScriptVTable {
    const char *path;                              /* graph asset path this was compiled from */
    void (*init)(ZScript *);
    void (*on_start)(ZGraphCtx *);
    void (*on_update)(ZGraphCtx *);
    void (*on_collision_enter)(ZGraphCtx *);
    void (*on_collision_exit)(ZGraphCtx *);
    void (*on_trigger_enter)(ZGraphCtx *);
    void (*on_key_pressed)(ZGraphCtx *, int key);
    void (*on_ui_click)(ZGraphCtx *);
    void (*on_timer)(ZGraphCtx *, int id);
    void (*on_named)(ZGraphCtx *, const char *);
    void (*on_scene_end)(ZGraphCtx *);
} ZScriptVTable;

/* Compiled scripts take priority over interpreting the .zgraph file. */
void z_script_register(const ZScriptVTable *vt);
void z_script_cache_clear(void);   /* drop cached interpreted graphs (after editing) */

/* Debugging: called by the interpreter before each executable node runs (compiled graphs are not traced). */
typedef void (*ZScriptDebugHook)(void *user, const char *graph_path, int node_id);
void z_script_set_debug_hook(ZScriptDebugHook hook, void *user);

void z_script_value_init(ZScript*,int,const char*,const char*);
float z_sapi_var_get(ZGraphCtx*,int);
void z_sapi_var_set(ZGraphCtx*,int,float);
/* Opaque scene-lifetime Actor token: 0 Self, negative not found. Generation checked on access. */
/* Explicit references use -1 for null; legacy token 0 remains Self. Tokens never
 * repeat within a process and are invalid after scene changes or destruction. */
float z_script_actor_token(ZGraphCtx*, ZEntity);
ZEntity z_script_actor_resolve(ZGraphCtx*, float);
float z_sapi_reference_get(ZGraphCtx*,float,const char*);
void z_sapi_reference_set(ZGraphCtx*,float,const char*,float);
float z_sapi_object_valid(ZGraphCtx*,float,bool widget);
float z_sapi_actor_is_a(ZGraphCtx*,float,const char*);
float z_sapi_widget_create(ZGraphCtx*,const char*,float parent);
void z_sapi_widget_attach(ZGraphCtx*,float widget,float parent);
void z_sapi_widget_remove(ZGraphCtx*,float widget);
float z_sapi_actor_find(ZGraphCtx*,const char *selector,float index,float by_class);
float z_sapi_actor_count(ZGraphCtx*,const char *selector,float by_class);
float z_sapi_actor_get(ZGraphCtx*,float actor,const char *name,float index);
void z_sapi_actor_set(ZGraphCtx*,float actor,const char *name,float index,float value);
void z_sapi_value_text(ZGraphCtx*,float actor,const char *name,const char *text_variable,float index,bool write);
float z_sapi_value_length(ZGraphCtx*,float actor,const char*name);
void z_sapi_value_resize(ZGraphCtx*,float actor,const char*name,float length);
void z_sapi_value_copy(ZGraphCtx*,float actor,const char *target,const char *source);
float z_sapi_integer(float value);
int z_sapi_repeat_count(float value);
float z_sapi_array_get(ZGraphCtx *c,float array,float index);
void z_sapi_array_set(ZGraphCtx *c,float array,float index,float value);
void z_sapi_array_clear(ZGraphCtx *c,float array);
void z_sapi_render_save(ZGraphCtx *c,const char *relative);
void z_sapi_render_load(ZGraphCtx *c,const char *relative);
void z_sapi_render_set(ZGraphCtx *c,const char *key,float value);
float z_sapi_render_get(ZGraphCtx *c,const char *key,float fallback);
void z_sapi_lut_set(ZGraphCtx *c,const char *path,float strength);
void z_sapi_file_read_project(ZGraphCtx *c,const char *path,const char *variable);
void z_sapi_file_read_user(ZGraphCtx *c,const char *path,const char *variable);
void z_sapi_file_write_user(ZGraphCtx *c,const char *path,const char *variable);
void z_sapi_set_resolution(ZGraphCtx *c,float width,float height);
void z_runtime_init(ZRuntime *rt, ZScene *scene, const ZInput *input);
struct ZProjectSettings;
void z_runtime_apply_settings(ZRuntime *rt, const struct ZProjectSettings *settings);   /* gravity, solver, step */
void z_runtime_free(ZRuntime *rt);
void z_runtime_update(ZRuntime *rt, float dt);
/* External pointer/controller UI activation uses the same graph/AOT event. */
void z_runtime_ui_activate(ZRuntime *,ZEntity);
/* Call after the host swapped the scene contents (load scene): drops timers, spawns, contacts, particles. */
void z_runtime_scene_will_change(ZRuntime *rt); /* before freeing/replacing the old scene */
uint64_t z_runtime_scene_request(ZRuntime *rt,const char *path);
uint64_t z_runtime_scene_instance(ZRuntime *rt,uint64_t request);
bool z_runtime_scene_unmount(ZRuntime *rt,uint64_t instance); /* control thread, between updates */
uint64_t z_sapi_scene_instance(ZGraphCtx *c);
float z_sapi_scene_object(ZGraphCtx *c,const char *persistent_id);
void z_sapi_scene_additive(ZGraphCtx *c,const char *path);
void z_sapi_scene_unload(ZGraphCtx *c,float instance); /* negative = this additive owner */
void z_runtime_scene_changed(ZRuntime *rt);   /* scripts -> physics -> contact events */

/* ---- script API (used by interpreter and generated code) ---- */
float z_sapi_pos_x(ZGraphCtx *c);
float z_sapi_pos_y(ZGraphCtx *c);
void  z_sapi_set_position(ZGraphCtx *c, float x, float y);
void  z_sapi_translate(ZGraphCtx *c, float dx, float dy);
float z_sapi_rotation(ZGraphCtx *c);
void  z_sapi_set_rotation(ZGraphCtx *c, float deg);
void  z_sapi_rotate(ZGraphCtx *c, float deg);
void  z_sapi_set_scale(ZGraphCtx *c, float x, float y);
void  z_sapi_destroy_self(ZGraphCtx *c);
void  z_sapi_destroy_other(ZGraphCtx *c);
void  z_sapi_set_active(ZGraphCtx *c, float active);
float z_sapi_vel_x(ZGraphCtx *c);
float z_sapi_vel_y(ZGraphCtx *c);
void  z_sapi_set_velocity(ZGraphCtx *c, float x, float y);
void  z_sapi_set_vel_x(ZGraphCtx *c, float x);
void  z_sapi_set_vel_y(ZGraphCtx *c, float y);
void  z_sapi_add_impulse(ZGraphCtx *c, float x, float y);
void  z_sapi_set_color(ZGraphCtx *c, float r, float g, float b, float a);
float z_sapi_key_down(ZGraphCtx *c, int key);
void  z_sapi_nav_move3(ZGraphCtx *c, float x, float y, float z, float speed);   /* body velocity along the path on the first Navigation Mesh */
void  z_sapi_play_model_anim(ZGraphCtx *c, const char *clip_name, float speed);   /* glTF animation of this entity's mesh, looping */
float z_sapi_pos_z(ZGraphCtx *c);
void  z_sapi_set_position3(ZGraphCtx *c, float x, float y, float z);
void  z_sapi_translate3(ZGraphCtx *c, float dx, float dy, float dz);
void  z_sapi_rotate3(ZGraphCtx *c, float x_deg, float y_deg, float z_deg);
void  z_sapi_set_rotation3(ZGraphCtx *c, float x_deg, float y_deg, float z_deg);
void  z_sapi_set_scale3(ZGraphCtx *c, float x, float y, float z);
void  z_sapi_set_mesh_color(ZGraphCtx *c, float r, float g, float b);
void  z_sapi_set_velocity3(ZGraphCtx *c, float x, float y, float z);
void  z_sapi_move3(ZGraphCtx *c, float x, float z);                         /* sets x / z velocity, keeps y (characters) */
void  z_sapi_add_impulse3(ZGraphCtx *c, float x, float y, float z);
float z_sapi_vel_y3(ZGraphCtx *c);
float z_sapi_raycast3_hit(ZGraphCtx *c, float dx, float dy, float dz, float max_dist);
float z_sapi_raycast3_distance(ZGraphCtx *c, float dx, float dy, float dz, float max_dist);
float z_sapi_is_grounded3(ZGraphCtx *c);                                    /* something solid just below the collider */
float z_sapi_key_axis(ZGraphCtx *c, int neg_key, int pos_key);
float z_sapi_action_value(ZGraphCtx *c, const char *action);
float z_sapi_action_down(ZGraphCtx *c, const char *action);
float z_sapi_action_pressed(ZGraphCtx *c, const char *action);
float z_sapi_action_axis(ZGraphCtx *c, const char *negative, const char *positive);
float z_sapi_raycast_hit(ZGraphCtx *c, float dir_x, float dir_y, float max_dist);       /* from the entity's position, ignoring itself */
float z_sapi_raycast_distance(ZGraphCtx *c, float dir_x, float dir_y, float max_dist);  /* -1 when nothing is hit */
float z_sapi_other_name_is(ZGraphCtx *c, const char *name);
float z_sapi_random(ZGraphCtx *c, float lo, float hi);
float z_sapi_divide(float a, float b);
float z_sapi_sqrt(float v);
void  z_sapi_play_sound(ZGraphCtx *c, const char *clip, float volume);
void  z_sapi_stop_sounds(ZGraphCtx *c);
void  z_sapi_play_animation(ZGraphCtx *c, const char *clip);
void  z_sapi_stop_animation(ZGraphCtx *c);
void  z_sapi_set_anim_speed(ZGraphCtx *c, float speed);
void  z_sapi_set_flip_x(ZGraphCtx *c, float flip);
void  z_sapi_play_music(ZGraphCtx *c, const char *clip, float volume, float fade_seconds);
void  z_sapi_stop_music(ZGraphCtx *c, float fade_seconds);
void  z_sapi_set_bus_volume(ZGraphCtx *c, const char *bus, float volume);   /* "sfx", "music", "ui", "voice" */
void  z_sapi_set_language(ZGraphCtx *c, const char *language);
void  z_sapi_move_along_path(ZGraphCtx *c, const char *tilemap_name, float target_x, float target_y, float speed);   /* sets velocity towards the next waypoint */
void  z_sapi_set_anim_param(ZGraphCtx *c, const char *target, const char *param, float value);   /* target name, empty = self */
/* Text variables: named strings (up to 64 bytes) that live in the script instance. */
void  z_sapi_text_set(ZGraphCtx *c, const char *var, const char *value);
void  z_sapi_text_from_ui(ZGraphCtx *c, const char *var, const char *ui_element);
void  z_sapi_text_to_ui(ZGraphCtx *c, const char *var, const char *ui_element);
void  z_sapi_text_to_save(ZGraphCtx *c, const char *var, const char *save_key);
void  z_sapi_text_from_save(ZGraphCtx *c, const char *var, const char *save_key);
float z_sapi_text_equals(ZGraphCtx *c, const char *var, const char *value);
float z_sapi_text_length(ZGraphCtx *c, const char *var);
void  z_sapi_save_ui_text(ZGraphCtx *c, const char *target, const char *save_key);   /* text of a UI element -> save store (string) */
void  z_sapi_set_ui_value(ZGraphCtx *c, const char *target, float value);   /* slider / progress value, toggle on/off */
float z_sapi_get_ui_value(ZGraphCtx *c, const char *target);
void  z_sapi_set_ui_text(ZGraphCtx *c, const char *target, const char *prefix, float value);
void  z_sapi_set_active_by_name(ZGraphCtx *c, const char *target, float active);
void  z_sapi_spawn_prefab(ZGraphCtx *c, const char *prefab, float x, float y);
void  z_sapi_load_scene(ZGraphCtx *c, const char *scene);
void  z_sapi_quit_game(ZGraphCtx *c);
void  z_sapi_play_particles(ZGraphCtx *c, const char *target);
void  z_sapi_stop_particles(ZGraphCtx *c, const char *target);
void  z_sapi_emit_burst(ZGraphCtx *c, const char *target, float count);
void  z_sapi_set_tile(ZGraphCtx *c, const char *target, float x, float y, float tile);
float z_sapi_get_tile(ZGraphCtx *c, const char *target, float x, float y);
void  z_sapi_delay(ZGraphCtx *c, float seconds, int node_id);
void  z_sapi_cancel_delays(ZGraphCtx *c);
void  z_sapi_play_timeline(ZGraphCtx *c, const char *target);
void  z_sapi_stop_timeline(ZGraphCtx *c, const char *target);
void  z_sapi_camera_shake(ZGraphCtx *c, float amount);
void  z_sapi_set_camera_zoom(ZGraphCtx *c, float size);
void  z_sapi_set_camera_target(ZGraphCtx *c, const char *name);
void  z_sapi_set_light_intensity(ZGraphCtx *c, const char *target, float intensity);
void  z_sapi_set_saved(ZGraphCtx *c, const char *key, float value);
float z_sapi_get_saved(ZGraphCtx *c, const char *key, float fallback);
float z_sapi_has_saved(ZGraphCtx *c, const char *key);
void  z_sapi_save_to_disk(ZGraphCtx *c);
void  z_sapi_load_slot(ZGraphCtx *c, float slot);
void  z_sapi_delete_save(ZGraphCtx *c, float slot);
void  z_sapi_set_fullscreen(ZGraphCtx *c, float on);
void  z_sapi_set_volume(ZGraphCtx *c, float volume);
void  z_sapi_print(ZGraphCtx *c, const char *label, float value);

#ifdef __cplusplus
}
#endif
#endif
