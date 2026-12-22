#include "zephyra/zephyra.h"
#include <filesystem>
#include <cassert>
#include <cstring>
#include <cstdio>
int main() {
    namespace fs = std::filesystem;
    if (fs::exists("Animation-Authoring.zproject")) {
        fprintf(stderr, "Use an empty directory\n");
        return 1;
    }
    for (const char *p : {"Assets/Animation", "Assets/Actors", "Assets/Scripts", "Assets/Scenes"})
        fs::create_directories(p);
    ZModel *m = z_model_authoring_new();
    assert(m);
    m->anim_count = 2;
    m->anims = (ZModelAnim *)z_alloc(sizeof(ZModelAnim) * 2);
    for (int i = 0; i < 2; i++) {
        snprintf(m->anims[i].name, 48, "%s", i ? "Wave" : "Idle");
        m->anims[i].duration = 2;
        ZPose3 pose{};
        pose.t = m->nodes[1].t;
        pose.s = z_v3(1, 1, 1);
        pose.r[3] = 1;
        assert(z_model_animation_key(m, i, 1, 0, &pose));
        if (i) {
            pose.r[2] = sinf(.6f);
            pose.r[3] = cosf(.6f);
        }
        assert(z_model_animation_key(m, i, 1, 1, &pose));
        pose.r[2] = 0;
        pose.r[3] = 1;
        assert(z_model_animation_key(m, i, 1, 2, &pose));
    }
    assert(z_model_export_gltf(m, "Assets/Animation/Rig.gltf"));
    z_model_free(m);
    auto *c = new ZAnim3DAsset;
    z_anim3d_asset_default(c);
    c->parameter_count = 1;
    strcpy(c->parameters[0], "blend");
    c->defaults[0] = .8f;
    c->node_count = 3;
    c->state_count = 1;
    strcpy(c->states[0].name, "Locomotion");
    c->states[0].node = 2;
    for (int i = 0; i < 2; i++) {
        strcpy(c->nodes[i].clip, i ? "Wave" : "Idle");
        c->nodes[i].speed = 1;
        c->nodes[i].loop = true;
    }
    c->nodes[2].type = Z_ANIM3D_BLEND1D;
    c->nodes[2].count = 2;
    c->nodes[2].children[1] = 1;
    c->nodes[2].points[1].x = 1;
    c->nodes[2].speed = 1;
    assert(z_anim3d_asset_save(c, "Assets/Animation/Controller.zanim3d"));
    delete c;
    ZGraph base{}, child{};
    z_graph_init(&base, "BaseActor");
    z_graph_init(&child, "DerivedActor");
    z_graph_add_var(&base, "health", 100);
    int begin = z_graph_add_node(&base, ZN_ON_START, 0, 0);
    int fog = z_graph_add_node(&base, ZN_RENDER_SET, 280, 0);
    strcpy(z_graph_find_node(&base, fog)->text, "fog");
    z_graph_find_node(&base, fog)->defaults[1] = 1;
    assert(z_graph_connect(&base, begin, 0, fog, 0));
    assert(z_graph_save(&base, "Assets/Scripts/Base.zgraph"));
    strcpy(child.parent, "Assets/Scripts/Base.zgraph");
    z_graph_add_var(&child, "health", 150);
    begin = z_graph_add_node(&child, ZN_ON_START, 0, 0);
    int parent = z_graph_add_node(&child, ZN_CALL_PARENT, 280, 0);
    strcpy(z_graph_find_node(&child, parent)->text, "on_start");
    assert(z_graph_connect(&child, begin, 0, parent, 0));
    assert(z_graph_save(&child, "Assets/Scripts/Derived.zgraph"));
    z_graph_free(&base);
    z_graph_free(&child);
    ZScene s;
    z_scene_init(&s, "Animation authoring");
    auto root = z_entity_create(&s, "Animated Actor", 0);
    auto *d = z_entity_get(&s, root);
    d->mask |= Z_COMP_SCRIPT;
    strcpy(d->script.graph, "Assets/Scripts/Derived.zgraph");
    auto mesh = z_entity_create(&s, "Skeletal Mesh", root);
    d = z_entity_get(&s, mesh);
    z_entity_add_mesh(d, "Assets/Animation/Rig.gltf");
    strcpy(d->mesh.animator3d.controller, "Assets/Animation/Controller.zanim3d");
    assert(z_actor_class_save(&s, root, "Assets/Actors/Base.zactor", ""));
    assert(z_actor_class_save(&s, root, "Assets/Actors/Derived.zactor", "Assets/Actors/Base.zactor"));
    auto inst = z_actor_instantiate(&s, "Assets/Actors/Derived.zactor", 0);
    assert(inst);
    z_entity_get(&s, inst)->transform.position.x = 2;
    assert(z_actor_property_set(&s, inst, "health", 42));
    auto ground = z_entity_create(&s, "Ground", 0);
    d = z_entity_get(&s, ground);
    z_entity_add_mesh(d, "primitive:plane");
    d->transform.scale = z_v2(10, 10);
    d->transform.scale_z = 10;
    d->mesh.color = {.15f, .2f, .25f, 1};
    auto cam = z_entity_create(&s, "Camera", 0);
    d = z_entity_get(&s, cam);
    d->mask |= Z_COMP_CAMERA;
    z_camera_defaults(&d->camera);
    d->camera.perspective = d->camera.primary = true;
    d->camera.fov = 55;
    d->camera.near_clip = .1f;
    d->camera.far_clip = 100;
    d->transform.position = z_v2(1, 2);
    d->transform.z = 6;
    d->transform.rot_x = -12;
    auto light = z_entity_create(&s, "Sun", 0);
    d = z_entity_get(&s, light);
    z_entity_add_light(d, Z_LIGHT_DIRECTIONAL);
    d->light.intensity = 2;
    d->transform.rot_x = -45;
    d->transform.rot_y = -25;
    assert(z_scene_save(&s, "Assets/Scenes/Main.zscene"));
    ZProjectSettings project;
    z_project_settings_default(&project);
    strcpy(project.name, "Animation authoring");
    strcpy(project.product, "Animation authoring");
    strcpy(project.template_id, "3d_empty");
    project.icon[0] = 0;
    strcpy(project.start_scene, "Assets/Scenes/Main.zscene");
    assert(z_project_settings_save(&project, "Animation-Authoring.zproject"));
    z_scene_free(&s);
    z_prefab_cache_clear();
    z_mesh_cache_clear();
    puts("Created animated rig, blend tree, inherited scripts and Actor classes");
}
