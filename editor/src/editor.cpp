#include "editor_xr.h"
#include "content_browser.h"
#include "asset_properties.h"
bool auxiliary_workspace_editing();
void auxiliary_focus_workspace();
#include "starter.h"
#include "save_review.h"
// Editor document model: undo/redo, play mode, scene operations, menus, toolbar.
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "editor.h"
#include "level_tools.h"
#include "editor_history.h"
#include "asset_import.h"
#include "console_log.h"

#include <algorithm>
#include <map>
#include <set>
#include <filesystem>

namespace fs = std::filesystem;

Editor ed;
static EditorLogQueue log_queue;

static bool any_prefab_instance();
static bool g_open_scene_popup, g_save_as_popup, g_about_popup;
static char g_save_as_buf[256];

static void free_stack(std::vector<ZScene> &v) {
    for (auto &s : v) z_scene_free(&s);
    v.clear();
}

static void reset_history() {
    ed_history_reset();
    free_stack(ed.undo);
    free_stack(ed.redo);
    z_scene_copy(&ed.baseline, &ed.scene);
    ed.edit_pending = false;
}

static void on_log(ZLogLevel level, const char *msg, void *) {
    log_queue.push(level, msg, z_time_now());
}

static void append_log(LogLine line) {
    auto level = line.level;
    ed.log.push_back(std::move(line));
    if (ed.log.size() > 2000) ed.log.erase(ed.log.begin(), ed.log.begin() + 500);
    if (level == Z_LOG_INFO || level == Z_LOG_TRACE) ed.log_infos++;
    else if (level == Z_LOG_WARN) ed.log_warns++;
    else ed.log_errors++;
}

void ed_flush_logs() {
    size_t dropped = 0;
    auto lines = log_queue.drain(dropped);
    if (dropped) append_log({Z_LOG_WARN, "[editor] Dropped " + std::to_string(dropped) +
        " log messages while the UI was busy", z_time_now()});
    for (auto &line : lines) append_log(std::move(line));
}

void ed_clear_logs() {
    log_queue.clear();
    ed.log.clear();
    ed.log_infos = ed.log_warns = ed.log_errors = 0;
}

static void generate_player_graph(const char *path) {
    if (z_file_exists(path)) return;
    ZGraph g;
    z_graph_init(&g, "PlayerController");
    z_graph_add_var(&g, "speed", 4.0f);
    z_graph_add_var(&g, "jump", 6.0f);
    int upd = z_graph_add_node(&g, ZN_ON_UPDATE, 40, 40);
    int axis = z_graph_add_node(&g, ZN_KEY_AXIS, 40, 180);
    int speed = z_graph_add_node(&g, ZN_GET_VAR, 40, 300);
    int mul = z_graph_add_node(&g, ZN_MUL, 320, 220);
    int setvx = z_graph_add_node(&g, ZN_SET_VEL_X, 520, 40);
    int key = z_graph_add_node(&g, ZN_ON_KEY_PRESSED, 40, 400);
    int key2 = z_graph_add_node(&g, ZN_ON_KEY_PRESSED, 40, 500);
    int jump = z_graph_add_node(&g, ZN_GET_VAR, 300, 560);
    int imp = z_graph_add_node(&g, ZN_ADD_IMPULSE, 520, 400);
    int ps = z_graph_add_node(&g, ZN_PLAY_SOUND, 780, 400);
    snprintf(z_graph_find_node(&g, ps)->text, 128, "Assets/Audio/jump.wav");
    z_graph_find_node(&g, speed)->ivalue = 0;
    z_graph_find_node(&g, jump)->ivalue = 1;
    z_graph_find_node(&g, key)->ivalue = Z_KEY_SPACE;
    z_graph_find_node(&g, key2)->ivalue = Z_KEY_UP;
    z_graph_connect(&g, upd, 0, setvx, 0);
    z_graph_connect(&g, axis, 0, mul, 0);
    z_graph_connect(&g, speed, 0, mul, 1);
    z_graph_connect(&g, mul, 0, setvx, 1);
    z_graph_connect(&g, key, 0, imp, 0);
    z_graph_connect(&g, key2, 0, imp, 0);
    z_graph_connect(&g, jump, 0, imp, 2);
    z_graph_connect(&g, imp, 0, ps, 0);

    /* picking up coins: bump the score variable and show it in the HUD */
    z_graph_add_var(&g, "score", 0.0f);
    int tev = z_graph_add_node(&g, ZN_ON_TRIGGER_ENTER, 40, 660);
    int who = z_graph_add_node(&g, ZN_OTHER_NAME_IS, 40, 780);
    int br = z_graph_add_node(&g, ZN_BRANCH, 300, 660);
    int getsc = z_graph_add_node(&g, ZN_GET_VAR, 300, 800);
    int add1 = z_graph_add_node(&g, ZN_ADD, 540, 800);
    int setsc = z_graph_add_node(&g, ZN_SET_VAR, 780, 660);
    int getsc2 = z_graph_add_node(&g, ZN_GET_VAR, 780, 800);
    int settext = z_graph_add_node(&g, ZN_SET_UI_TEXT, 1040, 660);
    snprintf(z_graph_find_node(&g, who)->text, 128, "Coin");
    z_graph_find_node(&g, getsc)->ivalue = 2;
    z_graph_find_node(&g, getsc2)->ivalue = 2;
    z_graph_find_node(&g, setsc)->ivalue = 2;
    z_graph_find_node(&g, add1)->defaults[1] = 1;
    snprintf(z_graph_find_node(&g, settext)->text, 128, "ScoreText");
    snprintf(z_graph_find_node(&g, settext)->text2, 128, "Score: ");
    z_graph_connect(&g, tev, 0, br, 0);
    z_graph_connect(&g, who, 0, br, 1);
    z_graph_connect(&g, br, 0, setsc, 0);
    z_graph_connect(&g, getsc, 0, add1, 0);
    z_graph_connect(&g, add1, 0, setsc, 1);
    int shake = z_graph_add_node(&g, ZN_CAMERA_SHAKE, 1300, 660);
    z_graph_find_node(&g, shake)->defaults[1] = 0.2f;
    z_graph_connect(&g, setsc, 0, settext, 0);
    z_graph_connect(&g, settext, 0, shake, 0);
    /* remember the best score across runs (and show it on start) */
    int ssaved = z_graph_add_node(&g, ZN_SET_SAVED, 1560, 660), todisk = z_graph_add_node(&g, ZN_SAVE_TO_DISK, 1820, 660);
    int maxn = z_graph_add_node(&g, ZN_MAX, 1300, 800), gsc3 = z_graph_add_node(&g, ZN_GET_VAR, 1040, 800), gbest = z_graph_add_node(&g, ZN_GET_SAVED, 1040, 880);
    snprintf(z_graph_find_node(&g, ssaved)->text, 128, "best");
    snprintf(z_graph_find_node(&g, gbest)->text, 128, "best");
    z_graph_find_node(&g, gsc3)->ivalue = 2;
    z_graph_connect(&g, shake, 0, ssaved, 0);
    z_graph_connect(&g, ssaved, 0, todisk, 0);
    z_graph_connect(&g, gsc3, 0, maxn, 0);
    z_graph_connect(&g, gbest, 0, maxn, 1);
    z_graph_connect(&g, maxn, 0, ssaved, 1);
    int st0 = z_graph_add_node(&g, ZN_ON_START, 40, 1200), setbest = z_graph_add_node(&g, ZN_SET_UI_TEXT, 300, 1200), gbest2 = z_graph_add_node(&g, ZN_GET_SAVED, 40, 1300);
    snprintf(z_graph_find_node(&g, setbest)->text, 128, "BestText");
    snprintf(z_graph_find_node(&g, setbest)->text2, 128, "Best: ");
    snprintf(z_graph_find_node(&g, gbest2)->text, 128, "best");
    z_graph_connect(&g, st0, 0, setbest, 0);
    z_graph_connect(&g, gbest2, 0, setbest, 1);
    z_graph_connect(&g, getsc2, 0, settext, 1);

    /* E drops a crate above the player (runtime prefab spawn) */
    int kev = z_graph_add_node(&g, ZN_ON_KEY_PRESSED, 40, 960);
    int spawn = z_graph_add_node(&g, ZN_SPAWN_PREFAB, 540, 960);
    int px = z_graph_add_node(&g, ZN_GET_POS_X, 300, 1040);
    int py = z_graph_add_node(&g, ZN_GET_POS_Y, 60, 1100);
    int py3 = z_graph_add_node(&g, ZN_ADD, 300, 1100);
    z_graph_find_node(&g, kev)->ivalue = Z_KEY_E;
    z_graph_find_node(&g, py3)->defaults[1] = 3;
    snprintf(z_graph_find_node(&g, spawn)->text, 128, "Assets/Prefabs/Crate.zprefab");
    z_graph_connect(&g, kev, 0, spawn, 0);
    z_graph_connect(&g, px, 0, spawn, 1);
    z_graph_connect(&g, py, 0, py3, 0);
    z_graph_connect(&g, py3, 0, spawn, 2);
    z_graph_save(&g, path);
    z_graph_free(&g);
}

static void add_key(ZTrack *tr, ZKeyframe k) { z_timeline_add_key(tr, &k); }

static void generate_reset_graph(const char *path) {
    if (z_file_exists(path)) return;
    ZGraph g;
    z_graph_init(&g, "ResetButton");
    int ev = z_graph_add_node(&g, ZN_ON_UI_CLICK, 40, 40);
    int ld = z_graph_add_node(&g, ZN_LOAD_SCENE, 300, 40);
    snprintf(z_graph_find_node(&g, ld)->text, 128, "Assets/Scenes/Main.zscene");
    z_graph_connect(&g, ev, 0, ld, 0);
    z_graph_save(&g, path);
    z_graph_free(&g);
}

static void generate_coin_graph(const char *path) {
    if (z_file_exists(path)) return;
    ZGraph g;
    z_graph_init(&g, "CoinPickup");
    int ev = z_graph_add_node(&g, ZN_ON_TRIGGER_ENTER, 40, 40);
    int who = z_graph_add_node(&g, ZN_OTHER_NAME_IS, 40, 180);
    int br = z_graph_add_node(&g, ZN_BRANCH, 300, 40);
    int snd = z_graph_add_node(&g, ZN_PLAY_SOUND, 560, 40);
    int kill = z_graph_add_node(&g, ZN_DESTROY_SELF, 820, 40);
    snprintf(z_graph_find_node(&g, who)->text, 128, "Player");
    snprintf(z_graph_find_node(&g, snd)->text, 128, "Assets/Audio/coin.wav");
    z_graph_connect(&g, ev, 0, br, 0);
    z_graph_connect(&g, who, 0, br, 1);
    int spawn = z_graph_add_node(&g, ZN_SPAWN_PREFAB, 820, 40);
    int cx = z_graph_add_node(&g, ZN_GET_POS_X, 560, 200), cy = z_graph_add_node(&g, ZN_GET_POS_Y, 560, 270);
    snprintf(z_graph_find_node(&g, spawn)->text, 128, "Assets/Prefabs/CoinSparkle.zprefab");
    z_graph_find_node(&g, kill)->x = 1090;
    z_graph_connect(&g, br, 0, snd, 0);
    z_graph_connect(&g, snd, 0, spawn, 0);
    z_graph_connect(&g, cx, 0, spawn, 1);
    z_graph_connect(&g, cy, 0, spawn, 2);
    z_graph_connect(&g, spawn, 0, kill, 0);
    z_graph_save(&g, path);
    z_graph_free(&g);
}

/* ---------------------------------------------------------- project settings */

static std::map<std::pair<std::string, int>, double> g_node_runs;
static std::set<std::pair<std::string, int>> g_breakpoints;

bool ed_has_breakpoint(const std::string &g, int n) { return g_breakpoints.count({g, n}) != 0; }
void ed_toggle_breakpoint(const std::string &g, int n) { auto k = std::make_pair(g, n); if (!g_breakpoints.erase(k)) g_breakpoints.insert(k); }
double ed_node_last_run(const std::string &g, int n) {
    auto it = g_node_runs.find({g, n});
    return it == g_node_runs.end() ? 1e9 : ImGui::GetTime() - it->second;
}

static void debug_hook(void *, const char *graph, int node) {
    auto key = std::make_pair(std::string(graph), node);
    g_node_runs[key] = ImGui::GetTime();
    if (ed.play == PlayState::Playing && g_breakpoints.count(key)) {
        ed.play = PlayState::Paused;
        Z_INFO("Breakpoint hit: %s node %d (paused after this frame)", graph, node);
    }
}

void ed_debug_install(bool on) { z_script_set_debug_hook(on ? debug_hook : nullptr, nullptr); if (!on) g_node_runs.clear(); }

void ed_load_actions() {
    z_input_map_free(&ed.actions);
    z_input_map_init(&ed.actions, &ed.game_input);
    if(!ed.input_system.initialized) z_input_system_init(&ed.input_system,nullptr);
    if(ed.input_system.initialized) z_input_map_attach(&ed.actions,&ed.input_system,0);
    if (!z_input_map_load(&ed.actions, "Assets/input.zinput")) return;
    ed.actions_dirty = false;
}

bool ed_save_actions() {
    bool ok = z_input_map_save(&ed.actions, "Assets/input.zinput");
    if (ok) ed.actions_dirty = false;
    return ok;
}

