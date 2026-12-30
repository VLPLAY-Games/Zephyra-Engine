// Zephyra Editor - shared editor state and panel entry points.
#pragma once
bool ed_compile_open_graph();

#include <atomic>
#include <string>
#include <vector>
#include <cstring>
#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif

#include "imgui.h"
#include "zephyra/zephyra.h"
#include "editor_log_queue.h"
#include "zephyra/project.h"

enum class Tool { Hand, Move, Rotate, Scale, Paint };
enum class TileTool { Paint, Erase, Fill, Pick, Terrain };
enum class PlayState { Edit, Playing, Paused };

using LogLine = EditorLogLine;

struct Editor {
    ZWindow *window = nullptr;
    std::string exe_dir;
    std::string project_name = "Project", project_template = "sandbox";
    ZProjectSettings settings{};
    std::string settings_path;
    std::vector<ZEntity> multi;     // extra selected entities besides `selected` (valid while multi_for == selected)
    ZEntity multi_for = Z_NULL_ENTITY;
    ZScene clipboard{};             // copied entity trees
    ZInputSystem input_system{};
    ZInputMap actions{};            // Assets/input.zinput
    bool actions_dirty = false;
    bool settings_dirty = false, show_settings = false, focus_settings = false;
    int saves_view_slot = 1;
    bool run_after_build = false;
    bool show_editor_settings=false,show_build=false;
    bool relaunch = false;   // restart into the project hub

    // Document
    ZScene scene{};
    uint64_t edit_revision = 0;
    ZScene baseline{};            // scene state at the last undo commit
    std::vector<ZScene> undo, redo;
    bool edit_pending = false;    // an edit happened this frame; commit when idle
    bool dirty = false;
    std::string scene_path = "Assets/Scenes/Main.zscene";
    ZEntity selected = Z_NULL_ENTITY;

    // Play mode
    PlayState play = PlayState::Edit;
    ZScene play_backup{};
    double play_time = 0;

    // Scene view
    Tool tool = Tool::Move;
    float brush3_radius = 3.0f, brush3_strength = 2.0f;   // terrain sculpting (radius, units per second)
    bool show_nav = false;          // draw the baked navigation mesh of the selected volume
    bool view3d = false;            // scene view shows the scene in 3D (fly / orbit camera)
    struct { ZVec3 pos{6, 5, 9}; float yaw = 0.55f, pitch = -0.38f, focus = 11.0f; } cam3;
    ZVec2 cam_pos{0, 0};
    float cam_zoom = 64.0f;       // pixels per world unit
    int tile_selected = 0, terrain_selected = 0;
    TileTool tile_tool = TileTool::Paint;
    bool show_lighting = true;
    bool show_grid = true, show_gizmos = true, snap = false;
    bool surface_snap = false;
    int viewport_mode = 0, viewport_quality = 2;
    float snap_move = 0.25f, snap_rot = 15.0f, snap_scale = 0.1f;
    ZRenderTarget scene_rt{}, game_rt{};
    bool focus_game_tab = false, focus_scene_tab = false, focus_graph_tab = false;

    // Runtime (play mode)
    ZRuntime rt{};
    bool rt_active = false;
    bool step_requested = false;
    bool game_input_enabled = false;
    ZInput game_input{};
    int game_view_w = 0, game_view_h = 0;    // size of the Game view image (UI layout space)
    ZVec2 game_mouse{0, 0};
    bool game_mouse_down = false;
    float game_wheel = 0;

    // Visual script editor
    ZGraph graph{};
    bool graph_open = false, graph_dirty = false, show_graph = true;
    int graph_selected = -1;

    bool show_material = false;

    // Animation clip editor
    ZAnimClip clip{};
    ZAnimController ctrl{};
    bool show_profiler = false;
    bool ctrl_open = false, ctrl_dirty = false, show_ctrl = false, focus_ctrl = false;
    bool clip_open = false, clip_dirty = false, show_anim = true, focus_anim_tab = false;
    float clip_preview_time = 0;

    // Timeline editor
    ZTimeline *timeline = nullptr;                  // heap: it is large
    bool timeline_open = false, timeline_dirty = false, show_timeline = true, focus_timeline_tab = false;
    float tl_time = 0;
    bool tl_playing = false;
    int tl_track = -1, tl_key = -1;
    ZScene timeline_backup{};                       // scene as it was before previewing
    bool timeline_preview = false;
    std::vector<std::string> timeline_assets;

    // Build
    std::atomic<bool> build_running{false};
    std::vector<std::string> pending_logs;   // lines from the build thread, flushed on the UI thread

    // Panels
    bool show_scenes = false;
    bool show_hierarchy = true, show_inspector = true, show_scene = true, show_game = true,
         show_content = true, show_console = true, show_stats = false, show_demo = false;
    bool reset_layout = false;

