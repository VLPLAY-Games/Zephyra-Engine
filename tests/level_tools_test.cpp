#include "zephyra/zephyra.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>
#include <chrono>
static bool close(float a, float b) { return fabsf(a - b) < .002f; }
static void finite_mesh(const ZMesh *m) {
    assert(m && m->vertex_count > 0 && m->index_count > 0);
    for (int i = 0; i < m->vertex_count; ++i) {
        for (float p : m->verts[i].pos)
            assert(std::isfinite(p));
        for (float p : m->verts[i].normal)
            assert(std::isfinite(p));
    }
    for (int i = 0; i < m->index_count; ++i)
        assert(m->indices[i] < (uint32_t)m->vertex_count);
}
int main() {
    static_assert((Z_COMP_LEVEL_SOURCE & (Z_OVR_TRANSFORM | Z_OVR_NAME | Z_OVR_ACTIVE)) == 0,
                  "authoring component must not overlap prefab flags");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto *b = z_brush_cube();
    assert(b && z_brush_vertex_count(b) == 8 && z_brush_face_count(b) == 6);
    auto *m = z_brush_build(b, 1);
    finite_mesh(m);
    assert(m->index_count == 36);
    assert(close(m->bounds_max.y, .5f));
    assert(z_level_save_obj(m, "level_cube.obj"));
    z_mesh_free(m);
    assert(z_brush_save(b, "level_before.zbrush"));
    assert(z_brush_extrude(b, 5, 1));
    assert(z_brush_face_count(b) == 10);
    m = z_brush_build(b, 2);
    finite_mesh(m);
    assert(close(m->bounds_max.y, 1.5f));
    assert(z_level_save_obj(m, "level_extruded.obj"));
    z_mesh_free(m);
    assert(z_brush_inset(b, 5, .25f));
    assert(z_brush_face_count(b) == 14);
    assert(!z_brush_inset(b, 5, 1));
    assert(!z_brush_extrude(b, 999, 1));
    assert(!z_brush_extrude(b, 0, nan));
    assert(z_brush_save(b, "level_after.zbrush"));
    auto *copy = z_brush_load("level_after.zbrush");
    assert(copy && z_brush_face_count(copy) == 14);
    z_brush_free(copy);
    z_brush_free(b);
    b = z_brush_load("level_before.zbrush");
    assert(z_brush_face_count(b) == 6);
    assert(z_brush_split_edge(b, 0, 1));
    assert(z_brush_vertex_count(b) == 9);
    assert(z_brush_merge(b, 0, 8));
    assert(z_brush_vertex_count(b) == 8);
    assert(z_brush_move_vertex(b, 6, {.6f, .7f, .8f}));
    m = z_brush_build(b, 1);
    finite_mesh(m);
    z_mesh_free(m);
    assert(!z_brush_move_vertex(b, 1, {nan, 0, 0}));
    z_brush_free(b);
    b = z_brush_from_mesh(z_mesh_get("level_cube.obj"));
    assert(b && z_brush_vertex_count(b) == 8);
    z_brush_free(b);
    const char *bad = "ZBRUSH 1\n3 1 1\n0 0 0\n1 0 0\n0 1 0\n3 0 1 99\n";
    assert(z_write_file("level_bad.zbrush", bad, strlen(bad)));
    assert(!z_brush_load("level_bad.zbrush"));
    ZSpline s = {};
    s.count = 4;
    s.points[0] = {0, 0, 0};
    s.points[1] = {3, 0, 0};
    s.points[2] = {6, 0, 0};
    s.points[3] = {10, 0, 0};
    ZVec3 p, t;
    assert(z_spline_sample(&s, 0, &p, &t) && close(p.x, 0));
    assert(z_spline_sample(&s, 1, &p, &t) && close(p.x, 10));
    assert(close(t.x, 1));
    assert(z_spline_save(&s, "level.zspline"));
    ZSpline loaded = {};
    assert(z_spline_load(&loaded, "level.zspline"));
    assert(loaded.count == 4);
    ZVec3 samples[64];
    int n = z_spline_resample(&s, 1, samples, 64);
    assert(n >= 10 && n <= 11);
    for (int i = 1; i < n; ++i)
        assert(close(z_v3_len(z_v3_sub(samples[i], samples[i - 1])), 1));
    m = z_spline_ribbon(&s, 2, 64, 1);
    finite_mesh(m);
    assert(m->vertex_count == 130 && m->index_count == 384);
    assert(close(m->bounds_min.z, -1) && close(m->bounds_max.z, 1));
    assert(m->verts[0].normal[1] > .99f);
    z_mesh_free(m);
    s.closed = true;
    assert(z_spline_sample(&s, 0, &p, nullptr));
    ZVec3 last;
    assert(z_spline_sample(&s, 1, &last, nullptr));
    assert(z_v3_len(z_v3_sub(p, last)) < .001f);
    assert(!z_spline_ribbon(&s, -1, 64, 1));
    assert(!z_spline_sample(&s, nan, nullptr, nullptr));
    ZScene scene = {};
    z_scene_init(&scene, "Level authoring");
    auto ground = z_entity_create(&scene, "Ground", 0);
    auto *g = z_entity_get(&scene, ground);
    z_entity_add_mesh(g, "primitive:plane");
    g->transform.scale = {30, 1};
    g->transform.scale_z = 30;
    assert(z_level_surface(&scene, {2, 10, 3}, {0, -1, 0}, 20, 0, &p, &t));
    assert(close(p.y, 0) && t.y > .99f);
    assert(!z_level_surface(&scene, {2, 10, 3}, {0, -1, 0}, 20, ground, &p, &t));
    auto parent = z_entity_create(&scene, "Parent", 0);
    auto child = z_entity_create(&scene, "Slope", parent);
    auto *d = z_entity_get(&scene, child);
    z_entity_add_mesh(d, "primitive:plane");
    d->transform.rot_x = 30;
    d->transform.scale = {3, 1};
    d->transform.scale_z = 3;
    d->transform.position.y = 3;
    assert(z_level_surface(&scene, {0, 10, 0}, {0, -1, 0}, 20, 0, &p, &t));
    assert(close(p.y, 3) && close(t.y, cosf(Z_PI / 6)));
    assert(z_level_surface(&scene, {0, 10, 0}, {0, -1, 0}, 20, parent, &p, &t) && close(p.y, 0));
    z_entity_get(&scene, parent)->active = false;
    assert(z_level_surface(&scene, {0, 10, 0}, {0, -1, 0}, 20, 0, &p, &t) && close(p.y, 0));
    ZScatterSettings scatter = {42, 256, {0, 0, 0}, {20, 20}, 10, 20, 20, -1, 1, .5f, 1.5f, .5f, 1, nullptr, 0, 0};
    ZScatterPoint a[256] = {}, c[256] = {};
    int count = z_level_scatter(&scene, &scatter, 0, a, 256), again = z_level_scatter(&scene, &scatter, 0, c, 256);
    assert(count > 128 && count == again && !memcmp(a, c, sizeof(a)));
    for (int i = 0; i < count; ++i) {
        assert(close(a[i].position.y, 0) && a[i].scale >= .5f && a[i].scale <= 1.5f);
        for (int j = 0; j < i; ++j)
            assert(z_v3_len(z_v3_sub(a[i].position, a[j].position)) >= .499f);
    }
    ZScatterAsset recipe = {};
    recipe.settings = scatter;
    strcpy(recipe.mesh, "primitive:cone");
    recipe.spline_spacing = 1;
    recipe.corridor_width = 2;
    assert(z_scatter_asset_save(&recipe, "level.zscatter"));
    ZScatterAsset recipe_read = {};
    assert(z_scatter_asset_load(&recipe_read, "level.zscatter"));
    assert(recipe_read.settings.seed == 42 && recipe_read.settings.mask == nullptr &&
           !strcmp(recipe_read.mesh, recipe.mesh));
    recipe.settings.density = nan;
    assert(!z_scatter_asset_save(&recipe, "level_invalid.zscatter"));
    unsigned char mask[4] = {0};
    scatter.mask = mask;
    scatter.mask_width = 2;
    scatter.mask_height = 2;
    assert(z_level_scatter(&scene, &scatter, 0, c, 256) == 0);
    scatter.mask = nullptr;
    scatter.max_scale = nan;
    assert(z_level_scatter(&scene, &scatter, 0, c, 256) == 0);
    auto terrain = z_entity_create(&scene, "Terrain", 0);
    d = z_entity_get(&scene, terrain);
    z_entity_add_terrain(d);
    auto &h = d->terrain;
    h.res = 17;
    h.size = {20, 10};
    h.height = 10;
    int r = z_terrain_resolution(&h);
    assert(r == 17);
    float *heights = z_terrain_heights(&h);
    for (int i = 0; i < r * r; ++i)
        heights[i] = .2f;
    z_terrain_mark_dirty(&h);
    assert(z_terrain_save_heights(&h, "level_before.zheight"));
    assert(z_terrain_sculpt(&h, 0, 0, 2, 2, 0, 0));
    assert(z_terrain_height_local(&h, 0, 0, &p.y, nullptr) && close(p.y, 4));
    assert(z_terrain_sculpt(&h, 0, 0, 2, 1, 2, 3));
    assert(z_terrain_height_local(&h, 0, 0, &p.y, nullptr) && close(p.y, 3));
    assert(z_terrain_sculpt(&h, 0, 0, 2, 1, 1, 0));
    assert(z_terrain_save_heights(&h, "level_after.zheight"));
    snprintf(h.heightmap, 256, "level_before.zheight");
    assert(z_terrain_height_local(&h, 0, 0, &p.y, nullptr) && close(p.y, 2));
    assert(!z_terrain_sculpt(&h, nan, 0, 1, 1, 0, 0));
    std::vector<unsigned char> weights(17 * 17 * 4);
    for (int i = 0; i < 17 * 17; ++i)
        weights[i * 4] = 255;
    assert(z_terrain_paint_weights(weights.data(), 17, h.size, 0, 0, 2, 1, 2));
    assert(weights[(8 * 17 + 8) * 4 + 2] == 255);
    assert(weights[0] == 255);
    for (int i = 0; i < 17 * 17; ++i)
        assert(weights[i * 4] + weights[i * 4 + 1] + weights[i * 4 + 2] + weights[i * 4 + 3] == 255);
    snprintf(h.layer_weights, 256, "Assets/weights.png");
    snprintf(h.layer_textures[2], 256, "Assets/rock.png");
    h.layer_tiling[2] = 8;
    z_entity_get(&scene, ground)->mask |= Z_COMP_LEVEL_SOURCE;
    snprintf(z_entity_get(&scene, ground)->level_source, 256, "Assets/source.zbrush");
    assert(z_scene_save(&scene, "level.zscene"));
    ZScene read = {};
    assert(z_scene_load(&read, "level.zscene"));
    auto *rd = z_entity_get(&read, z_scene_find_id(&read, d->persistent_id));
    assert(rd && !strcmp(rd->terrain.layer_weights, h.layer_weights) && rd->terrain.layer_tiling[2] == 8 &&
           !strcmp(rd->terrain.layer_textures[2], h.layer_textures[2]));
    auto copy_entity = z_entity_duplicate(&scene, ground);
    assert(!strcmp(z_entity_get(&scene, copy_entity)->level_source, "Assets/source.zbrush"));
    assert(z_prefab_save(&scene, ground, "level.zprefab"));
    auto prefab = z_prefab_instantiate(&read, "level.zprefab", 0);
    assert(prefab && (z_entity_get(&read, prefab)->mask & Z_COMP_LEVEL_SOURCE));
    assert(!strcmp(z_entity_get(&read, prefab)->level_source, "Assets/source.zbrush"));
    z_scene_free(&read);
    z_scene_free(&scene);
    z_terrain_cache_clear();
    // Multi-tile scene: removing a central obstacle preserves the rest of the tile grid.
    z_scene_init(&scene, "Regional navigation");
    ground = z_entity_create(&scene, "Floor", 0);
    g = z_entity_get(&scene, ground);
    z_entity_add_mesh(g, "primitive:plane");
    g->transform.scale = {50, 1};
    g->transform.scale_z = 50;
    auto wall = z_entity_create(&scene, "Obstacle", 0);
    d = z_entity_get(&scene, wall);
    z_entity_add_mesh(d, "primitive:cube");
    d->transform.scale = {2, 2};
    d->transform.scale_z = 2;
    d->transform.position.y = 1;
    auto config = z_poly_nav_defaults();
    config.cell = .3f;
    config.tile_cells = 32;
    auto *nav = z_poly_nav_build_scene(&scene, config);
    assert(nav && z_poly_nav_tiles(nav) > 16);
    int full = z_poly_nav_rebuilt_tiles(nav);
    z_entity_destroy(&scene, wall);
    auto start = std::chrono::steady_clock::now();
    auto *changed = z_poly_nav_rebuild_region(nav, &scene, {-1, 0, -1}, {1, 2, 1});
    assert(changed);
    int rebuilt = z_poly_nav_rebuilt_tiles(changed);
    assert(rebuilt > 0 && rebuilt < full);
    assert(z_poly_nav_tiles(changed) == z_poly_nav_tiles(nav));
    ZVec3 result;
    assert(z_poly_nav_nearest(changed, {0, 0, 0}, {1, 2, 1}, nullptr, &result));
    assert(z_poly_nav_save(changed, "level.znav"));
    auto *disk = z_poly_nav_load("level.znav");
    assert(disk && !z_poly_nav_rebuild_region(disk, &scene, {-1, 0, -1}, {1, 2, 1}));
    printf("Regional bake: %d / %d tiles, %.3f ms; entity %zu bytes; scatter %d instances\n", rebuilt, full,
           std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
           sizeof(ZEntityData), count);
    z_poly_nav_free(disk);
    z_poly_nav_free(changed);
    z_poly_nav_free(nav);
    z_scene_free(&scene);
    z_mesh_cache_clear();
    assert(z_poly_nav_allocated_bytes() == 0);
    puts("Level authoring CPU checks passed");
    return 0;
}
