/* Headless tilemap + particle checks. */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

int main(void) {
    /* ---- tile storage ---- */
    ZScene s; z_scene_init(&s, "t");
    ZEntity map = z_entity_create(&s, "Map", 0);
    ZEntityData *d = z_entity_get(&s, map);
    z_entity_add_tilemap(d, 6, 3);
    ZTilemap *t = &d->tilemap;
    CHECK(z_tilemap_get(t, 0, 0) == Z_TILE_EMPTY && z_tilemap_get(t, 99, 0) == Z_TILE_EMPTY, "new map is empty, outside is empty");
    for (int x = 0; x < 6; x++) z_tilemap_set(t, x, 0, 1);
    for (int y = 1; y < 3; y++) for (int x = 1; x <= 2; x++) z_tilemap_set(t, x, y, 1);
    z_tilemap_set_solid(t, 1, true);
    CHECK(!z_tilemap_set(t, 6, 0, 1) && !z_tilemap_set(t, 0, -1, 1), "set outside fails");
    ZRect rects[16];
    int n = z_tilemap_collision_rects(t, rects, 16);
    CHECK(n == 2, "collision rects merged to 2, got %d", n);
    CHECK(z_tilemap_collision_rects(t, NULL, 0) == 2, "count-only call");
    int changed = z_tilemap_flood_fill(t, 5, 2, 7);   /* the empty area above the ground */
    CHECK(changed == 6, "flood fill filled %d cells (8 empty, 2 of them walled off by the block)", changed);
    z_tilemap_resize(t, 8, 4);
    CHECK(t->width == 8 && t->height == 4 && z_tilemap_get(t, 1, 1) == 1 && z_tilemap_get(t, 7, 3) == Z_TILE_EMPTY, "resize keeps tiles");
    z_tilemap_resize(t, 2, 2);
    CHECK(z_tilemap_get(t, 1, 1) == 1 && z_tilemap_get(t, 3, 0) == Z_TILE_EMPTY, "shrink crops");
    z_tilemap_resize(t, 6, 3);

    /* ---- cell lookup follows the transform ---- */
    d->transform.position = (ZVec2){10, 20};
    d->tilemap.cell_size = 2;
    int cx, cy;
    CHECK(z_tilemap_cell_at(&s, map, (ZVec2){13, 25}, &cx, &cy) && cx == 1 && cy == 2, "cell_at with offset and cell size: %d %d", cx, cy);
    CHECK(!z_tilemap_cell_at(&s, map, (ZVec2){9, 25}, &cx, &cy), "outside");
    d->transform.position = (ZVec2){0, 0};
    d->tilemap.cell_size = 1;

    /* ---- deep copies own their tiles ---- */
    ZScene c; z_scene_init(&c, "c");
    z_scene_copy(&c, &s);
    z_tilemap_set(&z_entity_get(&c, map)->tilemap, 0, 0, 5);
    CHECK(z_tilemap_get(t, 0, 0) == 1, "copy does not alias the original");
    z_scene_free(&c);
    z_prefab_save(&s, map, "t_map.zprefab");
    ZEntity inst = z_prefab_instantiate(&s, "t_map.zprefab", 0);
    CHECK(inst && z_entity_get(&s, inst)->tilemap.tiles != z_entity_get(&s, map)->tilemap.tiles && z_tilemap_get(&z_entity_get(&s, inst)->tilemap, 1, 0) == 1, "prefab instance has its own tile buffer");
    z_entity_destroy(&s, inst);

    /* ---- save / load ---- */
    snprintf(d->tilemap.tileset, 256, "ts.png");
    d->tilemap.collide = true; d->tilemap.layer = 3;
    z_entity_add_particles(d);
    d->particles.rate = 12.5f; d->particles.angle = 33; d->particles.additive = false; d->particles.auto_destroy = true;
    snprintf(d->particles.texture, 256, "p.png");
    CHECK(z_scene_save(&s, "t_map.zscene"), "save");
    ZScene l; z_scene_init(&l, "l");
    CHECK(z_scene_load(&l, "t_map.zscene"), "load");
    const ZEntityData *ld = z_entity_get_const(&l, z_entity_handle(&l.slots[0], 0));
    CHECK(ld && (ld->mask & Z_COMP_TILEMAP) && ld->tilemap.width == 6 && ld->tilemap.height == 3 && ld->tilemap.collide && ld->tilemap.layer == 3 && !strcmp(ld->tilemap.tileset, "ts.png"), "tilemap header survives");
    bool same = ld != NULL;
    for (int y = 0; same && y < 3; y++) for (int x = 0; x < 6; x++) if (z_tilemap_get(&ld->tilemap, x, y) != z_tilemap_get(t, x, y)) same = false;
    CHECK(same, "all tiles survive (row order!)");
    CHECK(ld && z_tilemap_is_solid(&ld->tilemap, 1) && !z_tilemap_is_solid(&ld->tilemap, 2), "solid flags survive");
    CHECK(ld && (ld->mask & Z_COMP_PARTICLES) && ld->particles.rate == 12.5f && ld->particles.angle == 33 && ld->particles.auto_destroy && !ld->particles.additive && !strcmp(ld->particles.texture, "p.png"), "particle params survive");
    z_scene_free(&l);
    z_scene_free(&s);

    /* ---- auto-tiling ---- */
    {
        ZScene as; z_scene_init(&as, "a");
        ZEntity am = z_entity_create(&as, "A", 0);
        ZEntityData *ad = z_entity_get(&as, am);
        z_entity_add_tilemap(ad, 6, 6);
        ZTilemap *at = &ad->tilemap;
        at->terrains[0].enabled = true;
        snprintf(at->terrains[0].name, 16, "Grass");
        for (int i = 0; i < 16; i++) at->terrains[0].tiles[i] = (int16_t)(100 + i);   /* tile id encodes the neighbour mask */
        z_tilemap_paint_terrain(at, 3, 3, 0);
        CHECK(z_tilemap_get(at, 3, 3) == 100, "isolated cell has mask 0, got %d", z_tilemap_get(at, 3, 3));
        for (int y = 2; y <= 4; y++) for (int x = 2; x <= 4; x++) z_tilemap_paint_terrain(at, x, y, 0);
        CHECK(z_tilemap_get(at, 3, 3) == 115, "centre of a 3x3 block is fully connected (15), got %d", z_tilemap_get(at, 3, 3));
        CHECK(z_tilemap_get(at, 2, 2) == 100 + 3, "bottom-left corner connects N and E (mask 3), got %d", z_tilemap_get(at, 2, 2));
        CHECK(z_tilemap_get(at, 4, 4) == 100 + 12, "top-right corner connects S and W (mask 12), got %d", z_tilemap_get(at, 4, 4));
        CHECK(z_tilemap_get(at, 3, 4) == 100 + 14, "top edge connects E,S,W (mask 14), got %d", z_tilemap_get(at, 3, 4));
        z_tilemap_erase_terrain(at, 3, 3);
        CHECK(z_tilemap_get(at, 3, 3) == Z_TILE_EMPTY && z_tilemap_get(at, 3, 4) == 100 + 10, "erasing updates neighbours (top edge loses S: mask 10), got %d", z_tilemap_get(at, 3, 4));
        z_tilemap_set(at, 0, 0, 7);   /* a plain tile is not part of any terrain */
        CHECK(z_tilemap_terrain_of(at, 7) == -1 && z_tilemap_terrain_of(at, 105) == 0, "terrain_of");
        CHECK(z_scene_save(&as, "t_auto.zscene"), "save terrain scene");
        ZScene al; z_scene_init(&al, "l");
        CHECK(z_scene_load(&al, "t_auto.zscene"), "load terrain scene");
        const ZEntityData *dl = z_entity_get_const(&al, z_entity_handle(&al.slots[0], 0));
        CHECK(dl && dl->tilemap.terrains[0].enabled && !strcmp(dl->tilemap.terrains[0].name, "Grass") && dl->tilemap.terrains[0].tiles[9] == 109 && !dl->tilemap.terrains[1].enabled, "terrain definition survives save/load");
        z_scene_free(&al); z_scene_free(&as);
    }

    /* ---- physics against solid tiles ---- */
    {
        ZScene ps; z_scene_init(&ps, "p");
        ZEntity m = z_entity_create(&ps, "Ground", 0);
        ZEntityData *md = z_entity_get(&ps, m);
        z_entity_add_tilemap(md, 10, 2);
        md->tilemap.collide = true;
        z_tilemap_set_solid(&md->tilemap, 0, true);
        for (int x = 0; x < 10; x++) { z_tilemap_set(&md->tilemap, x, 0, 0); }
        ZEntity ball = z_entity_create(&ps, "ball", 0);
        ZEntityData *bd = z_entity_get(&ps, ball);
        bd->transform.position = (ZVec2){5, 4};
        z_entity_add_collider(bd); bd->collider.shape = Z_SHAPE_CIRCLE; bd->collider.radius = 0.5f;
        z_entity_add_rigidbody(bd);
        ZPhysicsWorld w; z_physics_init(&w);
        for (int i = 0; i < 240; i++) z_physics_update(&w, &ps, 1.0f / 60.0f);
        float y = z_entity_get(&ps, ball)->transform.position.y;
        printf("ball on tile ground rests at y=%.3f (expected 1.5)\n", y);
        CHECK(fabsf(y - 1.5f) < 0.06f, "ball should rest on the solid tiles, y=%f", y);
        /* empty (non-solid) tiles let it fall through */
        z_tilemap_set_solid(&z_entity_get(&ps, m)->tilemap, 0, false);
        for (int i = 0; i < 120; i++) z_physics_update(&w, &ps, 1.0f / 60.0f);
        CHECK(z_entity_get(&ps, ball)->transform.position.y < 0.0f, "non-solid tiles do not collide");
        z_physics_free(&w);
        z_scene_free(&ps);
    }

    /* ---- particles ---- */
    {
        ZScene ps; z_scene_init(&ps, "p");
        z_particles_reset();
        ZEntity e = z_entity_create(&ps, "Fountain", 0);
        ZEntityData *ed = z_entity_get(&ps, e);
        z_entity_add_particles(ed);
        z_particles_apply_preset(&ed->particles, Z_PARTICLES_FIRE);
        ed->particles.rate = 100; ed->particles.burst = 0; ed->particles.life_min = ed->particles.life_max = 0.5f; ed->particles.max_particles = 1000;
        for (int i = 0; i < 120; i++) z_particles_update(&ps, 1.0f / 60.0f, true);
        int steady = z_particles_count(e);
        printf("steady-state particles: %d (rate 100/s x 0.5 s life = ~50)\n", steady);
        CHECK(steady >= 45 && steady <= 55, "steady state count %d", steady);
        z_entity_get(&ps, e)->particles.playing = false;
        for (int i = 0; i < 40; i++) z_particles_update(&ps, 1.0f / 60.0f, true);
        CHECK(z_particles_count(e) == 0, "particles die out after the emitter stops, %d left", z_particles_count(e));

        z_particles_burst(&ps, e, 30);
        z_particles_update(&ps, 1.0f / 60.0f, true);
        CHECK(z_particles_count(e) == 30, "burst of 30 gives %d", z_particles_count(e));

        z_particles_apply_preset(&z_entity_get(&ps, e)->particles, Z_PARTICLES_EXPLOSION);   /* one-shot */
        ZParticles *q = &z_entity_get(&ps, e)->particles;
        q->auto_destroy = true; q->playing = true; q->time = 0;
        z_particles_restart(&ps, e);
        for (int i = 0; i < 6; i++) z_particles_update(&ps, 1.0f / 60.0f, true);
        CHECK(z_entity_valid(&ps, e) && z_particles_count(e) > 0, "explosion alive while particles fly");
        for (int i = 0; i < 120; i++) z_particles_update(&ps, 1.0f / 60.0f, true);
        CHECK(!z_entity_valid(&ps, e), "auto_destroy removes the finished emitter");
        z_particles_update(&ps, 1.0f / 60.0f, true);
        CHECK(z_particles_count(e) == 0, "state of the destroyed emitter is dropped");
        z_scene_free(&ps);
    }

    /* ---- script nodes: set tile / emit burst through the interpreter ---- */
    {
        ZGraph g; z_graph_init(&g, "tiles");
        int up = z_graph_add_node(&g, ZN_ON_UPDATE, 0, 0);
        int st = z_graph_add_node(&g, ZN_SET_TILE, 0, 0), bu = z_graph_add_node(&g, ZN_EMIT_BURST, 0, 0);
        snprintf(z_graph_find_node(&g, st)->text, 128, "Map");
        z_graph_find_node(&g, st)->defaults[1] = 2; z_graph_find_node(&g, st)->defaults[2] = 1; z_graph_find_node(&g, st)->defaults[3] = 9;
        snprintf(z_graph_find_node(&g, bu)->text, 128, "Sparks");
        z_graph_find_node(&g, bu)->defaults[1] = 12;
        z_graph_connect(&g, up, 0, st, 0);
        z_graph_connect(&g, st, 0, bu, 0);
        z_graph_save(&g, "t_tiles.zgraph");
        z_graph_free(&g);
        ZScene ps; z_scene_init(&ps, "p");
        ZEntity m = z_entity_create(&ps, "Map", 0);
        z_entity_add_tilemap(z_entity_get(&ps, m), 4, 4);
        ZEntity sp = z_entity_create(&ps, "Sparks", 0);
        z_entity_add_particles(z_entity_get(&ps, sp));
        z_entity_get(&ps, sp)->particles.playing = false;
        ZEntity scr = z_entity_create(&ps, "Script", 0);
        z_entity_get(&ps, scr)->mask |= Z_COMP_SCRIPT;
        snprintf(z_entity_get(&ps, scr)->script.graph, 256, "t_tiles.zgraph");
        ZInput in; memset(&in, 0, sizeof in);
        ZRuntime rt; z_runtime_init(&rt, &ps, &in);
        z_particles_reset();
        z_runtime_update(&rt, 1.0f / 60.0f);
        CHECK(z_tilemap_get(&z_entity_get(&ps, m)->tilemap, 2, 1) == 9, "Set Tile node painted the tile");
        CHECK(z_particles_count(sp) == 12, "Emit Burst node produced %d particles", z_particles_count(sp));
        z_runtime_free(&rt);
        z_scene_free(&ps);
    }

    printf(failures ? "%d FAILURES\n" : "tilemap+particles: all checks passed\n", failures);
    return failures != 0;
}
