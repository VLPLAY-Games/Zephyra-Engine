// Editor document model: undo/redo, play mode, scene operations, menus, toolbar.
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "editor.h"

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

Editor ed;

static const size_t kMaxUndo = 100;
static bool g_open_scene_popup, g_save_as_popup, g_about_popup;
static char g_save_as_buf[256];

static void free_stack(std::vector<ZScene> &v) {
    for (auto &s : v) z_scene_free(&s);
    v.clear();
}

static void reset_history() {
    free_stack(ed.undo);
    free_stack(ed.redo);
    z_scene_copy(&ed.baseline, &ed.scene);
    ed.edit_pending = false;
}

static void on_log(ZLogLevel level, const char *msg, void *) {
    ed.log.push_back({level, msg, z_time_now()});
    if (ed.log.size() > 2000) ed.log.erase(ed.log.begin(), ed.log.begin() + 500);
    if (level == Z_LOG_INFO || level == Z_LOG_TRACE) ed.log_infos++;
    else if (level == Z_LOG_WARN) ed.log_warns++;
    else ed.log_errors++;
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
    z_graph_connect(&g, br, 0, snd, 0);
    z_graph_connect(&g, snd, 0, kill, 0);
    z_graph_save(&g, path);
    z_graph_free(&g);
}

void ed_init() {
    z_log_set_callback(on_log, nullptr);
    z_audio_init();
    z_scene_init(&ed.scene, "Main");
    z_scene_init(&ed.baseline, "Main");
    z_scene_init(&ed.play_backup, "Backup");
    std::error_code ec;
    fs::create_directories("Assets/Scenes", ec);
    fs::create_directories("Assets/Sprites", ec);
    fs::create_directories("Assets/Scripts", ec);
    fs::create_directories("Assets/Audio", ec);
    fs::create_directories("Assets/Animations", ec);
    if (ed.project_template == "sandbox") { generate_player_graph("Assets/Scripts/PlayerController.zgraph"); generate_coin_graph("Assets/Scripts/CoinPickup.zgraph"); }
    ed_generate_default_assets();
    if (z_file_exists(ed.scene_path.c_str())) {
        ed_open_scene(ed.scene_path);
    } else {
        ed_new_scene();
        ed.scene_path = "Assets/Scenes/Main.zscene";
        snprintf(ed.scene.name, sizeof ed.scene.name, "Main");
        // Demo content so the first launch is not an empty void.
        z_entity_get(&ed.scene, z_scene_primary_camera(&ed.scene))->camera.clear_color = {0.10f, 0.12f, 0.17f, 1};
        if (ed.project_template == "sandbox") {
        ZEntity bg = ed_create_sprite("Background", "Assets/Sprites/checker.png");
        auto *b = z_entity_get(&ed.scene, bg);
        b->transform.scale = {18, 10}; b->sprite.color = {0.16f, 0.2f, 0.28f, 1}; b->sprite.layer = -10;
        ZEntity ground = ed_create_sprite("Ground", "Assets/Sprites/square.png");
        auto *g = z_entity_get(&ed.scene, ground);
        g->transform.position = {0, -3.5f}; g->transform.scale = {14, 1.2f}; g->sprite.color = {0.32f, 0.5f, 0.28f, 1};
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
        };
        phys(ground, Z_BODY_STATIC, false);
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
        for (int i = 0; i < 3; i++) {
            ZEntity coin = ed_create_animated_sprite();
            auto *cd = z_entity_get(&ed.scene, coin);
            snprintf(cd->name, sizeof cd->name, "Coin %d", i + 1);
            snprintf(cd->animator.clip, sizeof cd->animator.clip, "Assets/Animations/CoinSpin.zanim");
            cd->transform.position = {-1.0f + i * 1.8f, -1.6f};
            cd->transform.scale = {0.7f, 0.7f};
            cd->sprite.layer = 4;
            z_entity_add_collider(cd);
            cd->collider.shape = Z_SHAPE_CIRCLE; cd->collider.radius = 0.5f; cd->collider.is_trigger = true;
            cd->mask |= Z_COMP_SCRIPT;
            snprintf(cd->script.graph, sizeof cd->script.graph, "Assets/Scripts/CoinPickup.zgraph");
        }
        for (int side = -1; side <= 1; side += 2) {
            ZEntity wall = ed_create_sprite("Wall", "Assets/Sprites/square.png");
            auto *wd = z_entity_get(&ed.scene, wall);
            wd->transform.position = {side * 7.5f, 0}; wd->transform.scale = {1, 10};
            wd->sprite.color = {0.2f, 0.25f, 0.35f, 1};
            phys(wall, Z_BODY_STATIC, false);
        }
        }
        z_scene_save(&ed.scene, ed.scene_path.c_str());
    }
    reset_history();
    ed.dirty = false;
    ed_rescan_assets(true);
    Z_INFO("Zephyra Editor %s ready - project: %s", ZEPHYRA_VERSION_STRING, fs::current_path().string().c_str());
}

