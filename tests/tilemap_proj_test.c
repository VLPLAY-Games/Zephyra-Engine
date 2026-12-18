/* Isometric and hexagonal tilemaps: cell <-> local mapping, collision boxes, serialization. */
#include <stdio.h>
#include "zephyra/tilemap.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

int main(void) {
    for (int proj = 0; proj < 3; proj++) {
        ZTilemap t = {0};
        z_tilemap_init(&t, 9, 7);
        t.cell_size = 2.0f; t.projection = proj;
        int bad = 0;
        for (int y = 0; y < t.height; y++)
            for (int x = 0; x < t.width; x++) {
                ZVec2 c = z_tilemap_cell_center(&t, x, y);
                int cx, cy;
                if (!z_tilemap_local_to_cell(&t, c, &cx, &cy) || cx != x || cy != y) bad++;
                /* a point slightly off the centre stays in the same cell */
                ZVec2 q = {c.x + 0.1f * t.cell_size, c.y - 0.05f * t.cell_size};
                if (!z_tilemap_local_to_cell(&t, q, &cx, &cy) || cx != x || cy != y) bad++;
            }
        CHECK(bad == 0, "projection %d: %d cells do not round-trip", proj, bad);
        int cx, cy;
        CHECK(!z_tilemap_local_to_cell(&t, (ZVec2){-50, -50}, &cx, &cy) && !z_tilemap_local_to_cell(&t, (ZVec2){500, 500}, &cx, &cy), "outside the map (%d)", proj);
        z_tilemap_set_solid(&t, 1, true);
        z_tilemap_set(&t, 3, 3, 1); z_tilemap_set(&t, 4, 3, 1);
        ZRect r[8];
        int n = z_tilemap_collision_rects(&t, r, 8);
        CHECK(proj == 0 ? n == 1 : n == 2, "collision rects for projection %d: %d", proj, n);
        if (proj == 1) {
            ZVec2 c = z_tilemap_cell_center(&t, 3, 3);
            CHECK(fabsf((r[0].x + r[0].w * 0.5f) * t.cell_size - c.x) < 1e-4f && fabsf((r[0].y + r[0].h * 0.5f) * t.cell_size - c.y) < 1e-4f, "iso box is centred on the cell");
        }
        z_tilemap_free(&t);
    }
    { /* iso layout facts */
        ZTilemap t = {0}; z_tilemap_init(&t, 4, 4); t.cell_size = 4; t.projection = Z_TILEMAP_ISO;
        ZVec2 a = z_tilemap_cell_center(&t, 0, 0), b = z_tilemap_cell_center(&t, 1, 0), c = z_tilemap_cell_center(&t, 0, 1);
        CHECK(b.x > a.x && b.y > a.y && c.x < a.x && c.y > a.y, "x goes right/up, y goes left/up");
        z_tilemap_free(&t);
    }
    { /* scene round trip */
        ZScene s; z_scene_init(&s, "t");
        ZEntity e = z_entity_create(&s, "iso", 0);
        z_entity_add_tilemap(z_entity_get(&s, e), 4, 4);
        z_entity_get(&s, e)->tilemap.projection = Z_TILEMAP_HEX;
        z_scene_save(&s, "proj.zscene");
        ZScene l; z_scene_init(&l, "x");
        z_scene_load(&l, "proj.zscene");
        CHECK(z_entity_get_const(&l, z_scene_find_name(&l, "iso"))->tilemap.projection == Z_TILEMAP_HEX, "projection round trip");
        remove("proj.zscene");
        z_scene_free(&s); z_scene_free(&l);
    }
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("tilemap projection tests passed\n");
    return 0;
}
