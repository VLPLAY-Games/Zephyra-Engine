/* Sleeping, continuous collision, hinge motors and limits. */
#include <stdio.h>
#include "zephyra/physics.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

static ZEntity make(ZScene *s, const char *name, float x, float y, float w, float h, ZBodyType t) {
    ZEntity e = z_entity_create(s, name, 0);
    ZEntityData *d = z_entity_get(s, e);
    d->transform.position = (ZVec2){x, y};
    z_entity_add_collider(d); d->collider.size = (ZVec2){w, h};
    z_entity_add_rigidbody(d); d->body.type = t;
    return e;
}

int main(void) {
    ZPhysicsWorld w; z_physics_init(&w);
    { /* sleeping */
        ZScene s; z_scene_init(&s, "t");
        ZEntity ground = make(&s, "ground", 0, -5, 20, 1, Z_BODY_STATIC);
        ZEntity box = make(&s, "box", 0, -3.5f, 1, 1, Z_BODY_DYNAMIC);
        for (int i = 0; i < 180; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(z_entity_get(&s, box)->body.asleep, "resting box falls asleep");
        float y = z_entity_get(&s, box)->transform.position.y;
        for (int i = 0; i < 60; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(z_entity_get(&s, box)->transform.position.y == y && z_entity_get(&s, box)->body.asleep, "stays put and asleep");
        z_entity_get(&s, box)->body.velocity = (ZVec2){3, 0};
        z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(!z_entity_get(&s, box)->body.asleep, "a script velocity wakes it");
        for (int i = 0; i < 200; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        /* a falling box hits a sleeper */
        ZEntity sleeper = make(&s, "sleeper", 8, -4, 1, 1, Z_BODY_DYNAMIC);
        for (int i = 0; i < 180; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(z_entity_get(&s, sleeper)->body.asleep, "sleeper asleep");
        ZEntity faller = make(&s, "faller", 8, 3, 1, 1, Z_BODY_DYNAMIC);
        for (int i = 0; i < 120; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(z_entity_get(&s, faller)->transform.position.y > -3.6f && z_entity_get(&s, faller)->transform.position.y < -2.9f,
              "faller lands on the sleeping box, y=%f", z_entity_get(&s, faller)->transform.position.y);
        /* removing the ground wakes a sleeper */
        z_entity_destroy(&s, ground);
        for (int i = 0; i < 90; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(z_entity_get(&s, sleeper)->transform.position.y < -8.0f, "sleeper falls once its support is gone, y=%f", z_entity_get(&s, sleeper)->transform.position.y);
        z_scene_free(&s);
    }
    { /* tunnelling */
        for (int cont = 0; cont < 2; cont++) {
            ZScene s; z_scene_init(&s, "t");
            make(&s, "wall", 10, 0, 0.2f, 20, Z_BODY_STATIC);
            ZEntity bullet = make(&s, "bullet", 0, 0, 0.3f, 0.3f, Z_BODY_DYNAMIC);
            ZEntityData *b = z_entity_get(&s, bullet);
            b->body.gravity_scale = 0; b->body.velocity = (ZVec2){900, 0}; b->body.continuous = cont;
            for (int i = 0; i < 20; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
            float x = z_entity_get(&s, bullet)->transform.position.x;
            if (cont) CHECK(x < 10.0f, "continuous bullet stops at the wall, x=%f", x);
            else CHECK(x > 10.0f, "without it the bullet tunnels (sanity check of the test), x=%f", x);
            z_scene_free(&s);
        }
    }
    { /* hinge with motor and limits */
        ZScene s; z_scene_init(&s, "t");
        make(&s, "pivot", 0, 0, 0.2f, 0.2f, Z_BODY_STATIC);
        ZEntity arm = make(&s, "arm", 1, 0, 2, 0.2f, Z_BODY_DYNAMIC);
        ZEntityData *a = z_entity_get(&s, arm);
        a->body.gravity_scale = 0; a->body.can_sleep = false;
        z_entity_add_joint(a, Z_JOINT_PIN);
        snprintf(a->joint.target, sizeof a->joint.target, "pivot");
        a->joint.anchor = (ZVec2){-1, 0};
        a->joint.motor = true; a->joint.motor_speed = 90; a->joint.max_torque = 0;
        for (int i = 0; i < 60; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        float rot = z_entity_get(&s, arm)->transform.rotation;
        CHECK(rot > 70 && rot < 110, "motor turns the arm ~90 deg in a second, got %f", rot);
        a->joint.limit = true; a->joint.lower = -10; a->joint.upper = 45;
        for (int i = 0; i < 120; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        rot = z_entity_get(&s, arm)->transform.rotation;
        CHECK(rot < 55, "upper limit stops the motor near 45 deg, got %f", rot);
        a->joint.motor_speed = -90;
        for (int i = 0; i < 240; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        rot = z_entity_get(&s, arm)->transform.rotation;
        CHECK(rot > -20 && rot < -5, "lower limit holds near -10 deg, got %f", rot);
        z_scene_save(&s, "adv.zscene");
        ZScene l; z_scene_init(&l, "x");
        z_scene_load(&l, "adv.zscene");
        const ZEntityData *ld = z_entity_get_const(&l, z_scene_find_name(&l, "arm"));
        CHECK(ld->joint.motor && ld->joint.limit && ld->joint.upper == 45 && ld->joint.motor_speed == -90 && ld->body.can_sleep == false, "round trip");
        remove("adv.zscene");
        z_scene_free(&l); z_scene_free(&s);
    }
    z_physics_free(&w);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("advanced physics tests passed\n");
    return 0;
}