static void write_default_actions() {
    if (z_file_exists("Assets/input.zinput")) return;
    ZInputMap m;
    z_input_map_init(&m, nullptr);
    auto add = [&](const char *name, std::initializer_list<ZBinding> binds) {
        ZInputAction *a = z_input_action_add(&m, name);
        for (ZBinding b : binds) z_input_action_bind(a, (ZBindType)b.type, b.code);
    };
    add("Left", {{Z_BIND_KEY, Z_KEY_LEFT}, {Z_BIND_KEY, Z_KEY_A}, {Z_BIND_PAD_BUTTON, Z_PAD_DPAD_LEFT}, {Z_BIND_PAD_AXIS_NEG, Z_PAD_LX}});
    add("Right", {{Z_BIND_KEY, Z_KEY_RIGHT}, {Z_BIND_KEY, Z_KEY_D}, {Z_BIND_PAD_BUTTON, Z_PAD_DPAD_RIGHT}, {Z_BIND_PAD_AXIS_POS, Z_PAD_LX}});
    add("Up", {{Z_BIND_KEY, Z_KEY_UP}, {Z_BIND_KEY, Z_KEY_W}, {Z_BIND_PAD_BUTTON, Z_PAD_DPAD_UP}, {Z_BIND_PAD_AXIS_POS, Z_PAD_LY}});
    add("Down", {{Z_BIND_KEY, Z_KEY_DOWN}, {Z_BIND_KEY, Z_KEY_S}, {Z_BIND_PAD_BUTTON, Z_PAD_DPAD_DOWN}, {Z_BIND_PAD_AXIS_NEG, Z_PAD_LY}});
    add("Jump", {{Z_BIND_KEY, Z_KEY_SPACE}, {Z_BIND_PAD_BUTTON, Z_PAD_A}});
    add("Fire", {{Z_BIND_MOUSE, Z_MOUSE_LEFT}, {Z_BIND_KEY, Z_KEY_LCTRL}, {Z_BIND_PAD_BUTTON, Z_PAD_X}});
    z_input_map_save(&m, "Assets/input.zinput");
    z_input_map_free(&m);
}

void ed_load_settings() {
    std::error_code ec;
    ed.settings_path.clear();
    for (fs::directory_iterator it(".", ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file() && it->path().extension() == ".zproject") { ed.settings_path = it->path().generic_string(); break; }
    z_project_settings_default(&ed.settings);
    if (!ed.settings_path.empty()) z_project_settings_load(&ed.settings, ed.settings_path.c_str());
    else {   // an older project folder without a project file: create one
        snprintf(ed.settings.name, sizeof ed.settings.name, "%s", ed.project_name.c_str());
        snprintf(ed.settings.product, sizeof ed.settings.product, "%s", ed.project_name.c_str());
        snprintf(ed.settings.template_id, sizeof ed.settings.template_id, "%s", ed.project_template.c_str());
        ed.settings_path = ed.project_name + ".zproject";
        z_project_settings_save(&ed.settings, ed.settings_path.c_str());
    }
    if (!ed.settings.icon[0] && z_file_exists("Assets/Sprites/icon.png")) snprintf(ed.settings.icon, sizeof ed.settings.icon, "Assets/Sprites/icon.png");
    ed.settings_dirty = false;
}

bool ed_save_settings() {
    if (ed.settings_path.empty()) return false;
    if (!z_project_settings_save(&ed.settings, ed.settings_path.c_str())) { Z_ERROR("Cannot write %s", ed.settings_path.c_str()); return false; }
    ed.settings_dirty = false;
    return true;
}

void ed_init() {
    z_log_set_callback(on_log, nullptr);
    ed_load_settings();
    z_audio_init();
    std::error_code sec;
    fs::create_directories("Saves", sec);
    z_script_storage_init(".","Saves");
    z_save_init("Saves", ed.settings.default_slot);   // editor play sessions keep their save data inside the project
    z_scene_init(&ed.scene, "Main");
    z_scene_init(&ed.baseline, "Main");
    z_scene_init(&ed.clipboard, "Clipboard");
    z_scene_init(&ed.play_backup, "Backup");
    z_scene_init(&ed.timeline_backup, "TimelineBackup");
    std::error_code ec;
    fs::create_directories("Assets/Scenes", ec);
    fs::create_directories("Assets/Sprites", ec);
    fs::create_directories("Assets/Scripts", ec);
    fs::create_directories("Assets/Audio", ec);
    fs::create_directories("Assets/Prefabs", ec);
    fs::create_directories("Assets/Timelines", ec);
    fs::create_directories("Assets/Fonts", ec);
    fs::create_directories("Assets/Animations", ec);
    if (ed.project_template == "sandbox") { generate_player_graph("Assets/Scripts/PlayerController.zgraph"); generate_coin_graph("Assets/Scripts/CoinPickup.zgraph"); generate_reset_graph("Assets/Scripts/ResetButton.zgraph"); }
    ed_generate_default_assets();
    write_default_actions();
    ed_load_actions();
    if (!ed.settings.icon[0] && z_file_exists("Assets/Sprites/icon.png")) { snprintf(ed.settings.icon, sizeof ed.settings.icon, "Assets/Sprites/icon.png"); ed_save_settings(); }
    if (z_file_exists(ed.scene_path.c_str())) {
        ed_open_scene(ed.scene_path);
    } else {
        ed_new_scene();
        ed.scene_path = "Assets/Scenes/Main.zscene";
        snprintf(ed.scene.name, sizeof ed.scene.name, "Main");
        if (ed.project_template == "3d" || ed.project_template == "3d_empty") {
            ZEntity c2d = z_scene_primary_camera(&ed.scene);
            if (c2d) z_entity_destroy(&ed.scene, c2d);
            ed_create_demo_3d(ed.project_template == "3d");
            ed.view3d = true;
        } else
        // Demo content so the first launch is not an empty void.
        {
            ZCamera &cam = z_entity_get(&ed.scene, z_scene_primary_camera(&ed.scene))->camera;
            cam.clear_color = {0.10f, 0.12f, 0.17f, 1};
            cam.ortho_size = 3.8f;   // closer than the whole level: the camera follows the player
            if (ed.project_template == "sandbox") {
                snprintf(cam.follow, sizeof cam.follow, "Player");
                cam.follow_offset = {0, 0.6f}; cam.follow_speed = 5; cam.dead_zone = {0.8f, 0.4f};
                cam.use_bounds = true; cam.bounds = {-9, -5, 18, 10};
            }
        }
        if (ed.project_template == "sandbox") {
        ZEntity bg = ed_create_sprite("Background", "Assets/Sprites/checker.png");
        auto *b = z_entity_get(&ed.scene, bg);
        b->transform.scale = {18, 10}; b->sprite.color = {0.16f, 0.2f, 0.28f, 1}; b->sprite.layer = -10;
        ZEntity level = ed_create_tilemap();   // ground, walls and a staircase painted with the tile tools
        {
            auto *ld = z_entity_get(&ed.scene, level);
            snprintf(ld->name, sizeof ld->name, "Level");
            ld->transform.position = {-9, -5};
            z_tilemap_resize(&ld->tilemap, 18, 10);
            ld->tilemap.layer = -2;
            ZTilemap &tm = ld->tilemap;
            for (int k = 0; k < 2; k++) {   // two auto-tile terrains: grass/dirt and stone (4x4 blocks in rows 2..5 of the tileset)
                tm.terrains[k].enabled = true;
                snprintf(tm.terrains[k].name, sizeof tm.terrains[k].name, k ? "Stone" : "Grass");
                for (int i = 0; i < 16; i++) {
                    tm.terrains[k].tiles[i] = (int16_t)((2 + i / 4) * 8 + k * 4 + i % 4);
                    z_tilemap_set_solid(&tm, tm.terrains[k].tiles[i], true);
                }
            }
            for (int x = 0; x < 18; x++) for (int y = 0; y < 3; y++) z_tilemap_paint_terrain(&tm, x, y, 0);
            for (int y = 0; y < 10; y++) { z_tilemap_paint_terrain(&tm, 0, y, 1); z_tilemap_paint_terrain(&tm, 17, y, 1); }
            for (int x = 11; x <= 14; x++) z_tilemap_paint_terrain(&tm, x, 3, 0);
            for (int x = 13; x <= 14; x++) z_tilemap_paint_terrain(&tm, x, 4, 0);
            for (int x = 4; x <= 6; x++) { z_tilemap_erase_terrain(&tm, x, 2); z_tilemap_set(&tm, x, 2, 7); }   // water: decoration, not solid
            z_tilemap_refresh_terrains(&tm);
            tm.casts_shadow = true;
        }
        ZEntity player = ed_create_sprite("Player", "Assets/Sprites/circle.png");
        auto *p = z_entity_get(&ed.scene, player);
        p->transform.position = {-2.5f, -2.3f}; p->sprite.color = {0.25f, 0.6f, 1.0f, 1}; p->sprite.layer = 2;
        ZEntity eye = ed_create_sprite("Eye", "Assets/Sprites/circle.png", player);
        auto *e = z_entity_get(&ed.scene, eye);
        e->transform.position = {0.18f, 0.12f}; e->transform.scale = {0.28f, 0.28f}; e->sprite.layer = 3;
        for (int i = 0; i < 3; i++) {
            char name[32];
            snprintf(name, sizeof name, "Crate %d", i + 1);
            ZEntity c = ed_create_sprite(name, "Assets/Sprites/checker.png");
            auto *cd = z_entity_get(&ed.scene, c);
            cd->transform.position = {1.0f + i * 1.4f, -2.3f};
            cd->transform.rotation = i * 8.0f;
            cd->sprite.color = {0.95f, 0.65f, 0.25f, 1}; cd->sprite.layer = 1;
        }
        auto phys = [&](ZEntity e, ZBodyType type, bool circle) {
            ZEntityData *d = z_entity_get(&ed.scene, e);
            z_entity_add_collider(d);
            z_entity_add_rigidbody(d);
            d->body.type = type;
            if (circle) { d->collider.shape = Z_SHAPE_CIRCLE; d->collider.radius = 0.5f; }
            else d->collider.casts_shadow = true;
        };
        phys(player, Z_BODY_DYNAMIC, true);
        auto *pb = z_entity_get(&ed.scene, player);
        pb->body.fixed_rotation = true;
        pb->collider.friction = 0.2f;
        pb->mask |= Z_COMP_SCRIPT;
        snprintf(pb->script.graph, sizeof pb->script.graph, "Assets/Scripts/PlayerController.zgraph");
        for (int i = 0; i < 3; i++) {
            char name[32];
            snprintf(name, sizeof name, "Crate %d", i + 1);
            Z_SCENE_FOREACH(&ed.scene, ce)
                if (strcmp(z_entity_get(&ed.scene, ce)->name, name) == 0) phys(ce, Z_BODY_DYNAMIC, false);
        }
        {   // prefabs: a spinning coin with its pickup script, and a crate
            ZEntity tmp = ed_create_animated_sprite();
            auto *cd = z_entity_get(&ed.scene, tmp);
            snprintf(cd->name, sizeof cd->name, "Coin");
            snprintf(cd->animator.clip, sizeof cd->animator.clip, "Assets/Animations/CoinSpin.zanim");
            cd->transform.scale = {0.7f, 0.7f};
            cd->sprite.layer = 4;
            cd->sprite.unlit = true;   // coins glow
            z_entity_add_collider(cd);
            cd->collider.shape = Z_SHAPE_CIRCLE; cd->collider.radius = 0.5f; cd->collider.is_trigger = true;
            cd->mask |= Z_COMP_SCRIPT;
            snprintf(cd->script.graph, sizeof cd->script.graph, "Assets/Scripts/CoinPickup.zgraph");
            z_prefab_save(&ed.scene, tmp, "Assets/Prefabs/Coin.zprefab");
            z_entity_destroy(&ed.scene, tmp);

            ZEntity sparkle = ed_create_particles(Z_PARTICLES_SPARKS);
            {
                auto *sd = z_entity_get(&ed.scene, sparkle);
                snprintf(sd->name, 64, "CoinSparkle");
                ZParticles &q = sd->particles;
                q.loop = false; q.auto_destroy = true; q.rate = 0; q.burst = 18; q.duration = 0.1f; q.spread = 360;
                q.speed_min = 1.0f; q.speed_max = 3.0f; q.life_min = 0.3f; q.life_max = 0.6f; q.gravity = {0, -3};
                q.color_start = {1, 0.9f, 0.3f, 1}; q.color_end = {1, 0.6f, 0.1f, 0};
                z_prefab_save(&ed.scene, sparkle, "Assets/Prefabs/CoinSparkle.zprefab");
                z_entity_destroy(&ed.scene, sparkle);
            }

            ZEntity crate = ed_create_sprite("Crate", "Assets/Sprites/checker.png");
            auto *kd = z_entity_get(&ed.scene, crate);
            kd->sprite.color = {0.95f, 0.65f, 0.25f, 1}; kd->sprite.layer = 1;
            phys(crate, Z_BODY_DYNAMIC, false);
            z_prefab_save(&ed.scene, crate, "Assets/Prefabs/Crate.zprefab");
            z_entity_destroy(&ed.scene, crate);

            // a prefab built from other prefabs: two stacked crates
            ZEntity stack = z_entity_create(&ed.scene, "CrateStack", Z_NULL_ENTITY);
            for (int i = 0; i < 2; i++) {
                ZEntity c = z_prefab_instantiate(&ed.scene, "Assets/Prefabs/Crate.zprefab", stack);
                z_entity_get(&ed.scene, c)->transform.position = {0, (float)i * 1.05f};
            }
            z_scene_update_overrides(&ed.scene);
            z_prefab_save(&ed.scene, stack, "Assets/Prefabs/CrateStack.zprefab");
            z_entity_destroy(&ed.scene, stack);
        }
        {
            ZEntity st = z_prefab_instantiate(&ed.scene, "Assets/Prefabs/CrateStack.zprefab", Z_NULL_ENTITY);
            z_entity_get(&ed.scene, st)->transform.position = {-5.2f, -2.45f};
        }
        for (int i = 0; i < 3; i++) {
            ZEntity coin = z_prefab_instantiate(&ed.scene, "Assets/Prefabs/Coin.zprefab", Z_NULL_ENTITY);
            z_entity_get(&ed.scene, coin)->transform.position = {-1.0f + i * 1.8f, -1.6f};
        }
        {   // HUD
            ZEntity score = ed_create_ui(Z_UI_TEXT);
            ZUI &u = z_entity_get(&ed.scene, score)->ui;
            snprintf(z_entity_get(&ed.scene, score)->name, 64, "ScoreText");
            snprintf(u.text, sizeof u.text, "Score: 0");
            u.anchor = Z_ANCHOR_TOP_LEFT; u.pivot = {0, 0}; u.offset = {20, 14}; u.size = {320, 44}; u.font_size = 32; u.align = 0;
            ZEntity best = ed_create_ui(Z_UI_TEXT);
            ZUI &bu = z_entity_get(&ed.scene, best)->ui;
            snprintf(z_entity_get(&ed.scene, best)->name, 64, "BestText");
            snprintf(bu.text, sizeof bu.text, "Best: 0");
            bu.anchor = Z_ANCHOR_TOP_LEFT; bu.pivot = {0, 0}; bu.offset = {22, 52}; bu.size = {320, 28}; bu.font_size = 20; bu.align = 0;
            bu.color = {1.0f, 0.85f, 0.4f, 1};
            ZEntity hint = ed_create_ui(Z_UI_TEXT);
            ZUI &h = z_entity_get(&ed.scene, hint)->ui;
            snprintf(z_entity_get(&ed.scene, hint)->name, 64, "Hint");
            snprintf(h.text, sizeof h.text, "Arrows - move     Space - jump     E - drop a crate");
            h.anchor = Z_ANCHOR_BOTTOM; h.pivot = {0.5f, 1}; h.offset = {0, -14}; h.size = {760, 30}; h.font_size = 18; h.align = 1;
            h.color = {0.8f, 0.86f, 1.0f, 0.85f};
            ZEntity reset = ed_create_ui(Z_UI_BUTTON);
            auto *rd = z_entity_get(&ed.scene, reset);
            snprintf(rd->name, 64, "RestartButton");
            snprintf(rd->ui.text, sizeof rd->ui.text, "Restart");
            rd->ui.anchor = Z_ANCHOR_TOP_RIGHT; rd->ui.pivot = {1, 0}; rd->ui.offset = {-20, 14}; rd->ui.size = {140, 44};
            rd->mask |= Z_COMP_SCRIPT;
            snprintf(rd->script.graph, sizeof rd->script.graph, "Assets/Scripts/ResetButton.zgraph");
        }
        {   // scrolling quest list (vertical layout inside a scroll view)
            ZEntity qv = ed_create_ui(Z_UI_SCROLL);
            auto *qd = z_entity_get(&ed.scene, qv);
            snprintf(qd->name, 64, "Quests");
            qd->ui.anchor = Z_ANCHOR_TOP_LEFT; qd->ui.pivot = {0, 0}; qd->ui.offset = {20, 96}; qd->ui.size = {270, 150};
            static const char *lines[] = {"Collect all 3 coins", "Jump on the staircase", "Drop a crate with E", "Warm up at the campfire", "Cross the pond",
                                          "Push a crate off the step", "Find the firefly swarm", "Press Restart to try again"};
            for (const char *ln : lines) {
                ZEntity it = ed_create_ui(Z_UI_TEXT, qv);
                auto *id = z_entity_get(&ed.scene, it);
                snprintf(id->name, 64, "Quest");
                snprintf(id->ui.text, sizeof id->ui.text, "- %s", ln);
                id->ui.size = {250, 28}; id->ui.font_size = 18; id->ui.align = 0;
                id->ui.color = {0.85f, 0.9f, 1, 1};
            }
        }
        {   // intro: fade the HUD in, puff the fireflies and chime
            ZTimeline *tl = (ZTimeline *)z_alloc(sizeof(ZTimeline));
            z_timeline_init(tl);
            tl->duration = 2.0f;
            tl->track_count = 4;
            tl->tracks[0].type = Z_TRACK_COLOR; snprintf(tl->tracks[0].target, 64, "ScoreText");
            add_key(&tl->tracks[0], {0.0f, Z_INTERP_SMOOTH, {1, 1, 1, 0}, ""});
            add_key(&tl->tracks[0], {0.8f, Z_INTERP_LINEAR, {1, 1, 1, 1}, ""});
            tl->tracks[1].type = Z_TRACK_COLOR; snprintf(tl->tracks[1].target, 64, "Hint");
            add_key(&tl->tracks[1], {0.3f, Z_INTERP_SMOOTH, {0.8f, 0.86f, 1.0f, 0}, ""});
            add_key(&tl->tracks[1], {1.5f, Z_INTERP_LINEAR, {0.8f, 0.86f, 1.0f, 0.85f}, ""});
            tl->tracks[2].type = Z_TRACK_BURST; snprintf(tl->tracks[2].target, 64, "Fireflies");
            add_key(&tl->tracks[2], {0.2f, Z_INTERP_LINEAR, {30, 0, 0, 0}, ""});
            tl->tracks[3].type = Z_TRACK_SOUND;
            add_key(&tl->tracks[3], {0.1f, Z_INTERP_LINEAR, {0.5f, 0, 0, 0}, "Assets/Audio/coin.wav"});
            z_timeline_save(tl, "Assets/Timelines/Intro.ztimeline");
            z_free(tl);
            ZEntity dir = z_entity_create(&ed.scene, "Director", Z_NULL_ENTITY);
            z_entity_add_timeline(z_entity_get(&ed.scene, dir));
            snprintf(z_entity_get(&ed.scene, dir)->timeline.asset, 256, "Assets/Timelines/Intro.ztimeline");
        }
        {   // lighting: cool ambient, a warm shadow-casting campfire, a lantern on the player
            ZEntity amb = ed_create_light(Z_LIGHT_GLOBAL);
            snprintf(z_entity_get(&ed.scene, amb)->name, 64, "Ambient");
            z_entity_get(&ed.scene, amb)->light.color = {0.30f, 0.34f, 0.52f, 1};
            ZEntity fl = ed_create_light(Z_LIGHT_POINT);
            auto *fd = z_entity_get(&ed.scene, fl);
            snprintf(fd->name, 64, "Campfire Light");
            fd->transform.position = {4.0f, -2.3f};
            fd->light = {Z_LIGHT_POINT, {1.0f, 0.62f, 0.28f, 1}, 1.4f, 7.0f, 1.3f, 0, 70, 12, true, 0, false};
            ZEntity lantern = ed_create_light(Z_LIGHT_POINT, player);
            auto *ld2 = z_entity_get(&ed.scene, lantern);
            snprintf(ld2->name, 64, "Lantern");
            ld2->light = {Z_LIGHT_POINT, {1.0f, 0.92f, 0.75f, 1}, 0.9f, 4.5f, 1.4f, 0, 70, 12, false, 0, false};
        }
        {   // atmosphere: campfire with smoke, drifting fireflies
            ZEntity fire = ed_create_particles(Z_PARTICLES_FIRE);
            z_entity_get(&ed.scene, fire)->transform.position = {4.0f, -2.75f};
            snprintf(z_entity_get(&ed.scene, fire)->name, 64, "Campfire");
            ZEntity smoke = ed_create_particles(Z_PARTICLES_SMOKE);
            z_entity_get(&ed.scene, smoke)->transform.position = {4.0f, -2.2f};
            z_entity_get(&ed.scene, smoke)->particles.layer = 4;
            ZEntity magic = ed_create_particles(Z_PARTICLES_MAGIC);
            auto *md = z_entity_get(&ed.scene, magic);
            snprintf(md->name, 64, "Fireflies");
            md->transform.position = {0, -1};
            md->particles.radius = 6; md->particles.rate = 5; md->particles.life_min = 2; md->particles.life_max = 4;
            md->particles.color_start = {1.0f, 0.95f, 0.5f, 0.9f}; md->particles.color_end = {0.6f, 1.0f, 0.5f, 0};
        }
        }   // sandbox template
        z_scene_update_overrides(&ed.scene);
        z_scene_save(&ed.scene, ed.scene_path.c_str());
    }
    reset_history();
    ed.dirty = false;
    ed_rescan_assets(true);
    Z_INFO("Zephyra Editor %s ready - project: %s", ZEPHYRA_VERSION_STRING, fs::current_path().string().c_str());
}

void ed_shutdown() {
    ed_xr_stop();
    asset_properties_shutdown();
    ed_history_reset();
    z_input_map_free(&ed.actions);
    z_input_system_free(&ed.input_system);
    if (ed.settings_dirty) ed_save_settings();
    z_save_shutdown();
    ed_timeline_preview_end();
    z_free(ed.timeline);
    z_scene_free(&ed.timeline_backup);
    z_font_cache_clear();
    z_audio_shutdown();
    if (ed.rt_active) z_runtime_free(&ed.rt);
    z_graph_free(&ed.graph);
    free_stack(ed.undo);
    free_stack(ed.redo);
    z_scene_free(&ed.scene);
    z_scene_free(&ed.baseline);
    z_scene_free(&ed.play_backup);
}

/* ------------------------------------------------------------------- undo */

void ed_mark_edited() {
    if (ed.timeline_preview) return;   // the scene is a throw-away preview
    if (ed.play != PlayState::Edit) return;  // play-mode changes are discarded on stop
    ed.edit_pending = true;
    ++ed.edit_revision;
}

void ed_commit_if_idle() {
    if (ed.edit_pending && any_prefab_instance()) z_scene_update_overrides(&ed.scene);
    ed_history_commit();
    if (!ed.edit_pending || auxiliary_workspace_editing() || ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0)) return;
    if (any_prefab_instance()) z_scene_update_overrides(&ed.scene);
    z_scene_copy(&ed.baseline, &ed.scene); ed.edit_pending = false; ed.dirty = true;
}
void ed_undo() {
    ed_timeline_preview_end();
    if (ed.play == PlayState::Edit) ed_history_undo();
}
void ed_redo() {
    ed_timeline_preview_end();
    if (ed.play == PlayState::Edit) ed_history_redo();
}

