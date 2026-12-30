#include "zephyra/zephyra.h"
#include "../editor/src/content_listing.h"
#include "../editor/src/content_types.h"
#include "../editor/src/console_log.h"
#include "../editor/src/editor_log_queue.h"
#include "../editor/src/console_suggestions.h"
#include <cassert>
#include <filesystem>
#include <thread>
#include <limits>
#include <atomic>
#include <set>
namespace fs = std::filesystem;
static void init_value(ZScript &s, int i, const char *name, ZValue v) {
    char text[5000];
    assert(z_value_encode(&v, text, sizeof text));
    z_script_value_init(&s, i, name, text);
}
int main() {
    assert(content_type_matches("Assets/Hero.ZACTOR", "", " Actor "));
    assert(content_type_matches("Assets/Hero.ZACTOR", "actor", ".zactor"));
    assert(content_type_matches("Assets/Hero.ZACTOR", "actor", "ZACTOR"));
    assert(!content_type_matches("Assets/Hero.zactor", "actor", "scene"));
    assert(content_type_matches("Assets/ICON.ICO", "data", "Texture"));
    assert(content_type_matches("Assets/image.JPG", "", "image"));
    assert(content_type_matches("Assets/model.FBX", "", "mesh"));
    assert(content_type_matches("Assets/music.FLAC", "audio", "sound"));
    assert(content_type_matches("Assets/control.zinput", "", "Input"));
    assert(content_type_matches("Assets/Interface.OTF", "", "Font"));
    assert(content_type_matches("Assets/anything.unknown", "", " All "));
    assert(content_type_query("  \t").empty());
    assert(content_asset_type("Assets/level.zscene") == "scene");
    assert(console_log_severity(Z_LOG_INFO, "[ERROR] Cannot import") == Z_LOG_ERROR);
    assert(console_log_severity(Z_LOG_INFO, "[Import] [Warning] Missing texture") == Z_LOG_WARN);
    assert(console_log_severity(Z_LOG_ERROR, "[info] Still an error") == Z_LOG_ERROR);
    assert(console_log_severity(Z_LOG_INFO, "Import completed with 0 errors") == Z_LOG_INFO);
    assert(console_log_contains("[BUILD] Compilation", "[build]"));
    auto hints = console_command_suggestions("  render.s");
    assert(hints.matches.size() == 1 && !hints.arguments && !strcmp(z_command_name(hints.matches[0]), "render.set"));
    hints = console_command_suggestions("render.set exposure 1");
    assert(hints.matches.size() == 1 && hints.arguments && !strcmp(z_command_name(hints.matches[0]), "render.set"));
    hints = console_command_suggestions("stat f");
    assert(hints.matches.size() == 1 && !hints.arguments && !strcmp(z_command_name(hints.matches[0]), "stat fps"));
    hints = console_command_suggestions("stat fps extra");
    assert(hints.matches.size() == 1 && hints.arguments && !strcmp(z_command_name(hints.matches[0]), "stat fps"));
    assert(console_command_suggestions("STAT F").matches == console_command_suggestions("stat f").matches);
    assert(console_command_suggestions("RENDER.SET exposure 1").arguments);
    assert(console_log_contains("Build FAILED", "failed"));
    assert(content_search_contains("Ошибка Импорта", "ОШИБКА"));
    assert(console_command_suggestions("unknown args").matches.empty());
    assert(console_command_suggestions(" \t").matches.empty());
    {
        EditorLogQueue queue;
        std::atomic<int> done{0};
        std::thread writers[3];
        for (int worker = 0; worker < 3; ++worker)
            writers[worker] = std::thread([&, worker]() {
                for (int i = 0; i < 100; ++i) {
                    auto text = "worker " + std::to_string(worker) + " " + std::to_string(i);
                    queue.push(Z_LOG_INFO, text.c_str(), worker * 100 + i);
                }
                ++done;
            });
        std::set<std::string> received;
        auto consume = [&]() {
            size_t dropped = 0;
            auto lines = queue.drain(dropped);
            assert(dropped == 0);
            for (auto &line : lines) assert(received.insert(line.text).second);
        };
        while (done != 3) { consume(); std::this_thread::yield(); }
        for (auto &writer : writers) writer.join();
        consume();
        assert(received.size() == 300);
        for (size_t i = 0; i <= EditorLogQueue::max_lines; ++i) queue.push(Z_LOG_INFO, "overflow", i);
        size_t dropped = 0;
        auto lines = queue.drain(dropped);
        assert(dropped == 500 && lines.size() == 1501 && lines.front().time == 500);
        std::string large(EditorLogQueue::max_text + 100, 'x');
        queue.push(Z_LOG_INFO, large.c_str(), 0);
        lines = queue.drain(dropped);
        assert(dropped == 0 && lines.size() == 1 && lines[0].text.size() < EditorLogQueue::max_text + 32 &&
            lines[0].text.find("[truncated]") != std::string::npos);
        queue.push(Z_LOG_INFO, "[ERROR] queued error", 0);
        lines = queue.drain(dropped);
        assert(lines.size() == 1 && lines[0].level == Z_LOG_ERROR);
        queue.push(Z_LOG_INFO, "pending", 0);
        queue.clear();
        assert(queue.drain(dropped).empty() && dropped == 0);
    }
    fs::create_directories("editor-runtime-test");
    fs::current_path("editor-runtime-test");
    // Actual folder enumeration used by Content Browser: deep searches must
    // never escape the selected folder, expose sidecars, or follow links.
    fs::remove_all("listing");
    fs::create_directories("listing/Assets/Selected/Nested");
    fs::create_directories("listing/Assets/Selected/Empty");
    fs::create_directories("listing/Assets/Selected/.hidden");
    auto touch = [](const char *name) {
        FILE *f = fopen(name, "w");
        assert(f);
        fclose(f);
    };
    touch("listing/Assets/Selected/direct.txt");
    touch("listing/Assets/Selected/direct.txt.zmeta");
    touch("listing/Assets/Selected/direct.txt.zimport");
    touch("listing/Assets/Selected/direct.txt.ZMETA");
    touch("listing/Assets/Selected/direct.txt.ZIMPORT");
    touch("listing/Assets/Selected/Nested/deep.txt");
    touch("listing/Assets/Selected/.hidden/invisible.txt");
    touch("listing/Assets/outside.txt");
    std::error_code ec;
    fs::create_directory_symlink(fs::absolute("listing/Assets"), "listing/Assets/Selected/link", ec);
    // Windows may lack symlink privileges; the remaining cases still run.
    ec.clear();
    auto shallow = content_list_folder("listing/Assets/Selected", false, ec);
    assert(!ec && shallow.size() == 3);
    auto deep = content_list_folder("listing/Assets/Selected", true, ec);
    assert(!ec && deep.size() == 4);
    for (auto &item : deep) {
        assert(item.path.string().find("outside") == std::string::npos);
        assert(item.path.string().find("hidden") == std::string::npos);
        assert(item.path.extension() != ".zmeta" && item.path.extension() != ".zimport");
    }
    assert(content_list_folder("listing/Assets/Selected/Empty", true, ec).empty() && !ec);
    assert(content_list_folder("listing/Assets", true, ec).size() == 6 && !ec);
    assert(content_list_folder("listing/missing", true, ec).empty() && ec);
    fs::remove_all("listing");
    // All value types, Unicode/quotes/newlines, exact int64, corrupt encodings.
    for (int type = 0; type < 10; type++) {
        ZValue v{};
        v.type = type;
        v.element_type = Z_VALUE_STRING;
        v.count = 16;
        v.number[0] = type==Z_VALUE_ENTITY ? -1 : 4.125;
        v.integer[0] = INT64_MIN + 17;
        snprintf(v.text[0], 64, "hello \"мир\"\nline");
        char data[5000];
        assert(z_value_encode(&v, data, sizeof data));
        ZValue copy{};
        assert(z_value_decode(&copy, data));
        assert(!memcmp(&copy, &v, sizeof v));
        assert(!z_value_decode(&copy, "7 7 2"));
    }
    ZGraph g{};
    z_graph_init(&g, "Typed");
    for (int type = 0; type < 10; type++) {
        char name[32];
        snprintf(name, 32, "value%d", type);
        int i = z_graph_add_var(&g, name, 0);
        g.vars[i].value.type = type;
        g.vars[i].value.count = 3;
        g.vars[i].value.integer[0] = INT64_MAX;
        snprintf(g.vars[i].value.text[0], 64, "text");
    }
    int get = z_graph_add_node(&g, ZN_GET_VAR, 0, 0), set = z_graph_add_node(&g, ZN_SET_VAR, 200, 0),
        math = z_graph_add_node(&g, ZN_ADD, 400, 0);
    z_graph_find_node(&g, get)->ivalue = 4;
    z_graph_find_node(&g, set)->ivalue = 4;
    assert(z_graph_connect(&g, get, 0, set, 1));
    assert(!z_graph_connect(&g, get, 0, math, 0));
    assert(z_graph_save(&g, "typed.zgraph"));
    ZGraph loaded{};
    z_graph_init(&loaded, "");
    assert(z_graph_load(&loaded, "typed.zgraph"));
    assert(loaded.vars[9].value.integer[0] == INT64_MAX);
    char *code = z_graph_to_c(&loaded, "typed");
    assert(code && strstr(code, "z_script_value_init"));
    assert(z_write_file("typed.c", code, strlen(code)));
    z_free(code);
    ZScene scene{};
    z_scene_init(&scene, "Actors");
    ZEntity self = z_entity_create(&scene, "Writer", 0), other = z_entity_create(&scene, "Reader", 0);
    auto *a = z_entity_get(&scene, self);
    auto *b = z_entity_get(&scene, other);
    a->mask |= Z_COMP_SCRIPT;
    b->mask |= Z_COMP_SCRIPT;
    ZValue string{};
    string.type = Z_VALUE_STRING;
    snprintf(string.text[0], 64, "from Writer");
    init_value(a->script, 0, "message", string);
    string.text[0][0] = 0;
    init_value(b->script, 0, "message", string);
    ZValue number{};
    number.type = Z_VALUE_INT;
    number.number[0] = 12;
    init_value(a->script, 1, "health", number);
    init_value(b->script, 1, "health", number);
    ZValue array{};
    array.type = Z_VALUE_ARRAY;
    array.element_type = Z_VALUE_BOOL;
    array.count = 3;
    init_value(b->script, 2, "flags", array);
    ZRuntime runtime{};
    z_runtime_init(&runtime, &scene, nullptr);
    ZGraphCtx ctx{};
    ctx.scene = &scene;
    ctx.self = self;
    ctx.script = &a->script;
    ctx.rt = &runtime;
    float ref = z_sapi_actor_find(&ctx, "Reader", 0, 0);
    assert(ref > 0 && z_sapi_actor_count(&ctx, "Reader", 0) == 1);
    z_sapi_actor_set(&ctx, ref, "health", 0, 37.9f);
    assert(z_sapi_actor_get(&ctx, ref, "health", 0) == 37);
    z_sapi_actor_set(&ctx, ref, "flags", 2, 7);
    assert(b->script.values[2].number[2] == 1);
    z_sapi_actor_set(&ctx, ref, "flags", 3, 1);
    assert(b->script.values[2].number[3] == 0);
    z_sapi_value_copy(&ctx, ref, "message", "message");
    assert(!strcmp(b->script.values[0].text[0], "from Writer"));
    float missing = z_sapi_actor_find(&ctx, "missing", 0, 0);
    assert(missing < 0);
    z_sapi_actor_set(&ctx, missing, "health", 0, 99);
    assert(a->script.vars[1] == 12);
    z_sapi_var_set(&ctx, 1, 4.7f);
    assert(a->script.vars[1] == 4);
    z_sapi_var_set(&ctx, 1, std::numeric_limits<float>::infinity());
    assert(a->script.vars[1] == 4);
    z_entity_destroy(&scene, other);
    assert(z_sapi_actor_get(&ctx, ref, "health", 0) == 0);
    ZEntity replacement = z_entity_create(&scene, "Reader2", 0);
    assert(z_sapi_actor_get(&ctx, ref, "health", 0) == 0);
    (void)replacement;
    ZCommandContext command{&scene, &runtime, true};
    char output[8192];
    assert(z_command_execute(&command, "VSYNC OFF", output, sizeof output) && command.vsync_change && !command.vsync);
    assert(!z_command_execute(&command, "vsync invalid", output, sizeof output) && !command.vsync_change);
    assert(z_command_execute(&command, "StAt FPS", output, sizeof output) && command.stats == Z_STAT_FPS);
    command.stats = 0;
    assert(z_command_execute(&command, "help", output, sizeof output));
    assert(strstr(output, "render.set"));
    assert(z_command_execute(&command, "stat fps", output, sizeof output) && command.stats == Z_STAT_FPS);
    assert(z_command_execute(&command, "stat all", output, sizeof output) && command.stats == Z_STAT_ALL);
    assert(!z_command_execute(&command, "stat fps extra", output, sizeof output) && command.stats == Z_STAT_ALL);
    assert(z_command_execute(&command, "clear", output, sizeof output) && command.clear_log);
    assert(!z_command_execute(&command, "clear now", output, sizeof output) && !command.clear_log);
    assert(z_command_execute(&command, "stat off", output, sizeof output) && !command.stats);
    assert(z_command_execute(&command, "render.set exposure 1.75", output, sizeof output));
    assert(z_runtime_render_get(&scene, "exposure", 0) == 1.75f);
    assert(!z_command_execute(&command, "render.set exposure 9 extra", output, sizeof output));
    assert(z_runtime_render_get(&scene, "exposure", 0) == 1.75f);
    assert(!z_command_execute(&command, "render.get exposure extra", output, sizeof output));
    assert(!z_command_execute(&command, "pause extra", output, sizeof output));
    assert(!z_command_execute(&command, "resume extra", output, sizeof output));
    assert(!z_command_execute(&command, "entities extra", output, sizeof output));
    snprintf(z_entity_get(&scene, self)->name, 64, "Actor With Spaces");
    assert(z_command_execute(&command, "set \"Actor With Spaces\" health 7", output, sizeof output));
    assert(z_command_execute(&command, "get \"Actor With Spaces\" health", output, sizeof output));
    assert(!z_command_execute(&command, "set \"Actor With Spaces\" health 99 extra", output, sizeof output));
    assert(z_entity_get(&scene, self)->script.vars[1] == 7);
    assert(!z_command_execute(&command, "render.set exposure nan", output, sizeof output));
    assert(!z_command_execute(&command, "nonsense", output, sizeof output));
    // CPU scopes from different threads publish separately.
    z_prof_set_enabled(true);
    z_prof_frame_begin();
    std::thread one([]() { Z_PROF("worker") z_sleep_ms(2); });
    std::thread two([]() { Z_PROF("worker") z_sleep_ms(2); });
    one.join();
    two.join();
    z_prof_frame_end();
    assert(z_prof_scope_count() == 2);
    assert(z_prof_scope(0).thread != z_prof_scope(1).thread);
    z_prof_set_enabled(false);
#ifndef NDEBUG
    auto before = z_memory_snapshot();
    z_memory_tag("Test");
    void *p = z_alloc(417);
    auto after = z_memory_snapshot();
    if (before.allocations)
        assert(after.live_bytes >= before.live_bytes + 417);
    z_free(p);
    z_memory_tag(nullptr);
    assert(z_memory_snapshot().live_bytes == before.live_bytes);
#endif
    // Defaults for all Actors are initialized before any OnStart executes.
    ZGraph writer{};
    z_graph_init(&writer, "Writer");
    int begin = z_graph_add_node(&writer, ZN_ON_START, 0, 0), find = z_graph_add_node(&writer, ZN_ACTOR_FIND, 100, 0),
        write = z_graph_add_node(&writer, ZN_ACTOR_SET, 300, 0);
    strcpy(z_graph_find_node(&writer, find)->text, "Reader");
    strcpy(z_graph_find_node(&writer, write)->text, "value1");
    z_graph_find_node(&writer, write)->defaults[3] = 91;
    assert(z_graph_connect(&writer, begin, 0, write, 0) && z_graph_connect(&writer, find, 0, write, 1));
    assert(z_graph_save(&writer, "writer.zgraph"));
    ZScene starts{};
    z_scene_init(&starts, "Start order");
    auto first = z_entity_create(&starts, "Writer", 0), second = z_entity_create(&starts, "Reader", 0);
    auto *f = z_entity_get(&starts, first);
    auto *r = z_entity_get(&starts, second);
    f->mask |= Z_COMP_SCRIPT;
    r->mask |= Z_COMP_SCRIPT;
    strcpy(f->script.graph, "writer.zgraph");
    strcpy(r->script.graph, "typed.zgraph");
    ZValue override{};
    override.type = Z_VALUE_STRING;
    strcpy(override.text[0], "instance override");
    assert(z_actor_value_override(&starts, second, "value4", &override));
    assert(z_scene_save(&starts, "override.zscene"));
    ZScene reopened{};
    z_scene_init(&reopened, "");
    assert(z_scene_load(&reopened, "override.zscene"));
    auto *restored = z_entity_get(&reopened, z_scene_find_name(&reopened, "Reader"));
    assert(restored->script.exposed[0].typed && !strcmp(restored->script.exposed[0].data.text[0], override.text[0]));
    z_scene_free(&reopened);
    ZRuntime boot{};
    z_runtime_init(&boot, &starts, nullptr);
    z_runtime_update(&boot, .01f);
    assert(r->script.vars[1] == 91);
    assert(!strcmp(r->script.values[4].text[0], "instance override"));
    z_runtime_free(&boot);
    z_scene_free(&starts);
    z_graph_free(&writer);
    z_runtime_free(&runtime);
    z_scene_free(&scene);
    z_graph_free(&g);
    z_graph_free(&loaded);
    z_script_cache_clear();
    return 0;
}
