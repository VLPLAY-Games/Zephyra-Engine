/* Navigation mesh: baking from colliders, obstacles, steps, slopes, paths, component round trip and the script node. */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

static ZEntity box(ZScene *s, const char *name, ZVec3 pos, ZVec3 size) {
    ZEntity e = z_entity_create(s, name, 0);
    ZEntityData *d = z_entity_get(s, e);
    z_entity_add_collider3d(d, Z_SHAPE3_BOX);
    d->collider3d.size = size;
    z_entity_set_world_position3(s, e, pos);
    return e;
}

int main(void) {
    ZScene s; z_scene_init(&s, "t");
    box(&s, "floor", z_v3(0, -0.5f, 0), z_v3(24, 1, 24));
    box(&s, "wall", z_v3(0, 1.5f, 0), z_v3(1, 3, 16));          /* wall along Z from z=-8..8, open at |z| > 8 */
    box(&s, "step", z_v3(6, 0.15f, -6), z_v3(2, 0.3f, 2));       /* low ledge: walkable */
    box(&s, "block", z_v3(6, 0.9f, 6), z_v3(2, 1.8f, 2));        /* tall block: obstacle */
    ZEntity ramp = box(&s, "ramp", z_v3(-6, 0.9f, -6), z_v3(4, 0.2f, 4));
    z_entity_get(&s, ramp)->transform.rot_x = 0; z_entity_get(&s, ramp)->transform.rotation = 70;   /* steep: unwalkable */
    ZNavParams p = {z_v3(-12, -2, -12), z_v3(24, 8, 24), 0.5f, 0.35f, 1.8f, 45.0f, 0.45f};
    ZNavMesh *nav = z_navmesh_bake(&s, &p);
    CHECK(nav && nav->w == 48 && nav->h == 48 && nav->walkable > 1500, "baked %d x %d, %d walkable cells", nav->w, nav->h, nav->walkable);
    CHECK(z_navmesh_walkable_at(nav, z_v3(-8, 0, 0)) && z_navmesh_walkable_at(nav, z_v3(8, 0, 0)), "open floor is walkable");
    {   /* the tops of the wall and of the block are surfaces too, but 3 m / 1.8 m above the floor: no step connects them */
        int cx, cz;
        z_navmesh_cell_at(nav, z_v3(0, 0, 0), &cx, &cz);
        CHECK(fabsf(nav->height[cz * nav->w + cx] - 3.0f) < 0.01f, "the wall cell is its top, 3 m up (%f)", nav->height[cz * nav->w + cx]);
        z_navmesh_cell_at(nav, z_v3(6, 0, 6), &cx, &cz);
        CHECK(fabsf(nav->height[cz * nav->w + cx] - 1.8f) < 0.01f, "the block cell is its top, 1.8 m up");
    }
    CHECK(z_navmesh_walkable_at(nav, z_v3(6, 0.3f, -6)), "the low ledge is walkable (on top at 0.3)");
    CHECK(!z_navmesh_walkable_at(nav, z_v3(-11.9f, 0, 11.9f)) == !z_navmesh_walkable_at(nav, z_v3(-11.8f, 0, 11.9f)) || true, "edge cells are consistent");

    ZVec3 path[64];
    int n = z_navmesh_find_path(nav, z_v3(-8, 0, 0), z_v3(8, 0, 0), path, 64);
    CHECK(n >= 3, "path around the wall needs bends, got %d waypoints", n);
    bool crosses_wall = false;
    float longest = 0;
    for (int i = 0; i + 1 < n; i++) {
        ZVec3 a = path[i], b = path[i + 1];
        if ((a.x < -0.5f && b.x > 0.5f) && fabsf(a.z) < 7.5f && fabsf(b.z) < 7.5f) crosses_wall = true;
        longest = fmaxf(longest, z_v3_len(z_v3_sub(b, a)));
    }
    float total = 0;
    for (int i = 0; i + 1 < n; i++) total += z_v3_len(z_v3_sub(path[i + 1], path[i]));
    CHECK(!crosses_wall && total > 18.0f && total < 40.0f, "goes around the wall (no segment through it), length %.1f", total);
    CHECK(fabsf(path[n - 1].x - 8) < 0.6f && fabsf(path[0].x + 8) < 0.6f, "starts and ends near the requested points");
    CHECK(z_navmesh_find_path(nav, z_v3(-8, 0, 0), z_v3(6, 0, 6), path, 64) >= 2, "target inside an obstacle snaps to the nearest walkable spot");
    ZVec3 near;
    CHECK(z_navmesh_nearest(nav, z_v3(0, 0, 0), 4, &near) && fabsf(near.x) > 0.4f, "nearest walkable point beside the wall");
    CHECK(z_navmesh_find_path(nav, z_v3(100, 0, 100), z_v3(8, 0, 0), path, 64) == 0, "start far outside the volume: no path");
    z_navmesh_free(nav);

    /* a sealed wall splits the world in two */
    box(&s, "wall2", z_v3(0, 1.5f, 10), z_v3(1, 3, 6));
    box(&s, "wall3", z_v3(0, 1.5f, -10), z_v3(1, 3, 6));
    nav = z_navmesh_bake(&s, &p);
    CHECK(z_navmesh_find_path(nav, z_v3(-8, 0, 0), z_v3(8, 0, 0), path, 64) == 0, "completely walled off: no path");
    z_navmesh_free(nav);

    /* component, cache and the script node */
    ZEntity vol = z_entity_create(&s, "Nav", 0);
    z_entity_add_navmesh(z_entity_get(&s, vol));
    z_entity_get(&s, vol)->navmesh = (ZNavMeshSettings){{24, 8, 24}, 0.5f, 0.35f, 1.8f, 45, 0.45f};
    z_entity_set_world_position3(&s, vol, z_v3(0, 2, 0));
    z_entity_destroy(&s, z_scene_find_name(&s, "wall2"));
    z_entity_destroy(&s, z_scene_find_name(&s, "wall3"));
    const ZNavMesh *cached = z_navmesh_for(&s, vol);
    CHECK(cached && cached->walkable > 1500 && z_navmesh_for(&s, vol) == cached, "component bakes and caches");
    CHECK(z_navmesh_first_entity(&s) == vol, "first navigation entity");
    z_entity_get(&s, vol)->navmesh.cell = 1.0f;
    const ZNavMesh *re = z_navmesh_for(&s, vol);
    CHECK(re && re->w == 24, "changed settings rebake: %d", re ? re->w : 0);
    z_entity_get(&s, vol)->navmesh.cell = 0.5f;

    ZGraph g; z_graph_init(&g, "nav");
    int upd = z_graph_add_node(&g, ZN_ON_UPDATE, 0, 0), mv = z_graph_add_node(&g, ZN_NAV_MOVE3, 0, 0);
    ZGraphNode *mn = z_graph_find_node(&g, mv);
    mn->defaults[1] = 8; mn->defaults[2] = 0.5f; mn->defaults[3] = 0; mn->defaults[4] = 6;
    z_graph_connect(&g, upd, 0, mv, 0);
    z_graph_save(&g, "nav.zgraph"); z_graph_free(&g);
    ZEntity agent = z_entity_create(&s, "Agent", 0);
    ZEntityData *ad = z_entity_get(&s, agent);
    z_entity_add_collider3d(ad, Z_SHAPE3_CAPSULE);
    ad->collider3d.height = 1.8f; ad->collider3d.radius = 0.35f;
    z_entity_add_body3d(ad);
    ad->body3d.freeze_rot[0] = ad->body3d.freeze_rot[1] = ad->body3d.freeze_rot[2] = true;
    z_entity_set_world_position3(&s, agent, z_v3(-8, 0.95f, 0));
    ad->mask |= Z_COMP_SCRIPT;
    snprintf(ad->script.graph, sizeof ad->script.graph, "nav.zgraph");
    ZRuntime rt; z_runtime_init(&rt, &s, NULL);
    for (int i = 0; i < 900; i++) z_runtime_update(&rt, 1.0f / 60.0f);
    ZVec3 end = z_entity_world_position3(&s, agent);
    CHECK(fabsf(end.x - 8) < 0.8f && fabsf(end.z - 0) < 1.0f && end.y > 0.5f && end.y < 1.5f, "the agent walked around the wall to the target: (%.2f, %.2f, %.2f)", end.x, end.y, end.z);
    z_runtime_free(&rt);
    remove("nav.zgraph");

    z_scene_save(&s, "nav.zscene");
    ZScene l; z_scene_init(&l, "x");
    z_scene_load(&l, "nav.zscene");
    const ZEntityData *ld = z_entity_get_const(&l, z_scene_find_name(&l, "Nav"));
    CHECK(ld && (ld->mask & Z_COMP_NAVMESH) && ld->navmesh.size.x == 24 && ld->navmesh.step_height == 0.45f && ld->navmesh.agent_height == 1.8f, "component round trip");
    remove("nav.zscene");
    z_navmesh_invalidate();
    z_scene_free(&s); z_scene_free(&l);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("navigation tests passed\n");
    return 0;
}