/* ------------------------------------------------------------- scene ops */

void ed_select(ZEntity e) {
    ed.selected = z_entity_valid(&ed.scene, e) ? e : Z_NULL_ENTITY;
    ed.multi.clear();
}

bool ed_is_selected(ZEntity e) {
    if (!e) return false;
    if (e == ed.selected) return true;
    return ed.multi_for == ed.selected && std::find(ed.multi.begin(), ed.multi.end(), e) != ed.multi.end();
}

std::vector<ZEntity> ed_selection() {
    std::vector<ZEntity> out;
    if (z_entity_valid(&ed.scene, ed.selected)) out.push_back(ed.selected);
    if (ed.multi_for == ed.selected)
        for (ZEntity e : ed.multi) if (e != ed.selected && z_entity_valid(&ed.scene, e)) out.push_back(e);
    return out;
}

std::vector<ZEntity> ed_selection_roots() {
    std::vector<ZEntity> all = ed_selection(), out;
    for (ZEntity e : all) {
        bool nested = false;
        for (ZEntity o : all) nested |= o != e && z_entity_is_descendant(&ed.scene, e, o);
        if (!nested) out.push_back(e);
    }
    return out;
}

void ed_toggle_select(ZEntity e) {
    if (!z_entity_valid(&ed.scene, e)) return;
    std::vector<ZEntity> s = ed_selection();
    auto it = std::find(s.begin(), s.end(), e);
    ZEntity primary;
    if (it != s.end()) { s.erase(it); primary = s.empty() ? Z_NULL_ENTITY : s.back(); }
    else { s.push_back(e); primary = e; }
    ed.selected = primary;
    ed.multi.clear();
    for (ZEntity o : s) if (o != primary) ed.multi.push_back(o);
    ed.multi_for = primary;
}

void ed_select_all() {
    ed.multi.clear();
    ed.selected = Z_NULL_ENTITY;
    Z_SCENE_FOREACH(&ed.scene, e) {
        if (!ed.selected) ed.selected = e; else ed.multi.push_back(e);
    }
    ed.multi_for = ed.selected;
}

void ed_copy_selected() {
    std::vector<ZEntity> roots = ed_selection_roots();
    if (roots.empty()) return;
    z_scene_free(&ed.clipboard);
    z_scene_init(&ed.clipboard, "Clipboard");
    for (ZEntity e : roots) z_entity_copy_tree(&ed.clipboard, &ed.scene, e, Z_NULL_ENTITY);
}

void ed_cut_selected() { ed_copy_selected(); ed_delete_selected(); }

void ed_paste() {
    if (!ed.clipboard.root_first) return;
    ZEntity parent = z_entity_valid(&ed.scene, ed.selected) ? z_entity_get(&ed.scene, ed.selected)->parent : Z_NULL_ENTITY;
    std::vector<ZEntity> made;
    for (ZEntity r = ed.clipboard.root_first; r; r = z_entity_get_const(&ed.clipboard, r)->next_sibling) {
        ZEntity n = z_entity_copy_tree(&ed.scene, &ed.clipboard, r, parent);
        if (ZEntityData *nd = z_entity_get(&ed.scene, n)) { nd->transform.position.x += 0.5f; nd->transform.position.y -= 0.5f; }
        made.push_back(n);
    }
    if (made.empty()) return;
    ed.selected = made.back();
    ed.multi.assign(made.begin(), made.end() - 1);
    ed.multi_for = ed.selected;
    ed_mark_edited();
}

ZEntity ed_create_camera(ZEntity parent) {
    bool first = !z_scene_primary_camera(&ed.scene);
    ZEntity e = z_entity_create(&ed.scene, "Camera", parent);
    auto *d = z_entity_get(&ed.scene, e);
    d->mask |= Z_COMP_CAMERA;
    d->camera = {};
    d->camera.ortho_size = 5.0f;
    d->camera.clear_color = {0.1f, 0.1f, 0.12f, 1};
    d->camera.primary = first;
    z_camera_defaults(&d->camera);
    if (d->camera.primary) snprintf(d->name, sizeof d->name, "Main Camera");
    return e;
}

ZEntity ed_create_ui(ZUIType type, ZEntity parent) {
    if ((unsigned)type >= IM_ARRAYSIZE(ui_names)) return Z_NULL_ENTITY;
    ZEntity e = z_entity_create(&ed.scene, ui_names[type], parent);
    if (!e) return Z_NULL_ENTITY;
    ZEntityData *d = z_entity_get(&ed.scene, e);
    z_entity_add_ui(d, type);
    if (type == Z_UI_IMAGE) snprintf(d->ui.image, sizeof d->ui.image, "Assets/Sprites/square.png");
    return e;
}

