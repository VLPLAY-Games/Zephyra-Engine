/* Generates a normal, editable/exportable desktop+VR project in an empty folder.
 * Geometry, procedural UI click effect and graphs are original. */
#include "zephyra/zephyra.h"
#include "zephyra/xr_app.h"
#include <filesystem>
#include <cstdio>
#include <cstdlib>
namespace fs = std::filesystem;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            fprintf(stderr, "Failed %d: %s\n", __LINE__, #x);                                                          \
            return false;                                                                                              \
        }                                                                                                              \
    } while (0)
static void script(ZEntityData *d, const char *path) {
    d->mask |= Z_COMP_SCRIPT;
    snprintf(d->script.graph, sizeof d->script.graph, "%s", path);
}
static bool graph_save(ZGraph *g, const char *path) {
    char error[512];
    char *source = z_graph_compile(g, "xr_demo", nullptr, error, sizeof error);
    if (!source) {
        fprintf(stderr, "%s\n", error);
        return false;
    }
    z_free(source);
    return z_graph_save(g, path);
}
static void text(ZGraph *g, int node, const char *name) {
    snprintf(z_graph_find_node(g, node)->text, sizeof ZGraphNode::text, "%s", name);
}
static bool desktop_graph() {
    ZGraph g;
    z_graph_init(&g, "Desktop camera");
    int update = z_graph_add_node(&g, ZN_ON_UPDATE, 0, 0), translate = z_graph_add_node(&g, ZN_TRANSLATE3, 600, 0),
        rotate = z_graph_add_node(&g, ZN_ROTATE3, 900, 0), dt = z_graph_add_node(&g, ZN_DELTA_TIME, 0, 200);
    CHECK(z_graph_connect(&g, update, 0, translate, 0) && z_graph_connect(&g, translate, 0, rotate, 0));
    int keys[][2] = {{Z_KEY_A, Z_KEY_D}, {Z_KEY_W, Z_KEY_S}, {Z_KEY_RIGHT, Z_KEY_LEFT}};
    for (int i = 0; i < 3; i++) {
        int axis = z_graph_add_node(&g, ZN_KEY_AXIS, 0, 300 + i * 100),
            scale = z_graph_add_node(&g, ZN_MUL, 200, 200 + i * 100),
            speed = z_graph_add_node(&g, ZN_MUL, 400, 200 + i * 100);
        auto *n = z_graph_find_node(&g, axis);
        n->ivalue = keys[i][0];
        n->ivalue2 = keys[i][1];
        z_graph_find_node(&g, speed)->defaults[1] = i == 2 ? 60 : 2;
        CHECK(z_graph_connect(&g, axis, 0, scale, 0) && z_graph_connect(&g, dt, 0, scale, 1) &&
              z_graph_connect(&g, scale, 0, speed, 0) &&
              z_graph_connect(&g, speed, 0, i == 2 ? rotate : translate,
                              i == 0   ? 1
                              : i == 1 ? 3
                                       : 2));
    }
    bool ok = graph_save(&g, "Assets/Desktop.zgraph");
    z_graph_free(&g);
    return ok;
}
static bool volume_graph() {
    ZGraph g;
    z_graph_init(&g, "Persistent volume");
    int start = z_graph_add_node(&g, ZN_ON_START, 0, 0), get = z_graph_add_node(&g, ZN_GET_SAVED, 0, 200),
        ui = z_graph_add_node(&g, ZN_SET_UI_VALUE, 200, 0), set = z_graph_add_node(&g, ZN_SET_VOLUME, 400, 0);
    text(&g, get, "xr.volume");
    z_graph_find_node(&g, get)->defaults[0] = .7f;
    text(&g, ui, "Volume");
    CHECK(z_graph_connect(&g, start, 0, ui, 0) && z_graph_connect(&g, ui, 0, set, 0) &&
          z_graph_connect(&g, get, 0, ui, 1) && z_graph_connect(&g, get, 0, set, 1));
    int click = z_graph_add_node(&g, ZN_ON_UI_CLICK, 0, 400), value = z_graph_add_node(&g, ZN_GET_UI_VALUE, 0, 600),
        save = z_graph_add_node(&g, ZN_SET_SAVED, 200, 400), flush = z_graph_add_node(&g, ZN_SAVE_TO_DISK, 400, 400),
        volume = z_graph_add_node(&g, ZN_SET_VOLUME, 600, 400);
    text(&g, value, "Volume");
    text(&g, save, "xr.volume");
    CHECK(z_graph_connect(&g, click, 0, save, 0) && z_graph_connect(&g, save, 0, flush, 0) &&
          z_graph_connect(&g, flush, 0, volume, 0) && z_graph_connect(&g, value, 0, save, 1) &&
          z_graph_connect(&g, value, 0, volume, 1));
    bool ok = graph_save(&g, "Assets/Volume.zgraph");
    z_graph_free(&g);
    return ok;
}
static ZEntity ui(ZScene *s, const char *name, int type, int y, const char *label) {
    ZEntity e = z_entity_create(s, name, 0);
    auto *d = z_entity_get(s, e);
    z_entity_add_ui(d, (ZUIType)type);
    d->ui.anchor = Z_ANCHOR_TOP_LEFT;
    d->ui.pivot = z_v2(0, 0);
    d->ui.offset = z_v2(40, (float)y);
    d->ui.size = z_v2(660, 60);
    d->ui.font_size = 28;
    snprintf(d->ui.font, sizeof d->ui.font, "Assets/Fonts/Menu.zfont");
    snprintf(d->ui.text, sizeof d->ui.text, "%s", label);
    return e;
}
static bool generate() {
    CHECK(!fs::exists("XR-Demo.zproject") && !fs::exists("Assets"));
    fs::create_directories("Assets/Fonts");
    fs::create_directories("Assets/Scenes");
    CHECK(desktop_graph() && volume_graph());
    std::string root = ZEPHYRA_SOURCE_DIR;
    fs::copy_file(root + "/editor/assets/fonts/Roboto-Medium.ttf", "Assets/Fonts/Roboto-Medium.ttf");
    fs::copy_file(root + "/editor/assets/fonts/InterfaceJP.otf", "Assets/Fonts/InterfaceJP.otf");
    const char *font = "ZFONT 1\nfont \"Assets/Fonts/Roboto-Medium.ttf\"\nfont \"Assets/Fonts/InterfaceJP.otf\"\n";
    CHECK(z_write_file("Assets/Fonts/Menu.zfont", font, strlen(font)));
    const char *loc =
        "ZLOC 1\nlanguages en ru ja\n\"title\" \"Desktop / OpenXR\" \"ПК / OpenXR\" \"OpenXR\"\n\"volume\" \"Volume\" "
        "\"Громкость\" \"音量\"\n\"quality\" \"FXAA quality\" \"Качество FXAA\" \"FXAA\"\n";
    CHECK(z_write_file("Assets/Menu.zloc", loc, strlen(loc)));
    int language_index = 0;
    for (const char *language : {"en", "ru", "ja"}) {
        ZGraph graph;
        z_graph_init(&graph, language);
        int event = z_graph_add_node(&graph, ZN_ON_UI_CLICK, 0, 0),
            set = z_graph_add_node(&graph, ZN_SET_LANGUAGE, 200, 0);
        text(&graph, set, language);
        CHECK(z_graph_connect(&graph, event, 0, set, 0));
        int remember = z_graph_add_node(&graph, ZN_SET_SAVED, 400, 0),
            flush = z_graph_add_node(&graph, ZN_SAVE_TO_DISK, 600, 0);
        text(&graph, remember, "xr.language");
        z_graph_find_node(&graph, remember)->defaults[1] = (float)language_index;
        CHECK(z_graph_connect(&graph, set, 0, remember, 0) && z_graph_connect(&graph, remember, 0, flush, 0));
        int start = z_graph_add_node(&graph, ZN_ON_START, 0, 300),
            saved = z_graph_add_node(&graph, ZN_GET_SAVED, 0, 500),
            equal = z_graph_add_node(&graph, ZN_EQUAL, 200, 500),
            branch = z_graph_add_node(&graph, ZN_BRANCH, 400, 300),
            restore = z_graph_add_node(&graph, ZN_SET_LANGUAGE, 600, 300);
        text(&graph, saved, "xr.language");
        text(&graph, restore, language);
        z_graph_find_node(&graph, equal)->defaults[1] = (float)language_index++;
        CHECK(z_graph_connect(&graph, saved, 0, equal, 0) && z_graph_connect(&graph, equal, 0, branch, 1) &&
              z_graph_connect(&graph, start, 0, branch, 0) && z_graph_connect(&graph, branch, 0, restore, 0));
        std::string file = std::string("Assets/Language-") + language + ".zgraph";
        CHECK(graph_save(&graph, file.c_str()));
        z_graph_free(&graph);
    }
    ZGraph quality;
    z_graph_init(&quality, "Live VR quality");
    int event = z_graph_add_node(&quality, ZN_ON_UI_CLICK, 0, 0),
        set = z_graph_add_node(&quality, ZN_RENDER_SET, 200, 0),
        save = z_graph_add_node(&quality, ZN_RENDER_SAVE, 400, 0);
    text(&quality, set, "aa");
    z_graph_find_node(&quality, set)->defaults[1] = Z_AA_FXAA;
    CHECK(z_graph_connect(&quality, event, 0, set, 0) && z_graph_connect(&quality, set, 0, save, 0) &&
          graph_save(&quality, "Assets/Quality.zgraph"));
    z_graph_free(&quality);
    ZScene scene;
    z_scene_init(&scene, "Desktop / VR interaction sample");
    ZEntity camera = z_entity_create(&scene, "Desktop Camera", 0);
    auto *d = z_entity_get(&scene, camera);
    d->mask |= Z_COMP_CAMERA;
    z_camera_defaults(&d->camera);
    d->camera.primary = d->camera.perspective = true;
    d->transform.position = z_v2(0, 1.6f);
    d->transform.z = 2;
    script(d, "Assets/Desktop.zgraph");
    ZEntity ambient = z_entity_create(&scene, "Ambient", 0);
    d = z_entity_get(&scene, ambient);
    z_entity_add_light(d, Z_LIGHT_GLOBAL);
    d->light.intensity = .3f;
    ZEntity sun = z_entity_create(&scene, "Sun", 0);
    d = z_entity_get(&scene, sun);
    z_entity_add_light(d, Z_LIGHT_DIRECTIONAL);
    d->light.intensity = 2;
    d->light.shadows = true;
    d->transform.rot_x = -60;
    d->transform.rot_y = -30;
    ZEntity floor = z_entity_create(&scene, "Teleport floor", 0);
    d = z_entity_get(&scene, floor);
    z_entity_add_mesh(d, "primitive:plane");
    d->transform.scale = z_v2(16, 1);
    d->transform.scale_z = 16;
    d->mesh.color = (ZColor){.15f, .25f, .3f, 1};
    z_entity_add_collider3d(d, Z_SHAPE3_BOX);
    d->collider3d.size = z_v3(1, .1f, 1);
    for (int i = 0; i < 3; i++) {
        ZEntity cube = z_entity_create(&scene, i == 0 ? "Grab cube" : "Grab object", 0);
        d = z_entity_get(&scene, cube);
        z_entity_add_mesh(d, "primitive:cube");
        d->transform.position = z_v2((i - 1) * .7f, 1);
        d->transform.z = -.5f;
        d->transform.scale = z_v2(.25f, .25f);
        d->transform.scale_z = .25f;
        d->mesh.color = (ZColor){.7f, .2f + i * .2f, .25f, 1};
        z_entity_add_collider3d(d, Z_SHAPE3_BOX);
        z_entity_add_body3d(d);
        d->body3d.type = Z_BODY_DYNAMIC;
    }
    /* Short non-musical procedural click, reused as a looping positional beacon. */
    short click[4800];
    for (int i = 0; i < 4800; i++)
        click[i] = (short)(sinf(2 * Z_PI * 880 * i / 48000.f) * 2000 * expf(-i / 900.f));
    CHECK(z_audio_write_wav("Assets/Beacon.wav", click, 4800, 48000));
    ZEntity beacon = z_entity_create(&scene, "3D audio beacon", 0);
    d = z_entity_get(&scene, beacon);
    d->transform.position = z_v2(-2, 1.3f);
    d->transform.z = -2;
    z_entity_add_audio(d);
    strcpy(d->audio.clip, "Assets/Beacon.wav");
    d->audio.spatial = d->audio.hrtf = d->audio.loop = d->audio.play_on_start = true;
    d->audio.volume = .2f;
    ui(&scene, "Title", Z_UI_TEXT, 20, "#title");
    ui(&scene, "Volume label", Z_UI_TEXT, 90, "#volume");
    ZEntity volume = ui(&scene, "Volume", Z_UI_SLIDER, 150, "");
    d = z_entity_get(&scene, volume);
    d->ui.min_value = 0;
    d->ui.max_value = 1;
    script(d, "Assets/Volume.zgraph");
    const char *languages[] = {"en", "ru", "ja"};
    for (int i = 0; i < 3; i++) {
        ZEntity button = ui(&scene, languages[i], Z_UI_BUTTON, 240 + i * 75, languages[i]);
        std::string path = std::string("Assets/Language-") + languages[i] + ".zgraph";
        script(z_entity_get(&scene, button), path.c_str());
    }
    ZEntity button = ui(&scene, "Quality", Z_UI_BUTTON, 480, "#quality");
    script(z_entity_get(&scene, button), "Assets/Quality.zgraph");
    CHECK(z_scene_save(&scene, "Assets/Scenes/Main.zscene"));
    z_scene_free(&scene);
    ZXrSettings xr;
    z_xr_settings_defaults(&xr);
    xr.enabled = xr.world_ui = xr.stage = true;
    xr.origin = z_v3(0, 0, 2);
    CHECK(z_xr_settings_save(&xr, Z_XR_PROJECT_PATH));
    ZProjectSettings project;
    z_project_settings_default(&project);
    strcpy(project.name, "XR Demo");
    strcpy(project.template_id, "3d_empty");
    strcpy(project.product, "Zephyra XR Demo");
    strcpy(project.start_scene, "Assets/Scenes/Main.zscene");
    strcpy(project.localization, "Assets/Menu.zloc");
    strcpy(project.language, "en");
    project.pack_assets = true;
    CHECK(z_project_settings_save(&project, "XR-Demo.zproject"));
    fs::create_directories("licenses");
    fs::copy_file(root + "/editor/assets/fonts/InterfaceJP-LICENSE.txt", "licenses/InterfaceJP.txt");
    fs::copy_file(root + "/editor/assets/fonts/Roboto-LICENSE.txt", "licenses/Roboto.txt");
    return true;
}
int main() {
    try {
        return generate() ? 0 : 1;
    } catch (const std::exception &e) {
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