    // Console
    std::vector<LogLine> log;
    int log_infos = 0, log_warns = 0, log_errors = 0;

    // Assets
    std::string content_dir = "Assets";
    std::vector<std::string> image_assets;   // every image under Assets/ (cached)
    std::vector<std::string> material_assets;
    std::vector<std::string> shader_graph_assets;
    std::vector<std::string> graph_assets;   // every .zgraph under Assets/
    std::vector<std::string> audio_assets;   // .wav / .ogg
    std::vector<std::string> anim_assets;    // .zanim
    std::vector<std::string> model_assets;   // .obj
    std::vector<std::string> ctrl_assets;    // .zctrl
    std::vector<std::string> prefab_assets;  // .zprefab
    std::vector<std::string> scene_assets;   // .zscene
    double assets_scanned_at = -100;

    // Frame info
    float dt = 0, fps = 0;
    ZRenderStats scene_stats{};
    bool want_quit = false;
};

extern Editor ed;

// editor.cpp - document operations
void ed_init();
void ed_shutdown();
void ed_mark_edited();                 // call whenever the scene was modified
void ed_commit_if_idle();              // end of frame: push undo snapshot when no widget is active
void ed_undo();
void ed_redo();
void ed_select(ZEntity e);
void ed_new_scene();
bool ed_open_scene(const std::string &path);
bool ed_save_scene(const std::string &path);
void ed_play();
void ed_stop();
void ed_pause_toggle();
ZEntity ed_create_empty(ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_sprite(const char *name, const char *texture, ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_mesh(const char *primitive, ZEntity parent = Z_NULL_ENTITY);   // "cube", "sphere", ... or a model path
ZEntity ed_create_light3d(ZLightType type, ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_terrain(ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_physics3d(const char *primitive, bool body, ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_particles3d(ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_camera3d(ZEntity parent = Z_NULL_ENTITY);
ZVec3   ed_cam3_forward();
void    ed_create_demo_3d(bool full);   // camera, sun and (full) a small showcase scene
void    panel_scene_view_3d();
ZEntity ed_create_camera(ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_audio_source(ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_light(ZLightType type, ZEntity parent = Z_NULL_ENTITY);
inline constexpr const char *ui_names[] = {"Panel", "Text", "Image", "Button", "Scroll View", "Slider", "Toggle", "Progress Bar", "Text Input"};
static_assert(IM_ARRAYSIZE(ui_names) == Z_UI_INPUT + 1);
ZEntity ed_create_ui(ZUIType type, ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_tilemap(ZEntity parent = Z_NULL_ENTITY);
ZEntity ed_create_particles(ZParticlePreset preset, ZEntity parent = Z_NULL_ENTITY);
// prefabs
bool    ed_create_prefab(ZEntity e);                                   // saves e as Assets/Prefabs/<name>.zprefab and links it
ZEntity ed_instantiate_prefab(const std::string &path, ZEntity parent, const ZVec2 *world_pos);
void    ed_apply_prefab(ZEntity root);                                 // write instance back + refresh other instances
ZEntity ed_revert_prefab(ZEntity root);                                // reload the instance from the prefab file
void    ed_unpack_prefab(ZEntity root);
ZEntity ed_create_animated_sprite(ZEntity parent = Z_NULL_ENTITY);
void ed_delete_selected();
void ed_duplicate_selected();
void ed_rescan_assets(bool force);
ZEntity ed_create_physics_box(const char *name, ZBodyType type);
// visual scripts
bool ed_open_graph(const std::string &path);
bool ed_save_graph();
bool ed_create_graph(const std::string &path);
// Personal settings and build backend
struct EditorPreferences {int language=0;int jobs=0;float ui_scale=1,fly_speed=8,console_scale=1;int autosave_seconds=120;bool dark=true;int shortcuts[11]={18,13,14,25,24,3,2,23,21,0,15};bool preview_grid=true;char library[512]="",build_cache[512]="",assimp[512]="";};
extern EditorPreferences editor_preferences;
const char *ed_text(const char *english);
const char *ed_label(const char *english);
bool ed_combo(const char*,int*,const char*,int height=-1);
bool ed_combo(const char*,int*,const char* const[],int,int height=-1);
void editor_preferences_load();
bool editor_preferences_save();
int editor_build_jobs();
void panel_editor_settings();
void editor_preferences_tick();
void panel_build();
void build_shutdown();
void build_cancel();
// build (build.cpp)
void ed_start_build(bool run);
bool ed_is_selected(ZEntity e);
std::vector<ZEntity> ed_selection();              // primary first
std::vector<ZEntity> ed_selection_roots();        // selection without entities whose ancestor is selected too
void ed_toggle_select(ZEntity e);
void ed_select_all();
void ed_copy_selected();
void ed_cut_selected();
void ed_paste();
// Visual script debugging: nodes that ran recently glow, breakpoints pause play mode.
bool ed_has_breakpoint(const std::string &graph, int node);
void ed_toggle_breakpoint(const std::string &graph, int node);
double ed_node_last_run(const std::string &graph, int node);   // seconds ago, large when never
void ed_debug_install(bool on);
void ed_load_actions();
bool ed_save_actions();
void ed_load_settings();
bool ed_save_settings();
std::string ed_game_exe_name();     // file name of the built game, from the product name
void panel_settings();
void ed_flush_build_logs();     // call from the UI thread
struct BuildOptions {std::string profile="Release",target="native";int jobs=0,renderer_mode=0;bool dependency_only=false,aot=false;};
extern BuildOptions build_options;
bool build_project(const std::string &start_scene_override, void (*log)(const char *line, void *user), void *user);
void ed_generate_default_assets();
void ed_tick(float dt);
void ed_update_game_input();
void ed_draw_menu_bar();
void ed_draw_toolbar(float height);
void ed_draw_status_bar(float height);
void ed_handle_shortcuts();

// panels
void panel_hierarchy();
void panel_inspector();
void panel_scene_view();
void panel_game_view();
void panel_content();
void panel_console();
void scene_stats_overlay(ImVec2 origin, bool three_d);
void panel_graph(bool embedded=false);
void actor_editor_open(const std::string&);
void actor_editor_panel();
void actor_editor_shutdown();
bool actor_editor_focused();
bool actor_editor_documents_clean();
void panel_animation();
void panel_controller();
void panel_profiler();
void panel_timeline();
bool ed_open_timeline(const std::string &path);
bool ed_save_timeline();
bool ed_create_timeline(const std::string &path);
void ed_timeline_preview_end();      // restores the scene that was captured when previewing began
bool ed_open_clip(const std::string &path);
bool ed_save_clip();
bool ed_create_clip(const std::string &path);
bool ed_open_ctrl(const std::string &path);
bool ed_save_ctrl();
bool ed_create_ctrl(const std::string &path);
void ed_begin_rename(ZEntity e);

// platform_imgui.cpp
void imgui_platform_init(ZWindow *w);
void imgui_platform_event(const ZEvent &e);
void imgui_platform_new_frame(ZWindow *w, float dt);
void imgui_platform_apply_cursor();

// theme.cpp
void apply_theme();
void load_fonts(const std::string &exe_dir);

// icons.cpp - vector icons drawn with ImDrawList (font independent)
enum class Icon { Light, Timeline, Brush, Particles, Tilemap, Prefab, UIElement, Audio, Animation, Graph, Body, Collider, Play, Pause, Step, Stop, Hand, Move, Rotate, Scale, Folder, File, Image, Scene, Plus, Eye, Camera, Sprite, Entity, Grid };
void apply_editor_icon(ZWindow *window, const std::string &dir);
void draw_icon(ImDrawList *dl, Icon icon, ImVec2 center, float size, ImU32 color);
bool icon_button(const char *id, Icon icon, bool active, ImVec2 size, ImU32 active_color = 0, const char *tooltip = nullptr);
Icon icon_for_path(const std::string &path, bool is_dir);

static inline ImTextureID tex_id(const ZTexture &t) { return (ImTextureID)(intptr_t)t.id; }
static inline ImVec2 to_im(ZVec2 v) { return ImVec2(v.x, v.y); }

void ed_draw_create_menu(ZEntity parent);

void panel_material();
void panel_material_shutdown();
bool ed_open_material(const std::string &path);

bool panel_material_dirty();
void panel_material_close_document();

void panel_scenes();
void editor_scenes_sync();
void editor_scenes_shutdown();

uint64_t editor_scenes_active();
void editor_scenes_activate(uint64_t id);

const ZScene *editor_scenes_view();

bool editor_scenes_documents_clean();
void editor_scenes_content_changed(const std::string &from, const std::string &to);

void panel_authoring();
void panel_authoring_show();
void panel_authoring_shutdown();
std::vector<unsigned char> panel_authoring_capture();
void panel_authoring_restore(const std::vector<unsigned char>&);

void panel_authoring_open(const std::string&);

void panel_authoring_smoke(int step);

void actor_editor_smoke(int step);
void console_smoke_input();
void console_smoke_frame();
void ed_flush_logs();
void ed_clear_logs();

void auxiliary_actor_opened();
void auxiliary_workspace_frame(float dt);
void auxiliary_workspace_shutdown();

bool actor_editor_has_documents();
