/* Headless save store, project settings and save/settings script nodes. */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.0001f)

static void run_graph_once(const char *graph, float *var0) {
    ZScene s; z_scene_init(&s, "g");
    ZEntity e = z_entity_create(&s, "S", 0);
    z_entity_get(&s, e)->mask |= Z_COMP_SCRIPT;
    snprintf(z_entity_get(&s, e)->script.graph, 256, "%s", graph);
    ZInput in; memset(&in, 0, sizeof in);
    ZRuntime rt; z_runtime_init(&rt, &s, &in);
    z_runtime_update(&rt, 0.016f);
    if (var0) *var0 = z_entity_get(&s, e)->script.vars[0];
    z_runtime_free(&rt);
    z_scene_free(&s);
}

int main(void) {
    /* ---- store ---- */
    for (int i = 1; i <= 3; i++) { char f[64]; snprintf(f, sizeof f, "t_saves/save_%d.zsave", i); remove(f); }   /* start from a clean directory */
    z_save_init("t_saves", 1);
    CHECK(z_save_get_float("hp", 99) == 99 && !z_save_has("hp"), "missing key returns the fallback");
    z_save_set_float("hp", 12.5f);
    z_save_set_float("coins", 3);
    z_save_set_string("name", "Ada \"the\" Brave");
    CHECK(NEAR(z_save_get_float("hp", 0), 12.5f) && z_save_has("hp") && z_save_dirty(), "set/get float, dirty flag");
    CHECK(!strcmp(z_save_get_string("name", ""), "Ada 'the' Brave") || !strcmp(z_save_get_string("name", ""), "Ada \"the\" Brave"), "string value");
    CHECK(z_save_get_float("name", -1) == -1 && !strcmp(z_save_get_string("hp", "x"), "x"), "types are kept apart");
    CHECK(z_save_flush() && !z_save_dirty() && z_save_slot_exists(1) && !z_save_slot_exists(2), "flush writes slot 1 only");

    z_save_select_slot(2);
    CHECK(z_save_count() == 0 && z_save_current_slot() == 2, "slot 2 starts empty");
    z_save_set_float("hp", 1);
    z_save_flush();
    z_save_select_slot(1);
    CHECK(NEAR(z_save_get_float("hp", 0), 12.5f) && NEAR(z_save_get_float("coins", 0), 3), "slot 1 kept its own data");
    const char *invalid[] = {"", "ZSAVE 99\nf \"hp\" 1\n", "ZSAVEbroken\n",
        "ZSAVE 1\nf \"hp\" nan\n", "ZSAVE 1\nf \"hp\" junk\n", "ZSAVE 1\ns \"hp\" missing\n"};
    z_save_set_float("unsaved", 7);
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        CHECK(z_write_file("t_saves/save_3.zsave", invalid[i], strlen(invalid[i])), "write invalid save");
        CHECK(!z_save_select_slot(3), "reject invalid save %zu", i);
        CHECK(z_save_current_slot() == 1 && z_save_dirty() && z_save_get_float("unsaved", 0) == 7,
              "keep slot and unsaved data after failure %zu", i);
        CHECK(z_save_get_float("hp", 0) == 12.5f, "keep loaded save data %zu", i);
    }
    z_save_remove("unsaved");
    z_save_shutdown();
    const char future_save[] = "ZSAVE 99\nf \"hp\" 123\n";
    CHECK(z_write_file("t_saves/save_3.zsave", future_save, sizeof future_save - 1), "write future save");
    z_save_init("t_saves", 3);
    z_save_set_float("hp", 0);
    CHECK(!z_save_flush(), "do not overwrite a future save after failed initialization");
    char *future_data = z_read_file("t_saves/save_3.zsave", NULL);
    CHECK(future_data && !strcmp(future_data, future_save), "future save remains unchanged");
    z_free(future_data);
    z_save_shutdown();
    z_save_init("t_saves", 1);                                  /* a new process start */
    CHECK(NEAR(z_save_get_float("hp", 0), 12.5f) && z_save_count() == 3, "data survives a restart (%d keys)", z_save_count());
    z_save_remove("coins");
    CHECK(!z_save_has("coins") && z_save_count() == 2, "remove");
    int strings = 0;
    for (int i = 0; i < z_save_count(); i++) if (z_save_is_string_at(i)) strings++;
    CHECK(strings == 1, "iteration reports value kinds");
    CHECK(z_save_delete_slot(2) && !z_save_slot_exists(2), "delete a slot file");
    z_save_clear();
    CHECK(z_save_count() == 0, "clear");
    char dir[512];
    CHECK(z_user_data_dir("Test Game/Name", dir, sizeof dir) && strstr(dir, "Test Game_Name"), "user data dir sanitises the game name: %s", dir);

    /* ---- script nodes: write in one run, read in the next ---- */
    {
        ZGraph w; z_graph_init(&w, "writer");
        int st = z_graph_add_node(&w, ZN_ON_START, 0, 0), ss = z_graph_add_node(&w, ZN_SET_SAVED, 0, 0), sd = z_graph_add_node(&w, ZN_SAVE_TO_DISK, 0, 0);
        snprintf(z_graph_find_node(&w, ss)->text, 128, "highscore");
        z_graph_find_node(&w, ss)->defaults[1] = 42;
        z_graph_connect(&w, st, 0, ss, 0); z_graph_connect(&w, ss, 0, sd, 0);
        z_graph_save(&w, "t_writer.zgraph");
        z_graph_free(&w);

        ZGraph r; z_graph_init(&r, "reader");
        z_graph_add_var(&r, "v", 0);
        int st2 = z_graph_add_node(&r, ZN_ON_START, 0, 0), sv = z_graph_add_node(&r, ZN_SET_VAR, 0, 0), gs = z_graph_add_node(&r, ZN_GET_SAVED, 0, 0);
        snprintf(z_graph_find_node(&r, gs)->text, 128, "highscore");
        z_graph_find_node(&r, gs)->defaults[0] = 7;
        z_graph_connect(&r, st2, 0, sv, 0); z_graph_connect(&r, gs, 0, sv, 1);
        z_graph_save(&r, "t_reader.zgraph");
        snprintf(z_graph_find_node(&r, gs)->text, 128, "nothing-here");
        z_graph_save(&r, "t_reader_missing.zgraph");
        z_graph_free(&r);

        float v = -1;
        run_graph_once("t_reader_missing.zgraph", &v);
        CHECK(NEAR(v, 7), "Get Saved Value falls back to its default: %g", v);
        run_graph_once("t_writer.zgraph", NULL);
        z_save_shutdown();
        z_save_init("t_saves", 1);                              /* the game was closed and reopened */
        run_graph_once("t_reader.zgraph", &v);
        CHECK(NEAR(v, 42), "value written by a script is read back after a restart: %g", v);
    }
    z_save_shutdown();

    /* ---- project settings ---- */
    ZProjectSettings st;
    z_project_settings_default(&st);
    snprintf(st.name, 64, "MyGame"); snprintf(st.product, 64, "My Great Game"); snprintf(st.company, 64, "Acme");
    snprintf(st.icon, 256, "Assets/Sprites/icon.png"); snprintf(st.start_scene, 256, "Assets/Scenes/Level1.zscene");
    st.width = 1920; st.height = 1080; st.fullscreen = true; st.resizable = false; st.vsync = false; st.fps_cap = 144;
    st.gravity = (ZVec2){1.5f, -20}; st.physics_iterations = 20; st.physics_step = 1.0f / 120.0f; st.default_slot = 3; st.autosave_on_quit = false;
    st.package_seed = 4294967295u;
    CHECK(z_project_settings_save(&st, "t.zproject"), "save settings");
    ZProjectSettings ld;
    CHECK(z_project_settings_load(&ld, "t.zproject"), "load settings");
    CHECK(ld.package_seed == st.package_seed, "obfuscation seed persisted");
    CHECK(!strcmp(ld.name, "MyGame") && !strcmp(ld.product, "My Great Game") && !strcmp(ld.company, "Acme") && !strcmp(ld.icon, "Assets/Sprites/icon.png")
          && !strcmp(ld.start_scene, "Assets/Scenes/Level1.zscene"), "text settings round trip");
    CHECK(ld.width == 1920 && ld.height == 1080 && ld.fullscreen && !ld.resizable && !ld.vsync && ld.fps_cap == 144, "display settings round trip");
    CHECK(NEAR(ld.gravity.x, 1.5f) && NEAR(ld.gravity.y, -20) && ld.physics_iterations == 20 && NEAR(ld.physics_step, 1.0f / 120.0f) && ld.default_slot == 3 && !ld.autosave_on_quit, "physics + save settings round trip");
    /* a project file written by the hub (identity only) loads with defaults for everything else */
    z_write_file("t_old.zproject", "ZPROJECT 1\nname \"Old\"\ntemplate \"empty\"\nengine \"0.1.0\"\n", sizeof("ZPROJECT 1\nname \"Old\"\ntemplate \"empty\"\nengine \"0.1.0\"\n") - 1);
    CHECK(z_project_settings_load(&ld, "t_old.zproject") && !strcmp(ld.product, "Old") && ld.width == 1280 && ld.vsync && ld.autosave_on_quit && !strcmp(ld.template_id, "empty"), "old project files get defaults, product falls back to the name");
    CHECK(ld.package_seed == 0, "legacy projects retain unmasked output");
    CHECK(!z_project_settings_load(&ld, "does-not-exist.zproject"), "missing file");

    /* settings reach the physics world */
    ZScene s; z_scene_init(&s, "s");
    ZInput in; memset(&in, 0, sizeof in);
    ZRuntime rt; z_runtime_init(&rt, &s, &in);
    z_runtime_apply_settings(&rt, &st);
    CHECK(NEAR(rt.physics.gravity.y, -20) && rt.physics.iterations == 20 && NEAR(rt.physics.fixed_dt, 1.0f / 120.0f), "runtime takes gravity, iterations and step from the settings");
    CHECK(rt.fullscreen_request == -1, "no pending fullscreen request");
    z_runtime_free(&rt);
    z_scene_free(&s);

    printf(failures ? "%d FAILURES\n" : "saves+settings: all checks passed\n", failures);
    return failures != 0;
}
