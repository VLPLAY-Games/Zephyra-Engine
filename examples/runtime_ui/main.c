/* Generates a standalone project in an empty working directory. Reuses the
 * preceding stage-2 AI/audio fixture and adds animation + multilingual UI. */
#define Z_AI_AUDIO_GENERATOR_ONLY
#include "../ai_audio/main.c"
#include "zephyra/gl.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../third_party/stb/stb_image_write.h"
static bool copy_asset(const char *source, const char *destination) {
    size_t bytes;
    char *data = z_read_file(source, &bytes);
    if (!data)
        return false;
    bool ok = z_write_file(destination, data, bytes);
    z_free(data);
    return ok;
}
static ZEntity widget(ZScene *s, const char *name, ZEntity parent, ZUIType type, const char *text) {
    ZEntity e = z_entity_create(s, name, parent);
    ZUI *v;
    z_entity_add_ui(z_entity_get(s, e), type);
    v = &z_entity_get(s, e)->ui;
    v->pivot = z_v2(0, 0);
    v->anchor = Z_ANCHOR_TOP_LEFT;
    v->size = z_v2(310, 44);
    v->flex_shrink = 1;
    v->font_size = 22;
    strcpy(v->font, "Assets/Fonts/Menu.zfont");
    snprintf(v->text, sizeof v->text, "%s", text);
    return e;
}
static void click_graph(ZScene *s, ZEntity e, const char *path, int kind, const char *text, float value) {
    ZGraph graph;
    z_graph_init(&graph, "Menu");
    int event = z_graph_add_node(&graph, ZN_ON_UI_CLICK, 0, 0);
    int action = z_graph_add_node(&graph, kind, 150, 0);
    ZGraphNode *n = z_graph_find_node(&graph, action);
    snprintf(n->text, sizeof n->text, "%s", text);
    n->defaults[1] = value;
    z_graph_connect(&graph, event, 0, action, 0);
    z_graph_save(&graph, path);
    z_graph_free(&graph);
    ZEntityData *d = z_entity_get(s, e);
    d->mask |= Z_COMP_SCRIPT;
    snprintf(d->script.graph, sizeof d->script.graph, "%s", path);
}
static bool build_project(ZScene *s) {
    if (!generate(s))
        return false;
    MKDIR("Assets/Fonts");
    MKDIR("Assets/Gameplay");
    const char *files[] = {"Roboto-Medium.ttf",
                           "NotoSansArabic-Regular.ttf",
                           "DroidSansFallbackFull.ttf",
                           "Menu.zfont",
                           "Droid-COPYRIGHT",
                           "Noto-COPYRIGHT",
                           "Apache-2.0.txt"};
    for (unsigned i = 0; i < Z_ARRAY_LEN(files); i++) {
        char src[1024], dest[256];
        snprintf(src, sizeof src, "%s/examples/runtime_ui/Assets/Fonts/%s", Z_UI_SOURCE, files[i]);
        snprintf(dest, sizeof dest, "Assets/Fonts/%s", files[i]);
        if (!copy_asset(src, dest))
            return false;
    }
    char src[1024];
    snprintf(src, sizeof src, "%s/examples/runtime_ui/Assets/Menu.zloc", Z_UI_SOURCE);
    if (!copy_asset(src, "Assets/Menu.zloc"))
        return false;
    const char *rigs[] = {"Character.gltf", "Locomotion.zanim3d"};
    for (int i = 0; i < 2; i++) {
        char dst[256];
        snprintf(src, sizeof src, "%s/examples/gameplay/%s", Z_UI_SOURCE, rigs[i]);
        snprintf(dst, sizeof dst, "Assets/Gameplay/%s", rigs[i]);
        if (!copy_asset(src, dst))
            return false;
    }
    ZEntityData *agent = z_entity_get(s, z_scene_find_name(s, "Agent 00"));
    snprintf(agent->mesh.mesh, sizeof agent->mesh.mesh, "Assets/Gameplay/Character.gltf");
    strcpy(agent->mesh.animator3d.controller, "Assets/Gameplay/Locomotion.zanim3d");
    agent->transform.scale = z_v2(1.3f, 1.3f);
    agent->transform.scale_z = 1.3f;
    ZEntity panel = widget(s, "Settings", 0, Z_UI_SCROLL, "");
    ZUI *p = &z_entity_get(s, panel)->ui;
    p->anchor = Z_ANCHOR_STRETCH;
    p->offset = z_v2(24, 24);
    p->layout = Z_LAYOUT_FLEX_ROW;
    p->flex_wrap = true;
    p->padding = z_v2(18, 18);
    p->spacing = 16;
    p->color = (ZColor){.025f, .04f, .07f, .88f};
    ZEntity left = widget(s, "Labels", panel, Z_UI_PANEL, "");
    ZUI *col = &z_entity_get(s, left)->ui;
    col->size = z_v2(420, 540);
    col->min_size.x = 260;
    col->flex_grow = 1;
    col->layout = Z_LAYOUT_FLEX_COLUMN;
    col->spacing = 12;
    col->color = (ZColor){0, 0, 0, 0};
    col->cross_align = 3;
    widget(s, "Title", left, Z_UI_TEXT, "#title");
    widget(s, "Multilingual", left, Z_UI_TEXT, "Привет · 世界 · مرحبا");
    widget(s, "Volume label", left, Z_UI_TEXT, "#volume");
    ZEntity volume = widget(s, "Volume", left, Z_UI_SLIDER, "");
    z_entity_get(s, volume)->ui.value = .5f;
    widget(s, "Name label", left, Z_UI_TEXT, "#name");
    widget(s, "Name", left, Z_UI_INPUT, "");
    ZEntity rebind = widget(s, "Rebind", left, Z_UI_BUTTON, "#rebind");
    (void)rebind;
    widget(s, "Wave", left, Z_UI_BUTTON, "#wave");
    widget(s, "Hint", left, Z_UI_TEXT, "#hint");
    ZEntity right = widget(s, "Languages", panel, Z_UI_PANEL, "");
    col = &z_entity_get(s, right)->ui;
    col->size = z_v2(300, 380);
    col->min_size.x = 240;
    col->layout = Z_LAYOUT_FLEX_COLUMN;
    col->cross_align = 3;
    col->spacing = 12;
    col->color = (ZColor){0, 0, 0, 0};
    widget(s, "Language label", right, Z_UI_TEXT, "#language");
    const char *langs[] = {"en", "ru", "ar", "zh"}, *names[] = {"English", "Русский", "العربية", "中文"};
    for (int i = 0; i < 4; i++) {
        ZEntity e = widget(s, names[i], right, Z_UI_BUTTON, names[i]);
        char path[256];
        snprintf(path, sizeof path, "Assets/Language-%s.zgraph", langs[i]);
        click_graph(s, e, path, ZN_SET_LANGUAGE, langs[i], 0);
    }
    ZEntity mute = widget(s, "Mute music", right, Z_UI_BUTTON, "Music 0%");
    click_graph(s, mute, "Assets/Mute.zgraph", ZN_SET_BUS_VOLUME, "Music", 0);
    ZEntity full = widget(s, "Restore music", right, Z_UI_BUTTON, "Music 100%");
    click_graph(s, full, "Assets/Restore.zgraph", ZN_SET_BUS_VOLUME, "Music", 1);
    ZInputMap map;
    z_input_map_init(&map, NULL);
    const char *action_names[] = {"UI.Up", "UI.Down", "UI.Left", "UI.Right", "UI.Submit", "UI.Cancel", "Wave"};
    const int pad_buttons[] = {Z_PAD_DPAD_UP, Z_PAD_DPAD_DOWN, Z_PAD_DPAD_LEFT, Z_PAD_DPAD_RIGHT,
                               Z_PAD_A,       Z_PAD_B,         Z_PAD_Y};
    for (int i = 0; i < 7; i++)
        z_input_action_bind(z_input_action_add(&map, action_names[i]), Z_BIND_PAD_BUTTON, pad_buttons[i]);
    const int keys[] = {Z_KEY_UP, Z_KEY_DOWN, Z_KEY_LEFT, Z_KEY_RIGHT, Z_KEY_ENTER, Z_KEY_ESCAPE, Z_KEY_SPACE};
    for (int i = 0; i < 7; i++)
        z_input_action_bind(z_input_action_find(&map, action_names[i]), Z_BIND_KEY, keys[i]);
    z_input_action_bind(z_input_action_find(&map, "Wave"), Z_BIND_KEY, Z_KEY_SPACE);
    z_input_defaults_capture(&map);
    bool input_saved = z_input_map_save(&map, "Assets/input.zinput");
    z_input_map_free(&map);
    if (!input_saved)
        return false;
    ZGraph volume_graph;
    z_graph_init(&volume_graph, "Music volume");
    int click = z_graph_add_node(&volume_graph, ZN_ON_UI_CLICK, 0, 0);
    int get = z_graph_add_node(&volume_graph, ZN_GET_UI_VALUE, 0, 100),
        set = z_graph_add_node(&volume_graph, ZN_SET_BUS_VOLUME, 200, 0);
    strcpy(z_graph_find_node(&volume_graph, get)->text, "Volume");
    strcpy(z_graph_find_node(&volume_graph, set)->text, "Music");
    z_graph_connect(&volume_graph, click, 0, set, 0);
    z_graph_connect(&volume_graph, get, 0, set, 1);
    z_graph_save(&volume_graph, "Assets/Volume.zgraph");
    z_graph_free(&volume_graph);
    ZEntityData *volume_data = z_entity_get(s, volume);
    volume_data->mask |= Z_COMP_SCRIPT;
    strcpy(volume_data->script.graph, "Assets/Volume.zgraph");
    /* Custom C host callbacks belong to the standalone example, not generated visual scripts. */
    z_entity_get(s, rebind)->ui.interactable = false;
    z_entity_get(s, z_scene_find_name(s, "Wave"))->ui.interactable = false;
    ZProjectSettings project;
    z_project_settings_default(&project);
    strcpy(project.name, "Runtime UI");
    strcpy(project.product, "Runtime UI");
    strcpy(project.start_scene, "Assets/Main.zscene");
    strcpy(project.localization, "Assets/Menu.zloc");
    strcpy(project.language, "ru");
    project.width = 1280;
    project.height = 720;
    project.pack_assets = true;
    remove("AI-Audio.zproject");
    return z_project_settings_save(&project, "Runtime-UI.zproject") && z_scene_save(s, "Assets/Main.zscene");
}
static bool remap_requested, wave_requested;
static void remap(ZGraphCtx *ctx) {
    (void)ctx;
    remap_requested = true;
}
static void wave(ZGraphCtx *ctx) {
    (void)ctx;
    wave_requested = true;
}
int main(int argc, char **argv) {
    ZScene scene;
    if (!build_project(&scene))
        return 1;
    if (argc > 1 && !strcmp(argv[1], "--generate")) {
        z_scene_free(&scene);
        return 0;
    }
    int frames = argc > 1 ? atoi(argv[1]) : 0;
    int view_w = argc > 3 ? atoi(argv[3]) : 1280, view_h = argc > 4 ? atoi(argv[4]) : 720;
    ZWindow *window = z_window_create("Zephyra runtime UI", view_w, view_h);
    if (!window)
        return 77;
    if (!z_renderer_init())
        return 1;
    z_window_set_vsync(window, true);
    z_audio_init();
    z_loc_load("Assets/Menu.zloc");
    z_loc_set_language(argc > 2 ? argv[2] : "ru");
    ZInputSystem devices;
    bool pads = z_input_system_init(&devices, NULL);
    ZInputMap actions;
    z_input_map_init(&actions, z_window_input(window));
    if (pads)
        z_input_map_attach(&actions, &devices, 0);
    const char *names[] = {"UI.Up", "UI.Down", "UI.Left", "UI.Right", "UI.Submit", "UI.Cancel", "Wave"};
    int buttons[] = {Z_PAD_DPAD_UP, Z_PAD_DPAD_DOWN, Z_PAD_DPAD_LEFT, Z_PAD_DPAD_RIGHT, Z_PAD_A, Z_PAD_B, Z_PAD_Y};
    for (int i = 0; i < 7; i++)
        z_input_action_bind(z_input_action_add(&actions, names[i]), Z_BIND_PAD_BUTTON, buttons[i]);
    z_input_map_load(&actions, "Assets/input.zinput");
    z_input_action_bind(z_input_action_find(&actions, "Wave"), Z_BIND_KEY, Z_KEY_SPACE);
    z_input_defaults_capture(&actions);
    z_input_overrides_load(&actions, "Bindings.override");
    ZScriptVTable rebind_script = {.path = "sample:rebind", .on_ui_click = remap},
                  wave_script = {.path = "sample:wave", .on_ui_click = wave};
    z_script_register(&rebind_script);
    z_script_register(&wave_script);
    ZEntityData *button = z_entity_get(&scene, z_scene_find_name(&scene, "Rebind"));
    button->ui.interactable = true;
    button->mask |= Z_COMP_SCRIPT;
    strcpy(button->script.graph, "sample:rebind");
    button = z_entity_get(&scene, z_scene_find_name(&scene, "Wave"));
    button->ui.interactable = true;
    button->mask |= Z_COMP_SCRIPT;
    strcpy(button->script.graph, "sample:wave");
    ZRuntime rt;
    z_runtime_init(&rt, &scene, z_window_input(window));
    rt.actions = &actions;
    ZEntity volume = z_scene_find_name(&scene, "Volume");
    ZUIProperty gain = z_ui_property_create(rt.ui, (ZUIValue){.type = Z_UI_NUMBER, .number = .5});
    z_ui_bind(rt.ui, volume, Z_UI_BIND_VALUE, gain, true);
    double previous = z_time_now(), ui_ms = 0;
    double previous_gain = -1;
    int frame = 0;
    bool running = true;
    double loop_start = z_time_now();
    ZEntity actor = z_scene_find_name(&scene, "Agent 00");
    while (running && (!frames || frame < frames)) {
        double now = z_time_now();
        float dt = z_clamp((float)(now - previous), 0, .05f);
        previous = now;
        z_window_new_frame(window);
        ZEvent e;
        while (z_window_poll(window, &e))
            if (e.type == Z_EVENT_CLOSE)
                running = false;
        if (pads)
            z_input_system_update(&devices);
        z_input_map_update(&actions);
        if (remap_requested) {
            z_input_rebind_begin(&actions, "Wave", 0);
            remap_requested = false;
        }
        if (actions.rebind.status == Z_REBIND_CONFLICT)
            z_input_rebind_accept(&actions, true);
        if (actions.rebind.status == Z_REBIND_DONE) {
            z_input_overrides_save(&actions, "Bindings.override");
            actions.rebind.status = Z_REBIND_IDLE;
        }
        int w, h;
        z_window_size(window, &w, &h);
        rt.view_w = w;
        rt.view_h = h;
        const ZInput *input = z_window_input(window);
        rt.mouse = z_v2(input->mouse_x, input->mouse_y);
        rt.mouse_down = input->mouse_down[Z_MOUSE_LEFT];
        rt.mouse_wheel = input->scroll_y;
        double start = z_time_now();
        z_runtime_update(&rt, dt);
        ui_ms += (z_time_now() - start) * 1000;
        ZUIValue value;
        if (z_ui_property_get(rt.ui, gain, &value)) {
            if (value.number != previous_gain)
                z_audio_set_bus_volume(Z_BUS_MUSIC, (float)value.number);
            else {
                float bus = z_audio_bus_volume(Z_BUS_MUSIC);
                if (fabs(bus - value.number) > .001) {
                    value.number = bus;
                    z_ui_property_set(rt.ui, gain, value);
                }
            }
            previous_gain = value.number;
        }
        if (wave_requested || z_input_action_find(&actions, "Wave")->pressed) {
            z_anim3d_set_parameter(&scene, actor, "Wave", 1);
            wave_requested = false;
        }
        z_rt_bind(NULL, w, h);
        z_scene_render_3d(&scene, z_scene_primary_camera(&scene), w, h);
        z_ui_render(&scene, w, h);
        if (frames && frame == frames - 1 && getenv("ZEPHYRA_UI_SCREENSHOT")) {
            unsigned char *pixels = z_alloc((size_t)w * h * 4);
            glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
            stbi_flip_vertically_on_write(1);
            stbi_write_png(getenv("ZEPHYRA_UI_SCREENSHOT"), w, h, 4, pixels, w * 4);
            z_free(pixels);
        }
        z_window_swap(window);
        frame++;
    }
    printf("Runtime update (AI/animation/UI): %.3f ms; font CPU cache %zu bytes; layout evaluations %zu\n",
           frame ? ui_ms / frame : 0, z_font_cache_bytes(), z_ui_layout_evaluations());
    printf("Mean frame incl. rendering/swap: %.3f ms; sizeof ZUI %zu bytes\n",
           frame ? (z_time_now() - loop_start) * 1000 / frame : 0, sizeof(ZUI));
    z_runtime_free(&rt);
    z_input_map_free(&actions);
    z_input_system_free(&devices);
    z_scene_free(&scene);
    z_audio_shutdown();
    z_font_cache_clear();
    z_render3d_shutdown();
    z_mesh_cache_clear();
    z_renderer_shutdown();
    z_window_destroy(window);
    return 0;
}
