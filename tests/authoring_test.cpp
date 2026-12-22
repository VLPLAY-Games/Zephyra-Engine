#include "zephyra/zephyra.h"
#include <cassert>
#include <cmath>
#include <filesystem>
#include <cstring>
#include <cstdio>
#include <vector>
namespace fs = std::filesystem;
static int events;
static void event_hook(ZScene *, ZEntity, const char *name, float value, void *) {
    assert(!strcmp(name, "hit") && value == 7);
    events++;
}
static int node(ZGraph &g, ZNodeType type, const char *text = "") {
    int id = z_graph_add_node(&g, type, 0, 0);
    snprintf(z_graph_find_node(&g, id)->text, 128, "%s", text);
    return id;
}
int main() {
    fs::create_directories("authoring-fixture/user");
    auto cwd = fs::current_path();
    fs::current_path("authoring-fixture");
    float weights[] = {.2f, .3f, .5f, 0}, joints[] = {0, 1, 2, 0};
    assert(z_weights_paint(weights, joints, 3, .4f));
    float sum = 0;
    for (float w : weights)
        sum += w;
    assert(fabsf(sum - 1) < 1e-6f);
    assert(joints[3] == 3);
    assert(!z_weights_paint(weights, joints, -1, .5f));
    float bad[] = {NAN, 1, 0, 0};
    assert(!z_weights_normalize(bad));
    ZModel *m = z_model_authoring_new();
    assert(m && m->skins[0].joint_count == 3);
    m->anim_count = 1;
    m->anims = (ZModelAnim *)z_alloc(sizeof(ZModelAnim));
    strcpy(m->anims[0].name, "Edit");
    m->anims[0].duration = 2;
    ZPose3 pose{};
    pose.t = m->nodes[1].t;
    pose.s = z_v3(1, 1, 1);
    pose.r[3] = 1;
    assert(z_model_animation_key(m, 0, 1, 0, &pose));
    pose.t.y = 1;
    assert(z_model_animation_key(m, 0, 1, 1, &pose));
    pose.t.y = 1.5f;
    assert(z_model_animation_key(m, 0, 1, 1, &pose));
    assert(m->anims[0].channels[0].count == 2);
    std::vector<ZPose3> sampled_pose(m->node_count);
    assert(z_pose3_sample(m, 0, .5, false, sampled_pose.data()));
    assert(fabsf(sampled_pose[1].t.y - 1) < 1e-5f);
    static const unsigned char png[] = {137, 80,  78, 71,  13, 10, 26, 10,  0,   0,  0,   13, 73, 72,  68,  82,  0,
                                        0,   0,   1,  0,   0,  0,  1,  8,   6,   0,  0,   0,  31, 21,  196, 137, 0,
                                        0,   0,   11, 73,  68, 65, 84, 120, 156, 99, 248, 15, 4,  0,   9,   251, 3,
                                        253, 251, 94, 107, 43, 0,  0,  0,   0,   73, 69,  78, 68, 174, 66,  96,  130};
    m->parts[0].color_image = (unsigned char *)z_alloc(sizeof png);
    memcpy(m->parts[0].color_image, png, sizeof png);
    m->parts[0].color_image_size = sizeof png;
    m->parts[0].mat.color.r = .4f;
    assert(z_model_export_gltf(m, "rig.gltf"));
    ZModel *round = z_model_load_cpu("rig.gltf");
    assert(round && round->skin_count == 1 && round->parts[0].mesh->skin_weights);
    assert(round->skins[0].joint_count == 3);
    assert(round->node_count == m->node_count);
    assert(z_model_export_gltf(round, "round.gltf"));
    ZModel *again = z_model_load_cpu("round.gltf");
    assert(again && again->node_count == round->node_count);
    z_model_free(again);
    assert(round->parts[0].color_image_size == sizeof png && round->anim_count == 1);
    assert(fabsf(round->parts[0].mat.color.r - .4f) < .0001f);
    assert(round->parts[0].mesh->vertex_count == m->parts[0].mesh->vertex_count);
    assert(z_model_rebind(round));
    ZRetarget3D map;
    assert(z_retarget3d_by_name(m, round, &map));
    assert(z_retarget3d_save(&map, "map.zretarget", m, round));
    ZRetarget3D loaded;
    assert(z_retarget3d_load(&loaded, "map.zretarget", m, round));
    assert(loaded.count == map.count);
    auto *s = new ZSkeleton2D{};
    snprintf(s->texture, 256, "white.png");
    s->bone_count = 1;
    snprintf(s->bones[0].name, 64, "root");
    s->bones[0].parent = -1;
    s->bones[0].scale = z_v2(1, 1);
    s->mesh_count = 1;
    s->meshes[0].vertex_count = s->vertex_count = 3;
    s->meshes[0].index_count = s->index_count = 3;
    snprintf(s->meshes[0].name, 64, "quad");
    s->meshes[0].color = {1, 1, 1, 1};
    for (int i = 0; i < 3; i++) {
        s->vertices[i].position = z_v2(i == 1 ? 1 : 0, i == 2 ? 1 : 0);
        s->vertices[i].weights[0] = 1;
        s->indices[i] = (uint16_t)i;
    }
    assert(z_skeleton2d_save(s, "rig.zskel2d"));
    auto *s2 = new ZSkeleton2D;
    assert(z_skeleton2d_load(s2, "rig.zskel2d"));
    assert(s2->vertex_count == 3);
    delete s;
    delete s2;
    ZScene scene{};
    z_scene_init(&scene, "tools");
    auto e = z_entity_create(&scene, "Actor", 0);
    auto *d = z_entity_get(&scene, e);
    auto *tl = new ZTimeline;
    z_timeline_init(tl);
    tl->track_count = 2;
    tl->duration = 2;
    auto &tr = tl->tracks[0];
    tr.type = Z_TRACK_POSITION3;
    ZKeyframe a{}, b{};
    b.time = 2;
    b.v[0] = 2;
    b.v[1] = 4;
    b.v[2] = 6;
    z_timeline_add_key(&tr, &a);
    z_timeline_add_key(&tr, &b);
    z_timeline_apply(&scene, tl, e, 0, 1, false);
    assert(d->transform.z == 3 && d->transform.position.y == 2);
    float sampled[4];
    assert(z_timeline_sample(&tr, 1, sampled) && sampled[2] == 3);
    tl->tracks[1].type = Z_TRACK_EVENT;
    ZKeyframe ev{};
    ev.time = .5f;
    ev.v[0] = 7;
    snprintf(ev.text, 128, "hit");
    z_timeline_add_key(&tl->tracks[1], &ev);
    z_timeline_set_event_hook(event_hook, nullptr);
    z_timeline_apply(&scene, tl, e, 0, 1, false);
    assert(events == 0);
    z_timeline_apply(&scene, tl, e, 0, 1, true);
    assert(events == 1);
    z_timeline_set_event_hook(nullptr, nullptr);
    assert(z_timeline_save(tl, "clip.ztimeline"));
    assert(z_timeline_load(tl, "clip.ztimeline"));
    assert(tl->tracks[0].type == Z_TRACK_POSITION3);
    delete tl;
    ZEntity ca=z_entity_create(&scene,"camera A",0),cb=z_entity_create(&scene,"camera B",0),co=z_entity_create(&scene,"camera output",0);
    for(ZEntity camera:{ca,cb,co}){auto*c=z_entity_get(&scene,camera);c->mask|=Z_COMP_CAMERA;z_camera_defaults(&c->camera);}
    z_entity_get(&scene,cb)->transform.position.x=10;
    assert(z_camera_blend(&scene,co,ca,cb,.5f));assert(fabsf(z_entity_get(&scene,co)->transform.position.x-5)<.001f);

    ZGraph base{}, child{}, resolved{};
    z_graph_init(&base, "base");
    z_graph_init(&child, "child");
    z_graph_init(&resolved, "");
    z_graph_add_var(&base, "speed", 2);
    int start = node(base, ZN_ON_START), set = node(base, ZN_SET_VAR);
    base.nodes[1].defaults[1] = 3;
    assert(z_graph_connect(&base, start, 0, set, 0));
    assert(z_graph_save(&base, "base.zgraph"));
    snprintf(child.parent, 256, "base.zgraph");
    z_graph_add_var(&child, "speed", 5);
    int childstart = node(child, ZN_ON_START), parent = node(child, ZN_CALL_PARENT, "on_start"),
        add = node(child, ZN_TRANSLATE3);
    z_graph_find_node(&child, add)->defaults[1] = 4;
    assert(z_graph_connect(&child, childstart, 0, parent, 0));
    assert(z_graph_connect(&child, parent, 0, add, 0));
    assert(z_graph_save(&child, "child.zgraph"));
    assert(z_graph_resolve(&child, &resolved));
    int eventcount = 0;
    for (int i = 0; i < resolved.node_count; i++)
        eventcount += resolved.nodes[i].type == ZN_ON_START;
    assert(eventcount == 1 && resolved.vars[0].def == 5);
    snprintf(child.path, 256, "child.zgraph");
    char *code = z_graph_to_c(&child, "derived");
    assert(code && strstr(code, "z_sapi_translate3"));
    z_write_file("derived.c", code, strlen(code));
    z_free(code);
    d = z_entity_get(&scene, e);
    d->mask |= Z_COMP_SCRIPT;
    snprintf(d->script.graph, 256, "child.zgraph");
    assert(z_actor_property_set(&scene, e, "speed", 9));
    assert(!z_actor_property_set(&scene, e, "missing", 1));
    assert(z_actor_class_save(&scene, e, "base.zactor", ""));
    assert(z_actor_class_save(&scene, e, "derived.zactor", "base.zactor"));
    assert(!z_actor_class_save(&scene, e, "base.zactor", "derived.zactor"));
    auto inst = z_actor_instantiate(&scene, "derived.zactor", 0);
    assert(inst);
    ZRuntime rt;
    ZInput input{};
    z_runtime_init(&rt, &scene, &input);
    z_runtime_update(&rt, .01f);
    auto *id = z_entity_get(&scene, inst);
    assert(id->script.vars[0] == 3);
    assert(id->transform.position.x >= 4);
    z_runtime_free(&rt);
    // Initialization applies named overrides before OnStart; a graph without an overriding assignment retains them.
    ZGraph plain{};
    z_graph_init(&plain, "plain");
    z_graph_add_var(&plain, "health", 10);
    int function = node(plain, ZN_FUNCTION, "hit"), set_event = node(plain, ZN_SET_VAR),
        event_value = node(plain, ZN_EVENT_VALUE);
    assert(z_graph_connect(&plain, function, 0, set_event, 0));
    assert(z_graph_connect(&plain, event_value, 0, set_event, 1));
    assert(z_graph_save(&plain, "plain.zgraph"));
    auto pe = z_entity_create(&scene, "plain", 0);
    auto *pd = z_entity_get(&scene, pe);
    pd->mask |= Z_COMP_SCRIPT;
    snprintf(pd->script.graph, 256, "plain.zgraph");
    assert(z_actor_property_set(&scene, pe, "health", 42));
    z_runtime_init(&rt, &scene, &input);
    z_runtime_update(&rt, .01f);
    assert(z_entity_get(&scene, pe)->script.vars[0] == 42);
    z_entity_add_timeline(z_entity_get(&scene, pe));
    strcpy(z_entity_get(&scene, pe)->timeline.asset, "clip.ztimeline");
    z_entity_get(&scene, pe)->timeline.play_on_start = true;
    z_runtime_update(&rt, .6f);
    assert(z_entity_get(&scene, pe)->script.vars[0] == 7);
    z_runtime_free(&rt);
    z_graph_free(&plain);
    snprintf(base.parent, 256, "child.zgraph");
    assert(z_graph_save(&base, "base.zgraph"));
    assert(!z_graph_resolve(&child, &resolved));
    base.parent[0] = 0;
    assert(z_graph_save(&base, "base.zgraph"));
    assert(z_runtime_render_set(&scene, "aa", Z_AA_TAA));
    assert(!z_runtime_render_set(&scene, "aa", 4));
    assert(!z_runtime_render_set(&scene, "exposure", NAN));
    assert(z_runtime_render_set(&scene, "fog", 1));
    assert(z_runtime_render_get(&scene, "fog", 0) == 1);
    assert(z_runtime_render_save(&scene, "quality.zpipeline"));
    assert(z_runtime_render_set(&scene, "fog", 0));
    assert(z_runtime_render_load(&scene, "quality.zpipeline"));
    assert(z_runtime_render_get(&scene, "fog", 0) == 1);
    assert(z_script_storage_init(".", "user"));
    assert(z_script_file_write("settings/test.txt", "hello"));
    char text[64];
    assert(z_script_file_read(true, "settings/test.txt", text, 64) && !strcmp(text, "hello"));
    assert(!z_script_file_write("../escape", "x"));
    assert(!z_script_file_read(false, "../outside", text, 64));
    std::error_code ec;
    fs::create_directory_symlink(cwd, "user/link", ec);
    if (!ec)
        assert(!z_script_file_write("link/escape.txt", "x"));
    ZScript script{};
    ZGraphCtx ctx{};
    ctx.script = &script;
    ctx.scene = &scene;
    ctx.rt = &rt;
    z_sapi_array_set(&ctx, 0, 31, 8);
    assert(z_sapi_array_get(&ctx, 0, 31) == 8);
    z_sapi_array_set(&ctx, 0, 32, 9);
    assert(z_sapi_array_get(&ctx, 0, 32) == 0);
    z_sapi_array_clear(&ctx, 0);
    assert(z_sapi_array_get(&ctx, 0, 31) == 0);
    assert(z_sapi_integer(1.8f) == 1 && z_sapi_integer(NAN) == 0);
    z_graph_free(&base);
    z_graph_free(&child);
    z_graph_free(&resolved);
    z_scene_free(&scene);
    z_script_cache_clear();
    z_prefab_cache_clear();
    z_model_free(m);
    z_model_free(round);
    z_mesh_cache_clear();
    fs::current_path(cwd);
    printf("Animation / actor / inheritance / settings / storage authoring passed\n");
}
