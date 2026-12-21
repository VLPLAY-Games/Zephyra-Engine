/* Generates a self-contained editable project in the CURRENT empty directory. */
#include "zephyra/zephyra.h"
#include <filesystem>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cassert>
static void image(const char *path, int n, const std::vector<unsigned char> &rgba) {
    FILE *f = fopen(path, "wb");
    assert(f);
    unsigned char h[18] = {0};
    h[2] = 2;
    h[12] = n & 255;
    h[13] = n >> 8;
    h[14] = n & 255;
    h[15] = n >> 8;
    h[16] = 32;
    h[17] = 40;
    fwrite(h, 1, 18, f);
    for (int i = 0; i < n * n; ++i) {
        unsigned char p[4] = {rgba[i * 4 + 2], rgba[i * 4 + 1], rgba[i * 4], rgba[i * 4 + 3]};
        fwrite(p, 1, 4, f);
    }
    fclose(f);
}
int main() {
    if (std::filesystem::exists("Level-Tools.zproject")) {
        fprintf(stderr, "Use an empty directory; existing demo was kept.\n");
        return 1;
    }
    std::filesystem::create_directories("Assets/Level");
    std::filesystem::create_directories("Assets/Scenes");
    ZScene scene = {};
    z_scene_init(&scene, "Level tools demo");
    auto e = z_entity_create(&scene, "Sculpted terrain", 0);
    auto *d = z_entity_get(&scene, e);
    z_entity_add_terrain(d);
    auto &terrain = d->terrain;
    terrain.res = 33;
    terrain.size = {32, 24};
    terrain.height = 4;
    terrain.seed = 123;
    z_terrain_sculpt(&terrain, -6, 2, 5, 1.2f, 0, 0);
    z_terrain_sculpt(&terrain, 4, 0, 3, 1, 2, 1.4f);
    assert(z_terrain_save_heights(&terrain, "Assets/Level/land.zheight"));
    strcpy(terrain.heightmap, "Assets/Level/land.zheight");
    std::vector<unsigned char> weights(64 * 64 * 4);
    for (int i = 0; i < 64 * 64; i++)
        weights[i * 4] = 255;
    z_terrain_paint_weights(weights.data(), 64, terrain.size, 0, 0, 7, 1, 1);
    z_terrain_paint_weights(weights.data(), 64, terrain.size, -6, 2, 3, 1, 2);
    image("Assets/Level/weights.tga", 64, weights);
    strcpy(terrain.layer_weights, "Assets/Level/weights.tga");
    const unsigned char colors[4][3] = {{90, 140, 60}, {155, 125, 85}, {100, 105, 110}, {220, 225, 230}};
    for (int k = 0; k < 4; k++) {
        std::vector<unsigned char> px(8 * 8 * 4);
        for (int i = 0; i < 64; i++) {
            for (int c = 0; c < 3; c++)
                px[i * 4 + c] = colors[k][c] + (i % 3) * 3;
            px[i * 4 + 3] = 255;
        }
        char path[128];
        snprintf(path, sizeof path, "Assets/Level/layer%d.tga", k);
        image(path, 8, px);
        strcpy(terrain.layer_textures[k], path);
        terrain.layer_tiling[k] = 12;
    }
    auto *brush = z_brush_cube();
    assert(z_brush_inset(brush, 5, .25f) && z_brush_extrude(brush, 5, 1.5f));
    assert(z_brush_save(brush, "Assets/Level/tower.zbrush"));
    auto *mesh = z_brush_build(brush, 1);
    assert(z_level_save_obj(mesh, "Assets/Level/tower.obj"));
    z_mesh_free(mesh);
    z_brush_free(brush);
    e = z_entity_create(&scene, "Editable tower", 0);
    d = z_entity_get(&scene, e);
    z_entity_add_mesh(d, "Assets/Level/tower.obj");
    d->mask |= Z_COMP_LEVEL_SOURCE;
    strcpy(d->level_source, "Assets/Level/tower.zbrush");
    d->transform.position = {4, 2};
    d->transform.scale = {3, 3};
    d->transform.scale_z = 3;
    z_entity_add_collider3d(d, Z_SHAPE3_BOX);
    d->collider3d.size = {1, 2.5f, 1};
    d->collider3d.offset = {0, .75f, 0};
    ZSpline spline = {};
    spline.count = 4;
    spline.points[0] = {-12, 4, 6};
    spline.points[1] = {-4, 4, 3};
    spline.points[2] = {4, 4, 5};
    spline.points[3] = {12, 4, 0};
    spline.ribbon_width = 1.5f;
    spline.uv_per_unit = 1;
    spline.subdivisions = 96;
    assert(z_spline_save(&spline, "Assets/Level/path.zspline"));
    mesh = z_spline_ribbon(&spline, 1.5f, 96, 1);
    assert(z_level_save_obj(mesh, "Assets/Level/path.obj"));
    z_mesh_free(mesh);
    e = z_entity_create(&scene, "Editable spline ribbon", 0);
    d = z_entity_get(&scene, e);
    z_entity_add_mesh(d, "Assets/Level/path.obj");
    d->mask |= Z_COMP_LEVEL_SOURCE;
    strcpy(d->level_source, "Assets/Level/path.zspline");
    d->mesh.color = {.65f, .4f, .15f, 1};
    auto root = z_entity_create(&scene, "Seeded trees", 0);
    ZScatterSettings settings = {123, 180, {0, 0, 0}, {28, 20}, 20, 40, 50, 0, 4, .5f, 1.2f, 1, 1, nullptr, 0, 0};
    ZScatterAsset recipe = {};
    recipe.settings = settings;
    recipe.spline_spacing = 1;
    recipe.corridor_width = 1;
    strcpy(recipe.mesh, "primitive:cone");
    assert(z_scatter_asset_save(&recipe, "Assets/Level/trees.zscatter"));
    auto *root_data = z_entity_get(&scene, root);
    root_data->mask |= Z_COMP_LEVEL_SOURCE;
    strcpy(root_data->level_source, "Assets/Level/trees.zscatter");
    ZScatterPoint points[180];
    int count = z_level_scatter(&scene, &settings, root, points, 180);
    for (int i = 0; i < count; i++) {
        e = z_entity_create(&scene, "Tree", root);
        d = z_entity_get(&scene, e);
        z_entity_add_mesh(d, "primitive:cone");
        d->mesh.color = {.09f, .3f, .12f, 1};
        d->mesh.optimization.max_distance = 100;
        d->mesh.optimization.stream_textures = true;
        d->transform.position = {points[i].position.x, points[i].position.y + points[i].scale};
        d->transform.z = points[i].position.z;
        d->transform.scale = {points[i].scale, points[i].scale * 2};
        d->transform.scale_z = points[i].scale;
        d->transform.rot_y = points[i].yaw;
    }
    e = z_entity_create(&scene, "Sun", 0);
    d = z_entity_get(&scene, e);
    z_entity_add_light(d, Z_LIGHT_DIRECTIONAL);
    d->transform.rot_x = -50;
    d->transform.rot_y = -25;
    d->light.intensity = 2;
    e = z_entity_create(&scene, "Camera", 0);
    d = z_entity_get(&scene, e);
    d->mask |= Z_COMP_CAMERA;
    d->camera.primary = true;
    d->camera.perspective = true;
    d->camera.fov = 55;
    d->camera.near_clip = .1f;
    d->camera.far_clip = 200;
    d->camera.clear_color = {.05f, .08f, .12f, 1};
    d->transform.position = {0, 22};
    d->transform.z = 30;
    d->transform.rot_x = -35;
    ZProjectSettings project;
    z_project_settings_default(&project);
    strcpy(project.name, "Level tools");
    strcpy(project.template_id, "3d_empty");
    project.icon[0] = 0;
    strcpy(project.start_scene, "Assets/Scenes/Main.zscene");
    assert(z_project_settings_save(&project, "Level-Tools.zproject"));
    assert(z_scene_save(&scene, "Assets/Scenes/Main.zscene"));
    printf("Created editable level demo: %d trees, sculpted/layered terrain, brush and spline.\n", count);
    z_scene_free(&scene);
    z_terrain_cache_clear();
    z_mesh_cache_clear();
    return 0;
}