void ed_shutdown() {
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
    if (ed.play != PlayState::Edit) return;  // play-mode changes are discarded on stop
    ed.edit_pending = true;
}

void ed_commit_if_idle() {
    if (!ed.edit_pending || ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0)) return;
    ZScene snap{};
    z_scene_copy(&snap, &ed.baseline);
    ed.undo.push_back(snap);
    if (ed.undo.size() > kMaxUndo) { z_scene_free(&ed.undo.front()); ed.undo.erase(ed.undo.begin()); }
    free_stack(ed.redo);
    z_scene_copy(&ed.baseline, &ed.scene);
    ed.edit_pending = false;
    ed.dirty = true;
}

void ed_undo() {
    if (ed.undo.empty() || ed.play != PlayState::Edit) return;
    ZScene cur{};
    z_scene_copy(&cur, &ed.scene);
    ed.redo.push_back(cur);
    z_scene_free(&ed.scene);
    ed.scene = ed.undo.back();
    ed.undo.pop_back();
    z_scene_copy(&ed.baseline, &ed.scene);
    ed.edit_pending = false;
    ed.dirty = true;
}

void ed_redo() {
    if (ed.redo.empty() || ed.play != PlayState::Edit) return;
    ZScene cur{};
    z_scene_copy(&cur, &ed.scene);
    ed.undo.push_back(cur);
    z_scene_free(&ed.scene);
    ed.scene = ed.redo.back();
    ed.redo.pop_back();
    z_scene_copy(&ed.baseline, &ed.scene);
    ed.edit_pending = false;
    ed.dirty = true;
}

/* ------------------------------------------------------------- scene ops */

void ed_select(ZEntity e) { ed.selected = z_entity_valid(&ed.scene, e) ? e : Z_NULL_ENTITY; }

ZEntity ed_create_camera(ZEntity parent) {
    bool first = !z_scene_primary_camera(&ed.scene);
    ZEntity e = z_entity_create(&ed.scene, "Camera", parent);
    auto *d = z_entity_get(&ed.scene, e);
    d->mask |= Z_COMP_CAMERA;
    d->camera = {5.0f, {0.1f, 0.1f, 0.12f, 1}, first};
    if (d->camera.primary) snprintf(d->name, sizeof d->name, "Main Camera");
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
    ed.scene_path = path;
    ed.selected = Z_NULL_ENTITY;
    reset_history();
    ed.dirty = false;
    Z_INFO("Opened scene %s (%d entities)", path.c_str(), ed.scene.count - ed.scene.free_count);
    return true;
}

bool ed_save_scene(const std::string &path) {
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    if (!z_scene_save(&ed.scene, path.c_str())) return false;
    ed.scene_path = path;
    snprintf(ed.scene.name, sizeof ed.scene.name, "%s", fs::path(path).stem().string().c_str());
    ed.dirty = false;
    Z_INFO("Saved scene %s", path.c_str());
    return true;
}

void ed_delete_selected() {
    if (!z_entity_valid(&ed.scene, ed.selected)) return;
    z_entity_destroy(&ed.scene, ed.selected);
    ed.selected = Z_NULL_ENTITY;
    ed_mark_edited();
}

