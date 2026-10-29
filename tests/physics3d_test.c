/* 3D physics: resting contact, stacking, shapes, friction, triggers, queries, terrain, serialization. */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

static ZEntity body(ZScene *s, const char *name, ZShape3D shape, ZVec3 pos, ZVec3 size, ZBodyType type) {
    ZEntity e = z_entity_create(s, name, 0);
    ZEntityData *d = z_entity_get(s, e);
    z_entity_add_collider3d(d, shape);
    d->collider3d.size = size; d->collider3d.radius = size.x * 0.5f; d->collider3d.height = size.y;
    z_entity_add_body3d(d);
    d->body3d.type = type;
    z_entity_set_world_position3(s, e, pos);
    return e;
}

static void fresh(ZPhysics3DWorld *w) { z_physics3d_reset(w); }
static void run(ZPhysics3DWorld *w, ZScene *s, int frames) { for (int i = 0; i < frames; i++) z_physics3d_update(w, s, 1.0f / 60.0f); }
static float y_of(ZScene *s, ZEntity e) { return z_entity_world_position3(s, e).y; }

int main(void) {
    ZPhysics3DWorld w;
    z_physics3d_init(&w);
    { /* box on a static floor */
        ZScene s; z_scene_init(&s, "t"); fresh(&w);
        body(&s, "floor", Z_SHAPE3_BOX, z_v3(0, -0.5f, 0), z_v3(40, 1, 40), Z_BODY_STATIC);
        ZEntity box = body(&s, "box", Z_SHAPE3_BOX, z_v3(0, 3, 0), z_v3(1, 1, 1), Z_BODY_DYNAMIC);
        run(&w, &s, 180);
        CHECK(fabsf(y_of(&s, box) - 0.5f) < 0.03f, "box rests on the floor, y=%f", y_of(&s, box));
        CHECK(z_v3_len(z_entity_get(&s, box)->body3d.velocity) < 0.1f, "and is still");
        z_scene_free(&s);
    }
    { /* tilted box ends up lying flat, stack of three stays up */
        ZScene s; z_scene_init(&s, "t"); fresh(&w);
        body(&s, "floor", Z_SHAPE3_BOX, z_v3(0, -0.5f, 0), z_v3(40, 1, 40), Z_BODY_STATIC);
        ZEntity tilted = body(&s, "tilted", Z_SHAPE3_BOX, z_v3(6, 3, 0), z_v3(1, 1, 1), Z_BODY_DYNAMIC);
        z_entity_get(&s, tilted)->transform.rot_x = 35; z_entity_get(&s, tilted)->transform.rotation = 20;
        ZEntity st[3];
        for (int i = 0; i < 3; i++) st[i] = body(&s, "stack", Z_SHAPE3_BOX, z_v3(0, 0.5f + (float)i * 1.01f, 0), z_v3(1, 1, 1), Z_BODY_DYNAMIC);
        run(&w, &s, 240);
        ZEntityData *td = z_entity_get(&s, tilted);
        CHECK(fabsf(y_of(&s, tilted) - 0.5f) < 0.06f, "tilted box settles on a face: y=%f", y_of(&s, tilted));
        float rx = fmodf(fabsf(td->transform.rot_x), 90.0f), ry = fmodf(fabsf(td->transform.rot_y), 90.0f);
        CHECK(z_v3_len(td->body3d.velocity) < 0.2f && (rx < 4 || rx > 86) && (ry < 4 || ry > 86), "lies flat, rot %f %f", td->transform.rot_x, td->transform.rot_y);
        float top = y_of(&s, st[2]);
        CHECK(top > 2.4f && top < 2.7f && fabsf(z_entity_world_position3(&s, st[2]).x) < 0.25f, "stack of three keeps its height, top y=%f x=%f", top, z_entity_world_position3(&s, st[2]).x);
        z_scene_free(&s);
    }
    { /* sphere bounces, capsule stands */
        ZScene s; z_scene_init(&s, "t"); fresh(&w);
        body(&s, "floor", Z_SHAPE3_BOX, z_v3(0, -0.5f, 0), z_v3(40, 1, 40), Z_BODY_STATIC);
        ZEntity ball = body(&s, "ball", Z_SHAPE3_SPHERE, z_v3(0, 4, 0), z_v3(1, 1, 1), Z_BODY_DYNAMIC);
        z_entity_get(&s, ball)->collider3d.restitution = 0.8f;
        ZEntity cap = body(&s, "cap", Z_SHAPE3_CAPSULE, z_v3(5, 3, 0), z_v3(1, 2, 1), Z_BODY_DYNAMIC);
        ZEntityData *cd = z_entity_get(&s, cap);
        cd->body3d.freeze_rot[0] = cd->body3d.freeze_rot[1] = cd->body3d.freeze_rot[2] = true;
        float max_after = 0;
        bool hit = false;
        for (int i = 0; i < 200; i++) {
            z_physics3d_update(&w, &s, 1.0f / 60.0f);
            float y = y_of(&s, ball);
            if (y < 0.55f) hit = true;
            if (hit && i > 60) max_after = fmaxf(max_after, y);
        }
        CHECK(hit && max_after > 1.5f, "bouncy ball rebounds, peak after first hit %f", max_after);
        CHECK(fabsf(y_of(&s, cap) - 1.0f) < 0.05f, "capsule stands on its end: y=%f", y_of(&s, cap));
        z_scene_free(&s);
    }
    { /* friction: a box on a slope stays with high friction, slides with none */
        for (int slick = 0; slick < 2; slick++) {
            ZScene s; z_scene_init(&s, "t"); fresh(&w);
            ZEntity ramp = body(&s, "ramp", Z_SHAPE3_BOX, z_v3(0, 0, 0), z_v3(20, 1, 20), Z_BODY_STATIC);
            z_entity_get(&s, ramp)->transform.rotation = 20;   /* about Z: slope along X */
            ZEntity box = body(&s, "box", Z_SHAPE3_BOX, z_v3(0, 0.75f, 0), z_v3(1, 1, 1), Z_BODY_DYNAMIC);
            z_entity_get(&s, box)->transform.rotation = 20;
            z_entity_get(&s, box)->collider3d.friction = slick ? 0.0f : 1.0f;
            z_entity_get(&s, ramp)->collider3d.friction = slick ? 0.0f : 1.0f;
            ZVec3 start = z_entity_world_position3(&s, box);
            run(&w, &s, 120);
            float moved = z_v3_len(z_v3_sub(z_entity_world_position3(&s, box), start));
            if (slick) CHECK(moved > 3.0f, "frictionless box slides down: %f", moved);
            else CHECK(moved < 1.5f, "box with friction holds: %f", moved);
            z_scene_free(&s);
        }
    }
    { /* trigger events, kinematic mover, queries */
        ZScene s; z_scene_init(&s, "t"); fresh(&w);
        ZEntity zone = body(&s, "zone", Z_SHAPE3_BOX, z_v3(0, 1, 0), z_v3(2, 2, 2), Z_BODY_STATIC);
        z_entity_get(&s, zone)->collider3d.is_trigger = true;
        ZEntity mover = body(&s, "mover", Z_SHAPE3_SPHERE, z_v3(-4, 1, 0), z_v3(1, 1, 1), Z_BODY_KINEMATIC);
        z_entity_get(&s, mover)->body3d.velocity = z_v3(4, 0, 0);
        int enter = 0, exit = 0;
        for (int i = 0; i < 240; i++) {
            z_physics3d_update(&w, &s, 1.0f / 60.0f);
            for (int k = 0; k < w.event_count; k++) { if (w.events[k].type == Z_CONTACT_ENTER && w.events[k].trigger) enter++; if (w.events[k].type == Z_CONTACT_EXIT) exit++; }
        }
        CHECK(enter == 1 && exit == 1, "trigger enter %d exit %d", enter, exit);
        CHECK(y_of(&s, mover) == 1.0f && z_entity_world_position3(&s, mover).x > 5.5f, "kinematic body ignores gravity and keeps moving");
        ZEntity wall = body(&s, "wall", Z_SHAPE3_BOX, z_v3(10, 1, 0), z_v3(1, 4, 4), Z_BODY_STATIC);
        ZEntity ball = body(&s, "ball", Z_SHAPE3_SPHERE, z_v3(0, 5, 5), z_v3(1, 1, 1), Z_BODY_STATIC);
        z_entity_get(&s, ball)->collider3d.layer = 3;
        ZRayHit3D h;
        CHECK(z_physics3d_raycast(&s, z_v3(0, 1, 0), z_v3(1, 0, 0), 50, ~0u, mover, &h) && h.entity == wall && fabsf(h.distance - 9.5f) < 1e-3f && h.normal.x < -0.99f, "ray hits the wall at 9.5: %f", h.distance);
        CHECK(z_physics3d_raycast(&s, z_v3(0, 10, 5), z_v3(0, -1, 0), 50, ~0u, 0, &h) && h.entity == ball && fabsf(h.distance - 4.5f) < 1e-3f, "ray hits the sphere top");
        CHECK(!z_physics3d_raycast(&s, z_v3(0, 10, 5), z_v3(0, -1, 0), 50, ~(1u << 3), 0, &h), "layer mask hides the sphere");
        ZEntity out[4];
        CHECK(z_physics3d_overlap_sphere(&s, z_v3(10, 1, 0), 1.0f, ~0u, out, 4) >= 1 && out[0] == wall, "sphere overlap finds the wall");
        CHECK(z_physics3d_overlap_box(&s, z_v3(0, 5, 5), z_v3(0.2f, 0.2f, 0.2f), ~0u, out, 4) == 1 && out[0] == ball, "box overlap finds the ball");
        CHECK(z_physics3d_overlap_sphere(&s, z_v3(-20, 1, 0), 1.0f, ~0u, out, 4) == 0, "nothing far away");
        z_scene_free(&s);
    }
    { /* terrain: heights, samples, a ball rolls to the low side, ray, serialization */
        ZScene s; z_scene_init(&s, "t"); fresh(&w);
        ZEntity te = z_entity_create(&s, "ground", 0);
        z_entity_add_terrain(z_entity_get(&s, te));
        ZTerrain3D *t = &z_entity_get(&s, te)->terrain;
        t->size = (ZVec2){40, 40}; t->height = 8; t->res = 65;
        float h;
        ZVec3 n;
        CHECK(z_terrain_height_local(t, 0, 0, &h, &n) && h >= 0 && h <= 8 && n.y > 0, "terrain sample in the middle: %f", h);
        CHECK(!z_terrain_height_local(t, 25, 0, &h, &n), "outside the terrain");
        ZMat4 world = z_entity_world_matrix(&s, te), inv = z_mat4_inverse(world);
        float hw;
        CHECK(z_terrain_sample(t, world, inv, z_v3(3, 50, -4), &hw, &n), "world sample");
        ZEntity ball = body(&s, "ball", Z_SHAPE3_SPHERE, z_v3(3, hw + 1.5f, -4), z_v3(1, 1, 1), Z_BODY_DYNAMIC);
        run(&w, &s, 180);
        float ground;
        z_terrain_sample(t, world, inv, z_entity_world_position3(&s, ball), &ground, &n);
        CHECK(fabsf(y_of(&s, ball) - (ground + 0.5f)) < 0.35f, "ball rests on the terrain surface: ball %f ground+r %f", y_of(&s, ball), ground + 0.5f);
        ZRayHit3D hit;
        CHECK(z_physics3d_raycast(&s, z_v3(8, 60, 8), z_v3(0, -1, 0), 100, ~0u, 0, &hit) && hit.entity == te, "ray hits the terrain");
        z_terrain_sample(t, world, inv, z_v3(8, 0, 8), &ground, &n);
        CHECK(hit.point.y > ground - 0.15f && hit.point.y < ground + 0.15f, "at the sampled height: %f vs %f", hit.point.y, ground);
        float before;
        z_terrain_height_local(t, 5, 5, &before, NULL);
        z_terrain_brush(t, 5, 5, 4, 3.0f);
        float after;
        z_terrain_height_local(t, 5, 5, &after, NULL);
        CHECK(after > before + 0.5f, "brush raises the ground: %f -> %f", before, after);
        z_terrain_cache_clear();
        z_scene_save(&s, "p3d.zscene");
        ZScene l; z_scene_init(&l, "x");
        CHECK(z_scene_load(&l, "p3d.zscene"), "load");
        const ZEntityData *ld = z_entity_get_const(&l, z_scene_find_name(&l, "ground")), *lb = z_entity_get_const(&l, z_scene_find_name(&l, "ball"));
        CHECK(ld && (ld->mask & Z_COMP_TERRAIN) && ld->terrain.res == 65 && ld->terrain.height == 8 && ld->terrain.size.x == 40 && ld->terrain.seed == 7, "terrain round trip");
        CHECK(lb && (lb->mask & Z_COMP_COLLIDER3D) && lb->collider3d.shape == Z_SHAPE3_SPHERE && (lb->mask & Z_COMP_BODY3D) && lb->body3d.mass == 1.0f, "collider and body round trip");
        remove("p3d.zscene");
        z_scene_free(&s); z_scene_free(&l);
    }
    z_physics3d_free(&w);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("3D physics tests passed\n");
    return 0;
}
