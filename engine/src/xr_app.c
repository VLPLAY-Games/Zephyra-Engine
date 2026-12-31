#include "zephyra/xr_app.h"
#include "zephyra/audio.h"
#include <stdio.h>
struct ZXrApp {
    ZXr *xr;
    ZXrStereo *stereo;
    ZXrSettings settings;
    ZXrRig rig;
    ZXrFrame frame;
    ZXrInputAdapter adapter;
    ZInputSystem system;
    ZInputMap maps[2];
    bool map_ready[2], started;
    ZPolyNav *nav;
    ZXrCanvasRenderer *canvas;
    ZScene *scene;
    ZEntity controller[2];
    ZRenderPipelineSettings previous_render;
    char previous_pipeline[256];
    bool pending, nav_attempted, paused;
    double work_start, application_cpu_ms;
    uint64_t application_over_budget;
    char diagnostic[512], user_settings[512];
};
static ZVec3 rotate(const float q[4], ZVec3 v) {
    ZVec3 a = z_v3(q[0], q[1], q[2]), t = z_v3_mul(z_v3_cross(a, v), 2);
    return z_v3_add(v, z_v3_add(z_v3_mul(t, q[3]), z_v3_cross(a, t)));
}
ZXrApp *z_xr_app_create(ZWindow *window, const ZXrSettings *settings, const char *user_settings, char *error,
                        size_t capacity) {
    if (!z_xr_settings_validate(settings)) {
        if (error && capacity)
            snprintf(error, capacity, "Invalid XR project settings");
        return NULL;
    }
    ZXrApp *a = calloc(1, sizeof *a);
    if (!a)
        return NULL;
    a->settings = *settings;
    if (user_settings && user_settings[0]) {
        char path[600], message[256];
        snprintf(path, sizeof path, "%s.quality.zxr", user_settings);
        ZXrSettings saved;
        if (z_file_exists(path) && z_xr_settings_load(&saved, path, message, sizeof message))
            a->settings.render = saved.render;
    }
    if (user_settings && strlen(user_settings) < sizeof a->user_settings)
        snprintf(a->user_settings, sizeof a->user_settings, "%s", user_settings);
    if (!z_xr_create(window, &a->xr, error, capacity)) {
        free(a);
        return NULL;
    }
    if (settings->stage && !z_xr_use_stage(a->xr, true))
        Z_WARN("OpenXR STAGE is unavailable; using LOCAL");
    z_xr_rig_init(&a->rig);
    a->rig.origin = settings->origin;
    a->rig.yaw = settings->yaw;
    a->rig.comfort = settings->comfort;
    a->stereo = z_xr_stereo_create();
    a->adapter.xr = a->xr;
    ZInputBackend backend = z_xr_input_backend(&a->adapter);
    if (!a->stereo || !z_input_system_init(&a->system, &backend)) {
        if (error && capacity)
            snprintf(error, capacity, "Cannot initialize XR stereo/input resources");
        z_xr_app_destroy(a);
        return NULL;
    }
    a->system.deadzone = 0; /* Comfort filtering is applied once by the rig. */
    for (unsigned h = 0; h < 2; h++) {
        z_input_map_init(&a->maps[h], NULL);
        a->map_ready[h] = true;
        z_input_map_attach(&a->maps[h], &a->system, (int)h);
        const char *path = h ? settings->right_actions : settings->left_actions;
        if (path[0] && !z_input_map_load(&a->maps[h], path)) {
            if (error && capacity)
                snprintf(error, capacity, "Cannot load XR action map: %s", path);
            z_xr_app_destroy(a);
            return NULL;
        }
        z_input_map_attach(&a->maps[h], &a->system, (int)h);
        if (!z_xr_input_default_actions(&a->maps[h])) {
            if (error && capacity)
                snprintf(error, capacity,
                         "XR actions require select/grab/recenter and vector2 move with available binding slots");
            z_xr_app_destroy(a);
            return NULL;
        }
        z_input_defaults_capture(&a->maps[h]);
        if (a->user_settings[0]) {
            char file[600];
            snprintf(file, sizeof file, "%s.%u.zinput", a->user_settings, h);
            z_input_overrides_load(&a->maps[h], file);
        }
    }
    if (settings->world_ui) {
        a->canvas = z_xr_canvas_create(error, capacity);
        if (!a->canvas) {
            z_xr_app_destroy(a);
            return NULL;
        }
    }
    a->started = true;
    snprintf(a->diagnostic, sizeof a->diagnostic, "%s", z_xr_runtime(a->xr));
    return a;
}
void z_xr_app_scene_will_change(ZXrApp *a) {
    if (!a)
        return;
    z_audio_listener_set(NULL, z_v3(0, 0, 0), z_v3(1, 0, 0), z_v3(0, 1, 0));
    z_xr_rig_detach(&a->rig);
    if (a->scene)
        for (unsigned h = 0; h < 2; h++)
            if (z_entity_valid(a->scene, a->controller[h]))
                z_entity_destroy(a->scene, a->controller[h]);
    a->controller[0] = a->controller[1] = Z_NULL_ENTITY;
    if (a->scene) {
        /* Carry the current XR quality across primary-scene replacement. */
        a->settings.render = a->scene->render_settings;
        if (a->user_settings[0]) {
            char path[600];
            snprintf(path, sizeof path, "%s.quality.zxr", a->user_settings);
            ZXrSettings saved = a->settings;
            saved.render = a->scene->render_settings;
            z_xr_settings_save(&saved, path);
        }
        a->scene->render_settings = a->previous_render;
        snprintf(a->scene->render_pipeline, sizeof a->scene->render_pipeline, "%s", a->previous_pipeline);
    }
    z_poly_nav_free(a->nav);
    a->nav = NULL;
    a->scene = NULL;
    a->nav_attempted = false;
}
void z_xr_app_destroy(ZXrApp *a) {
    if (!a)
        return;
    z_xr_app_scene_will_change(a);
    for (unsigned h = 0; h < 2; h++) {
        if (!a->map_ready[h])
            continue;
        if (a->started && a->user_settings[0]) {
            char file[600];
            snprintf(file, sizeof file, "%s.%u.zinput", a->user_settings, h);
            z_input_overrides_save(&a->maps[h], file);
        }
        z_input_map_free(&a->maps[h]);
    }
    z_input_system_free(&a->system);
    if (a->pending)
        z_xr_end(a->xr);
    z_xr_canvas_destroy(a->canvas);
    z_xr_stereo_destroy(a->stereo);
    z_xr_destroy(a->xr);
    free(a);
}
static bool nav(ZXrApp *a) {
    if (!a->nav_attempted) {
        a->nav_attempted = true;
        a->nav = z_poly_nav_build_scene(a->scene, z_poly_nav_defaults());
    }
    return a->nav != NULL;
}
static void update_controllers(ZXrApp *a) {
    for (unsigned h = 0; h < 2; h++) {
        ZEntityData *d = z_entity_get(a->scene, a->controller[h]);
        if (!d)
            continue;
        d->active = a->rig.focused && a->frame.hands[h].active;
        if (d->active) {
            ZXrPose p = a->rig.grip[h];
            ZMat4 m = z_mat4_identity();
            ZVec3 right = rotate(p.rotation, z_v3(1, 0, 0)), up = rotate(p.rotation, z_v3(0, 1, 0)),
                  back = rotate(p.rotation, z_v3(0, 0, 1));
            m.m[0] = right.x;
            m.m[1] = right.y;
            m.m[2] = right.z;
            m.m[4] = up.x;
            m.m[5] = up.y;
            m.m[6] = up.z;
            m.m[8] = back.x;
            m.m[9] = back.y;
            m.m[10] = back.z;
            ZVec3 ignored, angles, scale;
            z_mat4_decompose(m, &ignored, &angles, &scale);
            d->transform.position = z_v2(p.position.x, p.position.y);
            d->transform.z = p.position.z;
            d->transform.rot_x = angles.x;
            d->transform.rot_y = angles.y;
            d->transform.rotation = angles.z;
        }
    }
}
bool z_xr_app_tick(ZXrApp *a, ZRuntime *rt, float dt, bool paused) {
    if (!a || !rt || !rt->scene)
        return false;
    if (a->pending) {
        z_xr_end(a->xr);
        a->pending = false;
    }
    if (a->scene != rt->scene) {
        z_xr_app_scene_will_change(a);
        a->scene = rt->scene;
        a->previous_render = a->scene->render_settings;
        snprintf(a->previous_pipeline, sizeof a->previous_pipeline, "%s", a->scene->render_pipeline);
        a->scene->render_settings = a->settings.render;
        a->scene->render_pipeline[0] = 0;
        for (unsigned h = 0; h < 2; h++) {
            a->controller[h] = z_entity_create(a->scene, h ? "__xr_controller_right" : "__xr_controller_left", 0);
            ZEntityData *d = z_entity_get(a->scene, a->controller[h]);
            z_entity_add_mesh(d, "primitive:cube");
            d->mesh.unlit = true;
            d->mesh.color = h ? (ZColor){.2f, .65f, 1, 1} : (ZColor){.8f, .3f, .2f, 1};
            d->transform.scale = z_v2(.07f, .07f);
            d->transform.scale_z = .14f;
            d->active = false;
        }
    }
    if (!z_xr_begin(a->xr, &a->frame)) {
        snprintf(a->diagnostic, sizeof a->diagnostic, "%s", z_xr_error(a->xr));
        return false;
    }
    a->work_start = z_time_now();
    a->pending = a->frame.running;
    a->paused = paused;
    if (!a->frame.running)
        z_sleep_ms(5);
    z_xr_rig_update(&a->rig, &a->frame, dt);
    z_xr_input_update(&a->adapter, &a->system, &a->frame);
    for (unsigned h = 0; h < 2; h++) {
        z_input_map_update(&a->maps[h]);
        a->rig.frame.hands[h].select = z_input_down(&a->maps[h], "select");
    }
    if (a->frame.loss_pending || a->frame.exit_requested) {
        snprintf(a->diagnostic, sizeof a->diagnostic, "OpenXR session ended. Stop XR and retry to reconnect.");
        return false;
    }
    update_controllers(a);
    if (!a->rig.focused || paused) {
        z_audio_listener_set(NULL, z_v3(0, 0, 0), z_v3(1, 0, 0), z_v3(0, 1, 0));
        return true;
    }
    rt->view_w = rt->view_h = 0; /* XR owns controller Canvas pointer updates this tick. */
    ZVec2 turn = z_input_vector(&a->maps[1], "move");
    z_xr_rig_turn(&a->rig, turn.x, dt);
    ZVec3 move = z_xr_rig_movement(&a->rig, z_input_vector(&a->maps[0], "move"), dt);
    if (z_v3_len(move) > 0 && nav(a)) {
        ZVec3 from, to;
        ZNavFilter filter = z_poly_nav_filter();
        ZVec3 extent = z_v3(.25f, 2, .25f);
        if (z_poly_nav_nearest(a->nav, a->rig.origin, extent, &filter, &from) &&
            z_poly_nav_nearest(a->nav, z_v3_add(from, move), extent, &filter, &to) &&
            z_v3_len(z_v3_sub(to, z_v3_add(from, move))) < .25f) {
            ZNavPoint path[8];
            if (z_poly_nav_path(a->nav, from, to, extent, &filter, path, 8) > 0) {
                ZVec3 delta = z_v3_sub(to, from);
                ZXrFrame frame = a->frame;
                frame.reference_changed = false;
                a->rig.origin = z_v3_add(a->rig.origin, delta);
                z_xr_rig_update(&a->rig, &frame, 0);
            }
        }
    }
    if (z_input_pressed(&a->maps[0], "recenter"))
        z_xr_rig_recenter(&a->rig, a->settings.origin, a->settings.yaw);
    for (unsigned h = 0; h < 2; h++) {
        a->rig.frame.hands[h].select = z_input_down(&a->maps[h], "select");
        ZVec2 pixel;
        bool ui = a->canvas && z_xr_ui_pointer(&a->rig, h, &a->settings.canvas, &pixel, NULL);
        if (a->canvas) {
            ZEntity clicked[16];
            int n = z_xr_ui_update(&a->rig, h, &a->settings.canvas, a->scene, clicked, 16);
            for (int i = 0; i < n; i++)
                z_runtime_ui_activate(rt, clicked[i]);
        }
        if (!ui && z_input_pressed(&a->maps[h], "select")) {
            ZRayHit3D hit;
            if (z_xr_rig_raycast(&a->rig, h, a->scene, a->rig.comfort.teleport_distance, UINT32_MAX, &hit) &&
                hit.normal.y > .7f && nav(a))
                z_xr_rig_teleport(&a->rig, a->nav, hit.point, NULL);
        }
        if (z_input_pressed(&a->maps[h], "grab")) {
            ZEntity candidates[16];
            int n = z_physics3d_overlap_sphere(a->scene, a->rig.grip[h].position, .4f, UINT32_MAX, candidates, 16);
            for (int i = 0; i < n; i++) {
                ZEntityData *d = z_entity_get(a->scene, candidates[i]);
                if (d && (d->mask & Z_COMP_BODY3D) && d->body3d.type == Z_BODY_DYNAMIC &&
                    z_xr_rig_grab(&a->rig, h, a->scene, candidates[i])) {
                    z_xr_haptic(a->xr, h, .25f, .03f, 0);
                    break;
                }
            }
        }
        if (!z_input_down(&a->maps[h], "grab"))
            z_xr_rig_release(&a->rig, h);
    }
    update_controllers(a);
    z_audio_listener_set(a->scene, a->rig.head.position, rotate(a->rig.head.rotation, z_v3(1, 0, 0)),
                         rotate(a->rig.head.rotation, z_v3(0, 1, 0)));
    return true;
}
bool z_xr_app_render(ZXrApp *a, const ZScene *scene, float time, int width, int height) {
    if (!a || !a->pending)
        return false;
    a->pending = false;
    if (a->canvas && !z_xr_canvas_update(a->canvas, &a->settings.canvas, scene)) {
        z_xr_end(a->xr);
        return false;
    }
    ZRenderPipeline pipeline;
    z_render_pipeline_init(&pipeline);
    pipeline.settings = scene->render_settings;
    bool result =
        z_xr_stereo_render(a->stereo, a->xr, &a->frame, &a->rig, scene, &pipeline, a->settings.near_z,
                           a->settings.far_z, time, a->rig.fade > 0, a->canvas, a->canvas ? &a->settings.canvas : NULL,
                           a->settings.mirror ? width : 0, a->settings.mirror ? height : 0);
    a->application_cpu_ms = (z_time_now() - a->work_start) * 1000;
    if (a->application_cpu_ms > a->frame.period * 1e-6)
        a->application_over_budget++;
    return result;
}
bool z_xr_app_focused(const ZXrApp *a) { return a && a->rig.focused; }
const char *z_xr_app_diagnostic(const ZXrApp *a) { return a ? a->diagnostic : "XR is stopped"; }
ZXrTiming z_xr_app_timing(const ZXrApp *a) {
    if (!a)
        return (ZXrTiming){0};
    ZXrTiming timing = z_xr_stereo_timing(a->stereo);
    timing.cpu_ms = a->application_cpu_ms;
    if (a->application_over_budget > timing.over_budget)
        timing.over_budget = a->application_over_budget;
    return timing;
}
const ZXrFrame *z_xr_app_frame(const ZXrApp *a) { return a ? &a->frame : NULL; }

bool z_xr_app_should_pause(const ZXrApp *a) { return a && a->settings.pause_unfocused && !a->rig.focused; }

ZInputMap *z_xr_app_actions(ZXrApp *a, unsigned h) { return a && h < 2 ? &a->maps[h] : NULL; }