/* ------------------------------------------------------------------ prefabs */

bool ed_create_prefab(ZEntity e) {
    ZEntityData *d = z_entity_get(&ed.scene, e);
    if (!d) return false;
    std::string base;
    for (char c : std::string(d->name)) base += (isalnum((unsigned char)c) || c == '_' || c == '-') ? c : '_';
    if (base.empty()) base = "Prefab";
    std::error_code ec;
    fs::create_directories("Assets/Prefabs", ec);
    std::string path = "Assets/Prefabs/" + base + ".zprefab";
    for (int i = 1; fs::exists(path); i++) path = "Assets/Prefabs/" + base + "_" + std::to_string(i) + ".zprefab";
    if (!z_prefab_save(&ed.scene, e, path.c_str())) { Z_ERROR("Cannot write prefab %s", path.c_str()); return false; }
    snprintf(d->prefab, sizeof d->prefab, "%s", path.c_str());
    ed_rescan_assets(true);
    ed_mark_edited();
    Z_INFO("Created prefab %s", path.c_str());
    return true;
}

ZEntity ed_instantiate_prefab(const std::string &path, ZEntity parent, const ZVec2 *pos) {
    z_prefab_cache_clear();
    ZEntity e = z_prefab_instantiate(&ed.scene, path.c_str(), parent);
    if (!e) return Z_NULL_ENTITY;
    if (pos) z_entity_set_world_position(&ed.scene, e, *pos);
    ed_mark_edited();
    return e;
}

static bool any_prefab_instance() {
    for (int i = 0; i < ed.scene.count; i++) if (ed.scene.slots[i].alive && ed.scene.slots[i].prefab[0]) return true;
    return false;
}

// Re-selects an instance root after a refresh replaced the entities (same prefab, same placement).
static ZEntity find_instance(const std::string &path, ZVec2 pos) {
    ZEntity found = Z_NULL_ENTITY;
    Z_SCENE_FOREACH(&ed.scene, e) {
        const ZEntityData *d = z_entity_get_const(&ed.scene, e);
        if (path == d->prefab && fabsf(d->transform.position.x - pos.x) < 1e-4f && fabsf(d->transform.position.y - pos.y) < 1e-4f) found = e;
    }
    return found;
}

void ed_apply_prefab(ZEntity e) {
    ZEntity root = z_prefab_root_of(&ed.scene, e);
    ZEntityData *d = z_entity_get(&ed.scene, root);
    if (!d) return;
    std::string path = d->prefab;
    ZVec2 pos = d->transform.position;
    bool actor=fs::path(path).extension()==".zactor";
    if (!(actor?z_actor_class_apply(&ed.scene,root,path.c_str()):z_prefab_save(&ed.scene, root, path.c_str()))) { Z_ERROR("Cannot write %s", path.c_str()); return; }
    z_prefab_clear_overrides(&ed.scene, root);
    // other instances: rebuilt from the new file, each keeping its own overrides
    int n = z_scene_refresh_prefabs(&ed.scene);
    ZEntity sel = find_instance(path, pos);
    if (sel) ed_select(sel);
    ed_mark_edited();
    Z_INFO("Applied changes to %s (%d instance%s refreshed)", path.c_str(), n, n == 1 ? "" : "s");
}

ZEntity ed_revert_prefab(ZEntity e) {
    ZEntity root = z_prefab_root_of(&ed.scene, e);
    if (!root) return Z_NULL_ENTITY;
    z_prefab_cache_clear();
    ZEntity n = z_prefab_refresh(&ed.scene, root, false);   // drops every override except the placement
    ed_select(n);
    ed_mark_edited();
    return n;
}

void ed_unpack_prefab(ZEntity e) {
    ZEntity root = z_prefab_root_of(&ed.scene, e);
    ZEntityData *d = z_entity_get(&ed.scene, root);
    if (!d) return;
    z_prefab_clear_overrides(&ed.scene, root);
    d->prefab[0] = 0;
    ed_mark_edited();
}

ZEntity ed_create_tilemap(ZEntity parent) {
    ZEntity e = z_entity_create(&ed.scene, "Tilemap", parent);
    ZEntityData *d = z_entity_get(&ed.scene, e);
    z_entity_add_tilemap(d, 20, 12);
    snprintf(d->tilemap.tileset, sizeof d->tilemap.tileset, "Assets/Sprites/tileset.png");
    d->tilemap.collide = true;
    for (int i = 0; i < 7; i++) z_tilemap_set_solid(&d->tilemap, i, true);
    d->transform.position = {-10, -6};
    return e;
}

ZEntity ed_create_particles(ZParticlePreset preset, ZEntity parent) {
    ZEntity e = z_entity_create(&ed.scene, z_particles_preset_name(preset), parent);
    ZEntityData *d = z_entity_get(&ed.scene, e);
    z_entity_add_particles(d);
    snprintf(d->particles.texture, sizeof d->particles.texture, "Assets/Sprites/particle.png");
    z_particles_apply_preset(&d->particles, preset);
    d->particles.layer = 5;
    return e;
}

ZVec3 ed_cam3_forward() {
    float cp = cosf(ed.cam3.pitch);
    return z_v3(sinf(ed.cam3.yaw) * cp, sinf(ed.cam3.pitch), -cosf(ed.cam3.yaw) * cp);
}

static ZVec3 spawn_point3() {
    ZVec3 p = z_v3_add(ed.cam3.pos, z_v3_mul(ed_cam3_forward(), ed.cam3.focus * 0.6f));
    if (p.y < 0.5f) p.y = 0.5f;
    return p;
}

ZEntity ed_create_mesh(const char *prim, ZEntity parent) {
    bool model = strchr(prim, '.') != nullptr;
    std::string key = model ? prim : std::string("primitive:") + prim;
    std::string name = model ? std::filesystem::path(prim).stem().string() : prim;
    if (!name.empty() && !model) name[0] = (char)toupper(name[0]);
    ZEntity e = z_entity_create(&ed.scene, name.c_str(), parent);
    z_entity_add_mesh(z_entity_get(&ed.scene, e), key.c_str());
    if (ed.view3d) z_entity_set_world_position3(&ed.scene, e, spawn_point3());
    if (!strcmp(prim, "plane")) { z_entity_get(&ed.scene, e)->transform.scale = {10, 10}; z_entity_get(&ed.scene, e)->transform.scale_z = 10; z_entity_set_world_position3(&ed.scene, e, z_v3(0, 0, 0)); }
    return e;
}

ZEntity ed_create_terrain(ZEntity parent) {
    ZEntity e = z_entity_create(&ed.scene, "Terrain", parent);
    z_entity_add_terrain(z_entity_get(&ed.scene, e));
    z_entity_set_world_position3(&ed.scene, e, z_v3(0, 0, 0));
    return e;
}

ZEntity ed_create_physics3d(const char *prim, bool body, ZEntity parent) {
    ZEntity e = ed_create_mesh(prim, parent);
    ZEntityData *d = z_entity_get(&ed.scene, e);
    ZShape3D shape = !strcmp(prim, "sphere") ? Z_SHAPE3_SPHERE : (!strcmp(prim, "capsule") || !strcmp(prim, "cylinder")) ? Z_SHAPE3_CAPSULE : Z_SHAPE3_BOX;
    z_entity_add_collider3d(d, shape);
    if (!strcmp(prim, "capsule")) { d->collider3d.radius = 0.5f; d->collider3d.height = 2.0f; }
    if (!strcmp(prim, "cylinder")) { d->collider3d.radius = 0.5f; d->collider3d.height = 1.0f; }
    if (body) z_entity_add_body3d(d);
    return e;
}

ZEntity ed_create_particles3d(ZEntity parent) {
    ZEntity e = ed_create_particles(Z_PARTICLES_FIRE, parent);
    ZEntityData *d = z_entity_get(&ed.scene, e);
    d->particles.mode3d = true; d->particles.spread = 25; d->particles.size_start = 0.7f; d->particles.size_end = 0.1f; d->particles.gravity = {0, 1.0f};
    d->particles.speed_min = 1.0f; d->particles.speed_max = 2.2f; d->particles.radius = 0.2f; d->particles.rate = 80;
    d->particles.angle = 90;
    if (ed.view3d) z_entity_set_world_position3(&ed.scene, e, z_v3_add(ed.cam3.pos, z_v3_mul(ed_cam3_forward(), ed.cam3.focus * 0.6f)));
    return e;
}

ZEntity ed_create_light3d(ZLightType type, ZEntity parent) {
    static const char *names[] = {"Point Light", "Spot Light", "Ambient Light", "Directional Light"};
    ZEntity e = z_entity_create(&ed.scene, names[type], parent);
    ZEntityData *d = z_entity_get(&ed.scene, e);
    z_entity_add_light(d, type);
    d->light.radius = 12; d->light.intensity = type == Z_LIGHT_DIRECTIONAL ? 3.0f : type == Z_LIGHT_GLOBAL ? 0.35f : 40.0f;
    d->light.cone = 50; d->light.cone_soft = 12;
    if (type == Z_LIGHT_GLOBAL) d->light.color = {0.55f, 0.65f, 0.9f, 1};
    if (type == Z_LIGHT_DIRECTIONAL) { d->transform.rot_x = -50; d->transform.rot_y = -30; d->transform.z = 5; d->transform.position = {0, 8}; d->light.shadows = true; }
    else if (type != Z_LIGHT_GLOBAL) { d->transform.position = {0, 4}; d->transform.z = 0; }
    if (type == Z_LIGHT_SPOT) d->transform.rot_x = -90;
    return e;
}

ZEntity ed_create_camera3d(ZEntity parent) {
    bool first = !z_scene_primary_camera(&ed.scene);
    ZEntity e = z_entity_create(&ed.scene, "Camera", parent);
    ZEntityData *d = z_entity_get(&ed.scene, e);
    d->mask |= Z_COMP_CAMERA;
    d->camera = {};
    d->camera.ortho_size = 5; d->camera.clear_color = {0.55f, 0.68f, 0.85f, 1}; d->camera.primary = first;
    z_camera_defaults(&d->camera);
    d->camera.perspective = true;
    d->transform.position = {0, 3}; d->transform.z = 9; d->transform.rot_x = -15;
    return e;
}

static void generate_spin_graph(const char *path) {
    ZGraph g;
    z_graph_init(&g, "Spin");
    int upd = z_graph_add_node(&g, ZN_ON_UPDATE, 40, 40), mul = z_graph_add_node(&g, ZN_MUL, 260, 120), rot = z_graph_add_node(&g, ZN_ROTATE3, 480, 40);
    z_graph_find_node(&g, mul)->defaults[1] = 60;
    z_graph_connect(&g, upd, 1, mul, 0);
    z_graph_connect(&g, upd, 0, rot, 0);
    z_graph_connect(&g, mul, 0, rot, 2);
    z_graph_save(&g, path);
    z_graph_free(&g);
}

void ed_create_demo_3d(bool full) {
    ZEntity cam = ed_create_camera3d();
    ZEntityData *cd = z_entity_get(&ed.scene, cam);
    cd->transform.position = {0, 4.2f}; cd->transform.z = 11; cd->transform.rot_x = -17;
    ZEntity sun = ed_create_light3d(Z_LIGHT_DIRECTIONAL);
    (void)sun;
    ed_create_light3d(Z_LIGHT_GLOBAL);
    bool was3d = ed.view3d;
    ed.view3d = false;   // place things exactly where we say, not in front of the editor camera
    auto place = [&](ZEntity e, float x, float y, float z) { z_entity_set_world_position3(&ed.scene, e, z_v3(x, y, z)); };
    if (full) {
        ZEntity ground = ed_create_mesh("plane");
        z_entity_get(&ed.scene, ground)->mesh.color = {0.55f, 0.58f, 0.6f, 1};
        z_entity_get(&ed.scene, ground)->transform.scale = {30, 30}; z_entity_get(&ed.scene, ground)->mesh.roughness = 0.9f;
        z_entity_get(&ed.scene, ground)->transform.scale_z = 30;
        snprintf(z_entity_get(&ed.scene, ground)->mesh.texture, 256, "Assets/Sprites/checker.png");
        z_entity_get(&ed.scene, ground)->mesh.uv_scale = {30, 30};
        struct { const char *prim; float x, y, z; ZColor col; float metal, rough; } objs[] = {
            {"cube", -3.2f, 0.5f, 0, {0.9f, 0.35f, 0.25f, 1}, 0.0f, 0.55f},
            {"sphere", 0, 0.5f, 0, {0.95f, 0.78f, 0.25f, 1}, 1.0f, 0.18f},
            {"sphere", 1.6f, 0.5f, 1.4f, {0.25f, 0.55f, 0.95f, 1}, 0.0f, 0.12f},
            {"capsule", 3.2f, 1.0f, 0, {0.35f, 0.85f, 0.45f, 1}, 0.0f, 0.4f},
            {"cylinder", -1.6f, 0.5f, 2.2f, {0.8f, 0.8f, 0.85f, 1}, 1.0f, 0.4f},
            {"cone", 5.4f, 0.5f, -1.2f, {0.8f, 0.4f, 0.9f, 1}, 0.0f, 0.6f}};
        for (auto &o : objs) {
            ZEntity e = ed_create_mesh(o.prim);
            ZEntityData *d = z_entity_get(&ed.scene, e);
            d->mesh.color = o.col; d->mesh.metallic = o.metal; d->mesh.roughness = o.rough;
            place(e, o.x, o.y, o.z);
            if (!strcmp(o.prim, "cube") && o.x < 0) {   // the red cube spins from a visual script
                generate_spin_graph("Assets/Scripts/Spin.zgraph");
                d->mask |= Z_COMP_SCRIPT;
                snprintf(d->script.graph, sizeof d->script.graph, "Assets/Scripts/Spin.zgraph");
            }
        }
        ZEntity wall = ed_create_mesh("cube");
        z_entity_get(&ed.scene, wall)->transform.scale = {8, 3}; z_entity_get(&ed.scene, wall)->transform.scale_z = 0.4f;
        place(wall, 0, 1.5f, -4);
        z_entity_get(&ed.scene, wall)->mesh.color = {0.8f, 0.8f, 0.75f, 1};
        ZEntity spot = ed_create_light3d(Z_LIGHT_SPOT);
        ZEntityData *sd = z_entity_get(&ed.scene, spot);
        sd->light.color = {1.0f, 0.75f, 0.45f, 1}; sd->light.intensity = 90; sd->light.radius = 14; sd->light.cone = 48; sd->light.shadows = false;
        place(spot, -5, 5, 4);
        sd->transform.rot_x = -38; sd->transform.rot_y = -45; sd->transform.rotation = 0;
        ZEntity glow = ed_create_mesh("sphere");
        ZEntityData *gd = z_entity_get(&ed.scene, glow);
        gd->transform.scale = {0.4f, 0.4f}; gd->transform.scale_z = 0.4f;
        gd->mesh.color = {1, 0.5f, 0.2f, 1}; gd->mesh.emissive = {1, 0.5f, 0.2f, 4}; gd->mesh.cast_shadow = false;
        place(glow, 4.4f, 0.4f, 2.6f);
        ZEntity pl = ed_create_light3d(Z_LIGHT_POINT);
        z_entity_get(&ed.scene, pl)->light.color = {1, 0.55f, 0.25f, 1}; z_entity_get(&ed.scene, pl)->light.intensity = 25; z_entity_get(&ed.scene, pl)->light.radius = 9; z_entity_get(&ed.scene, pl)->light.shadows = true;
        place(pl, 4.4f, 1.0f, 2.6f);
    }
    ed.view3d = was3d;
}

