/* Headless physics checks: no window or GL context needed. */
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

    /* 1. a box dropped on the ground comes to rest on top of it */
    {
        ZScene s; z_scene_init(&s, "t");
        ZEntity ground = make_box(&s, "ground", 0, -5, 20, 1, Z_BODY_STATIC);
        ZEntity box = make_box(&s, "box", 0, 2, 1, 1, Z_BODY_DYNAMIC);
        int enter = 0;
        for (int i = 0; i < 300; i++) {
            z_physics_update(&w, &s, 1.0f / 60.0f);
            for (int k = 0; k < w.event_count; k++) if (w.events[k].type == Z_CONTACT_ENTER) enter++;
        }
        ZEntityData *d = z_entity_get(&s, box);
        printf("box rest y=%.4f vy=%.4f enter events=%d\n", d->transform.position.y, d->body.velocity.y, enter);
        CHECK(fabsf(d->transform.position.y - (-4.0f)) < 0.05f, "box should rest at y=-4, got %f", d->transform.position.y);
        CHECK(fabsf(d->body.velocity.y) < 0.1f, "box should be still");
        CHECK(enter == 1, "expected one enter event, got %d", enter);
        CHECK(z_entity_get(&s, ground)->transform.position.y == -5.0f, "ground must not move");
        z_scene_free(&s);
    }

    /* 2. a stack of three boxes stays stacked */
    {
        z_physics_reset(&w);
        ZScene s; z_scene_init(&s, "t");
        make_box(&s, "ground", 0, -5, 20, 1, Z_BODY_STATIC);
        ZEntity b[3];
        for (int i = 0; i < 3; i++) b[i] = make_box(&s, "b", 0, -4.0f + i * 1.0f + 0.0f, 1, 1, Z_BODY_DYNAMIC);
        for (int i = 0; i < 600; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        for (int i = 0; i < 3; i++) {
            ZEntityData *d = z_entity_get(&s, b[i]);
            printf("stack[%d] = (%.3f, %.3f) rot %.2f\n", i, d->transform.position.x, d->transform.position.y, d->transform.rotation);
            CHECK(fabsf(d->transform.position.x) < 0.1f, "stack should not slide");
        }
        CHECK(z_entity_get(&s, b[2])->transform.position.y < -1.5f, "top box should be near y=-2");
        z_scene_free(&s);
    }

    /* 3. circle rolls off and bounces, restitution keeps it moving */
    {
        z_physics_reset(&w);
        ZScene s; z_scene_init(&s, "t");
        make_box(&s, "ground", 0, -5, 20, 1, Z_BODY_STATIC);
        ZEntity c = z_entity_create(&s, "ball", 0);
        ZEntityData *d = z_entity_get(&s, c);
        d->transform.position = (ZVec2){0, 0};
        z_entity_add_collider(d); d->collider.shape = Z_SHAPE_CIRCLE; d->collider.radius = 0.5f; d->collider.restitution = 0.8f;
        z_entity_add_rigidbody(d);
        float max_after_bounce = -100; bool bounced = false;
        for (int i = 0; i < 240; i++) {
            z_physics_update(&w, &s, 1.0f / 60.0f);
            if (d->body.velocity.y > 1.0f) bounced = true;
            if (bounced && d->transform.position.y > max_after_bounce) max_after_bounce = d->transform.position.y;
        }
        printf("ball bounced=%d peak after bounce=%.3f\n", bounced, max_after_bounce);
        CHECK(bounced, "ball should bounce");
        CHECK(max_after_bounce > -3.5f, "bounce too weak (%f)", max_after_bounce);
        z_scene_free(&s);
    }

    /* 4. trigger produces events but no collision response */
    {
        z_physics_reset(&w);
        ZScene s; z_scene_init(&s, "t");
        ZEntity zone = make_box(&s, "zone", 0, -3, 4, 1, Z_BODY_STATIC);
        z_entity_get(&s, zone)->collider.is_trigger = true;
        ZEntity box = make_box(&s, "box", 0, 2, 1, 1, Z_BODY_DYNAMIC);
        int enter = 0, exit_ = 0;
        for (int i = 0; i < 180; i++) {
            z_physics_update(&w, &s, 1.0f / 60.0f);
            for (int k = 0; k < w.event_count; k++) {
                if (w.events[k].type == Z_CONTACT_ENTER && w.events[k].trigger) enter++;
                if (w.events[k].type == Z_CONTACT_EXIT && w.events[k].trigger) exit_++;
            }
        }
        printf("trigger enter=%d exit=%d y=%.2f\n", enter, exit_, z_entity_get(&s, box)->transform.position.y);
        CHECK(enter == 1 && exit_ == 1, "trigger events enter=%d exit=%d", enter, exit_);
        CHECK(z_entity_get(&s, box)->transform.position.y < -3.5f, "box must fall through trigger");
        z_scene_free(&s);
    }

    z_physics_free(&w);
    printf(failures ? "%d FAILURES\n" : "physics: all checks passed\n", failures);
    return failures != 0;
}
