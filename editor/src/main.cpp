#include "editor_xr.h"
#include "window_chrome.h"
#include "save_review.h"
void actor_editor_restore_documents();
#include "player_plugins.h"
// Zephyra Editor entry point.
#include "editor.h"
#include "interface_smoke.h"
#include "starter.h"
#include "level_tools.h"
#include "editor_history.h"
#include "asset_import.h"
#include "content_browser.h"
#include "asset_properties.h"
#include "content_preview.h"
#include "zephyra/gl.h"
#include "stb_image_write.h"
#include "project.h"

#include <filesystem>

#include "backends/imgui_impl_opengl3.h"
#include "imgui_internal.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

static std::string executable_dir() {
#ifdef _WIN32
    wchar_t buf[32768];
    DWORD length = GetModuleFileNameW(nullptr, buf, 32768);
    if (!length || length >= 32768) return {};
    return fs::path(buf).parent_path().u8string();
#else
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? "." : p.parent_path().string();
#endif
}

static void build_default_layout(ImGuiID dock) {
    ImGui::DockBuilderRemoveNode(dock);
    ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dock, ImGui::GetMainViewport()->WorkSize);
    ImGuiID center = dock, left, right, bottom;
    left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.17f, nullptr, &center);
    right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.22f, nullptr, &center);
    bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.29f, nullptr, &center);
    ImGui::DockBuilderDockWindow("Hierarchy", left);
    ImGui::DockBuilderDockWindow("Scenes", left);
    ImGui::DockBuilderDockWindow("Inspector", right);
    ImGui::DockBuilderDockWindow("Scene", center);
    ImGui::DockBuilderDockWindow("Game", center);
    ImGui::DockBuilderDockWindow("Content Browser", bottom);
    ImGui::DockBuilderDockWindow("Console", bottom);
    ImGui::DockBuilderDockWindow("Visual Script", center);
    ImGui::DockBuilderDockWindow("Animation Clip", center);
    ImGui::DockBuilderDockWindow("Timeline", center);
    ImGui::DockBuilderFinish(dock);
}