void ed_duplicate_selected() {
    if (!z_entity_valid(&ed.scene, ed.selected)) return;
    ed.selected = z_entity_duplicate(&ed.scene, ed.selected);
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
    if (ed.graph_open && ed.graph_dirty) ed_save_graph();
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
    if (ed.clip_open && ed.clip_dirty) ed_save_clip();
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

/* -------------------------------------------------------------- play mode */

void ed_play() {
    if (ed.play != PlayState::Edit) return;
    ed_commit_if_idle();
    if (ed.graph_open && ed.graph_dirty) ed_save_graph();
    if (ed.clip_open && ed.clip_dirty) ed_save_clip();
    z_script_cache_clear();   // re-read graphs from disk so the latest edits run
    z_anim_cache_clear();
    z_scene_copy(&ed.play_backup, &ed.scene);
    z_runtime_init(&ed.rt, &ed.scene, &ed.game_input);
    ed.rt_active = true;
    ed.play = PlayState::Playing;
    ed.play_time = 0;
    ed.focus_game_tab = true;
    Z_INFO("Entered play mode");
}

void ed_stop() {
    if (ed.play == PlayState::Edit) return;
    if (ed.rt_active) { z_runtime_free(&ed.rt); ed.rt_active = false; }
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

void ed_tick(float dt) {
    if (!z_entity_valid(&ed.scene, ed.selected)) ed.selected = Z_NULL_ENTITY;
    ed_flush_build_logs();
    bool run = ed.play == PlayState::Playing || (ed.play == PlayState::Paused && ed.step_requested);
    if (run && ed.rt_active) {
        float step = ed.step_requested ? 1.0f / 60.0f : (dt > 0.1f ? 0.1f : dt);
        z_runtime_update(&ed.rt, step);
        ed.play_time += step;
        // an entity destroyed by a script must not stay selected
        if (!z_entity_valid(&ed.scene, ed.selected)) ed.selected = Z_NULL_ENTITY;
    }
    ed.step_requested = false;
    // clear edges after scripts consumed them
    memset(ed.game_input.key_pressed, 0, sizeof ed.game_input.key_pressed);
}

/* ----------------------------------------------------------------- assets */

void ed_rescan_assets(bool force) {
    double now = z_time_now();
    if (!force && now - ed.assets_scanned_at < 2.0) return;
    ed.assets_scanned_at = now;
    ed.image_assets.clear();
    ed.graph_assets.clear();
    ed.audio_assets.clear();
    ed.anim_assets.clear();
    std::error_code ec;
    for (fs::recursive_directory_iterator it("Assets", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        std::string p = it->path().generic_string();
        Icon ic = icon_for_path(p, false);
        if (ic == Icon::Image) ed.image_assets.push_back(p);
        else if (ic == Icon::Graph) ed.graph_assets.push_back(p);
        else if (ic == Icon::Audio) ed.audio_assets.push_back(p);
        else if (ic == Icon::Animation) ed.anim_assets.push_back(p);
    }
    std::sort(ed.image_assets.begin(), ed.image_assets.end());
    std::sort(ed.graph_assets.begin(), ed.graph_assets.end());
    std::sort(ed.audio_assets.begin(), ed.audio_assets.end());
    std::sort(ed.anim_assets.begin(), ed.anim_assets.end());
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

void ed_generate_default_assets() {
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
    if (ImGui::MenuItem("Empty Entity")) { ed.selected = ed_create_empty(parent); ed_mark_edited(); }
    if (ImGui::MenuItem("Sprite")) { ed.selected = ed_create_sprite("Sprite", "Assets/Sprites/square.png", parent); ed_mark_edited(); }
    if (ImGui::MenuItem("Circle")) { ed.selected = ed_create_sprite("Circle", "Assets/Sprites/circle.png", parent); ed_mark_edited(); }
    if (ImGui::MenuItem("Camera")) { ed.selected = ed_create_camera(parent); ed_mark_edited(); }
    if (ImGui::MenuItem("Animated Sprite")) { ed.selected = ed_create_animated_sprite(parent); ed_mark_edited(); }
    if (ImGui::MenuItem("Audio Source")) { ed.selected = ed_create_audio_source(parent); ed_mark_edited(); }
    ImGui::Separator();
    if (ImGui::MenuItem("Box Body (dynamic)")) { ed.selected = ed_create_physics_box("Box Body", Z_BODY_DYNAMIC); ed_mark_edited(); }
    if (ImGui::MenuItem("Circle Body (dynamic)")) { ed.selected = ed_create_physics_box("Circle Body", Z_BODY_DYNAMIC); ed_mark_edited(); }
    if (ImGui::MenuItem("Static Box")) { ed.selected = ed_create_physics_box("Static Box", Z_BODY_STATIC); ed_mark_edited(); }
}

void ed_draw_create_menu(ZEntity parent) { create_menu_items(parent); }

void ed_draw_menu_bar() {
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("New Scene", "Ctrl+N")) { ed_stop(); ed_new_scene(); }
            if (ImGui::MenuItem("Open Scene...", "Ctrl+O")) g_open_scene_popup = true;
            ImGui::Separator();
            if (ImGui::MenuItem("Save", "Ctrl+S")) ed_save_scene(ed.scene_path);
            if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S")) {
                snprintf(g_save_as_buf, sizeof g_save_as_buf, "%s", ed.scene_path.c_str());
                g_save_as_popup = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Switch Project...")) {
                if (ed.dirty) ed_save_scene(ed.scene_path);
                ed_stop();
                ed.relaunch = true;
                ed.want_quit = true;
            }
            if (ImGui::MenuItem("Exit", "Alt+F4")) ed.want_quit = true;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit")) {
            if (ImGui::MenuItem("Undo", "Ctrl+Z", false, !ed.undo.empty())) ed_undo();
            if (ImGui::MenuItem("Redo", "Ctrl+Y", false, !ed.redo.empty())) ed_redo();
            ImGui::Separator();
            bool has = z_entity_valid(&ed.scene, ed.selected);
            if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, has)) ed_duplicate_selected();
            if (ImGui::MenuItem("Delete", "Del", false, has)) ed_delete_selected();
            if (ImGui::MenuItem("Rename", "F2", false, has)) ed_begin_rename(ed.selected);
            ImGui::Separator();
            if (ImGui::MenuItem("Deselect All")) ed.selected = Z_NULL_ENTITY;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Entity")) {
            create_menu_items(Z_NULL_ENTITY);
            ImGui::Separator();
            bool has = z_entity_valid(&ed.scene, ed.selected);
            if (ImGui::BeginMenu("Create Child", has)) { create_menu_items(ed.selected); ImGui::EndMenu(); }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Build")) {
            if (ImGui::MenuItem("Build Game (generate C + compile)", nullptr, false, !ed.build_running)) ed_start_build();
            ImGui::TextDisabled("Output: Build/game");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Window")) {
            ImGui::MenuItem("Hierarchy", nullptr, &ed.show_hierarchy);
            ImGui::MenuItem("Inspector", nullptr, &ed.show_inspector);
            ImGui::MenuItem("Scene", nullptr, &ed.show_scene);
            ImGui::MenuItem("Game", nullptr, &ed.show_game);
            ImGui::MenuItem("Content Browser", nullptr, &ed.show_content);
            ImGui::MenuItem("Console", nullptr, &ed.show_console);
            ImGui::MenuItem("Visual Script", nullptr, &ed.show_graph);
            ImGui::MenuItem("Animation Clip", nullptr, &ed.show_anim);
            ImGui::MenuItem("Statistics", nullptr, &ed.show_stats);
            ImGui::Separator();
            if (ImGui::MenuItem("Reset Layout")) ed.reset_layout = true;
            ImGui::MenuItem("ImGui Demo", nullptr, &ed.show_demo);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Help")) {
            if (ImGui::MenuItem("About Zephyra")) g_about_popup = true;
            ImGui::EndMenu();
        }
        // centered scene title
        std::string title = ed.scene.name;
        if (ed.dirty) title += " *";
        float w = ImGui::CalcTextSize(title.c_str()).x;
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - w) * 0.5f);
        ImGui::TextDisabled("%s", title.c_str());
        ImGui::EndMainMenuBar();
    }

    if (g_open_scene_popup) { ImGui::OpenPopup("Open Scene"); g_open_scene_popup = false; }
    if (g_save_as_popup) { ImGui::OpenPopup("Save Scene As"); g_save_as_popup = false; }
    if (g_about_popup) { ImGui::OpenPopup("About Zephyra"); g_about_popup = false; }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(420, 320), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Open Scene", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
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
        if (!any) ImGui::TextDisabled("No scenes found in Assets/");
        ImGui::EndChild();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Save Scene As", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::SetNextItemWidth(360);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        bool enter = ImGui::InputText("##path", g_save_as_buf, sizeof g_save_as_buf, ImGuiInputTextFlags_EnterReturnsTrue);
        if ((ImGui::Button("Save") || enter) && g_save_as_buf[0]) {
            std::string p = g_save_as_buf;
            if (fs::path(p).extension() != ".zscene") p += ".zscene";
            ed_save_scene(p);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("About Zephyra", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Text("Zephyra Engine %s", ZEPHYRA_VERSION_STRING);
        ImGui::TextDisabled("2D game engine - C11 core, OpenGL 3.3, ImGui editor");
        ImGui::Spacing();
        if (ImGui::Button("Close", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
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
            {Tool::Rotate, Icon::Rotate, "Rotate (E)"}, {Tool::Scale, Icon::Scale, "Scale (R)"}};
        for (auto &t : tools) {
            ImGui::PushID((int)t.t);
            if (icon_button("##tool", t.i, ed.tool == t.t, sz, accent, t.tip)) ed.tool = t.t;
            ImGui::PopID();
            ImGui::SameLine(0, 3);
        }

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

        // Right-aligned view toggles.
        float right_w = 3 * 30 + 2 * 3 + 130;
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - right_w - 10);
        if (icon_button("##grid", Icon::Grid, ed.show_grid, sz, accent, "Toggle grid")) ed.show_grid = !ed.show_grid;
        ImGui::SameLine(0, 3);
        if (icon_button("##gizmos", Icon::Eye, ed.show_gizmos, sz, accent, "Toggle gizmos")) ed.show_gizmos = !ed.show_gizmos;
        ImGui::SameLine(0, 3);
        if (icon_button("##snap", Icon::Entity, ed.snap, sz, accent, "Snap to grid / angle (hold Ctrl to toggle)")) ed.snap = !ed.snap;
        ImGui::SameLine(0, 10);
        ImGui::SetNextItemWidth(120);
        float zoom_pct = ed.cam_zoom / 64.0f * 100.0f;
        if (ImGui::SliderFloat("##zoom", &zoom_pct, 5.0f, 800.0f, "Zoom %.0f%%", ImGuiSliderFlags_Logarithmic))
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
        snprintf(right, sizeof right, "%d entities   %d draw calls   %.0f FPS", ed.scene.count - ed.scene.free_count, ed.scene_stats.draw_calls, ed.fps);
        ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(right).x - 12);
        ImGui::TextDisabled("%s", right);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void ed_handle_shortcuts() {
    ImGuiIO &io = ImGui::GetIO();
    if (io.WantTextInput) return;
    bool ctrl = io.KeyCtrl, shift = io.KeyShift;
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        if (shift) { snprintf(g_save_as_buf, sizeof g_save_as_buf, "%s", ed.scene_path.c_str()); g_save_as_popup = true; }
        else ed_save_scene(ed.scene_path);
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_N, false)) { ed_stop(); ed_new_scene(); }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_O, false)) g_open_scene_popup = true;
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z, true)) { if (shift) ed_redo(); else ed_undo(); }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y, true)) ed_redo();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) ed_duplicate_selected();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_P, false)) { if (ed.play == PlayState::Edit) ed_play(); else ed_stop(); }
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) ed_delete_selected();
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_F2, false) && ed.selected) ed_begin_rename(ed.selected);
    if (!ctrl && !io.KeyAlt && !io.MouseDown[1]) {
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) ed.tool = Tool::Hand;
        if (ImGui::IsKeyPressed(ImGuiKey_W, false)) ed.tool = Tool::Move;
        if (ImGui::IsKeyPressed(ImGuiKey_E, false)) ed.tool = Tool::Rotate;
        if (ImGui::IsKeyPressed(ImGuiKey_R, false)) ed.tool = Tool::Scale;
    }
}
