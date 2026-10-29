/* Zephyra standalone player: runs ZG_START_SCENE with compiled scripts.
 * Built by the editor's "Build Game" command together with generated/registry.c. */
#include "zephyra/zephyra.h"

#ifndef ZG_START_SCENE
#define ZG_START_SCENE "Assets/Scenes/Main.zscene"
#endif

extern void zg_register_all(void);

int main(void) {
    ZWindow *win = z_window_create("Zephyra Game", 1280, 720);
    if (!win) return 1;
    z_window_set_vsync(win, true);
    if (!z_renderer_init()) return 1;
    z_audio_init();
    zg_register_all();

    ZScene scene;
    z_scene_init(&scene, "Game");
    if (!z_scene_load(&scene, ZG_START_SCENE)) { Z_ERROR("Cannot load start scene %s", ZG_START_SCENE); return 1; }

    ZRuntime rt;
    z_runtime_init(&rt, &scene, z_window_input(win));

    bool running = true;
    double last = z_time_now();
    while (running) {
        double now = z_time_now();
        float dt = (float)(now - last);
        last = now;
        if (dt > 0.1f) dt = 0.1f;

        z_window_new_frame(win);
        ZEvent ev;
        while (z_window_poll(win, &ev)) {
            if (ev.type == Z_EVENT_CLOSE) running = false;
            if (ev.type == Z_EVENT_KEY && ev.down && ev.key == Z_KEY_ESCAPE && (ev.mods & Z_MOD_SHIFT)) running = false;
        }

        {
            const ZInput *in = z_window_input(win);
            int vw, vh;
            z_window_size(win, &vw, &vh);
            rt.view_w = vw; rt.view_h = vh;
            rt.mouse = (ZVec2){in->mouse_x, in->mouse_y};
            rt.mouse_down = in->mouse_down[Z_MOUSE_LEFT];
            rt.mouse_wheel = in->scroll_y;
        }
        z_runtime_update(&rt, dt);
        if (rt.quit_requested) running = false;
        if (rt.pending_scene[0]) {
            ZScene next;
            z_scene_init(&next, "Game");
            if (z_scene_load(&next, rt.pending_scene)) {
                z_scene_free(&scene);
                scene = next;
                z_runtime_scene_changed(&rt);
            } else {
                z_scene_free(&next);
            }
            rt.pending_scene[0] = 0;
        }

        int w, h;
        z_window_size(win, &w, &h);
        z_rt_bind(NULL, w, h);
        ZEntity cam = z_scene_primary_camera(&scene);
        if (cam) {
            z_renderer_clear(z_entity_get(&scene, cam)->camera.clear_color);
            z_renderer_begin(z_camera_view_proj(&scene, cam, h > 0 ? (float)w / (float)h : 1.0f));
            z_scene_render(&scene);
            z_renderer_end();
        } else {
            z_renderer_clear((ZColor){0, 0, 0, 1});
        }
        z_ui_render(&scene, w, h);
        z_window_swap(win);
    }

    z_runtime_free(&rt);
    z_scene_free(&scene);
    z_font_cache_clear();
    z_audio_shutdown();
    z_renderer_shutdown();
    z_window_destroy(win);
    return 0;
}