#ifdef Z_MODULE_VERSION_FN
extern "C" int zephyra_editor_run(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
    ed.exe_dir = executable_dir();
    if (argc == 2 && !strcmp(argv[1], "--smoke-sleep")) { z_sleep_ms(5000); return 0; }

    if (argc == 4 && !strcmp(argv[1], "--install-player")) {
        auto error = install_player_package(fs::u8path(argv[3]), fs::u8path(ed.exe_dir)/"sdk", argv[2]);
        if (!error.empty()) fprintf(stderr, "%s\n", error.c_str());
        return error.empty() ? 0 : 1;
    }
    if (argc == 4 && !strcmp(argv[1], "--install-starter")) {
        StarterJob job;
        auto error = job.install(fs::u8path(argv[2]), fs::u8path(argv[3]));
        if (!error.empty()) fprintf(stderr, "%s\n", error.c_str());
        return error.empty() ? 0 : 1;
    }
    if(argc>2 && !strcmp(argv[1],"--import-assets")) {
        std::error_code ec;fs::current_path(argv[2],ec);if(ec)return 1;
        std::vector<std::string> args={"import"};
        for(int i=3;i<argc;i++)args.emplace_back(argv[i]);
        return asset_pipeline_command(args,[](const char *line,void*){puts(line);},nullptr)?0:1;
    }
    // Headless build: zephyra_editor --build <project> [start_scene]
    if (argc > 2 && strcmp(argv[1], "--build") == 0) {
        std::error_code bec;
        fs::current_path(argv[2], bec);
        if (bec) { fprintf(stderr, "Cannot open project '%s'\n", argv[2]); return 1; }
        editor_preferences_load();std::string scene;
        for(int i=3;i<argc;i++){std::string a=argv[i];if(a=="--aot")build_options.aot=true;else if(a=="--renderer"&&i+1<argc){std::string p=argv[++i];if(p=="Auto")build_options.renderer_mode=0;else if(p=="2D")build_options.renderer_mode=1;else if(p=="3D")build_options.renderer_mode=2;else if(p=="Mixed")build_options.renderer_mode=3;else return 2;}else if(a=="--dependencies")build_options.dependency_only=true;else if(a=="--debug")build_options.profile="Debug";else if(a=="--release")build_options.profile="Release";else if(a=="--jobs"&&i+1<argc){try{build_options.jobs=std::stoi(argv[++i]);}catch(...){return 2;}if(build_options.jobs<1||build_options.jobs>256)return 2;}else if(a=="--target"&&i+1<argc)build_options.target=argv[++i];else if(a.size()&&a[0]!='-')scene=a;else return 2;}
        return build_project(scene, [](const char *line, void *) { printf("%s\n", line); fflush(stdout); }, nullptr) ? 0 : 1;
    }

    // The working directory is the project root: <project>/Assets, imgui.ini, ...
    ProjectInfo proj;
    std::error_code ec;
    if (argc > 1 && argv[1][0] && argv[1][0] != '-') {
        if (fs::path(argv[1]).extension() == ".zproject") {
            static std::string project_folder;
            project_folder = fs::absolute(fs::u8path(argv[1])).parent_path().u8string();
            argv[1] = project_folder.data();
        }
        fs::create_directories(argv[1], ec);
        project_read(argv[1], proj);
    } else {
        editor_preferences_load();
        if (!run_hub(ed.exe_dir, proj))
            return 0;   // launcher closed without choosing a project
    }
    fs::current_path(proj.path, ec);
    if (ec) { fprintf(stderr, "Cannot open project '%s': %s\n", proj.path.c_str(), ec.message().c_str()); return 1; }
    recent_projects_add(proj);
    ed.project_name = proj.name;
    ed.project_template = proj.template_id;

    ed.window = z_window_create("Zephyra Editor", 1680, 960);
    if (!ed.window) return 1;
    apply_editor_icon(ed.window, ed.exe_dir);
    z_window_set_decorated(ed.window, false);
    z_window_set_vsync(ed.window, ed.settings.vsync);
    if (!z_renderer_init()) return 1;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.ConfigDockingTransparentPayload = true;
    io.IniFilename = "imgui.ini";
    load_fonts(ed.exe_dir);
    apply_theme();
    imgui_platform_init(ed.window);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    editor_preferences_load();
    ed_init();
    if(getenv("ZEPHYRA_AUTOTEST")&&!strcmp(getenv("ZEPHYRA_AUTOTEST"),"assetimport"))show_asset_import=true;
    z_assets_load("Assets/.zassets");
    actor_editor_restore_documents();
    if(const char *preview=getenv("ZEPHYRA_PREVIEW_ASSET"))content_preview_open(preview);
    if(const char *dir=getenv("ZEPHYRA_CONTENT_DIR"))ed.content_dir=dir;

    double last = z_time_now();
    bool first_frame = true;
    while (!ed.want_quit) {
        asset_import_poll();
        asset_properties_poll();
        content_browser_poll();
        double now = z_time_now();
        float dt = (float)(now - last);
        last = now;
        ed.dt = dt;
        ed.fps = ed.fps * 0.95f + (dt > 0 ? 1.0f / dt : 0) * 0.05f;

        z_window_new_frame(ed.window);
        ZEvent ev;
        while (z_window_poll(ed.window, &ev)) {
            if (ev.type == Z_EVENT_CLOSE) ed.want_quit = true;
            imgui_platform_event(ev);
        }

        // Dev aid: ZEPHYRA_AUTOTEST=play|graph runs a canned scenario for screenshots / smoke tests.
        static const char *autotest = getenv("ZEPHYRA_AUTOTEST");
        static int frame_no = 0;
        frame_no++;
        if (autotest && frame_no == 30) {
            if (!strcmp(autotest, "graph")) ed_open_graph("Assets/Scripts/PlayerController.zgraph");
            else if (!strcmp(autotest, "materials")) { ed_open_material("examples/materials/FloatingChecker.zmat"); }
            else if (!strcmp(autotest, "play")) ed_play();
            else if (!strcmp(autotest, "store")) show_store = true;
            else if (!strcmp(autotest, "buildpack")) { z_window_focus(ed.window); ed.show_build = true; ed.settings.pack_assets = false; ed.settings.package_seed = 0; ed.settings_dirty = true; ed_save_settings(); }
            else if (!strcmp(autotest, "settings")) { ed.show_settings = true; ed.focus_settings = true; z_save_set_float("best", 12); z_save_set_string("player", "Ada"); }
            else if (!strcmp(autotest, "light") || !strcmp(autotest, "camera")) {
                Z_SCENE_FOREACH(&ed.scene, e)
                    if (!strcmp(z_entity_get(&ed.scene, e)->name, !strcmp(autotest, "light") ? "Campfire Light" : "Main Camera")) ed.selected = e;
                ed.focus_scene_tab = true;
            }
            else if (!strcmp(autotest, "paint") || !strcmp(autotest, "fire")) {
                Z_SCENE_FOREACH(&ed.scene, e)
                    if (!strcmp(z_entity_get(&ed.scene, e)->name, !strcmp(autotest, "paint") ? "Level" : "Campfire")) ed.selected = e;
                if (!strcmp(autotest, "paint")) ed.tool = Tool::Paint;
                ed.focus_scene_tab = true;
            }
            else if (!strcmp(autotest, "timeline")) { ed_open_timeline("Assets/Timelines/Intro.ztimeline"); ed.tl_track = 0; ed.tl_key = 1; }
            else if (!strcmp(autotest, "prefab")) {   // select a crate inside the nested stack and recolour it (an override)
                Z_SCENE_FOREACH(&ed.scene, e) {
                    ZEntityData *cd = z_entity_get(&ed.scene, e);
                    ZEntityData *pd = z_entity_get(&ed.scene, cd->parent);
                    if (pd && !strcmp(pd->name, "CrateStack") && !strcmp(cd->name, "Crate")) { ed.selected = e; cd->sprite.color = {0.3f, 0.9f, 0.4f, 1}; }
                }
                ed_mark_edited();
                ed.focus_scene_tab = true;
            }
            else if (!strcmp(autotest, "ctrl")) {
                ZAnimController c; z_anim_ctrl_default(&c);
                snprintf(c.param_names[0], 32, "speed"); snprintf(c.param_names[1], 32, "attack"); c.param_count = 2;
                const char *names[] = {"Idle", "Run", "Attack"};
                for (int i = 0; i < 3; i++) { snprintf(c.states[i].name, 32, "%s", names[i]); snprintf(c.states[i].clip, 256, "Assets/Animations/CoinSpin.zanim"); c.states[i].speed = 1; }
                c.state_count = 3;
                c.transitions[0] = ZAnimTransition{0, 1, false, 0, 1, {{0, Z_COND_GREATER, 0.1f}}};
                c.transitions[1] = ZAnimTransition{1, 0, false, 0, 1, {{0, Z_COND_LESS, 0.1f}}};
                c.transitions[2] = ZAnimTransition{-1, 2, false, 0, 1, {{1, Z_COND_GREATER, 0.5f}}};
                c.transitions[3] = ZAnimTransition{2, 0, true, 1.0f, 0, {}};
                c.transition_count = 4;
                z_anim_ctrl_save(&c, "Assets/Animations/Hero.zctrl");
                ed_rescan_assets(true);
                ed_open_ctrl("Assets/Animations/Hero.zctrl");
            }
            else if (!strcmp(autotest, "softlight")) {
                Z_SCENE_FOREACH(&ed.scene, e) {
                    ZEntityData *ld = z_entity_get(&ed.scene, e);
                    if (ld->mask & Z_COMP_LIGHT) { if (ld->light.type != Z_LIGHT_GLOBAL) { ld->light.shadows = true; ld->light.softness = 0.5f; ld->light.radius = 7; ld->light.intensity = 1.6f; } }
                    if ((ld->mask & Z_COMP_COLLIDER) && !strncmp(ld->name, "Crate", 5)) ld->collider.casts_shadow = true;
                }
                ed.focus_game_tab = true;
            }
            else if (!strcmp(autotest, "normals")) {
                const int n = 64;   // a dome normal map
                std::vector<unsigned char> px((size_t)n * n * 4);
                for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
                    float fx = ((float)x + 0.5f) / n * 2 - 1, fy = 1 - ((float)y + 0.5f) / n * 2, r2 = fx * fx + fy * fy;
                    float nz = r2 < 1 ? sqrtf(1 - r2) : 0, nx = fx, ny = fy;
                    if (r2 >= 1) { nx = 0; ny = 0; nz = 1; }
                    unsigned char *q = &px[((size_t)y * n + x) * 4];
                    q[0] = (unsigned char)((nx * 0.5f + 0.5f) * 255); q[1] = (unsigned char)((ny * 0.5f + 0.5f) * 255); q[2] = (unsigned char)((nz * 0.5f + 0.5f) * 255); q[3] = 255;
                }
                stbi_write_png("Assets/Sprites/dome_n.png", n, n, 4, px.data(), n * 4);
                Z_SCENE_FOREACH(&ed.scene, e) {
                    ZEntityData *ld = z_entity_get(&ed.scene, e);
                    if ((ld->mask & Z_COMP_SPRITE) && (!strncmp(ld->name, "Crate", 5) || !strcmp(ld->name, "Player") || !strcmp(ld->name, "Coin"))) snprintf(ld->sprite.normal_map, sizeof ld->sprite.normal_map, "Assets/Sprites/dome_n.png");
                    if ((ld->mask & Z_COMP_LIGHT) && ld->light.type != Z_LIGHT_GLOBAL) { ld->light.intensity = 2.0f; ld->light.radius = 9; }
                }
                ed.focus_game_tab = true;
            }
            else if(!strcmp(autotest,"runtimeui")) {
                z_scene_load(&ed.scene,"Assets/Main.zscene");
                z_loc_load("Assets/Menu.zloc");z_loc_set_language("ru");
                ed.view3d=true;ed.cam3.pos={18,26,40};ed.cam3.yaw=0;ed.cam3.pitch=-0.66f;
                ed.selected=z_scene_find_name(&ed.scene,"Settings");ed.focus_game_tab=true;
            }
            else if(!strcmp(autotest,"aiaudio")) {
                z_scene_load(&ed.scene,"Assets/Main.zscene");
                ed.view3d=true;ed.cam3.pos={18,26,40};ed.cam3.yaw=0;ed.cam3.pitch=-0.66f;
                ed.selected=z_scene_find_name(&ed.scene,"Agent 00");ed.focus_scene_tab=true;
            }
            else if(!strcmp(autotest,"animation3d")) {
                z_scene_load(&ed.scene,"Assets/Main.zscene");
                ed.view3d=true;ed.cam3.pos={0,1.5f,7};ed.cam3.yaw=0;ed.cam3.pitch=0;
                Z_SCENE_FOREACH(&ed.scene,e) if(!strcmp(z_entity_get(&ed.scene,e)->name,"Tall rig")) ed.selected=e;
                ed.focus_scene_tab=true;
            }
            else if(!strcmp(autotest,"sprite2d")) {
                z_scene_load(&ed.scene,"examples/sprite2d/Demo.zscene");
                ed.view3d=false;ed.cam_pos={0,0};ed.cam_zoom=65;
                ed.selected=z_scene_find_name(&ed.scene,"Skinned Robot");ed.focus_scene_tab=true;
            }
            else if (!strcmp(autotest, "scene3d") || !strcmp(autotest,"post3d") || !strcmp(autotest,"optimization")) {
                ed_new_scene();
                ZEntity c2d = z_scene_primary_camera(&ed.scene);
                if (c2d) z_entity_destroy(&ed.scene, c2d);
                ed_create_demo_3d(true);
                ed.view3d = true;
                ed.cam3.pos = {7.5f, 5.0f, 10.0f}; ed.cam3.yaw = -0.64f; ed.cam3.pitch = -0.38f;
                Z_SCENE_FOREACH(&ed.scene, e) if (!strcmp(z_entity_get(&ed.scene, e)->name, "Sphere")) { ed.selected = e; break; }
                ed.focus_scene_tab = true;
                if(!strcmp(autotest,"optimization")) {
                    z_scene_load(&ed.scene,"examples/scene_optimization/Forest.zscene");
                    ed.selected=z_scene_find_name(&ed.scene,"Tree Patch");
                    ed.cam3.pos={12,8,20};ed.cam3.yaw=-.5f;ed.cam3.pitch=-.25f;
                }
                if(!strcmp(autotest,"post3d")) {
                    auto &fx=ed.scene.render_settings.post; fx.aa=Z_AA_TAA; fx.motion_blur=fx.dof=fx.ssr=fx.fog=true;
                    fx.focus_distance=12; fx.fog_density=.015f; ed.show_settings=true; ed.focus_settings=true;
                }
            }
            else if (!strcmp(autotest, "pointshadow")) {
                ed_new_scene();
                ZEntity c2d = z_scene_primary_camera(&ed.scene);
                if (c2d) z_entity_destroy(&ed.scene, c2d);
                ed_create_demo_3d(true);
                std::vector<ZEntity> kill;
                Z_SCENE_FOREACH(&ed.scene, e) { ZEntityData *ld = z_entity_get(&ed.scene, e); if ((ld->mask & Z_COMP_LIGHT) && ld->light.type != Z_LIGHT_POINT) kill.push_back(e); }
                for (ZEntity e : kill) z_entity_destroy(&ed.scene, e);
                Z_SCENE_FOREACH(&ed.scene, e) { ZEntityData *ld = z_entity_get(&ed.scene, e); if (ld->mask & Z_COMP_LIGHT) { ld->light.intensity = 120; ld->light.radius = 14; ld->light.color = {1, 0.9f, 0.8f, 1}; ld->transform.position = {-0.5f, 3.2f}; ld->transform.z = 0.8f; } }
                ed.view3d = true;
                ed.cam3.pos = {5.5f, 4.5f, 8.0f}; ed.cam3.yaw = -0.6f; ed.cam3.pitch = -0.4f;
                ed.focus_scene_tab = true;
            }
            else if (!strcmp(autotest, "gltf")) {
                ed_new_scene();
                ZEntity c2d = z_scene_primary_camera(&ed.scene);
                if (c2d) z_entity_destroy(&ed.scene, c2d);
                ed_create_demo_3d(false);
                ZEntity bar = ed_create_mesh("Assets/Models/bar.gltf");
                ZEntityData *bd = z_entity_get(&ed.scene, bar);
                snprintf(bd->mesh.anim, sizeof bd->mesh.anim, "Bend"); bd->mesh.anim_playing = true; bd->mesh.anim_loop = true;
                bd->transform.scale = {1.5f, 1.5f}; bd->transform.scale_z = 1.5f;
                z_entity_set_world_position3(&ed.scene, bar, z_v3(-1.5f, 0, 0));
                ed.view3d = true;
                ed.cam3.pos = {0.5f, 1.5f, 6.0f}; ed.cam3.yaw = 0; ed.cam3.pitch = -0.1f;
                ed.selected = bar;
                ed.focus_scene_tab = true;
            }
            else if (!strcmp(autotest, "world3d")) {
                ed_new_scene();
                ZEntity c2d = z_scene_primary_camera(&ed.scene);
                if (c2d) z_entity_destroy(&ed.scene, c2d);
                ed.view3d = true;
                ed_create_demo_3d(false);
                ZEntity terr = ed_create_terrain();
                z_entity_get(&ed.scene, terr)->terrain.size = {70, 70};
                z_entity_get(&ed.scene, terr)->terrain.height = 9;
                for (int i = 0; i < 6; i++) {
                    ZEntity b = ed_create_physics3d(i % 3 == 0 ? "sphere" : i % 3 == 1 ? "cube" : "capsule", true);
                    float h = 0; ZVec3 n;
                    ZMat4 w = z_entity_world_matrix(&ed.scene, terr);
                    z_terrain_sample(&z_entity_get(&ed.scene, terr)->terrain, w, z_mat4_inverse(w), z_v3(-2.0f + (float)i * 1.3f, 0, 2), &h, &n);
                    z_entity_set_world_position3(&ed.scene, b, z_v3(-2.0f + (float)i * 1.3f, h + 3.0f + (float)i * 0.6f, 2));
                    z_entity_get(&ed.scene, b)->mesh.color = {0.9f - 0.1f * (float)i, 0.4f + 0.08f * (float)i, 0.3f, 1};
                }
                ZEntity fire = ed_create_particles3d();
                ZMat4 w = z_entity_world_matrix(&ed.scene, terr);
                float h = 0; ZVec3 n;
                z_terrain_sample(&z_entity_get(&ed.scene, terr)->terrain, w, z_mat4_inverse(w), z_v3(2, 0, -2), &h, &n);
                z_entity_set_world_position3(&ed.scene, fire, z_v3(2, h + 0.2f, -2));
                ed.cam3.pos = {9, 9, 14}; ed.cam3.yaw = -0.6f; ed.cam3.pitch = -0.4f;
                if (getenv("ZEPHYRA_SAVE")) { ed.scene_path = "Assets/Scenes/Main.zscene"; ed_save_scene(ed.scene_path); }
                else ed_play();
            }
            else if (!strcmp(autotest, "multi")) {
                Z_SCENE_FOREACH(&ed.scene, e)
                    if (!strncmp(z_entity_get(&ed.scene, e)->name, "Crate ", 6) || !strcmp(z_entity_get(&ed.scene, e)->name, "Player")) { if (!ed.selected) ed_select(e); else ed_toggle_select(e); }
                ed_copy_selected();
                ed_paste();
                ed.focus_scene_tab = true;
            }
            else if (!strcmp(autotest, "postfx")) {
                ZEntityData *cd = z_entity_get(&ed.scene, z_scene_primary_camera(&ed.scene));
                ZPostFX &f = cd->camera.fx;
                z_postfx_defaults(&f);
                f.enabled = true; f.bloom = true; f.bloom_threshold = 0.55f; f.bloom_intensity = 1.0f; f.vignette = 0.7f; f.saturation = 1.25f;
                f.tint = {1.0f, 0.95f, 0.85f, 1}; f.scanlines = 0.12f;
                ed.selected = z_scene_primary_camera(&ed.scene);
                ed.focus_game_tab = true;
            }
            else if (!strcmp(autotest, "minimap")) {
                ZEntity mm = ed_create_ui(Z_UI_PANEL);   // not used: just make the scene busy
                (void)mm;
                ZEntity cam2 = z_entity_create(&ed.scene, "Minimap Camera", Z_NULL_ENTITY);
                ZEntityData *cd = z_entity_get(&ed.scene, cam2);
                cd->mask |= Z_COMP_CAMERA;
                cd->camera = {};
                cd->camera.ortho_size = 9; cd->camera.clear_color = {0.05f, 0.05f, 0.08f, 1};
                z_camera_defaults(&cd->camera);
                cd->camera.viewport_enabled = true; cd->camera.viewport = {0.72f, 0.04f, 0.26f, 0.3f}; cd->camera.border = true;
                ed.selected = cam2;
                ed.focus_game_tab = true;
            }
            else if (!strcmp(autotest, "widgets")) {
                ZEntity panel = ed_create_ui(Z_UI_PANEL);
                auto *pd = z_entity_get(&ed.scene, panel);
                pd->ui.anchor = Z_ANCHOR_TOP_LEFT; pd->ui.offset = {40, 40}; pd->ui.pivot = {0, 0}; pd->ui.size = {320, 300}; pd->ui.layout = Z_LAYOUT_VERTICAL;
                for (int type = Z_UI_SLIDER; type <= Z_UI_INPUT; ++type) {
                    auto *widget = z_entity_get(&ed.scene, ed_create_ui((ZUIType)type, panel));
                    if (!widget || strcmp(widget->name, ui_names[type])) abort();
                }
                ZEntity tx = ed_create_ui(Z_UI_TEXT, panel);
                auto *td = z_entity_get(&ed.scene, tx);
                td->ui.wrap = true; td->ui.size.y = 90; td->ui.font_size = 18;
                snprintf(td->ui.text, sizeof td->ui.text, "This long sentence is wrapped to the width of the panel by the word wrap option.");
                ed.selected = tx;
                ed.focus_game_tab = true;
            }
            else if (!strcmp(autotest, "anim")) ed_open_clip("Assets/Animations/CoinSpin.zanim");
        }
        if (autotest && !strcmp(autotest, "play") && frame_no > 60 && frame_no < 140) ed.game_input.key_down[Z_KEY_RIGHT] = true;

        imgui_platform_new_frame(ed.window, dt);
        ImGui_ImplOpenGL3_NewFrame();
        content_browser_smoke_input();
        console_smoke_input();
        save_review_smoke_input();
        ImGui::NewFrame();
        ed_flush_logs();
        imgui_platform_apply_cursor();

        z_prof_frame_begin();
        const bool content_locked = content_browser_editing_locked();
        // Keep the dockspace and all viewports drawing during background work.
        // Mutations freeze editing, while ordinary indexing remains interactive.
        {
            if (!content_locked) {
                ed_history_begin_frame();
                ed_update_game_input();
                if(autotest && !strcmp(autotest,"authoring") && frame_no>=36 && frame_no<=46)panel_authoring_smoke(frame_no-36);
                if(autotest && !strcmp(autotest,"leveltools") && frame_no>=36 && frame_no<=63) level_tools_smoke(frame_no-36);
                if(autotest && !strcmp(autotest,"editing") && frame_no>35) {
                    static int step=0; static uint64_t entity_id=0; static float x=0;
                    if(step==0) {
                        auto e=ed.scene.root_first;
                        if(!e)e=z_entity_create(&ed.scene,"History smoke",0);
                        auto *d=z_entity_get(&ed.scene,e); entity_id=d->persistent_id; x=d->transform.position.x;
                        d->transform.position.x=x+3; ed.selected=e; ed_mark_edited();
                    } else if(step==1) ed_undo();
                    else if(step==2) {
                        auto *d=z_entity_get(&ed.scene,z_scene_find_id(&ed.scene,entity_id));
                        if(!d || fabsf(d->transform.position.x-x)>.001f) { Z_ERROR("Editor history smoke: undo failed"); return 2; }
                        ed_redo();
                    } else if(step==3) {
                        auto *d=z_entity_get(&ed.scene,z_scene_find_id(&ed.scene,entity_id));
                        if(!d || fabsf(d->transform.position.x-x-3)>.001f) { Z_ERROR("Editor history smoke: redo failed"); return 2; }
                        Z_INFO("Editor history smoke: undo/redo passed");
                    } else if(step==4) {
                        auto cube=z_entity_create(&ed.scene,"Multi-edit cube",0);
                        z_entity_add_mesh(z_entity_get(&ed.scene,cube),"primitive:cube");
                        z_entity_get(&ed.scene,cube)->transform.position.x=2;
                        ed.selected=cube; ed.multi_for=cube; ed.multi={ed.scene.root_first}; ed.view3d=true; ed_mark_edited();
                    }
                    ++step;
                }
                if (autotest && !strcmp(autotest, "play") && (frame_no == 100 || frame_no == 118))
                    ed.game_input.key_pressed[Z_KEY_E] = true;
                if (autotest && !strcmp(autotest, "play") && frame_no > 60 && frame_no < 140)
                    ed.game_input.key_down[Z_KEY_RIGHT] = true;
                if(autotest&&!strcmp(autotest,"properties")&&frame_no>=36&&frame_no<=41)asset_properties_smoke(frame_no-36);
                if(autotest&&!strcmp(autotest,"workspace")&&frame_no>=36&&frame_no<=39)actor_editor_smoke(frame_no-36);
                ed_tick(dt);
                ed_handle_shortcuts();
            }
            ImGui::BeginDisabled(content_locked);
            if (window_chrome(ed.window, "ZEPHYRA / EDITOR")) ed.want_quit = true;
            ed_draw_menu_bar();

            const float toolbar_h = 40, status_h = 26;
            ed_draw_toolbar(toolbar_h);

            ImGuiViewport *vp = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y + toolbar_h));
            ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, vp->WorkSize.y - toolbar_h - status_h));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
            ImGui::Begin("##DockHost", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoBackground);
            ImGui::PopStyleVar(2);
            ImGuiID dock = ImGui::GetID("ZephyraDockSpace");
            if (first_frame || ed.reset_layout || !ImGui::DockBuilderGetNode(dock)) {
                if (first_frame ? !ImGui::DockBuilderGetNode(dock) || ed.reset_layout : true)
                    build_default_layout(dock);
                ed.reset_layout = false;
            }
            ImGui::DockSpace(dock, ImVec2(0, 0), ImGuiDockNodeFlags_None);
            ImGui::End();
            first_frame = false;

            panel_scenes();
            panel_level_tools();
            panel_hierarchy();
            panel_inspector();
            panel_scene_view();
            panel_game_view();
            panel_content();
            content_preview_panel();
            panel_asset_import();
            panel_store();
            panel_console();
            panel_graph();
            panel_material();
            panel_animation();
            panel_authoring();

            panel_controller();
            panel_profiler();
            panel_timeline();

            editor_preferences_tick();

            panel_build();
            if (ed.show_demo)
                ImGui::ShowDemoWindow(&ed.show_demo);

            ed_draw_status_bar(status_h);
            ImGui::EndDisabled();
            auxiliary_workspace_frame(dt);
            draw_save_review();
            if (!content_locked) {
                ed_commit_if_idle();
                editor_scenes_sync();
            }
        }
        if (content_browser_working()) {
            ImGui::SetNextWindowSize(ImVec2(430, 145), ImGuiCond_Always);
            ImGui::Begin(ed_label("Content Browser operation"), nullptr, ImGuiWindowFlags_NoCollapse);
            ImGui::TextWrapped("%s",ed_text(content_locked ? "Applying validated file changes. Editing resumes when the operation completes."
                                             : "Updating the asset database in the background."));
            ImGui::Text(ed_text("Working%s"), int(z_time_now() * 2) % 2 ? "..." : "");
            if (ImGui::Button(ed_label("Cancel operation")))
                content_browser_cancel();
            ImGui::End();
        }

        if(autotest&&!strcmp(autotest,"interface")){if(frame_no==1&&getenv("ZEPHYRA_EDITOR_CONFIG")){for(int lang=0;lang<3;lang++){editor_preferences.language=lang;if(!editor_preferences_save())abort();editor_preferences.language=-1;editor_preferences_load();if(editor_preferences.language!=lang)abort();}Z_INFO("Interface language persistence passed: en/ru/ja");}if(frame_no<3)z_window_focus(ed.window);editor_preferences.language=((frame_no-1)/12)%3;interface_smoke_frame(frame_no-1,editor_preferences.language);if(frame_no==36)ed.want_quit=true;}
        if(autotest&&!strcmp(autotest,"xr")&&frame_no==40)ed_xr_smoke();
        content_browser_smoke_frame();
        console_smoke_frame();

        char title[256];
        snprintf(title, sizeof title, "Zephyra Editor - %s - %s%s", ed.project_name.c_str(), ed.scene.name,
                 ed.dirty ? "*" : "");
        static char last_title[256];
        if (strcmp(title, last_title) != 0) {
            z_window_set_title(ed.window, title);
            strcpy(last_title, title);
        }

        ImGui::Render();
        int w, h;
        z_window_size(ed.window, &w, &h);
        z_rt_bind(nullptr, w, h);
        z_renderer_clear({0.07f, 0.07f, 0.08f, 1});
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        const bool screenshot_mode = autotest &&
            (!strcmp(autotest, "materials") || !strcmp(autotest, "post3d") || !strcmp(autotest, "optimization") ||
             !strcmp(autotest, "sprite2d") || !strcmp(autotest, "animation3d") || !strcmp(autotest, "aiaudio") ||
             !strcmp(autotest, "runtimeui") || !strcmp(autotest, "assetimport") || !strcmp(autotest, "content") ||
             !strcmp(autotest, "editing") || !strcmp(autotest, "leveltools") || !strcmp(autotest, "authoring") ||
             !strcmp(autotest, "properties") || !strcmp(autotest, "store") || !strcmp(autotest, "console") || !strcmp(autotest, "workspace") || !strcmp(autotest, "widgets") || !strcmp(autotest, "play") || !strcmp(autotest,"xr"));
        if ((autotest && !strcmp(autotest,"interface") && frame_no==36) || (screenshot_mode && frame_no == 90) || (autotest && !strcmp(autotest, "contentfixes") && ed.want_quit)) {
            const char *path = getenv("ZEPHYRA_SMOKE_SCREENSHOT");
            if (path) {
                std::vector<unsigned char> pixels((size_t)w * h * 4);
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                stbi_flip_vertically_on_write(1);
                stbi_write_png(path, w, h, 4, pixels.data(), w * 4);
                stbi_flip_vertically_on_write(0);
            }
            ed.want_quit = true;
        }
        z_prof_frame_end();
        static int applied_vsync = -1;
        const bool desired_vsync=ed_xr_active()?false:ed.settings.vsync;
        if (applied_vsync != int(desired_vsync)) { z_window_set_vsync(ed.window, desired_vsync); applied_vsync = int(desired_vsync); }
        z_window_swap(ed.window);
    }

    store_shutdown();
    content_browser_shutdown();
    content_preview_shutdown();
    build_shutdown();
    auxiliary_workspace_shutdown();
    actor_editor_shutdown();
    panel_authoring_shutdown();
    panel_material_shutdown();
    asset_import_shutdown();
    editor_scenes_shutdown();
    ed_shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    z_rt_destroy(&ed.scene_rt);
    z_rt_destroy(&ed.game_rt);
    z_lighting_shutdown();
    z_postfx_shutdown();
    z_debug_shutdown();
    z_render3d_shutdown();
    z_renderer_shutdown();
    z_assets_clear();
    z_window_destroy(ed.window);
    z_log_set_callback(nullptr, nullptr);
#ifndef _WIN32
    if (ed.relaunch) {   // back to the project hub
        std::string exe = (fs::path(ed.exe_dir) / "zephyra_editor").string();
        execl(exe.c_str(), exe.c_str(), (char *)nullptr);
    }
#else
    if (ed.relaunch) _spawnl(_P_NOWAIT, (fs::path(ed.exe_dir) / "zephyra_editor.exe").string().c_str(), "zephyra_editor.exe", nullptr);
#endif
    return 0;
}