ZEntity ed_create_light(ZLightType type, ZEntity parent) {
    static const char *names[] = {"Point Light", "Spot Light", "Global Light"};
    ZEntity e = z_entity_create(&ed.scene, names[type], parent);
    z_entity_add_light(z_entity_get(&ed.scene, e), type);
    return e;
}

ZEntity ed_create_audio_source(ZEntity parent) {
    ZEntity e = z_entity_create(&ed.scene, "Audio Source", parent);
    z_entity_add_audio(z_entity_get(&ed.scene, e));
    return e;
}

ZEntity ed_create_animated_sprite(ZEntity parent) {
    ZEntity e = ed_create_sprite("Animated Sprite", "", parent);
    z_entity_add_animator(z_entity_get(&ed.scene, e));
    return e;
}

ZEntity ed_create_empty(ZEntity parent) {
    ZEntity e = z_entity_create(&ed.scene, "Entity", parent);
    return e;
}

ZEntity ed_create_sprite(const char *name, const char *texture, ZEntity parent) {
    ZEntity e = z_entity_create(&ed.scene, name, parent);
    auto *d = z_entity_get(&ed.scene, e);
    d->mask |= Z_COMP_SPRITE;
    d->sprite.color = Z_COLOR_WHITE;
    d->sprite.pixels_per_unit = 64.0f;
    snprintf(d->sprite.texture, sizeof d->sprite.texture, "%s", texture ? texture : "");
    return e;
}

void ed_new_scene() {
    z_scene_clear(&ed.scene);
    snprintf(ed.scene.name, sizeof ed.scene.name, "Untitled");
    ed_create_camera();
    ed.selected = Z_NULL_ENTITY;
    ed.scene_path = "Assets/Scenes/Untitled.zscene";
    ed.cam_pos = {0, 0};
    reset_history();
    ed.dirty = true;
}

bool ed_open_scene(const std::string &path) {
    if (!z_scene_load(&ed.scene, path.c_str())) return false;
    z_prefab_cache_clear();
    if (int n = z_scene_refresh_prefabs(&ed.scene)) Z_INFO("Refreshed %d prefab instance%s from their prefab files", n, n == 1 ? "" : "s");
    ed.scene_path = path;
    ed.selected = Z_NULL_ENTITY;
    reset_history();
    ed.dirty = false;
    Z_INFO("Opened scene %s (%d entities)", path.c_str(), ed.scene.count - ed.scene.free_count);
    return true;
}

bool ed_save_scene(const std::string &path) {
    level_terrain_end();
    ed_timeline_preview_end();
    if (ed.edit_pending && any_prefab_instance()) z_scene_update_overrides(&ed.scene);
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    if (!z_scene_save(&ed.scene, path.c_str())) return false;
    ed.scene_path = path;
    snprintf(ed.scene.name, sizeof ed.scene.name, "%s", fs::path(path).stem().string().c_str());
    // Saving includes pending edits, even while the Save button/widget is active.
    // Do not mark that same transaction dirty again when the widget releases.
    z_scene_copy(&ed.baseline,&ed.scene);
    ed.edit_pending = false;
    ed.dirty = false;
    Z_INFO("Saved scene %s", path.c_str());
    return true;
}

void ed_delete_selected() {
    std::vector<ZEntity> roots = ed_selection_roots();
    if (roots.empty()) return;
    for (ZEntity e : roots) {if(z_actor_inherited(&ed.scene,e,0)){Z_WARN("Inherited Actor component: edit the base class or unpack the instance first");continue;}z_entity_destroy(&ed.scene, e);}
    ed.selected = Z_NULL_ENTITY;
    ed.multi.clear();
    ed_mark_edited();
}

void ed_duplicate_selected() {
    std::vector<ZEntity> roots = ed_selection_roots();
    if (roots.empty()) return;
    std::vector<ZEntity> made;
    for (ZEntity e : roots) made.push_back(z_entity_duplicate(&ed.scene, e));
    ed.selected = made.back();
    ed.multi.assign(made.begin(), made.end() - 1);
    ed.multi_for = ed.selected;
    ed_mark_edited();
}

ZEntity ed_create_physics_box(const char *name, ZBodyType type) {
    bool circle = strcmp(name, "Circle Body") == 0;
    ZEntity e = ed_create_sprite(name, circle ? "Assets/Sprites/circle.png" : "Assets/Sprites/square.png");
    ZEntityData *d = z_entity_get(&ed.scene, e);
    z_entity_add_collider(d);
    z_entity_add_rigidbody(d);
    d->body.type = type;
    if (circle) d->collider.shape = Z_SHAPE_CIRCLE;
    return e;
}

/* ----------------------------------------------------------- visual scripts */

bool ed_save_graph() {
    if (!ed.graph_open || ed.graph.path[0] == 0) return false;
    if (!z_graph_save(&ed.graph, ed.graph.path)) return false;
    ed.graph_dirty = false;
    z_script_cache_clear();
    Z_INFO("Saved graph %s", ed.graph.path);
    return true;
}

bool ed_open_graph(const std::string &path) {
    if(ed.graph_open && path==ed.graph.path){ed.show_graph=true;ed.focus_graph_tab=true;return true;}
    if(ed.graph_open && ed.graph_dirty){request_save_review();return false;}
    ZGraph g;
    z_graph_init(&g, "Graph");
    if (!z_graph_load(&g, path.c_str())) { z_graph_free(&g); return false; }
    z_graph_free(&ed.graph);
    ed.graph = g;
    ed.graph_open = true;
    ed.graph_dirty = false;
    ed.graph_selected = -1;
    ed.show_graph = true;
    ed.focus_graph_tab = true;
    return true;
}

bool ed_create_graph(const std::string &path) {
    ZGraph g;
    z_graph_init(&g, fs::path(path).stem().string().c_str());
    z_graph_add_node(&g, ZN_ON_UPDATE, 60, 60);
    bool ok = z_graph_save(&g, path.c_str());
    z_graph_free(&g);
    if (ok) { Z_INFO("Created %s", path.c_str()); ed_rescan_assets(true); }
    return ok;
}

/* ----------------------------------------------------------------- timelines */

bool ed_save_timeline() {
    if (!ed.timeline_open || !ed.timeline->path[0]) return false;
    if (!z_timeline_save(ed.timeline, ed.timeline->path)) return false;
    ed.timeline_dirty = false;
    z_timeline_cache_clear();
    Z_INFO("Saved timeline %s", ed.timeline->path);
    return true;
}

bool ed_open_timeline(const std::string &path) {
    if(ed.timeline_open && ed.timeline_dirty){request_save_review();return false;}
    ed_timeline_preview_end();
    if (!ed.timeline) ed.timeline = (ZTimeline *)z_alloc(sizeof(ZTimeline));
    ZTimeline *t = (ZTimeline *)z_alloc(sizeof(ZTimeline));
    if (!z_timeline_load(t, path.c_str())) { Z_ERROR("Cannot open timeline %s", path.c_str()); z_free(t); return false; }
    *ed.timeline = *t;
    z_free(t);
    ed.timeline_open = true;
    ed.timeline_dirty = false;
    ed.tl_time = 0; ed.tl_playing = false; ed.tl_track = ed.tl_key = -1;
    ed.show_timeline = true;
    ed.focus_timeline_tab = true;
    return true;
}

bool ed_create_timeline(const std::string &path) {
    ZTimeline *t = (ZTimeline *)z_alloc(sizeof(ZTimeline));
    z_timeline_init(t);
    bool ok = z_timeline_save(t, path.c_str());
    z_free(t);
    if (ok) { Z_INFO("Created %s", path.c_str()); ed_rescan_assets(true); }
    return ok;
}

void ed_timeline_preview_end() {
    if (!ed.timeline_preview) return;
    ed.timeline_preview = false;
    ed.tl_playing = false;
    z_scene_free(&ed.scene);
    z_scene_copy(&ed.scene, &ed.timeline_backup);
    z_scene_free(&ed.timeline_backup);
    z_scene_init(&ed.timeline_backup, "backup");
    ed.tl_time = 0;
    z_particles_reset();
}

/* ---------------------------------------------------------- animation clips */

bool ed_save_clip() {
    if (!ed.clip_open || !ed.clip.path[0]) return false;
    if (!z_anim_clip_save(&ed.clip, ed.clip.path)) return false;
    ed.clip_dirty = false;
    z_anim_cache_clear();
    Z_INFO("Saved animation %s", ed.clip.path);
    return true;
}

bool ed_open_clip(const std::string &path) {
    if(ed.clip_open && ed.clip_dirty){request_save_review();return false;}
    ZAnimClip c;
    if (!z_anim_clip_load(&c, path.c_str())) { Z_ERROR("Cannot open animation %s", path.c_str()); return false; }
    ed.clip = c;
    ed.clip_open = true;
    ed.clip_dirty = false;
    ed.clip_preview_time = 0;
    ed.show_anim = true;
    ed.focus_anim_tab = true;
    return true;
}

bool ed_create_clip(const std::string &path) {
    ZAnimClip c;
    z_anim_clip_default(&c);
    if (!ed.image_assets.empty()) snprintf(c.texture, sizeof c.texture, "%s", ed.image_assets[0].c_str());
    bool ok = z_anim_clip_save(&c, path.c_str());
    if (ok) { Z_INFO("Created %s", path.c_str()); ed_rescan_assets(true); }
    return ok;
}

bool ed_save_ctrl() {
    if (!ed.ctrl_open || !ed.ctrl.path[0]) return false;
    if (!z_anim_ctrl_save(&ed.ctrl, ed.ctrl.path)) return false;
    ed.ctrl_dirty = false;
    z_anim_cache_clear();
    Z_INFO("Saved animator controller %s", ed.ctrl.path);
    return true;
}

bool ed_open_ctrl(const std::string &path) {
    if(ed.ctrl_open && ed.ctrl_dirty){request_save_review();return false;}
    ZAnimController c;
    if (!z_anim_ctrl_load(&c, path.c_str())) { Z_ERROR("Cannot open animator controller %s", path.c_str()); return false; }
    ed.ctrl = c;
    ed.ctrl_open = true;
    ed.ctrl_dirty = false;
    ed.show_ctrl = true;
    ed.focus_ctrl = true;
    return true;
}

bool ed_create_ctrl(const std::string &path) {
    ZAnimController c;
    z_anim_ctrl_default(&c);
    snprintf(c.states[0].name, sizeof c.states[0].name, "Idle");
    c.states[0].speed = 1;
    c.state_count = 1;
    bool ok = z_anim_ctrl_save(&c, path.c_str());
    if (ok) { Z_INFO("Created %s", path.c_str()); ed_rescan_assets(true); }
    return ok;
}

/* -------------------------------------------------------------- play mode */

void ed_play() {
    if (ed.play != PlayState::Edit) return;
    const double play_begin = z_time_now();
    ed_timeline_preview_end();
    ed_commit_if_idle();
    if((ed.graph_open&&ed.graph_dirty)||(ed.clip_open&&ed.clip_dirty)||(ed.ctrl_open&&ed.ctrl_dirty)||!actor_editor_documents_clean()) {
        request_save_review();Z_WARN("Save graph/Actor/animation documents before Play; live graph recompilation is disabled during Play.");return;
    }
    z_script_cache_clear();   // re-read graphs from disk so the latest edits run
    z_anim_cache_clear();
    z_timeline_cache_clear();
    const double prepared = z_time_now();
    z_scene_copy(&ed.play_backup, &ed.scene);
    const ZScene *play_world=editor_scenes_view();
    if(play_world!=&ed.scene)z_scene_copy(&ed.scene,play_world);
    const double copied = z_time_now();
    z_particles_reset();
    if (ed.settings.localization[0] && z_loc_load(ed.settings.localization) && ed.settings.language[0]) z_loc_set_language(ed.settings.language);
    z_navmesh_invalidate();
    z_runtime_init(&ed.rt, &ed.scene, &ed.game_input);
    ed.rt.actions = &ed.actions;
    ed.actions.input = &ed.game_input;
    z_runtime_apply_settings(&ed.rt, &ed.settings);
    z_save_select_slot(ed.settings.default_slot);      // reload from disk: a fresh session
    ed.rt_active = true;
    ed_debug_install(true);
    ed.play = PlayState::Playing;
    ed.play_time = 0;
    ed.focus_game_tab = true;
    Z_INFO("Entered play mode in %.1f ms (prepare %.1f, scene copy %.1f, runtime %.1f)",
           (z_time_now()-play_begin)*1000, (prepared-play_begin)*1000,
           (copied-prepared)*1000, (z_time_now()-copied)*1000);
}

