/* Zephyra standalone player: runs the start scene with compiled scripts.
 * Built by the editor's "Build Game" command together with generated/registry.c.
 * Window, physics and save settings come from game.zproject next to the executable. */
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "zephyra/zephyra.h"
#include "debug_console.h"
#ifdef ZEPHYRA_HAS_XR
#include "zephyra/xr_app.h"
#endif

#ifndef ZG_START_SCENE
#define ZG_START_SCENE "Assets/Scenes/Main.zscene"
#endif

extern void zg_register_all(void);

#ifdef __SWITCH__
#include <switch.h>
#include <unistd.h>
static void unmount_game(void) { romfsExit(); }
#endif
#ifdef ZEPHYRA_NX_TRACE
static void nx_trace(ZLogLevel level, const char *message, void *user) {
    FILE *file = fopen("sdmc:/zephyra-startup.log", "a");
    if (!file) return;
    fprintf(file, "[%d] %s\n", level, message);
    fclose(file);
}
#endif

#ifdef Z_MODULE_VERSION_FN
int zephyra_player_run(void) {
#else
int main(void) {
#endif
#ifdef ZEPHYRA_NX_TRACE
    z_log_set_callback(nx_trace, NULL);
    Z_INFO("Starting Switch player");
#endif
#ifdef __SWITCH__
    if (R_FAILED(romfsInit())) return 1;
    atexit(unmount_game);
    if (chdir("romfs:/")) return 1;
#endif
    if (z_file_exists("data.zpak") && !z_pak_mount("data.zpak")) {
        Z_ERROR("Cannot mount data.zpak. Check archive integrity and player version.");
#ifdef _WIN32
        MessageBoxW(NULL,L"Cannot open data.zpak. Check the archive and player version.\n\nEncrypted packages also require the matching data.zpak.key or ZEPHYRA_PACKAGE_KEY, writable temporary storage and enough free disk space.",L"Zephyra package startup error",MB_OK|MB_ICONERROR);
#endif
        return 1;
    }
    z_assets_load("Assets/.zassets");
    ZProjectSettings st;
    z_project_settings_default(&st);
    if (!z_project_settings_load(&st, "game.zproject")) snprintf(st.start_scene, sizeof st.start_scene, "%s", ZG_START_SCENE);
    if (!st.start_scene[0]) snprintf(st.start_scene, sizeof st.start_scene, "%s", ZG_START_SCENE);

    ZWindow *win = z_window_create(st.product[0] ? st.product : "Zephyra Game", st.width, st.height);
    if (!win) return 1;
    z_window_set_resizable(win, st.resizable);
    if (st.fullscreen) z_window_set_fullscreen(win, true);
    if (st.icon[0]) {
        int iw, ih;
        unsigned char *px = z_image_load_rgba(st.icon, &iw, &ih);
        if (px) { z_window_set_icon(win, px, iw, ih); z_image_free(px); }
    }
    z_window_set_vsync(win, st.vsync);
    if (!z_renderer_init()) return 1;
    z_audio_init();
#ifdef ZEPHYRA_NX_TRACE
    Z_INFO("Renderer and audio initialized");
#endif
#ifndef NDEBUG
    z_log_set_callback(debug_console_log,NULL);
#endif
    zg_register_all();

    char save_dir[512];
    z_user_data_dir(st.product[0] ? st.product : "ZephyraGame", save_dir, sizeof save_dir);
    z_save_init(save_dir, st.default_slot);
    z_script_storage_init(".",save_dir);

    ZScene scene;
    z_scene_init(&scene, "Game");
    if (!z_scene_load(&scene, st.start_scene)) { Z_ERROR("Cannot load start scene %s", st.start_scene); return 1; }

    if (st.localization[0] && z_loc_load(st.localization) && st.language[0]) z_loc_set_language(st.language);
    ZRuntime rt;
    z_runtime_init(&rt, &scene, z_window_input(win));
    z_runtime_apply_settings(&rt, &st);
    float saved_w=z_save_get_float("__graphics.width",0),saved_h=z_save_get_float("__graphics.height",0);
    if(isfinite(saved_w)&&isfinite(saved_h)&&saved_w>=320&&saved_w<=7680&&saved_h>=200&&saved_h<=4320)z_window_resize(win,(int)saved_w,(int)saved_h);
    ZInputSystem input_system;
    bool modern_input=z_input_system_init(&input_system,NULL);
    ZInputMap actions;
    z_input_map_init(&actions, z_window_input(win));
    z_input_map_load(&actions, "Assets/input.zinput");
    if(modern_input) z_input_map_attach(&actions,&input_system,0);
    rt.actions = &actions;

#ifdef ZEPHYRA_HAS_XR
    ZXrApp *xr_app=NULL;ZXrSettings xr_settings;z_xr_settings_defaults(&xr_settings);
    char xr_error[512]={0};
    if(z_file_exists(Z_XR_PROJECT_PATH)){
        if(!z_xr_settings_load(&xr_settings,Z_XR_PROJECT_PATH,xr_error,sizeof xr_error)){Z_ERROR("%s",xr_error);return 1;}
        if(xr_settings.enabled){char path[600];snprintf(path,sizeof path,"%s/xr-controls",save_dir);xr_app=z_xr_app_create(win,&xr_settings,path,xr_error,sizeof xr_error);
            if(!xr_app){Z_WARN("XR unavailable: %s",xr_error);if(xr_settings.required)return 1;}else z_window_set_vsync(win,false);}
    }
#endif

#ifdef ZEPHYRA_NX_TRACE
    Z_INFO("Scene loaded: %s", st.start_scene);
#endif
    bool running = true;
    const bool graphics_smoke=getenv("ZEPHYRA_GRAPHICS_SMOKE")!=NULL;
    unsigned graphics_frame=0;
    double last = z_time_now();
    while (running) {
#ifndef NDEBUG
        z_prof_frame_begin();
#endif
        double now = z_time_now();
        float frame_dt = (float)(now - last), dt=frame_dt;
        last = now;
        if (dt > 0.1f) dt = 0.1f;

        z_window_new_frame(win);
        ZEvent ev;
        while (z_window_poll(win, &ev)) {
            #ifndef NDEBUG
            debug_console_event(&ev,&scene,&rt);
            if (debug_console.vsync_change) { z_window_set_vsync(win, debug_console.vsync); debug_console.vsync_change = false; }
            if(debug_console.open&&ev.type!=Z_EVENT_CLOSE)continue;
            #endif
            if (ev.type == Z_EVENT_CLOSE) running = false;
            if (ev.type == Z_EVENT_KEY && ev.down && ev.key == Z_KEY_ESCAPE && (ev.mods & Z_MOD_SHIFT)) running = false;
            if (ev.type == Z_EVENT_KEY && ev.down && !ev.repeat && ev.key == Z_KEY_ENTER && (ev.mods & Z_MOD_ALT))
                z_window_set_fullscreen(win, !z_window_is_fullscreen(win));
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
        input_system.deadzone=actions.deadzone;
        if(graphics_smoke){++graphics_frame;rt.mouse=z_v2(20,20);rt.mouse_down=graphics_frame==10;}
        if(modern_input) z_input_system_update(&input_system);
        z_input_map_update(&actions);
#ifdef ZEPHYRA_HAS_XR
        if(xr_app&&!z_xr_app_tick(xr_app,&rt,dt,false)){Z_WARN("%s",z_xr_app_diagnostic(xr_app));z_xr_app_destroy(xr_app);xr_app=NULL;z_window_set_vsync(win,st.vsync);if(xr_settings.required)running=false;}
#endif
#ifndef NDEBUG
        ZInput blocked={0};const ZInput*normal=rt.input;ZInputMap*map=rt.actions;
        bool capture_input=debug_console.open||debug_console.release_input;
        if(capture_input){rt.input=&blocked;rt.actions=NULL;rt.mouse_down=false;rt.mouse_wheel=0;}
        if(!debug_console.paused
#ifdef ZEPHYRA_HAS_XR
            &&!z_xr_app_should_pause(xr_app)
#endif
        )z_runtime_update(&rt,dt);
        rt.input=normal;rt.actions=map;
        if(debug_console.release_input&&!debug_console.open){bool held=false;for(int key=0;key<Z_KEY_COUNT;key++)held|=normal->key_down[key];for(int button=0;button<Z_MOUSE_COUNT;button++)held|=normal->mouse_down[button];for(int action=0;action<actions.count;action++)held|=actions.actions[action].down;if(!held)debug_console.release_input=false;}
#else
#ifdef ZEPHYRA_HAS_XR
        if(!z_xr_app_should_pause(xr_app))
#endif
        z_runtime_update(&rt, dt);
#endif
        if (rt.quit_requested) running = false;
        if(rt.resolution_w>0){z_window_resize(win,rt.resolution_w,rt.resolution_h);rt.resolution_w=rt.resolution_h=0;}
        if (rt.fullscreen_request >= 0) { z_window_set_fullscreen(win, rt.fullscreen_request != 0); rt.fullscreen_request = -1; }
        if (rt.pending_scene[0]) {
            ZScene next;
            z_scene_init(&next, "Game");
            if (z_scene_load(&next, rt.pending_scene)) {
#ifdef ZEPHYRA_HAS_XR
                z_xr_app_scene_will_change(xr_app);
#endif
                z_runtime_scene_will_change(&rt);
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
        bool xr_rendered=false;
#ifdef ZEPHYRA_HAS_XR
        if(xr_app)xr_rendered=z_xr_app_render(xr_app,&scene,(float)now,w,h)&&xr_settings.mirror;
#endif
        if(!xr_rendered){Z_PROF("render") z_scene_render_cameras(&scene,w,h);z_ui_render(&scene,w,h);}
#ifdef ZEPHYRA_HAS_XR
        static unsigned xr_smoke_frames;
        if(getenv("ZEPHYRA_XR_SMOKE")&&++xr_smoke_frames==24){Z_INFO("XR player smoke passed: project, rendering and desktop fallback");running=false;}
#endif
        if(graphics_smoke&&graphics_frame==14) {
            bool ok=z_runtime_render_get(&scene,"aa",-1)==Z_AA_FXAA && z_runtime_render_get(&scene,"exposure",0)==1.5f &&
                z_runtime_render_get(&scene,"shadow_resolution",0)==512 && z_runtime_render_get(&scene,"draw_distance",0)==300;
#ifndef ZEPHYRA_NO_3D_RENDERER
            ok=ok&&z_render3d_stats().shadow_maps>0&&z_render3d_stats().post_passes>0;
#endif
            if(!ok){Z_ERROR("Graphics menu smoke failed: live UI graph/render policy mismatch");return 2;}
            Z_INFO("Graphics menu smoke passed: live UI graph, AA, exposure, shadows, draw distance and render passes");
            running=false;
        }
#ifndef NDEBUG
        z_prof_frame_end();
        debug_console_draw(w,h,frame_dt);
#endif
        z_window_swap(win);
#ifdef ZEPHYRA_NX_TRACE
        static unsigned presented;
        if (++presented == 1 || presented == 60) Z_INFO("Swap %u (%dx%d)", presented, w, h);
#endif
#ifdef ZEPHYRA_DEMO
        static unsigned frames;
        if (++frames == 30 && getenv("ZEPHYRA_DEMO_SMOKE")) running = false;
#endif

        if (st.fps_cap > 0
#ifdef ZEPHYRA_HAS_XR
            && !xr_app
#endif
        ) {   /* frame limiter on top of (or instead of) vsync */
            double spent = z_time_now() - now, target = 1.0 / (double)st.fps_cap;
            if (spent < target) z_sleep_ms((int)((target - spent) * 1000.0));
        }
    }

    if (st.autosave_on_quit && z_save_dirty()) z_save_flush();
    z_save_shutdown();
#ifdef ZEPHYRA_HAS_XR
    z_xr_app_destroy(xr_app);
#endif
    z_runtime_free(&rt);
    z_input_map_free(&actions);
    z_input_system_free(&input_system);
    z_scene_free(&scene);

#ifndef ZEPHYRA_NO_2D_RENDERER
    z_lighting_shutdown();
#endif
    z_postfx_shutdown();

#ifndef ZEPHYRA_NO_3D_RENDERER
    z_render3d_shutdown();
#endif
    z_font_cache_clear();
    z_audio_shutdown();
    z_renderer_shutdown();
    z_assets_clear();
    z_window_destroy(win);
    return 0;
}
