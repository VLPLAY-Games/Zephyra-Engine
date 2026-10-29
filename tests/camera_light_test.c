/* Headless camera behaviour, light data and shadow geometry checks. */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.01f)

static ZEntity make_camera(ZScene *s, const char *name) {
    ZEntity e = z_entity_create(s, name, 0);
    ZEntityData *d = z_entity_get(s, e);
    d->mask |= Z_COMP_CAMERA;
    d->camera.ortho_size = 5;
    d->camera.primary = true;
    z_camera_defaults(&d->camera);
    return e;
}

int main(void) {
    ZScene s; z_scene_init(&s, "t");
    ZEntity target = z_entity_create(&s, "Hero", 0);
    ZEntity cam = make_camera(&s, "Cam");
    ZEntityData *cd = z_entity_get(&s, cam);

    /* ---- follow ---- */
    snprintf(cd->camera.follow, 64, "Hero");
    cd->camera.follow_speed = 0;   /* snap */
    z_entity_get(&s, target)->transform.position = (ZVec2){4, 3};
    z_cameras_update(&s, 1.0f / 60.0f, 16.0f / 9.0f);
    CHECK(NEAR(z_entity_get(&s, cam)->transform.position.x, 4) && NEAR(z_entity_get(&s, cam)->transform.position.y, 3), "snap follow");
    cd = z_entity_get(&s, cam);
    cd->camera.follow_speed = 5;
    cd->camera.follow_offset = (ZVec2){0, 1};
    z_entity_get(&s, target)->transform.position = (ZVec2){14, 3};
    z_cameras_update(&s, 0.1f, 16.0f / 9.0f);
    float x1 = z_entity_get(&s, cam)->transform.position.x;
    CHECK(x1 > 4 && x1 < 14, "smoothed follow moves part of the way: %g", x1);
    for (int i = 0; i < 200; i++) z_cameras_update(&s, 1.0f / 60.0f, 16.0f / 9.0f);
    CHECK(NEAR(z_entity_get(&s, cam)->transform.position.x, 14) && NEAR(z_entity_get(&s, cam)->transform.position.y, 4), "converges to target + offset");

    /* ---- dead zone ---- */
    cd = z_entity_get(&s, cam);
    cd->camera.follow_speed = 0;
    cd->camera.follow_offset = (ZVec2){0, 0};
    cd->camera.dead_zone = (ZVec2){2, 1};
    z_entity_get(&s, target)->transform.position = (ZVec2){15, 4};
    z_cameras_update(&s, 1.0f / 60.0f, 16.0f / 9.0f);
    CHECK(NEAR(z_entity_get(&s, cam)->transform.position.x, 14), "inside the dead zone the camera stays put");
    z_entity_get(&s, target)->transform.position = (ZVec2){20, 4};
    z_cameras_update(&s, 1.0f / 60.0f, 16.0f / 9.0f);
    CHECK(NEAR(z_entity_get(&s, cam)->transform.position.x, 18), "leaving the dead zone pulls the camera by the excess: %g", z_entity_get(&s, cam)->transform.position.x);

    /* ---- bounds ---- */
    cd = z_entity_get(&s, cam);
    cd->camera.dead_zone = (ZVec2){0, 0};
    cd->camera.use_bounds = true;
    cd->camera.bounds = (ZRect){-10, -5, 30, 12};   /* x -10..20, y -5..7 */
    z_entity_get(&s, target)->transform.position = (ZVec2){100, 100};
    z_cameras_update(&s, 1.0f / 60.0f, 2.0f);       /* half-height 5, half-width 10 */
    CHECK(NEAR(z_entity_get(&s, cam)->transform.position.x, 10) && NEAR(z_entity_get(&s, cam)->transform.position.y, 2), "view kept inside the bounds: %g %g", z_entity_get(&s, cam)->transform.position.x, z_entity_get(&s, cam)->transform.position.y);
    z_entity_get(&s, target)->transform.position = (ZVec2){-100, -100};
    z_cameras_update(&s, 1.0f / 60.0f, 2.0f);
    CHECK(NEAR(z_entity_get(&s, cam)->transform.position.x, 0) && NEAR(z_entity_get(&s, cam)->transform.position.y, 0), "lower bound");
    z_entity_get(&s, cam)->camera.bounds = (ZRect){-3, -2, 6, 4};   /* smaller than the view: centred */
    z_cameras_update(&s, 1.0f / 60.0f, 2.0f);
    CHECK(NEAR(z_entity_get(&s, cam)->transform.position.x, 0) && NEAR(z_entity_get(&s, cam)->transform.position.y, 0), "bounds smaller than the view centre the camera");

    /* ---- zoom ---- */
    cd = z_entity_get(&s, cam);
    cd->camera.use_bounds = false; cd->camera.follow[0] = 0;
    cd->camera.zoom_target = 8; cd->camera.zoom_speed = 0;
    z_cameras_update(&s, 1.0f / 60.0f, 1.0f);
    CHECK(NEAR(z_entity_get(&s, cam)->camera.ortho_size, 8) && z_entity_get(&s, cam)->camera.zoom_target == 0, "instant zoom");
    z_entity_get(&s, cam)->camera.zoom_target = 4; z_entity_get(&s, cam)->camera.zoom_speed = 6;
    z_cameras_update(&s, 0.1f, 1.0f);
    CHECK(z_entity_get(&s, cam)->camera.ortho_size < 8 && z_entity_get(&s, cam)->camera.ortho_size > 4, "eased zoom");

    /* ---- shake ---- */
    z_camera_shake(&s, cam, 0.7f);
    z_camera_shake(&s, cam, 0.7f);
    CHECK(NEAR(z_entity_get(&s, cam)->camera.trauma, 1.0f), "trauma is clamped to 1");
    float max_off = 0;
    for (int i = 0; i < 20; i++) {
        z_cameras_update(&s, 1.0f / 60.0f, 1.0f);
        max_off = fmaxf(max_off, fabsf(z_entity_get(&s, cam)->camera.shake_x) + fabsf(z_entity_get(&s, cam)->camera.shake_y));
    }
    CHECK(max_off > 0.05f && max_off < 2 * z_entity_get(&s, cam)->camera.shake_max + 0.001f, "shake produces a bounded offset (%g)", max_off);
    for (int i = 0; i < 200; i++) z_cameras_update(&s, 1.0f / 60.0f, 1.0f);
    CHECK(z_entity_get(&s, cam)->camera.trauma == 0 && NEAR(z_entity_get(&s, cam)->camera.shake_x, 0), "shake decays to nothing");
    z_entity_get(&s, cam)->camera.shake_x = 0.5f;
    ZMat4 vp = z_camera_view_proj(&s, cam, 1.0f);
    z_entity_get(&s, cam)->camera.shake_x = 0;
    ZMat4 vp0 = z_camera_view_proj(&s, cam, 1.0f);
    CHECK(fabsf(vp.m[12] - vp0.m[12]) > 0.01f, "the shake offset moves the view");

    /* ---- camera + light serialization ---- */
    cd = z_entity_get(&s, cam);
    snprintf(cd->camera.follow, 64, "Hero");
    cd->camera.follow_speed = 3.5f; cd->camera.dead_zone = (ZVec2){1.5f, 0.5f}; cd->camera.use_bounds = true; cd->camera.bounds = (ZRect){-9, -8, 40, 20};
    ZEntity lamp = z_entity_create(&s, "Lamp", 0);
    z_entity_add_light(z_entity_get(&s, lamp), Z_LIGHT_SPOT);
    z_entity_get(&s, lamp)->light.radius = 7.5f; z_entity_get(&s, lamp)->light.cone = 55; z_entity_get(&s, lamp)->light.shadows = true;
    ZEntity wall = z_entity_create(&s, "Wall", 0);
    z_entity_add_collider(z_entity_get(&s, wall));
    z_entity_get(&s, wall)->collider.casts_shadow = true;
    z_entity_get(&s, wall)->mask |= Z_COMP_SPRITE;
    z_entity_get(&s, wall)->sprite.unlit = true;
    CHECK(z_scene_save(&s, "t_cl.zscene"), "save");
    ZScene l; z_scene_init(&l, "l");
    CHECK(z_scene_load(&l, "t_cl.zscene"), "load");
    int ok = 0;
    for (int i = 0; i < l.count; i++) {
        const ZEntityData *d = &l.slots[i];
        if (!d->alive) continue;
        if ((d->mask & Z_COMP_CAMERA) && !strcmp(d->camera.follow, "Hero") && NEAR(d->camera.follow_speed, 3.5f) && NEAR(d->camera.dead_zone.x, 1.5f) && d->camera.use_bounds && NEAR(d->camera.bounds.w, 40)) ok |= 1;
        if ((d->mask & Z_COMP_LIGHT) && d->light.type == Z_LIGHT_SPOT && NEAR(d->light.radius, 7.5f) && NEAR(d->light.cone, 55) && d->light.shadows) ok |= 2;
        if ((d->mask & Z_COMP_COLLIDER) && d->collider.casts_shadow && d->sprite.unlit) ok |= 4;
    }
    CHECK(ok == 7, "camera rig, light and shadow/unlit flags survive save/load (%d)", ok);
    CHECK(z_scene_has_lights(&l), "scene with a light reports lighting");
    z_scene_free(&l);

    /* ---- shadow geometry ---- */
    ZVec2 square[4] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};    /* counter-clockwise */
    ZVec2 quads[4][4];
    int nq = z_shadow_volume((ZVec2){-5, 0}, 10, square, 4, quads);
    CHECK(nq == 1, "a light to the left of a square sees one edge, got %d quads", nq);
    if (nq == 1) {
        CHECK(NEAR(quads[0][0].x, -1) && NEAR(quads[0][1].x, -1), "the quad starts at the lit edge");
        CHECK(quads[0][2].x > 5 && quads[0][3].x > 5, "and is extruded away from the light (x=%g)", quads[0][2].x);
        CHECK(quads[0][2].y < quads[0][1].y - 1 && quads[0][3].y > quads[0][0].y + 1, "the volume widens behind the object (%g .. %g)", quads[0][2].y, quads[0][3].y);
    }
    nq = z_shadow_volume((ZVec2){-4, -4}, 10, square, 4, quads);
    CHECK(nq == 2, "a light at a corner direction sees two edges, got %d", nq);
    nq = z_shadow_volume((ZVec2){0, 0}, 10, square, 4, quads);
    CHECK(nq == 0, "a light inside the polygon casts no volume");

    z_scene_free(&s);
    printf(failures ? "%d FAILURES\n" : "camera+light: all checks passed\n", failures);
    return failures != 0;
}