void ed_stop() {
    ed_xr_stop();
    if (ed.play == PlayState::Edit) return;
    if (ed.rt_active) { z_runtime_free(&ed.rt); ed.rt_active = false; }
    ed_debug_install(false);
    if (ed.settings.autosave_on_quit && z_save_dirty()) z_save_flush();
    z_particles_reset();
    z_scene_free(&ed.scene);
    z_scene_copy(&ed.scene, &ed.play_backup);
    z_scene_free(&ed.play_backup);
    z_scene_init(&ed.play_backup, "Backup");
    ed.play = PlayState::Edit;
    ed.focus_scene_tab = true;
    ed_select(ed.selected);
    z_scene_copy(&ed.baseline, &ed.scene);
    Z_INFO("Left play mode");
}

void ed_pause_toggle() {
    if (ed.play == PlayState::Playing) ed.play = PlayState::Paused;
    else if (ed.play == PlayState::Paused) ed.play = PlayState::Playing;
}

void ed_update_game_input() {
    // Scripts only see the keyboard while the Game view has focus during play.
    if (ed.game_input_enabled && ed.play != PlayState::Edit && !ImGui::GetIO().WantTextInput) ed.game_input = *z_window_input(ed.window);
    else memset(&ed.game_input, 0, sizeof ed.game_input);
}

/* Hot reload: assets that change on disk are reloaded without restarting (images, clips, controllers, graphs, sounds,
 * prefabs, fonts, string tables, input maps). */
static void hot_reload_poll() {
    static double last_poll;
    static std::map<std::string, std::filesystem::file_time_type> seen;
    static bool primed = false;
    double now = z_time_now();
    if (now - last_poll < 0.5) return;
    last_poll = now;
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::recursive_directory_iterator it("Assets", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        std::string p = it->path().generic_string(), ext = it->path().extension().string();
        auto t = it->last_write_time(ec);
        auto f = seen.find(p);
        if (f == seen.end()) {
            seen[p] = t;
            if (primed) {
                ed.assets_scanned_at = -100;
                if(ext==".zatlas"||ext==".zskel2d")z_sprite2d_cache_clear();
                else if(ext==".spriteglsl")z_sprite_effect_reload(p.c_str());
            }
            continue;
        }
        if (f->second == t) continue;
        f->second = t;
        if (!primed) continue;
        bool done = true;
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga" || ext == ".zimport") {
            std::string img = ext == ".zimport" ? p.substr(0, p.size() - 8) : p;
            z_texture_cache_invalidate(img.c_str());
        }
        else if (ext == ".zanim" || ext == ".zctrl") z_anim_cache_clear();
        else if (ext == ".zatlas" || ext == ".zskel2d") z_sprite2d_cache_clear();
        else if (ext == ".spriteglsl") z_sprite_effect_reload(p.c_str());
        else if (ext == ".zgraph") { if (!(ed.graph_open && ed.graph_dirty)) z_script_cache_clear(); }
        else if (ext == ".wav" || ext == ".ogg") z_audio_clip_invalidate(p.c_str());
        else if (ext == ".zprefab" || ext == ".zactor") z_prefab_cache_clear();
        else if (ext == ".ttf") z_font_cache_clear();
        else if (ext == ".zloc") z_loc_load(p.c_str());
        else if (ext == ".zinput" && !ed.actions_dirty) ed_load_actions();
        else if (ext == ".zanim3d" || ext == ".zretarget") z_anim3d_cache_clear();
        else if (ext == ".zimport") {}
        else done = false;
        if (done) { Z_INFO("Hot reload: %s", p.c_str()); ed.assets_scanned_at = -100; }
    }
    primed = true;
}

void ed_tick(float dt) {
    ed.input_system.deadzone=ed.actions.deadzone;
    z_input_system_update(&ed.input_system);
    hot_reload_poll();
    if (!z_entity_valid(&ed.scene, ed.selected)) ed.selected = Z_NULL_ENTITY;
    if (ed.multi_for != ed.selected) ed.multi.clear();
    ed.multi.erase(std::remove_if(ed.multi.begin(), ed.multi.end(), [](ZEntity e) { return !z_entity_valid(&ed.scene, e); }), ed.multi.end());
    ed_flush_build_logs();
    bool run = ed.play == PlayState::Playing || (ed.play == PlayState::Paused && ed.step_requested);
    if (run && ed.rt_active) {
        float step = ed.step_requested ? 1.0f / 60.0f : (dt > 0.1f ? 0.1f : dt);
        ed.rt.view_w = ed.game_view_w; ed.rt.view_h = ed.game_view_h;
        z_input_map_update(&ed.actions);
        ed_xr_tick(step);
        ed.rt.mouse = ed.game_mouse; ed.rt.mouse_down = ed.game_mouse_down; ed.rt.mouse_wheel = ed.game_wheel;
        if(!ed_xr_should_pause())z_runtime_update(&ed.rt, step);
        if (ed.rt.quit_requested) { Z_INFO("Quit Game requested by a script: leaving play mode"); ed_stop(); return; }
        if (ed.rt.pending_scene[0]) {
            std::string path = ed.rt.pending_scene;
            ed.rt.pending_scene[0] = 0;
            ZScene next;
            z_scene_init(&next, "next");
            if (z_scene_load(&next, path.c_str())) {
                ed_xr_scene_change();
                z_runtime_scene_will_change(&ed.rt);
                z_script_cache_clear();
                z_scene_free(&ed.scene);
                ed.scene = next;
                z_runtime_scene_changed(&ed.rt);
                ed.selected = Z_NULL_ENTITY;
                Z_INFO("Play mode loaded scene %s", path.c_str());
            } else {
                z_scene_free(&next);
            }
        }
        ed.play_time += step;
        // an entity destroyed by a script must not stay selected
        if (!z_entity_valid(&ed.scene, ed.selected)) ed.selected = Z_NULL_ENTITY;
    }
    if(!run&&ed.play!=PlayState::Edit)ed_xr_tick(dt);
    ed.step_requested = false;
    if (ed.play == PlayState::Edit) { z_particles_update(&ed.scene, dt > 0.05f ? 0.05f : dt, false); z_models_update(&ed.scene, dt > 0.05f ? 0.05f : dt); }   // live preview of emitters
    // clear edges after scripts consumed them
    memset(ed.game_input.key_pressed, 0, sizeof ed.game_input.key_pressed);
}

/* ----------------------------------------------------------------- assets */

void ed_rescan_assets(bool force) {
    double now = z_time_now();
    if (!force && now - ed.assets_scanned_at < 2.0) return;
    ed.assets_scanned_at = now;
    ed.image_assets.clear();
    ed.graph_assets.clear(); ed.material_assets.clear(); ed.shader_graph_assets.clear();
    ed.audio_assets.clear();
    ed.anim_assets.clear();
    ed.ctrl_assets.clear();
    ed.model_assets.clear();
    ed.prefab_assets.clear();
    ed.timeline_assets.clear();
    ed.scene_assets.clear();
    std::error_code ec;
    for (fs::recursive_directory_iterator it("Assets", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        std::string p = it->path().generic_string();
        if(it->path().extension()==".zmat") { ed.material_assets.push_back(p); continue; }
        if(it->path().extension()==".zshadergraph") { ed.shader_graph_assets.push_back(p); continue; }
        Icon ic = icon_for_path(p, false);
        if (z_model_is_path(p.c_str()) || (p.size() > 4 && p.compare(p.size() - 4, 4, ".obj") == 0)) { ed.model_assets.push_back(p); continue; }
        if (ic == Icon::Image) ed.image_assets.push_back(p);
        else if (ic == Icon::Graph) ed.graph_assets.push_back(p);
        else if (ic == Icon::Audio) ed.audio_assets.push_back(p);
        else if (ic == Icon::Animation) (p.size() > 6 && p.compare(p.size() - 6, 6, ".zctrl") == 0 ? ed.ctrl_assets : ed.anim_assets).push_back(p);
        else if (ic == Icon::Prefab) ed.prefab_assets.push_back(p);
        else if (ic == Icon::Timeline) ed.timeline_assets.push_back(p);
        else if (ic == Icon::Scene) ed.scene_assets.push_back(p);
    }
    std::sort(ed.image_assets.begin(), ed.image_assets.end());
    std::sort(ed.graph_assets.begin(), ed.graph_assets.end());
    std::sort(ed.material_assets.begin(),ed.material_assets.end());
    std::sort(ed.shader_graph_assets.begin(),ed.shader_graph_assets.end());
    std::sort(ed.audio_assets.begin(), ed.audio_assets.end());
    std::sort(ed.anim_assets.begin(), ed.anim_assets.end());
    std::sort(ed.ctrl_assets.begin(), ed.ctrl_assets.end());
    std::sort(ed.prefab_assets.begin(), ed.prefab_assets.end());
    std::sort(ed.scene_assets.begin(), ed.scene_assets.end());
}

static void write_sprite(const char *path, int n, float (*shape)(int, int, int)) {
    if (z_file_exists(path)) return;
    std::vector<unsigned char> px((size_t)n * n * 4);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float a = shape(x, y, n);
            unsigned char *p = &px[((size_t)y * n + x) * 4];
            float shade = 1.0f - 0.18f * (float)y / (float)n;
            p[0] = p[1] = p[2] = (unsigned char)(255 * shade);
            p[3] = (unsigned char)(255 * z_clamp(a, 0, 1));
        }
    stbi_write_png(path, n, n, 4, px.data(), n * 4);
}

static void write_sound(const char *path, float seconds, float (*gen)(float t, float dur)) {
    if (z_file_exists(path)) return;
    const int rate = 22050;
    int n = (int)(seconds * rate);
    std::vector<short> pcm((size_t)n);
    for (int i = 0; i < n; i++) pcm[(size_t)i] = (short)(z_clamp(gen((float)i / rate, seconds), -1, 1) * 22000);
    z_audio_write_wav(path, pcm.data(), n, rate);
}

static void write_coin_sheet(const char *path) {
    if (z_file_exists(path)) return;
    const int cell = 64, frames = 6, w = cell * frames;
    std::vector<unsigned char> px((size_t)w * cell * 4, 0);
    for (int f = 0; f < frames; f++) {
        float sx = fmaxf(0.18f, fabsf(cosf((float)f * Z_PI / (float)frames)));
        for (int y = 0; y < cell; y++)
            for (int x = 0; x < cell; x++) {
                float dx = ((float)x + 0.5f - cell * 0.5f) / (28.0f * sx), dy = ((float)y + 0.5f - cell * 0.5f) / 28.0f;
                float d = sqrtf(dx * dx + dy * dy);
                if (d > 1.0f) continue;
                float rim = d > 0.82f ? 0.6f : z_clamp(0.85f - 0.15f * dy, 0.6f, 1.0f);
                unsigned char *p = &px[((size_t)y * w + (size_t)(f * cell + x)) * 4];
                p[0] = (unsigned char)(255 * rim); p[1] = (unsigned char)(205 * rim); p[2] = (unsigned char)(60 * rim); p[3] = 255;
            }
    }
    stbi_write_png(path, w, cell, 4, px.data(), w * 4);
}

static void ensure_default_font() {
    if (z_file_exists(Z_DEFAULT_FONT)) return;
    fs::path candidates[] = {fs::path(ed.exe_dir) / "assets/fonts/Roboto-Medium.ttf", fs::path(ZEPHYRA_SOURCE_DIR) / "editor/assets/fonts/Roboto-Medium.ttf"};
    for (auto &c : candidates) {
        std::error_code ec;
        if (fs::exists(c) && fs::copy_file(c, Z_DEFAULT_FONT, ec)) { Z_INFO("Installed default UI font: %s", Z_DEFAULT_FONT); return; }
    }
    Z_WARN("No default UI font available: UI text will not render until %s exists", Z_DEFAULT_FONT);
}

