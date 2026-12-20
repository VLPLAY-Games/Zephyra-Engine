#include "zephyra/zephyra.h"
#include <stdio.h>
static int failures;
#ifdef Z_TEST_ALLOC_WRAP
static size_t allocations;
void *__real_z_alloc(size_t);
void *__real_z_realloc(void *, size_t);
void *__wrap_z_alloc(size_t n) {
    allocations++;
    return __real_z_alloc(n);
}
void *__wrap_z_realloc(void *p, size_t n) {
    allocations++;
    return __real_z_realloc(p, n);
}
#endif
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            printf("FAIL line %d: %s\n", __LINE__, #x);                                                                \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < .003f)
static void text(const char *p, const char *s) { CHECK(z_write_file(p, s, strlen(s))); }
static void path(char *out, const char *root, const char *name) {
    snprintf(out, 512, "%s/examples/gameplay/%s", root, name);
}
int main(int argc, char **argv) {
    const char *root = argc > 1 ? argv[1] : ".";
    char filename[512], tallfile[512];
    path(filename, root, "Character.gltf");
    path(tallfile, root, "TallCharacter.gltf");
    ZModel *m = z_model_load_cpu(filename), *tall = z_model_load_cpu(tallfile);
    CHECK(m && tall);
    if (!m || !tall)
        return 1;
    ZPose3 a[8], b[8], p[8], ref[8];
    ZMat4 world[8], joints[64];
    unsigned char scratch[8];
    CHECK(z_pose3_sample(m, 1, .25, false, a));
    CHECK(z_pose3_world(m, a, world, scratch));
    CHECK(NEAR(world[0].m[14], .25f));
    z_model_skin_matrices(m, 0, world, joints);
    ZVec3 skinned[8];
    CHECK(z_pose3_skin_cpu(m->parts[0].mesh, joints, 4, skinned));
    CHECK(fabsf(skinned[6].z - .25f) > .2f && skinned[6].y > 0);
    /* actual knee deformation */
    CHECK(z_pose3_sample(m, 1, -.25, true, b));
    CHECK(NEAR(b[0].t.z, .75f));
    CHECK(z_pose3_sample(m, 1, 1000000000.25, true, b));
    CHECK(NEAR(b[0].t.z, .25f));
    CHECK(z_pose3_sample(m, 1, 2, false, b));
    CHECK(NEAR(b[0].t.z, 1));
    CHECK(!z_pose3_sample(m, 1, NAN, true, b));
    z_pose3_bind(m, ref);
    z_pose3_blend(ref, a, .5f, NULL, 5, p);
    CHECK(NEAR(p[0].t.z, .125f));
    float mask[8] = {0, 0, 1, 0, 0};
    z_pose3_blend(ref, a, 1, mask, 5, p);
    CHECK(p[0].t.z == 0 && NEAR(p[2].r[0], a[2].r[0]));
    z_pose3_additive(ref, a, ref, .5f, NULL, 5, p);
    CHECK(NEAR(p[0].t.z, .125f));
    float times2[2] = {0, 1}, cubic_values[18] = {0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0};
    ZModelChannel cubic = {.node = 0, .path = 0, .linear = 2, .count = 2, .times = times2, .values = cubic_values};
    ZModelAnim cubic_anim = {.duration = 1, .channels = &cubic, .channel_count = 1};
    ZModel cm = *m;
    cm.anims = &cubic_anim;
    cm.anim_count = 1;
    CHECK(z_pose3_sample(&cm, 0, .5f, false, p) && NEAR(p[0].t.x, 1));
    z_pose3_bind(m, p);
    p[1].r[0] = sqrtf(.5f);
    p[1].r[3] = sqrtf(.5f);
    CHECK(z_ik3_limit(m, p, 1, z_v3(0, -1, 0), 10, 20));
    CHECK(2 * acosf(fabsf(p[1].r[3])) * Z_RAD2DEG < 10.01f);
    ZRetarget3D map;
    CHECK(z_retarget3d_by_name(m, tall, &map));
    map.root_scale = 1.5f;
    CHECK(z_retarget3d_pose(m, a, tall, &map, p));
    CHECK(NEAR(p[0].t.z, .375f) && NEAR(p[2].t.y, -1.5f));
    path(filename, root, "Retarget.zretarget");
    CHECK(z_retarget3d_load(&map, filename, m, tall));
    CHECK(NEAR(map.root_scale, 1.5f));
    z_pose3_bind(m, p);
    CHECK(z_ik3_two_bone(m, p, 1, 2, 3, z_v3(.6f, .4f, 0), z_v3(0, 1, 1), 1));
    CHECK(z_pose3_world(m, p, world, scratch));
    CHECK(z_v3_len(z_v3_sub(z_mat4_point3(world[3], z_v3(0, 0, 0)), z_v3(.6f, .4f, 0))) < .004f);
    CHECK(NEAR(z_v3_len(z_v3_sub(z_mat4_point3(world[2], z_v3(0, 0, 0)), z_mat4_point3(world[1], z_v3(0, 0, 0)))), 1));
    int chain[3] = {1, 2, 3};
    z_pose3_bind(m, p);
    CHECK(z_ik3_fabrik(m, p, chain, 3, z_v3(1, .5f, 0), 32, .0001f, 1));
    CHECK(z_pose3_world(m, p, world, scratch));
    CHECK(z_v3_len(z_v3_sub(z_mat4_point3(world[3], z_v3(0, 0, 0)), z_v3(1, .5f, 0))) < .004f);
    z_pose3_bind(m, p);
    CHECK(z_ik3_fabrik(m, p, chain, 3, z_v3(10, 2, 0), 32, .001f, 1));
    CHECK(z_pose3_world(m, p, world, scratch));
    CHECK(NEAR(world[3].m[12], 2));
    CHECK(!z_ik3_fabrik(m, p, (int[]){1, 3}, 2, z_v3(0, 0, 0), 4, .01f, 1));
    ZModelNode bad_nodes[2] = {0};
    bad_nodes[0].parent = 1;
    bad_nodes[1].parent = 0;
    ZModel bad = {.nodes = bad_nodes, .node_count = 2};
    CHECK(!z_pose3_world(&bad, p, world, scratch));
    ZAnim3DAsset *asset = z_alloc(sizeof *asset), *loaded = z_alloc(sizeof *loaded);
    path(filename, root, "Locomotion.zanim3d");
    CHECK(z_anim3d_asset_load(asset, filename));
    CHECK(z_anim3d_asset_save(asset, "animation-test.zanim3d"));
    CHECK(z_anim3d_asset_load(loaded, "animation-test.zanim3d"));
    CHECK(loaded->node_count == 5 && loaded->ik[0].count == 3 && loaded->event_count == 4);
    int saved = loaded->node_count;
    text("bad-anim.zanim3d", "ZANIM3D 1\nnode 0 0 0 nan 1 \"Walk\" \"-\" \"-\"\nstate \"Bad\" 0 0\n");
    CHECK(!z_anim3d_asset_load(loaded, "bad-anim.zanim3d") && loaded->node_count == saved);
    int child = asset->nodes[3].children[0];
    asset->nodes[3].children[0] = 3;
    CHECK(!z_anim3d_asset_validate(asset));
    asset->nodes[3].children[0] = child;
    ZScene scene;
    z_scene_init(&scene, "3D animation");
    ZEntity e = z_entity_create(&scene, "Character", 0);
    ZEntityData *d = z_entity_get(&scene, e);
    path(filename, root, "Character.gltf");
    z_entity_add_mesh(d, filename);
    snprintf(d->mesh.animator3d.controller, 256, "animation-test.zanim3d");
    CHECK(z_anim3d_set_parameter(&scene, e, "Speed", 1));
    z_models_update(&scene, .25f);
    CHECK(!strcmp(z_anim3d_state(&scene, e), "Locomotion"));
    const ZModel *cached = z_model_get(filename);
    CHECK(z_anim3d_entity_world(&scene, e, cached, world));
    CHECK(NEAR(world[0].m[14], 0));
    ZVec3 delta;
    float rotation[4];
    CHECK(z_anim3d_root_delta(&scene, e, &delta, rotation));
    CHECK(NEAR(delta.z, .25f));
    ZAnim3DEmitted events[16];
    unsigned dropped = 99;
    int count = z_anim3d_events(&scene, events, 16, &dropped);
    CHECK(count == 1 && events[0].occurrences == 1 && !strcmp(events[0].name, "Footstep") && dropped == 0);
    z_models_update(&scene, 3);
    CHECK(z_anim3d_root_delta(&scene, e, &delta, rotation));
    CHECK(NEAR(delta.z, 3));
    count = z_anim3d_events(&scene, events, 16, NULL);
    CHECK(count == 2 && events[0].occurrences == 3 && events[1].occurrences == 3);
    CHECK(z_anim3d_trigger(&scene, e, "Wave"));
    z_models_update(&scene, .1f);
    CHECK(!strcmp(z_anim3d_state(&scene, e), "Wave") && d->mesh.animator3d.parameters[1] == 0);
    z_models_update(&scene, 1);
    z_models_update(&scene, .1f);
    CHECK(!strcmp(z_anim3d_state(&scene, e), "Locomotion"));
    d->mesh.animator3d.paused = true;
    z_models_update(&scene, .5f);
    CHECK(z_anim3d_root_delta(&scene, e, &delta, rotation) && NEAR(delta.z, 0));
    d->mesh.animator3d.paused = false;
    d->mesh.animator3d.root_mode = 2;
    d->mesh.animator3d.ik_weights[0] = .3f;
    d->mesh.animator3d.ik_targets[0] = z_v3(.6f, .4f, 0);
    d->mesh.animator3d.ik_poles[0] = z_v3(0, 1, 1);
    z_models_update(&scene, .25f);
    CHECK(d->transform.z > 0);
    CHECK(z_scene_save(&scene, "animation-test.zscene"));
    ZScene copy;
    z_scene_init(&copy, "copy");
    CHECK(z_scene_load(&copy, "animation-test.zscene"));
    ZEntityData *cd = &copy.slots[0];
    CHECK(cd->mesh.animator3d.root_mode == 2 && NEAR(cd->mesh.animator3d.ik_weights[0], .3f) &&
          NEAR(cd->mesh.animator3d.parameters[0], 1));
    z_scene_copy(&copy, &scene);
    CHECK(!copy.animation3d_runtime);
    z_models_update(&copy, .1f);
    CHECK(copy.animation3d_runtime != scene.animation3d_runtime);
    z_anim3d_cache_clear();
    CHECK(!z_anim3d_entity_world(&scene, e, cached, world));
    z_models_update(&scene, .1f);
    CHECK(z_anim3d_entity_world(&scene, e, cached, world));
    /* 2D weights and additive layers round-trip and actually affect evaluation. */
    asset->nodes[3].type = Z_ANIM3D_BLEND2D;
    asset->nodes[3].param_y = 1;
    asset->nodes[3].points[2].y = 1;
    asset->layer_count = 1;
    asset->layers[0].node = 4;
    asset->layers[0].weight = .5f;
    asset->layers[0].weight_param = -1;
    asset->layers[0].additive = true;
    asset->layers[0].mask[2] = 1;
    CHECK(z_anim3d_asset_save(asset, "animation-test.zanim3d"));
    CHECK(z_anim3d_asset_load(loaded, "animation-test.zanim3d") && loaded->layers[0].mask[0] == 0 &&
          loaded->layers[0].mask[2] == 1);
    z_anim3d_cache_clear();
    z_models_update(&scene, .2f);
    CHECK(z_anim3d_entity_world(&scene, e, cached, world));
    /* Transfer the same clip from the short rig onto a taller rig through the runtime graph. */
    path(filename, root, "Character.gltf");
    snprintf(asset->nodes[1].source, 256, "%.255s", filename);
    path(filename, root, "Retarget.zretarget");
    snprintf(asset->nodes[1].retarget, 256, "%.255s", filename);
    asset->ik[0].max_swing[0] = 80;
    asset->ik[0].max_twist[0] = 40;
    CHECK(z_anim3d_asset_save(asset, "animation-test.zanim3d"));
    z_anim3d_cache_clear();
    ZEntity tall_entity = z_entity_create(&scene, "Tall", 0);
    ZEntityData *td = z_entity_get(&scene, tall_entity);
    z_entity_add_mesh(td, tallfile);
    snprintf(td->mesh.animator3d.controller, 256, "animation-test.zanim3d");
    CHECK(z_anim3d_set_parameter(&scene, tall_entity, "Speed", 1));
    z_models_update(&scene, .25f);
    const ZModel *tall_cached = z_model_get(tallfile);
    CHECK(z_anim3d_entity_world(&scene, tall_entity, tall_cached, world));
    CHECK(NEAR(world[0].m[13], 3));
    CHECK(z_anim3d_root_delta(&scene, tall_entity, &delta, rotation) && NEAR(delta.z, .375f));
    /* Dynamic-body root motion must advance through physics, rather than teleport. */
    td->mesh.animator3d.root_mode = 2;
    z_entity_add_collider3d(td, Z_SHAPE3_CAPSULE);
    z_entity_add_body3d(td);
    td->body3d.gravity_scale = 0;
    td->body3d.linear_drag = 0;
    ZPhysics3DWorld physics;
    z_physics3d_init(&physics);
    float before_z = td->transform.z;
    z_models_update(&scene, .1f);
    CHECK(NEAR(td->transform.z, before_z) && td->body3d.velocity.z > 1);
    z_physics3d_update(&physics, &scene, .1f);
    CHECK(td->transform.z > before_z + .1f);
    ZEntity wall = z_entity_create(&scene, "Wall", 0);
    ZEntityData *wd = z_entity_get(&scene, wall);
    wd->transform.z = 1;
    z_entity_add_collider3d(wd, Z_SHAPE3_BOX);
    wd->collider3d.size = z_v3(10, 10, .2f);
    for (int frame = 0; frame < 40; frame++) {
        z_models_update(&scene, 1.f / 60);
        z_physics3d_update(&physics, &scene, 1.f / 60);
    }
    CHECK(td->transform.z < .6f);
    z_entity_destroy(&scene, wall);
    z_physics3d_free(&physics);
    z_entity_destroy(&scene, tall_entity);
    z_models_update(&scene, 0);
    /* Stable graph evaluation must not allocate per frame. */
    z_models_update(&scene, 1.f / 60);
#ifdef Z_TEST_ALLOC_WRAP
    size_t before_allocations = allocations;
#endif
    double started = z_time_now();
    for (int frame = 0; frame < 1000; frame++) {
        z_models_update(&scene, 1.f / 60);
        z_anim3d_events(&scene, events, 16, NULL);
    }
    printf("steady graph evaluation: %.3f us/frame (one 5-node rig, IK + additive layer)\n",
           (z_time_now() - started) * 1e3);
#ifdef Z_TEST_ALLOC_WRAP
    CHECK(allocations == before_allocations);
#endif
    z_scene_free(&scene);
    z_scene_free(&copy);
    z_model_free(m);
    z_model_free(tall);
    z_model_cache_clear();
    z_free(asset);
    z_free(loaded);
    remove("animation-test.zanim3d");
    remove("animation-test.zscene");
    remove("bad-anim.zanim3d");
    printf("animation3d: %d failures\n", failures);
    return failures ? 1 : 0;
}
