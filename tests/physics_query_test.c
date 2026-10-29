/* Layers, one-way platforms, raycasts, overlap queries, tags and the broad phase. */
#include <stdio.h>
#include "zephyra/physics.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

static ZEntity make_box(ZScene *s, const char *name, float x, float y, float w, float h, ZBodyType type) {
    ZEntity e = z_entity_create(s, name, 0);
    ZEntityData *d = z_entity_get(s, e);
    d->transform.position = (ZVec2){x, y};
    z_entity_add_collider(d);
    d->collider.size = (ZVec2){w, h};
    z_entity_add_rigidbody(d);
    d->body.type = type;
    return e;
}

int main(void) {
    ZPhysicsWorld w;
    z_physics_init(&w);

    { /* layers: a box on layer 1 that ignores layer 0 falls through the ground */
        ZScene s; z_scene_init(&s, "t");
        make_box(&s, "ground", 0, -5, 20, 1, Z_BODY_STATIC);
        ZEntity ghost = make_box(&s, "ghost", 0, 0, 1, 1, Z_BODY_DYNAMIC);
        ZEntity solid = make_box(&s, "solid", 5, 0, 1, 1, Z_BODY_DYNAMIC);
        ZEntityData *g = z_entity_get(&s, ghost);
        g->collider.layer = 1; g->collider.mask = ~1u;
        for (int i = 0; i < 240; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(z_entity_get(&s, ghost)->transform.position.y < -8.0f, "ghost should fall through, y=%f", z_entity_get(&s, ghost)->transform.position.y);
        CHECK(fabsf(z_entity_get(&s, solid)->transform.position.y + 4.0f) < 0.05f, "solid should rest on the ground");
        z_scene_free(&s);
    }
    { /* one-way platform: passes from below, catches from above */
        ZScene s; z_scene_init(&s, "t");
        ZEntity plat = make_box(&s, "plat", 0, 0, 6, 0.4f, Z_BODY_STATIC);
        z_entity_get(&s, plat)->collider.one_way = true;
        ZEntity up = make_box(&s, "up", -1, -3, 1, 1, Z_BODY_DYNAMIC);
        z_entity_get(&s, up)->body.velocity = (ZVec2){0, 14};
        ZEntity down = make_box(&s, "down", 1.5f, 3, 1, 1, Z_BODY_DYNAMIC);
        for (int i = 0; i < 240; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(fabsf(z_entity_get(&s, up)->transform.position.y - 0.7f) < 0.06f, "box thrown up through the platform lands on top of it, y=%f", z_entity_get(&s, up)->transform.position.y);
        CHECK(fabsf(z_entity_get(&s, down)->transform.position.y - 0.7f) < 0.06f, "box falling from above should stand on the platform, y=%f", z_entity_get(&s, down)->transform.position.y);
        z_scene_free(&s);
    }
    { /* raycast and overlap */
        ZScene s; z_scene_init(&s, "t");
        ZEntity wall = make_box(&s, "wall", 10, 0, 2, 10, Z_BODY_STATIC);
        ZEntity ball = z_entity_create(&s, "ball", 0);
        ZEntityData *b = z_entity_get(&s, ball);
        b->transform.position = (ZVec2){4, 0};
        z_entity_add_collider(b);
        b->collider.shape = Z_SHAPE_CIRCLE; b->collider.radius = 0.5f;
        b->collider.layer = 2;
        ZRayHit h;
        CHECK(z_physics_raycast(&s, (ZVec2){0, 0}, (ZVec2){1, 0}, 100, ~0u, 0, &h), "ray should hit");
        CHECK(h.entity == ball && fabsf(h.distance - 3.5f) < 1e-3f && h.normal.x < -0.99f, "ray hits the ball first, d=%f", h.distance);
        CHECK(z_physics_raycast(&s, (ZVec2){0, 0}, (ZVec2){1, 0}, 100, ~(1u << 2), 0, &h) && h.entity == wall && fabsf(h.distance - 9.0f) < 1e-3f,
              "with the ball's layer masked out the ray reaches the wall at 9, got %f", h.distance);
        CHECK(!z_physics_raycast(&s, (ZVec2){0, 0}, (ZVec2){1, 0}, 5, ~(1u << 2), 0, &h), "wall is out of range");
        CHECK(!z_physics_raycast(&s, (ZVec2){0, 20}, (ZVec2){1, 0}, 100, ~0u, 0, &h), "ray above everything misses");
        ZEntity out[8];
        CHECK(z_physics_overlap_circle(&s, (ZVec2){4.4f, 0}, 0.3f, ~0u, out, 8) == 1 && out[0] == ball, "circle overlaps the ball");
        CHECK(z_physics_overlap_circle(&s, (ZVec2){7, 0}, 0.3f, ~0u, out, 8) == 0, "nothing at x=7");
        CHECK(z_physics_overlap_box(&s, (ZVec2){9.2f, 3}, (ZVec2){0.5f, 0.5f}, 30, ~0u, out, 8) == 1 && out[0] == wall, "box overlaps the wall");
        z_scene_free(&s);
    }
    { /* tags survive a save and are searchable */
        ZScene s; z_scene_init(&s, "t");
        for (int i = 0; i < 3; i++) {
            ZEntity e = z_entity_create(&s, "coin", 0);
            snprintf(z_entity_get(&s, e)->tag, 32, "pickup");
        }
        ZEntity p = z_entity_create(&s, "player", 0);
        ZEntityData *pd = z_entity_get(&s, p);
        z_entity_add_collider(pd);
        pd->collider.layer = 3; pd->collider.mask = 0x35; pd->collider.one_way = true;
        z_scene_save(&s, "phys_query.zscene");
        ZScene l; z_scene_init(&l, "x");
        CHECK(z_scene_load(&l, "phys_query.zscene"), "load");
        ZEntity found[8];
        CHECK(z_scene_find_tag(&l, "pickup", found, 8) == 3, "three pickups");
        ZEntity lp = z_scene_find_name(&l, "player");
        ZEntityData *ld = z_entity_get(&l, lp);
        CHECK(ld && ld->collider.layer == 3 && ld->collider.mask == 0x35 && ld->collider.one_way, "layer data round-trips");
        remove("phys_query.zscene");
        z_scene_free(&s); z_scene_free(&l);
    }
    { /* broad phase: 600 bodies stay stable and fast */
        ZScene s; z_scene_init(&s, "t");
        make_box(&s, "ground", 0, -1, 200, 2, Z_BODY_STATIC);
        for (int i = 0; i < 600; i++) {
            ZEntity e = make_box(&s, "b", (float)(i % 60) * 1.5f - 45.0f, 1.0f + (float)(i / 60) * 1.2f, 1, 1, Z_BODY_DYNAMIC);
            (void)e;
        }
        double t0 = z_time_now();
        for (int i = 0; i < 120; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        double dt = z_time_now() - t0;
        printf("600 bodies, 120 steps: %.1f ms\n", dt * 1000);
        int bad = 0;
        for (int i = 0; i < s.count; i++) if (s.slots[i].alive && s.slots[i].transform.position.y < -0.5f && s.slots[i].body.type == Z_BODY_DYNAMIC) bad++;
        CHECK(bad == 0, "%d bodies sank into the ground", bad);
        CHECK(dt < 4.0, "broad phase too slow: %.2fs", dt);
        z_scene_free(&s);
    }
    z_physics_free(&w);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("physics query tests passed\n");
    return 0;
}
