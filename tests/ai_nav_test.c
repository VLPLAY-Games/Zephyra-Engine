#include "zephyra/ai.h"
#include "zephyra/nav_poly.h"
#include "zephyra/script.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)
static ZVec3 verts[128];
static int tris[256], nv, nt;
static void floor_quad(float x, float z, float width, float depth, float y) {
    int b = nv;
    verts[nv++] = z_v3(x, y, z);
    verts[nv++] = z_v3(x, y, z + depth);
    verts[nv++] = z_v3(x + width, y, z + depth);
    verts[nv++] = z_v3(x + width, y, z);
    int t[] = {b, b + 1, b + 2, b, b + 2, b + 3};
    memcpy(tris + nt * 3, t, sizeof t);
    nt += 2;
}
static int aborts, entered[8];
static ZBTStatus action(void *u, int id, ZBlackboard *b, float dt, bool enter) {
    (void)u;
    (void)b;
    (void)dt;
    if (enter)
        entered[id]++;
    return id == 2 ? Z_BT_SUCCESS : Z_BT_RUNNING;
}
static void abort_action(void *u, int id, ZBlackboard *b) {
    (void)u;
    (void)id;
    (void)b;
    aborts++;
}
static void behavior_test(void) {
    ZBehaviorTree t = {.count = 4,
                       .nodes = {{Z_BT_SELECTOR, 1, -1, 0, 0},
                                 {Z_BT_GUARD, 3, 2, 0, 0},
                                 {Z_BT_ACTION, -1, -1, 1, 0},
                                 {Z_BT_ACTION, -1, -1, 0, 0}}};
    ZAIInstance a;
    CHECK(z_ai_init(&a, &t, action, abort_action, NULL));
    z_ai_key(&a.blackboard, "alert", true);
    CHECK(z_ai_tick(&a, 0.1f, 16) == Z_BT_RUNNING && entered[1] == 1);
    a.blackboard.values[0].number = 1;
    CHECK(z_ai_tick(&a, 0.1f, 16) == Z_BT_RUNNING && entered[0] == 1 && aborts == 1);
    a.blackboard.values[0].number = 0;
    CHECK(z_ai_tick(&a, 0.1f, 16) == Z_BT_RUNNING && aborts == 2 && entered[1] == 2);
    CHECK(z_ai_tick(&a, 0.1f, 1) == Z_BT_RUNNING && a.budget_used == 1);
    z_ai_reset(&a);
    CHECK(aborts == 3);
    CHECK(z_ai_tree_save(&t, "behavior.zbt"));
    ZBehaviorTree loaded = {0};
    CHECK(z_ai_tree_load(&loaded, "behavior.zbt"));
    CHECK(memcmp(&t, &loaded, sizeof t) == 0);
    t.nodes[1].next = 1;
    CHECK(!z_ai_tree_valid(&t));
    remove("behavior.zbt");
    ZBehaviorTree seq = {
        .count = 3, .nodes = {{Z_BT_SEQUENCE, 1, -1, 0, 0}, {Z_BT_ACTION, -1, 2, 2, 0}, {Z_BT_ACTION, -1, -1, 2, 0}}};
    CHECK(z_ai_init(&a, &seq, action, abort_action, NULL));
    CHECK(z_ai_tick(&a, 0, 8) == Z_BT_SUCCESS);
    seq.nodes[0].kind = Z_BT_PARALLEL;
    seq.nodes[2].action = 1;
    CHECK(z_ai_init(&a, &seq, action, abort_action, NULL));
    CHECK(z_ai_tick(&a, 0, 8) == Z_BT_RUNNING);
    z_ai_reset(&a);
}
static void sensor_test(void) {
    ZScene s;
    z_scene_init(&s, "sensors");
    ZEntity wall = z_entity_create(&s, "wall", 0);
    ZEntityData *d = z_entity_get(&s, wall);
    z_entity_add_collider3d(d, Z_SHAPE3_BOX);
    d->transform.position.y = 1;
    d->transform.z = -3;
    d->collider3d.size = z_v3(5, 5, 0.5f);
    ZPhysics3DSnapshot *snapshot = z_physics3d_snapshot(&s);
    ZAISensor sensor = {
        .range = 20, .half_angle = 60, .interval = 0.1f, .memory_seconds = 1, .layers = ~0u, .categories = 1};
    ZEntity target = 123;
    ZVec3 p = z_v3(0, 1, -6);
    z_ai_sense(&sensor, snapshot, 456, z_v3(0, 1, 0), z_v3(0, 0, -1), &target, &p, 1, NULL, 0, 1);
    CHECK(!sensor.seen);
    p = z_v3(0, 1, -1);
    ZAINoise noise = {z_v3(2, 1, 0), target, 10, 1, 1, 1.2};
    z_ai_sense(&sensor, snapshot, 456, z_v3(0, 1, 0), z_v3(0, 0, -1), &target, &p, 1, &noise, 1, 1.2);
    CHECK(sensor.seen == target && sensor.heard == target);
    z_ai_sense(&sensor, snapshot, 456, z_v3(0, 1, 0), z_v3(0, 0, -1), NULL, NULL, 0, NULL, 0, 3);
    CHECK(!sensor.seen && !sensor.heard);
    z_physics3d_snapshot_free(snapshot);
    z_scene_free(&s);
}
int main(void) {
    behavior_test();
    sensor_test();
    // Large overlapping floors plus a separated island requiring an off-mesh link.
    floor_quad(0, 0, 24, 20, 0);
    floor_quad(0, 0, 24, 20, 4);
    floor_quad(28, 0, 8, 20, 0);
    ZNavLink link = {z_v3(22, 0, 10), z_v3(30, 0, 10), 1, 4, 2, true, 77};
    ZNavBuild cfg = z_poly_nav_defaults();
    cfg.tile_cells = 32;
    ZPolyNav *n = z_poly_nav_build(verts, nv, tris, nt, NULL, &link, 1, cfg);
    CHECK(n);
    CHECK(z_poly_nav_tiles(n) > 1);
    ZNavFilter f = z_poly_nav_filter();
    ZVec3 nearest, ext = z_v3(1, 1, 1);
    CHECK(z_poly_nav_nearest(n, z_v3(3, 4, 3), ext, &f, &nearest) && nearest.y > 3.9f);
    CHECK(z_poly_nav_nearest(n, z_v3(3, 0, 3), ext, &f, &nearest) && nearest.y < 0.3f);
    ZNavPoint path[64];
    int count = z_poly_nav_path(n, z_v3(2, 0, 2), z_v3(20, 0, 18), ext, &f, path, 64);
    CHECK(count >= 2 && path[count - 1].end);
    CHECK(!z_poly_nav_path(n, z_v3(2, 0, 2), z_v3(2, 4, 2), ext, &f, path, 64));
    count = z_poly_nav_path(n, z_v3(2, 0, 10), z_v3(32, 0, 10), ext, &f, path, 64);
    CHECK(count >= 3);
    bool has_link = false;
    for (int i = 0; i < count; i++)
        has_link |= path[i].link == 77;
    CHECK(has_link);
    f.exclude |= 4;
    CHECK(!z_poly_nav_path(n, z_v3(2, 0, 10), z_v3(32, 0, 10), ext, &f, path, 64));
    f.exclude = 0x8000;

    CHECK(z_poly_nav_link_enabled(n, 77, false));
    CHECK(!z_poly_nav_path(n, z_v3(2, 0, 10), z_v3(32, 0, 10), ext, &f, path, 64));
    CHECK(z_poly_nav_link_enabled(n, 77, true));
    CHECK(z_poly_nav_save(n, "levels.znav"));
    ZPolyNav *loaded = z_poly_nav_load("levels.znav");
    CHECK(loaded && z_poly_nav_tiles(loaded) == z_poly_nav_tiles(n));
    z_poly_nav_free(loaded);
    for (int population = 16; population <= 128; population *= 2) {
        size_t baseline = z_poly_nav_allocated_bytes();
        ZNavCrowd *c = z_nav_crowd_create(n, population, 0.4f);
        size_t crowd_bytes = z_poly_nav_allocated_bytes() - baseline;
        CHECK(c);
        for (int i = 0; i < population; i++) {
            int id = z_nav_crowd_add(c, z_v3(2 + (i % 8) * 0.7f, 0, 2 + (i / 8) * 0.8f),
                                     (ZCrowdParams){0.25f, 1.8f, 3, 8, 2});
            CHECK(id >= 0);
            CHECK(z_nav_crowd_target(c, id, z_v3(32, 0, 10)));
        }
        double start = z_time_now();
        for (int i = 0; i < 600; i++)
            z_nav_crowd_update(c, 1.0f / 30);
        double elapsed = z_time_now() - start;
        int reached = 0;
        for (int i = 0; i < population; i++) {
            ZCrowdAgent a;
            CHECK(z_nav_crowd_agent(c, i, &a));
            CHECK(isfinite(a.position.x));
            reached += a.position.x > 28;
        }
        printf("crowd %d: %.3f ms/update; %d reached island; tile bytes=%zu; crowd allocations=%zu\n", population,
               elapsed * 1000 / 600, reached, z_poly_nav_bytes(n), crowd_bytes);
        CHECK(reached > population / 2);
        z_nav_crowd_free(c);
    }
    // Scene component -> serialized settings -> standard runtime movement + independent copy.
    ZScene scene;
    z_scene_init(&scene, "agents");
    ZEntity e = z_entity_create(&scene, "agent", 0);
    ZEntityData *d = z_entity_get(&scene, e);
    z_entity_add_ai(d);
    strcpy(d->ai.navigation, "levels.znav");
    d->ai.destination = z_v3(20, 0, 10);
    d->transform.position = z_v2(2, 0.1f);
    d->transform.z = 10;
    CHECK(z_scene_save(&scene, "agents.zscene"));
    ZScene copy;
    z_scene_init(&copy, "copy");
    CHECK(z_scene_load(&copy, "agents.zscene"));
    CHECK(z_entity_get(&copy, z_scene_find_name(&copy, "agent"))->mask & Z_COMP_AI);
    ZRuntime runtime;
    z_runtime_init(&runtime, &scene, NULL);
    for (int i = 0; i < 180; i++)
        z_runtime_update(&runtime, 1.0f / 30);
    CHECK(z_entity_world_position3(&scene, e).x > 15);
    z_runtime_free(&runtime);
    z_scene_free(&scene);
    z_scene_free(&copy);
    nv = nt = 0;
    floor_quad(0, 0, 8, 20, 0);
    floor_quad(8, 0, 8, 7, 0);
    floor_quad(8, 13, 8, 7, 0);
    floor_quad(16, 0, 8, 20, 0);
    unsigned char areas[] = {1, 1, 2, 2, 3, 3, 1, 1};
    ZPolyNav *cost_nav = z_poly_nav_build(verts, nv, tris, nt, areas, NULL, 0, cfg);
    CHECK(cost_nav);
    f = z_poly_nav_filter();
    f.costs[2] = 30;
    int cost_count = z_poly_nav_path(cost_nav, z_v3(2, 0, 3), z_v3(22, 0, 3), ext, &f, path, 64);
    CHECK(cost_count > 2);
    bool around = false;
    for (int i = 0; i < cost_count; i++)
        around |= path[i].position.z > 12;
    CHECK(around);
    z_poly_nav_free(cost_nav);
    z_poly_nav_free(n);
    CHECK(z_poly_nav_allocated_bytes() == 0);
    remove("levels.znav");
    remove("agents.zscene");
    puts("AI polygon navigation tests passed");
    return 0;
}
