/* Path finding, localization, post-processing data and the nodes that use them. */
#include <stdio.h>
#include "zephyra/animation.h"
#include "zephyra/tilemap.h"
#include "zephyra/script.h"
#include "zephyra/pathfinding.h"
#include "zephyra/localization.h"
#include "zephyra/postfx.h"
#include "zephyra/project.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

int main(void) {
    { /* A*: a wall with one gap */
        ZPathGrid g;
        z_path_grid_init(&g, 10, 10, 1.0f, (ZVec2){0, 0});
        for (int y = 0; y < 10; y++) if (y != 8) z_path_grid_set_blocked(&g, 5, y, true);
        ZVec2 pts[64];
        int n = z_path_find(&g, (ZVec2){0.5f, 0.5f}, (ZVec2){9.5f, 0.5f}, true, false, pts, 64);
        CHECK(n > 10, "detour through the gap, n=%d", n);
        bool through_gap = false;
        for (int i = 0; i < n; i++) if ((int)pts[i].x == 5) through_gap = (int)pts[i].y == 8;
        CHECK(through_gap, "path crosses the wall at the gap");
        CHECK(pts[0].x == 0.5f && pts[0].y == 0.5f && pts[n - 1].x == 9.5f, "starts and ends at the cell centres");
        int ns = z_path_find(&g, (ZVec2){0.5f, 0.5f}, (ZVec2){9.5f, 0.5f}, true, true, pts, 64);
        CHECK(ns >= 3 && ns < n, "smoothing drops waypoints (%d -> %d)", n, ns);
        z_path_grid_set_blocked(&g, 5, 8, true);
        CHECK(z_path_find(&g, (ZVec2){0.5f, 0.5f}, (ZVec2){9.5f, 0.5f}, true, true, pts, 64) == 0, "sealed wall: no path");
        CHECK(z_path_find(&g, (ZVec2){0.5f, 0.5f}, (ZVec2){5.5f, 3.5f}, true, true, pts, 64) == 0, "target inside a wall: no path");
        z_path_grid_free(&g);

        /* no diagonal squeeze between two touching blocks */
        z_path_grid_init(&g, 3, 3, 1.0f, (ZVec2){0, 0});
        z_path_grid_set_blocked(&g, 1, 0, true); z_path_grid_set_blocked(&g, 0, 1, true);
        CHECK(z_path_find(&g, (ZVec2){0.5f, 0.5f}, (ZVec2){2.5f, 2.5f}, true, false, pts, 64) == 0, "corner cutting refused");
        z_path_grid_free(&g);

        /* big open grid stays fast */
        z_path_grid_init(&g, 300, 300, 0.5f, (ZVec2){-10, -10});
        double t0 = z_time_now();
        int big = z_path_find(&g, (ZVec2){-9.7f, -9.7f}, (ZVec2){139.0f, 139.0f}, true, true, pts, 64);
        printf("300x300 path: %.1f ms, %d waypoints\n", (z_time_now() - t0) * 1000, big);
        CHECK(big >= 2, "path over a big grid");
        z_path_grid_free(&g);
    }
    { /* grid from a tilemap and colliders */
        ZScene s; z_scene_init(&s, "t");
        ZEntity map = z_entity_create(&s, "Map", 0);
        ZEntityData *md = z_entity_get(&s, map);
        z_entity_add_tilemap(md, 8, 6);
        md->tilemap.cell_size = 1.0f;
        md->transform.position = (ZVec2){10, 20};
        z_tilemap_set_solid(&md->tilemap, 3, true);
        for (int y = 0; y < 5; y++) z_tilemap_set(&md->tilemap, 4, y, 3);
        ZPathGrid g;
        CHECK(z_path_grid_from_tilemap(&g, &s, map), "grid from tilemap");
        CHECK(g.width == 8 && z_path_grid_is_blocked(&g, 4, 2) && !z_path_grid_is_blocked(&g, 4, 5) && g.origin.x == 10, "solid tiles are blocked");
        ZVec2 pts[64];
        int n = z_path_find(&g, (ZVec2){10.5f, 20.5f}, (ZVec2){17.5f, 20.5f}, true, true, pts, 64);
        CHECK(n >= 3, "path around the tile wall, n=%d", n);
        z_path_grid_free(&g);

        ZPathGrid h;
        z_path_grid_init(&h, 6, 6, 1, (ZVec2){0, 0});
        ZEntity crate = z_entity_create(&s, "crate", 0);
        z_entity_get(&s, crate)->transform.position = (ZVec2){3, 3};
        z_entity_add_collider(z_entity_get(&s, crate));
        z_path_grid_block_colliders(&h, &s);
        CHECK(z_path_grid_is_blocked(&h, 2, 2) || z_path_grid_is_blocked(&h, 3, 3), "collider blocks cells");
        z_path_grid_free(&h);

        /* script node: walk around the wall */
        ZGraph gr; z_graph_init(&gr, "p");
        int upd = z_graph_add_node(&gr, ZN_ON_UPDATE, 0, 0), mv = z_graph_add_node(&gr, ZN_MOVE_ALONG_PATH, 0, 0);
        ZGraphNode *mn = z_graph_find_node(&gr, mv);
        snprintf(mn->text, 128, "Map"); mn->defaults[1] = 17.5f; mn->defaults[2] = 20.5f; mn->defaults[3] = 4;
        z_graph_connect(&gr, upd, 0, mv, 0);
        z_graph_save(&gr, "path.zgraph"); z_graph_free(&gr);
        ZEntity walker = z_entity_create(&s, "walker", 0);
        ZEntityData *wd = z_entity_get(&s, walker);
        wd->transform.position = (ZVec2){10.5f, 20.5f};
        z_entity_add_rigidbody(wd); wd->body.type = Z_BODY_KINEMATIC;
        wd->mask |= Z_COMP_SCRIPT;
        snprintf(wd->script.graph, sizeof wd->script.graph, "path.zgraph");
        ZPhysicsWorld pw; z_physics_init(&pw);
        ZRuntime rt; z_runtime_init(&rt, &s, NULL);
        z_runtime_update(&rt, 1.0f / 60.0f);
        z_physics_update(&pw, &s, 1.0f / 60.0f);
        CHECK(z_entity_get(&s, walker)->body.velocity.y > 0.5f, "first step heads up towards the gap, v=(%f,%f)", z_entity_get(&s, walker)->body.velocity.x, z_entity_get(&s, walker)->body.velocity.y);
        for (int i = 0; i < 900; i++) { z_runtime_update(&rt, 1.0f / 60.0f); z_physics_update(&pw, &s, 1.0f / 60.0f); }
        ZVec2 end = z_entity_get(&s, walker)->transform.position;
        CHECK(fabsf(end.x - 17.5f) < 0.3f && fabsf(end.y - 20.5f) < 0.3f, "walker reached the goal, at (%f,%f)", end.x, end.y);
        z_physics_free(&pw);
        z_runtime_free(&rt);
        remove("path.zgraph");
        z_scene_free(&s);
    }
    { /* localization */
        const char *table = "ZLOC 1\nlanguages en ru de\n\"menu.start\" \"Start\" \"Старт\" \"Spiel starten\"\n\"menu.quit\" \"Quit\" \"Выход\" \"\"\n\"only.en\" \"English only\" \"\" \"\"\n\"multi\" \"Line 1\\nLine \\\"2\\\"\" \"\" \"\"\n";
        z_write_file("loc_test.zloc", table, strlen(table));
        CHECK(z_loc_load("loc_test.zloc"), "load table");
        CHECK(z_loc_language_count() == 3 && !strcmp(z_loc_language(), "en"), "languages, default is the first");
        CHECK(!strcmp(z_loc_get("menu.start"), "Start"), "english");
        CHECK(z_loc_set_language("ru") && !strcmp(z_loc_get("menu.start"), "Старт"), "russian");
        CHECK(!strcmp(z_loc_get("only.en"), "English only"), "falls back to the first language");
        CHECK(z_loc_set_language("de") && !strcmp(z_loc_get("menu.quit"), "Quit"), "empty translation falls back");
        CHECK(!strcmp(z_loc_get("no.such.key"), "no.such.key"), "unknown key is returned as is");
        CHECK(!z_loc_set_language("fr") && !strcmp(z_loc_language(), "de"), "unknown language refused");
        CHECK(!strcmp(z_loc_text("#menu.start"), "Spiel starten") && !strcmp(z_loc_text("plain"), "plain"), "#key syntax");
        CHECK(!strcmp(z_loc_get("multi"), "Line 1\nLine \"2\""), "escapes");
        CHECK(z_loc_load("loc_test.zloc") && !strcmp(z_loc_language(), "de"), "reload keeps the language");
        z_loc_clear();
        CHECK(!strcmp(z_loc_get("menu.start"), "menu.start"), "cleared");
        remove("loc_test.zloc");
        ZProjectSettings st;
        z_project_settings_default(&st);
        snprintf(st.localization, sizeof st.localization, "Assets/s.zloc"); snprintf(st.language, sizeof st.language, "ru");
        z_project_settings_save(&st, "loc.zproject");
        ZProjectSettings l;
        CHECK(z_project_settings_load(&l, "loc.zproject") && !strcmp(l.localization, "Assets/s.zloc") && !strcmp(l.language, "ru"), "settings round trip");
        remove("loc.zproject");
    }
    { /* post-processing */
        ZPostFX fx;
        z_postfx_defaults(&fx);
        ZColor c = z_postfx_grade(&fx, (ZColor){0.3f, 0.5f, 0.7f, 1});
        CHECK(fabsf(c.r - 0.3f) < 1e-5f && fabsf(c.b - 0.7f) < 1e-5f, "neutral grading changes nothing");
        fx.saturation = 0;
        c = z_postfx_grade(&fx, (ZColor){1, 0, 0, 1});
        CHECK(fabsf(c.r - c.g) < 1e-5f && fabsf(c.r - 0.299f) < 1e-3f, "zero saturation is grey");
        fx.saturation = 1; fx.brightness = 0.2f; fx.tint = (ZColor){1, 0.5f, 1, 1};
        c = z_postfx_grade(&fx, (ZColor){0.3f, 0.3f, 0.3f, 1});
        CHECK(fabsf(c.r - 0.5f) < 1e-5f && fabsf(c.g - 0.25f) < 1e-5f, "brightness then tint");
        ZScene s; z_scene_init(&s, "t");
        ZEntity cam = z_entity_create(&s, "cam", 0);
        ZEntityData *cd = z_entity_get(&s, cam);
        cd->mask |= Z_COMP_CAMERA;
        cd->camera.ortho_size = 5; cd->camera.primary = true;
        z_camera_defaults(&cd->camera);
        cd->camera.fx.enabled = true; cd->camera.fx.bloom = true; cd->camera.fx.vignette = 0.6f; cd->camera.fx.pixelate = 4;
        cd->camera.fx.tint = (ZColor){1, 0.9f, 0.8f, 1};
        z_scene_save(&s, "fx.zscene");
        ZScene l; z_scene_init(&l, "x");
        CHECK(z_scene_load(&l, "fx.zscene"), "load");
        const ZPostFX *f = &z_entity_get_const(&l, z_scene_find_name(&l, "cam"))->camera.fx;
        CHECK(f->enabled && f->bloom && f->vignette == 0.6f && f->pixelate == 4 && f->tint.g == 0.9f && f->saturation == 1.0f && f->bloom_threshold == 0.7f, "post-processing round trip");
        remove("fx.zscene");
        { /* extra views */
            ZCamera c; memset(&c, 0, sizeof c);
            z_camera_defaults(&c);
            ZRect full = z_camera_viewport_pixels(&c, 800, 600);
            CHECK(full.x == 0 && full.w == 800 && full.h == 600, "no extra view: full screen");
            c.viewport_enabled = true; c.viewport = (ZRect){0.5f, 0.25f, 0.5f, 0.5f};
            ZRect r = z_camera_viewport_pixels(&c, 800, 600);
            CHECK(r.x == 400 && r.y == 150 && r.w == 400 && r.h == 300, "viewport pixels %g %g %g %g", r.x, r.y, r.w, r.h);
            c.viewport = (ZRect){0.9f, 0.9f, 0.5f, 0.5f};
            r = z_camera_viewport_pixels(&c, 800, 600);
            CHECK(r.x + r.w <= 800 && r.y + r.h <= 600, "viewport clamped to the screen");
            ZEntityData *cdd = z_entity_get(&s, cam);
            cdd->camera.viewport_enabled = true; cdd->camera.viewport = (ZRect){0.1f, 0.2f, 0.3f, 0.4f}; cdd->camera.depth = 2; cdd->camera.border = true;
            z_scene_save(&s, "view.zscene");
            ZScene vl; z_scene_init(&vl, "x");
            CHECK(z_scene_load(&vl, "view.zscene"), "load views");
            const ZCamera *vc = &z_entity_get_const(&vl, z_scene_find_name(&vl, "cam"))->camera;
            CHECK(vc->viewport_enabled && vc->viewport.w == 0.3f && vc->depth == 2 && vc->border, "camera view round trip");
            remove("view.zscene");
            z_scene_free(&vl);
        }
        z_scene_free(&s); z_scene_free(&l);
    }
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("path, localization and post-processing tests passed\n");
    return 0;
}