static unsigned hash2(int x, int y, int seed) {
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static void write_tileset(const char *path) {
    if (z_file_exists(path)) return;
    const int ts = 32, cols = 8, rows = 6, w = ts * cols, h = ts * rows;
    std::vector<unsigned char> px((size_t)w * h * 4, 255);
    struct Base { int r, g, b; } base[16] = {{110, 78, 52}, {120, 84, 56}, {128, 130, 138}, {176, 82, 60}, {170, 120, 70}, {222, 200, 140}, {170, 220, 240}, {60, 120, 220},
                                              {96, 150, 70}, {90, 92, 100}, {120, 60, 50}, {60, 40, 30}, {235, 190, 60}, {200, 200, 210}, {150, 90, 170}, {50, 160, 150}};
    for (int t = 0; t < cols * rows; t++)
        for (int y = 0; y < ts; y++)
            for (int x = 0; x < ts; x++) {
                if (t >= 16) {   // rows 2..5: two auto-tile blocks (grass-dirt, stone), tile = block cell, index = neighbour mask
                    int tc = t % cols, tr = t / cols - 2, block = tc >= 4, mask = tr * 4 + tc % 4;
                    bool n_ = mask & 1, e_ = mask & 2, s_ = mask & 4, w_ = mask & 8;
                    int nz = (int)(hash2(x, y, t) % 21) - 10;
                    int r = block ? 128 + nz : 118 + nz, g = block ? 130 + nz : 84 + nz, b = block ? 138 + nz : 56 + nz;
                    int fromTop = y, fromBot = ts - 1 - y, fromL = x, fromR = ts - 1 - x;
                    if (!n_ && fromTop < (block ? 3 : 9)) { if (block) { r = 170; g = 172; b = 180; } else { r = 70 + nz; g = 160 + nz; b = 60 + nz; } }
                    bool edge = (!n_ && fromTop < 2) || (!s_ && fromBot < 2) || (!w_ && fromL < 2) || (!e_ && fromR < 2);
                    if (edge) { r = r * 3 / 5; g = g * 3 / 5; b = b * 3 / 5; }
                    unsigned char *q = &px[((size_t)(y + (t / cols) * ts) * w + (size_t)(x + (t % cols) * ts)) * 4];
                    q[0] = (unsigned char)z_clamp((float)r, 0, 255); q[1] = (unsigned char)z_clamp((float)g, 0, 255); q[2] = (unsigned char)z_clamp((float)b, 0, 255); q[3] = 255;
                    continue;
                }
                int n = (int)(hash2(x, y, t) % 31) - 15;
                int r = base[t].r + n, g = base[t].g + n, b = base[t].b + n, a = 255;
                if (t == 0 && y < 9) { r = 70 + n; g = 160 + n; b = 60 + n; }                    // grass on top of dirt
                if (t == 3 && (y % 8 == 0 || (x + (y / 8) * 8) % 16 == 0)) { r = 215; g = 205; b = 190; }   // brick mortar
                if (t == 4 && (y % 10 == 0)) { r -= 40; g -= 40; b -= 40; }                       // wood planks
                if (t == 7) a = 170;                                                              // water is see-through
                if (x == 0 || y == 0 || x == ts - 1 || y == ts - 1) { r -= 18; g -= 18; b -= 18; }
                unsigned char *p = &px[((size_t)(y + (t / cols) * ts) * w + (size_t)(x + (t % cols) * ts)) * 4];
                p[0] = (unsigned char)z_clamp((float)r, 0, 255); p[1] = (unsigned char)z_clamp((float)g, 0, 255);
                p[2] = (unsigned char)z_clamp((float)b, 0, 255); p[3] = (unsigned char)a;
            }
    stbi_write_png(path, w, h, 4, px.data(), w * 4);
}

static void write_icon(const char *path) {
    if (z_file_exists(path)) return;
    const int n = 64;
    std::vector<unsigned char> px((size_t)n * n * 4, 0);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float cx = fminf((float)x + 0.5f, (float)n - (float)x - 0.5f), cy = fminf((float)y + 0.5f, (float)n - (float)y - 0.5f);
            float rr = 12.0f, d = (cx >= rr || cy >= rr) ? 1.0f : z_clamp(rr - hypotf(rr - cx, rr - cy) + 0.5f, 0, 1);
            float t = (float)y / (float)n;
            unsigned char *p = &px[((size_t)y * n + x) * 4];
            p[0] = (unsigned char)(60 + 60 * t); p[1] = (unsigned char)(120 + 40 * (1 - t)); p[2] = 255; p[3] = (unsigned char)(255 * d);
            bool z = (x > 18 && x < 46 && (y < 24 || y > 40) && y > 16 && y < 48) || (x + y > 62 && x + y < 74 && y > 16 && y < 48 && x > 18 && x < 46);   // a "Z"
            if (z && d > 0.5f) { p[0] = p[1] = p[2] = 255; }
        }
    stbi_write_png(path, n, n, 4, px.data(), n * 4);
}

static void write_particle(const char *path) {
    if (z_file_exists(path)) return;
    const int n = 32;
    std::vector<unsigned char> px((size_t)n * n * 4);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float d = hypotf((float)x + 0.5f - n * 0.5f, (float)y + 0.5f - n * 0.5f) / (n * 0.5f);
            float a = z_clamp(1.0f - d, 0, 1);
            unsigned char *p = &px[((size_t)y * n + x) * 4];
            p[0] = p[1] = p[2] = 255; p[3] = (unsigned char)(255 * a * a * (3 - 2 * a));
        }
    stbi_write_png(path, n, n, 4, px.data(), n * 4);
}

void ed_generate_default_assets() {
    ensure_default_font();
    write_tileset("Assets/Sprites/tileset.png");
    write_particle("Assets/Sprites/particle.png");
    write_icon("Assets/Sprites/icon.png");
    write_sound("Assets/Audio/jump.wav", 0.18f, [](float t, float d) { float f = 300 + 500 * t / d; return sinf(2 * Z_PI * f * t) * (1 - t / d) * 0.8f; });
    write_sound("Assets/Audio/hit.wav", 0.14f, [](float t, float d) { float n = sinf(t * 91237.0f) * sinf(t * 7919.0f); return (n * 0.6f + sinf(2 * Z_PI * 120 * t) * 0.5f) * (1 - t / d); });
    write_sound("Assets/Audio/coin.wav", 0.22f, [](float t, float d) { float f = t < 0.08f ? 988 : 1319; return sinf(2 * Z_PI * f * t) * (1 - t / d) * 0.7f; });
    write_coin_sheet("Assets/Sprites/coin_sheet.png");
    if (!z_file_exists("Assets/Animations/CoinSpin.zanim")) {
        ZAnimClip c;
        z_anim_clip_default(&c);
        snprintf(c.texture, sizeof c.texture, "Assets/Sprites/coin_sheet.png");
        c.cols = 6; c.rows = 1; c.fps = 10;
        z_anim_clip_save(&c, "Assets/Animations/CoinSpin.zanim");
    }
    write_sprite("Assets/Sprites/square.png", 64, [](int x, int y, int n) {
        float r = 8, cx = fminf((float)x + 0.5f, (float)n - (float)x - 0.5f), cy = fminf((float)y + 0.5f, (float)n - (float)y - 0.5f);
        if (cx >= r || cy >= r) return 1.0f;
        float d = hypotf(r - cx, r - cy);
        return z_clamp(r - d + 0.5f, 0, 1);
    });
    write_sprite("Assets/Sprites/circle.png", 64, [](int x, int y, int n) {
        float h = n * 0.5f, d = hypotf((float)x + 0.5f - h, (float)y + 0.5f - h);
        return z_clamp(h - d, 0, 1);
    });
    write_sprite("Assets/Sprites/checker.png", 64, [](int x, int y, int n) {
        (void)n;
        bool edge = x < 2 || y < 2 || x >= 62 || y >= 62;
        bool dark = ((x / 16) + (y / 16)) & 1;
        return edge ? 1.0f : (dark ? 0.78f : 1.0f);
    });
}

/* ---------------------------------------------------------- menus & shell */

static void create_menu_items(ZEntity parent) {
    if (ImGui::MenuItem(ed_label("Empty Entity"))) { ed.selected = ed_create_empty(parent); ed_mark_edited(); }
    if (ImGui::BeginMenu(ed_label("3D Object"))) {
        for (int i = 0; i < z_mesh_primitive_count(); i++) {
            std::string nm = z_mesh_primitive_name(i);
            if (nm == "quad") continue;
            nm[0] = (char)toupper(nm[0]);
            if (ImGui::MenuItem(nm.c_str())) { ed.selected = ed_create_mesh(z_mesh_primitive_name(i), parent); ed_mark_edited(); }
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ed_label("Terrain"))) { ed.selected = ed_create_terrain(parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Navigation Mesh"))) {
            ed.selected = z_entity_create(&ed.scene, "Navigation Mesh", parent);
            z_entity_add_navmesh(z_entity_get(&ed.scene, ed.selected));
            ed_mark_edited();
        }
        if (ImGui::MenuItem(ed_label("Particle System (3D)"))) { ed.selected = ed_create_particles3d(parent); ed_mark_edited(); }
        if (ImGui::BeginMenu(ed_label("Physics Object"))) {
            for (const char *pn : {"cube", "sphere", "capsule", "cylinder"}) {
                std::string label = std::string("Dynamic ") + pn;
                if (ImGui::MenuItem(label.c_str())) { ed.selected = ed_create_physics3d(pn, true, parent); ed_mark_edited(); }
            }
            if (ImGui::MenuItem(ed_label("Static cube"))) { ed.selected = ed_create_physics3d("cube", false, parent); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Character (capsule)"))) {
                ed.selected = ed_create_physics3d("capsule", true, parent);
                ZEntityData *cd = z_entity_get(&ed.scene, ed.selected);
                cd->body3d.freeze_rot[0] = cd->body3d.freeze_rot[1] = cd->body3d.freeze_rot[2] = true;
                snprintf(cd->name, sizeof cd->name, "Character");
                ed_mark_edited();
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ed_label("Directional Light"))) { ed.selected = ed_create_light3d(Z_LIGHT_DIRECTIONAL, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Point Light (3D)"))) { ed.selected = ed_create_light3d(Z_LIGHT_POINT, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Spot Light (3D)"))) { ed.selected = ed_create_light3d(Z_LIGHT_SPOT, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Ambient Light (3D)"))) { ed.selected = ed_create_light3d(Z_LIGHT_GLOBAL, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Camera (3D)"))) { ed.selected = ed_create_camera3d(parent); ed_mark_edited(); }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem(ed_label("Sprite"))) { ed.selected = ed_create_sprite("Sprite", "Assets/Sprites/square.png", parent); ed_mark_edited(); }
    if (ImGui::MenuItem(ed_label("Circle"))) { ed.selected = ed_create_sprite("Circle", "Assets/Sprites/circle.png", parent); ed_mark_edited(); }
    if (ImGui::MenuItem(ed_label("Camera"))) { ed.selected = ed_create_camera(parent); ed_mark_edited(); }
    if (ImGui::MenuItem(ed_label("Animated Sprite"))) { ed.selected = ed_create_animated_sprite(parent); ed_mark_edited(); }
    if (ImGui::MenuItem(ed_label("Audio Source"))) { ed.selected = ed_create_audio_source(parent); ed_mark_edited(); }
    if (ImGui::MenuItem(ed_label("Tilemap"))) { ed.selected = ed_create_tilemap(parent); ed.tool = Tool::Paint; ed_mark_edited(); }
    if (ImGui::BeginMenu(ed_label("Light"))) {
        if (ImGui::MenuItem(ed_label("Global Light (ambient)"))) { ed.selected = ed_create_light(Z_LIGHT_GLOBAL, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Point Light"))) { ed.selected = ed_create_light(Z_LIGHT_POINT, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Spot Light"))) { ed.selected = ed_create_light(Z_LIGHT_SPOT, parent); ed_mark_edited(); }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem(ed_label("Timeline Player"))) {
        ed.selected = z_entity_create(&ed.scene, "Director", parent);
        z_entity_add_timeline(z_entity_get(&ed.scene, ed.selected));
        ed_mark_edited();
    }
    if (ImGui::BeginMenu(ed_label("Particle System"))) {
        for (int i = 0; i < Z_PARTICLES_PRESET_COUNT; i++)
            if (ImGui::MenuItem(z_particles_preset_name((ZParticlePreset)i))) { ed.selected = ed_create_particles((ZParticlePreset)i, parent); ed_mark_edited(); }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(ed_label("UI"))) {
        if (ImGui::MenuItem(ed_label("Panel"))) { ed.selected = ed_create_ui(Z_UI_PANEL, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Text"))) { ed.selected = ed_create_ui(Z_UI_TEXT, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Button"))) { ed.selected = ed_create_ui(Z_UI_BUTTON, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Image"))) { ed.selected = ed_create_ui(Z_UI_IMAGE, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Slider"))) { ed.selected = ed_create_ui(Z_UI_SLIDER, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Toggle"))) { ed.selected = ed_create_ui(Z_UI_TOGGLE, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Text Input"))) { ed.selected = ed_create_ui(Z_UI_INPUT, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Progress Bar"))) { ed.selected = ed_create_ui(Z_UI_PROGRESS, parent); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Scroll View"))) { ed.selected = ed_create_ui(Z_UI_SCROLL, parent); ed_mark_edited(); }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(ed_label("Prefab"), !ed.prefab_assets.empty())) {
        for (auto &pf : ed.prefab_assets)
            if (ImGui::MenuItem(std::filesystem::path(pf).stem().string().c_str())) {
                ZEntity n = ed_instantiate_prefab(pf, parent, nullptr);
                if (n) ed.selected = n;
            }
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem(ed_label("Box Body (dynamic)"))) { ed.selected = ed_create_physics_box("Box Body", Z_BODY_DYNAMIC); ed_mark_edited(); }
    if (ImGui::MenuItem(ed_label("Circle Body (dynamic)"))) { ed.selected = ed_create_physics_box("Circle Body", Z_BODY_DYNAMIC); ed_mark_edited(); }
    if (ImGui::MenuItem(ed_label("Static Box"))) { ed.selected = ed_create_physics_box("Static Box", Z_BODY_STATIC); ed_mark_edited(); }
}

void ed_draw_create_menu(ZEntity parent) { create_menu_items(parent); }

void ed_draw_menu_bar() {
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu(ed_label("File"))) {
            if (ImGui::MenuItem(ed_label("New Scene"), "Ctrl+N")) { ed_stop(); ed_new_scene(); }
            if (ImGui::MenuItem(ed_label("Open Scene..."), "Ctrl+O")) g_open_scene_popup = true;
            ImGui::Separator();
            if (ImGui::MenuItem(ed_label("Save"), "Ctrl+S")) ed_save_scene(ed.scene_path);
            if (ImGui::MenuItem(ed_label("Save All..."), "Ctrl+Alt+S", false, ed.play == PlayState::Edit)) request_save_review();
            if (ImGui::MenuItem(ed_label("Save As..."), "Ctrl+Shift+S")) {
                snprintf(g_save_as_buf, sizeof g_save_as_buf, "%s", ed.scene_path.c_str());
                g_save_as_popup = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ed_label("Switch Project..."))) {
                ed_stop();
                ed.relaunch = true;
                ed.want_quit = true;
            }
            if (ImGui::MenuItem(ed_label("Exit"), "Alt+F4")) ed.want_quit = true;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(ed_label("Edit"))) {
            if (ImGui::MenuItem(ed_label("Undo"), "Ctrl+Z", false, ed_history_can_undo())) ed_undo();
            if (ImGui::MenuItem(ed_label("Redo"), "Ctrl+Y", false, ed_history_can_redo())) ed_redo();
            ImGui::Separator();
            bool has = z_entity_valid(&ed.scene, ed.selected);
            if (ImGui::MenuItem(ed_label("Cut"), "Ctrl+X", false, has)) ed_cut_selected();
            if (ImGui::MenuItem(ed_label("Copy"), "Ctrl+C", false, has)) ed_copy_selected();
            if (ImGui::MenuItem(ed_label("Paste"), "Ctrl+V", false, ed.clipboard.root_first != Z_NULL_ENTITY)) ed_paste();
            if (ImGui::MenuItem(ed_label("Select All"), "Ctrl+A")) ed_select_all();
            if (ImGui::MenuItem(ed_label("Duplicate"), "Ctrl+D", false, has)) ed_duplicate_selected();
            if (ImGui::MenuItem(ed_label("Delete"), "Del", false, has)) ed_delete_selected();
            if (ImGui::MenuItem(ed_label("Rename"), "F2", false, has)) ed_begin_rename(ed.selected);
            if (ImGui::MenuItem(ed_label("Create Prefab from Selection"), nullptr, false, has)) ed_create_prefab(ed.selected);
            if (ImGui::MenuItem(ed_label("Refresh All Prefab Instances"))) {
                z_prefab_cache_clear();
                int n = z_scene_refresh_prefabs(&ed.scene);
                Z_INFO("Refreshed %d prefab instance%s", n, n == 1 ? "" : "s");
                ed.selected = Z_NULL_ENTITY;
                ed_mark_edited();
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ed_label("Deselect All"))) { ed.selected = Z_NULL_ENTITY; ed.multi.clear(); }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(ed_label("Entity"))) {
            create_menu_items(Z_NULL_ENTITY);
            ImGui::Separator();
            bool has = z_entity_valid(&ed.scene, ed.selected);
            if (ImGui::BeginMenu(ed_label("Create Child"), has)) { create_menu_items(ed.selected); ImGui::EndMenu(); }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(ed_label("Build"))) {
            if(ImGui::MenuItem(ed_label("Build Window...")))ed.show_build=true;
            if(ImGui::MenuItem(ed_label("Editor Settings..."))){ed.show_editor_settings=true;auxiliary_focus_workspace();}
            if (ImGui::MenuItem(ed_label("Build Game (generate C + compile)"), nullptr, false, !ed.build_running)) ed_start_build(false);
            if (ImGui::MenuItem(ed_label("Build and Run"), nullptr, false, !ed.build_running)) ed_start_build(true);
            ImGui::Separator();
            if (ImGui::MenuItem(ed_label("Project Settings..."))) { ed.show_settings = true; ed.focus_settings = true; }
            ImGui::TextDisabled(ed_text("Output: Build/%s"), ed_game_exe_name().c_str());
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(ed_label("Window"))) {
            ImGui::MenuItem(ed_label("Hierarchy"), nullptr, &ed.show_hierarchy);
            ImGui::MenuItem(ed_label("Scenes"), nullptr, &ed.show_scenes);
            ImGui::MenuItem(ed_label("Level Tools"), nullptr, &show_level_tools);
            if(ImGui::MenuItem(ed_label("Animation Tools / Actor Classes")))panel_authoring_show();
            ImGui::MenuItem(ed_label("Inspector"), nullptr, &ed.show_inspector);
            ImGui::MenuItem(ed_label("Scene"), nullptr, &ed.show_scene);
            ImGui::MenuItem(ed_label("Game"), nullptr, &ed.show_game);
            ImGui::MenuItem(ed_label("Content Browser"), nullptr, &ed.show_content);
            ImGui::MenuItem(ed_label("Asset Import"), nullptr, &show_asset_import);
            ImGui::MenuItem(ed_label("Asset Store"), nullptr, &show_store);
            ImGui::MenuItem(ed_label("Console"), nullptr, &ed.show_console);
            ImGui::MenuItem(ed_label("Visual Script"), nullptr, &ed.show_graph);
            ImGui::MenuItem(ed_label("Material / Shader Graph"), nullptr, &ed.show_material);
            ImGui::MenuItem(ed_label("Animation Clip"), nullptr, &ed.show_anim);
            if (ImGui::MenuItem(ed_label("Animator Controller"), nullptr, &ed.show_ctrl)) ed.focus_ctrl = ed.show_ctrl;
            ImGui::MenuItem(ed_label("Timeline"), nullptr, &ed.show_timeline);
            ImGui::MenuItem(ed_label("Profiler"), nullptr, &ed.show_profiler);
            if(ImGui::MenuItem(ed_label("Editor Settings"),nullptr,&ed.show_editor_settings)&&ed.show_editor_settings)auxiliary_focus_workspace();
            ImGui::MenuItem(ed_label("Build Window"),nullptr,&ed.show_build);
            if (ImGui::MenuItem(ed_label("Project Settings"), nullptr, &ed.show_settings)) ed.focus_settings = ed.show_settings;
            ImGui::MenuItem(ed_label("Statistics"), nullptr, &ed.show_stats);
            ImGui::Separator();
            if (ImGui::MenuItem(ed_label("Reset Layout"))) ed.reset_layout = true;
            ImGui::MenuItem(ed_label("ImGui Demo"), nullptr, &ed.show_demo);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(ed_label("Help"))) {
            if (ImGui::MenuItem(ed_label("About Zephyra"))) g_about_popup = true;
            ImGui::EndMenu();
        }
        // centered scene title
        std::string title = ed.scene.name;
        if (ed.dirty) title += " *";
        float w = ImGui::CalcTextSize(title.c_str()).x;
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - w) * 0.5f);
        ImGui::TextDisabled(ed_text("%s"), title.c_str());
        ImGui::EndMainMenuBar();
    }

    if (g_open_scene_popup) { ImGui::OpenPopup(ed_label("Open Scene")); g_open_scene_popup = false; }
    if (g_save_as_popup) { ImGui::OpenPopup(ed_label("Save Scene As")); g_save_as_popup = false; }
    if (g_about_popup) { ImGui::OpenPopup(ed_label("About Zephyra")); g_about_popup = false; }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(420, 320), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal(ed_label("Open Scene"), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::BeginChild("##scenes", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);
        std::error_code ec;
        bool any = false;
        for (fs::recursive_directory_iterator it("Assets", ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file() || it->path().extension() != ".zscene") continue;
            any = true;
            std::string p = it->path().generic_string();
            if (ImGui::Selectable(p.c_str(), p == ed.scene_path, ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(0)) {
                ed_stop();
                ed_open_scene(p);
                ImGui::CloseCurrentPopup();
            }
        }
        if (!any) ImGui::TextDisabled(ed_text("%s"),ed_text("No scenes found in Assets/"));
        ImGui::EndChild();
        if (ImGui::Button(ed_label("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(ed_label("Save Scene As"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::SetNextItemWidth(360);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        bool enter = ImGui::InputText("##path", g_save_as_buf, sizeof g_save_as_buf, ImGuiInputTextFlags_EnterReturnsTrue);
        if ((ImGui::Button(ed_label("Save")) || enter) && g_save_as_buf[0]) {
            std::string p = g_save_as_buf;
            if (fs::path(p).extension() != ".zscene") p += ".zscene";
            ed_save_scene(p);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(ed_label("About Zephyra"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Text(ed_text("Zephyra Engine %s"), ZEPHYRA_VERSION_STRING);
        ImGui::TextDisabled(ed_text("%s"),ed_text("2D game engine - C11 core, OpenGL 3.3, ImGui editor"));
        ImGui::Spacing();
        if (ImGui::Button(ed_label("Close"), ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

static ImGuiWindowFlags kBarFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
                                    ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;

void ed_draw_toolbar(float height) {
    ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 5));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
    if (ImGui::Begin("##Toolbar", nullptr, kBarFlags)) {
        const ImVec2 sz(30, 28);
        const ImU32 accent = ImGui::GetColorU32(ImVec4(0.24f, 0.55f, 1.0f, 0.9f));
        struct { Tool t; Icon i; const char *tip; } tools[] = {
            {Tool::Hand, Icon::Hand, "Hand tool (Q)"}, {Tool::Move, Icon::Move, "Move (W)"},
            {Tool::Rotate, Icon::Rotate, "Rotate (E)"}, {Tool::Scale, Icon::Scale, "Scale (R)"},
            {Tool::Paint, Icon::Brush, "Tile paint (T)"}};
        for (auto &t : tools) {
            ImGui::PushID((int)t.t);
            if (icon_button("##tool", t.i, ed.tool == t.t, sz, accent, t.tip)) ed.tool = t.t;
            ImGui::PopID();
            ImGui::SameLine(0, 3);
        }

        ImGui::SameLine(0, 10);
        if (ImGui::Button(ed_label(ed.view3d ? "3D" : "2D"), ImVec2(34, 28))) { ed.view3d = !ed.view3d; if (ed.view3d && ed.tool == Tool::Hand) ed.tool = Tool::Move; }
        ImGui::SetItemTooltip(ed_text("%s"),ed_text("Scene view mode (2D / 3D)"));

        // Play controls, centred.
        float group_w = 3 * 34 + 2 * 4;
        ImGui::SameLine();
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - group_w) * 0.5f);
        bool playing = ed.play != PlayState::Edit;
        const ImU32 green = ImGui::GetColorU32(ImVec4(0.18f, 0.62f, 0.34f, 1));
        const ImU32 amber = ImGui::GetColorU32(ImVec4(0.80f, 0.55f, 0.12f, 1));
        if (icon_button("##play", playing ? Icon::Stop : Icon::Play, playing, ImVec2(34, 28), green, playing ? "Stop (Ctrl+P)" : "Play (Ctrl+P)")) {
            if (playing) ed_stop(); else ed_play();
        }
        ImGui::SameLine(0, 4);
        if (icon_button("##pause", Icon::Pause, ed.play == PlayState::Paused, ImVec2(34, 28), amber, "Pause")) ed_pause_toggle();
        ImGui::SameLine(0, 4);
        if (icon_button("##step", Icon::Step, false, ImVec2(34, 28), 0, "Step one frame") && ed.play == PlayState::Paused) ed.step_requested = true;

        ed_xr_toolbar();
        // Right-aligned view toggles.
        float right_w = 4 * 30 + 3 * 3 + 130;
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - right_w - 10);
        if (icon_button("##grid", Icon::Grid, ed.show_grid, sz, accent, "Toggle grid")) ed.show_grid = !ed.show_grid;
        ImGui::SameLine(0, 3);
        if (icon_button("##light", Icon::Light, ed.show_lighting, sz, accent, "Toggle lighting preview")) ed.show_lighting = !ed.show_lighting;
        ImGui::SameLine(0, 3);
        if (icon_button("##gizmos", Icon::Eye, ed.show_gizmos, sz, accent, "Toggle gizmos")) ed.show_gizmos = !ed.show_gizmos;
        ImGui::SameLine(0, 3);
        if (icon_button("##snap", Icon::Entity, ed.snap, sz, accent, "Snap to grid / angle (hold Ctrl to toggle)")) ed.snap = !ed.snap;
        ImGui::SameLine(0, 10);
        ImGui::SetNextItemWidth(120);
        float zoom_pct = ed.cam_zoom / 64.0f * 100.0f;
        if (ImGui::SliderFloat("##zoom", &zoom_pct, 5.0f, 800.0f, ed_text("Zoom %.0f%%"), ImGuiSliderFlags_Logarithmic))
            ed.cam_zoom = zoom_pct / 100.0f * 64.0f;
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void ed_draw_status_bar(float height) {
    ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y + vp->WorkSize.y - height));
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
    if (ImGui::Begin("##Status", nullptr, kBarFlags)) {
        if (ed.play != PlayState::Edit) {
            ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.5f, 1), ed.play == PlayState::Paused ? "PAUSED" : "PLAYING");
            ImGui::SameLine();
        }
        if (!ed.log.empty()) {
            const LogLine &l = ed.log.back();
            ImVec4 col = l.level == Z_LOG_ERROR ? ImVec4(1, 0.4f, 0.4f, 1) : l.level == Z_LOG_WARN ? ImVec4(1, 0.8f, 0.3f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
            ImGui::TextColored(col, "%s", l.text.c_str());
        }
        char right[96];
        snprintf(right, sizeof right, ed_text("%d entities   %d draw calls   %.0f FPS"), ed.scene.count - ed.scene.free_count, ed.scene_stats.draw_calls, ed.fps);
        ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(right).x - 12);
        ImGui::TextDisabled(ed_text("%s"), right);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void ed_handle_shortcuts() {
    ImGuiIO &io = ImGui::GetIO();
    if (!io.WantTextInput && io.KeyCtrl && io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        if (ed.play == PlayState::Edit) request_save_review();
        return;
    }
    if (io.AppFocusLost || io.WantTextInput || ImGui::GetDragDropPayload()) return;
    bool ctrl = io.KeyCtrl, shift = io.KeyShift;
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[0]), false)) {
        if (shift) { snprintf(g_save_as_buf, sizeof g_save_as_buf, "%s", ed.scene_path.c_str()); g_save_as_popup = true; }
        else ed_save_scene(ed.scene_path);
    }
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[1]), false)) { ed_stop(); ed_new_scene(); }
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[2]), false)) g_open_scene_popup = true;
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[3]), true)) { if (shift) ed_redo(); else ed_undo(); }
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[4]), true)) ed_redo();
    if (content_browser_owns_keyboard()) return;
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[5]), false)) ed_duplicate_selected();
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[6]), false)) ed_copy_selected();
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[7]), false)) ed_cut_selected();
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[8]), false)) ed_paste();
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[9]), false)) ed_select_all();
    if (ctrl && ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[10]), false)) { if (ed.play == PlayState::Edit) ed_play(); else ed_stop(); }
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) ed_delete_selected();
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_F2, false) && ed.selected) ed_begin_rename(ed.selected);
    if (!ctrl && !io.KeyAlt && !io.MouseDown[1]) {
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) ed.tool = Tool::Hand;
        if (ImGui::IsKeyPressed(ImGuiKey_W, false)) ed.tool = Tool::Move;
        if (ImGui::IsKeyPressed(ImGuiKey_E, false)) ed.tool = Tool::Rotate;
        if (ImGui::IsKeyPressed(ImGuiKey_R, false)) ed.tool = Tool::Scale;
        if (ImGui::IsKeyPressed(ImGuiKey_T, false)) ed.tool = Tool::Paint;
    }
}
