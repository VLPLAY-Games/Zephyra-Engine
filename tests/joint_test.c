/* Joints: rigid rod pendulum, rope, spring, pin hinge, no-collide between connected bodies, serialization. */
#include <stdio.h>
#include "zephyra/physics.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

static ZEntity make_body(ZScene *s, const char *name, float x, float y, ZBodyType type, bool circle) {
    ZEntity e = z_entity_create(s, name, 0);
    ZEntityData *d = z_entity_get(s, e);
    d->transform.position = (ZVec2){x, y};
    z_entity_add_collider(d);
    if (circle) { d->collider.shape = Z_SHAPE_CIRCLE; d->collider.radius = 0.25f; } else d->collider.size = (ZVec2){0.5f, 0.5f};
    z_entity_add_rigidbody(d);
    d->body.type = type;
    return e;
}

int main(void) {
    ZPhysicsWorld w;
    z_physics_init(&w);

    { /* rigid rod to a world point: a pendulum keeps its radius */
        ZScene s; z_scene_init(&s, "t");
        ZEntity bob = make_body(&s, "bob", 3, 0, Z_BODY_DYNAMIC, true);
        z_entity_get(&s, bob)->body.fixed_rotation = true;
        z_entity_add_joint(z_entity_get(&s, bob), Z_JOINT_DISTANCE);
        z_entity_get(&s, bob)->joint.length = 3; z_entity_get(&s, bob)->joint.target_anchor = (ZVec2){0, 0};
        float min_r = 1e9f, max_r = 0, lowest = 0;
        for (int i = 0; i < 360; i++) {
            z_physics_update(&w, &s, 1.0f / 60.0f);
            ZVec2 p = z_entity_get(&s, bob)->transform.position;
            float r = hypotf(p.x, p.y);
            if (i > 10) { min_r = fminf(min_r, r); max_r = fmaxf(max_r, r); }
            lowest = fminf(lowest, p.y);
        }
        CHECK(min_r > 2.9f && max_r < 3.1f, "pendulum radius stays 3, got %f..%f", min_r, max_r);
        CHECK(lowest < -2.5f, "pendulum swings down, lowest y=%f", lowest);
        z_scene_free(&s);
    }
    { /* rope: free fall until taut, then hangs at its length */
        ZScene s; z_scene_init(&s, "t");
        ZEntity weight = make_body(&s, "weight", 0, -1, Z_BODY_DYNAMIC, true);
        z_entity_add_joint(z_entity_get(&s, weight), Z_JOINT_ROPE);
        z_entity_get(&s, weight)->joint.length = 2; z_entity_get(&s, weight)->joint.target_anchor = (ZVec2){0, 0};
        z_physics_update(&w, &s, 0.1f);
        CHECK(z_entity_get(&s, weight)->body.velocity.y < -0.5f, "slack rope lets the weight fall");
        for (int i = 0; i < 600; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        float y = z_entity_get(&s, weight)->transform.position.y;
        CHECK(y < -1.9f && y > -2.3f, "taut rope holds the weight at ~2 below, y=%f", y);
        z_scene_free(&s);
    }
    { /* spring: oscillates around a rest length longer than the start */
        ZScene s; z_scene_init(&s, "t");
        ZEntity ball = make_body(&s, "ball", 0, -1, Z_BODY_DYNAMIC, true);
        ZEntityData *bd = z_entity_get(&s, ball);
        bd->body.gravity_scale = 0;
        z_entity_add_joint(bd, Z_JOINT_DISTANCE);
        bd->joint.length = 3; bd->joint.frequency = 2; bd->joint.damping = 0.1f; bd->joint.target_anchor = (ZVec2){0, 0};
        float min_y = 0, max_y = -10;
        for (int i = 0; i < 240; i++) {
            z_physics_update(&w, &s, 1.0f / 60.0f);
            float y = z_entity_get(&s, ball)->transform.position.y;
            min_y = fminf(min_y, y); max_y = fmaxf(max_y, y);
        }
        CHECK(min_y < -3.0f && max_y > -2.9f + 0.0f - 0.2f, "spring overshoots its rest length: y in [%f, %f]", min_y, max_y);
        CHECK(max_y - min_y > 1.0f, "visible oscillation");
        z_scene_free(&s);
    }
    { /* pin hinge between a static anchor box and a swinging beam */
        ZScene s; z_scene_init(&s, "t");
        ZEntity anchor = make_body(&s, "anchor", 0, 0, Z_BODY_STATIC, false);
        (void)anchor;
        ZEntity beam = make_body(&s, "beam", 1, 0, Z_BODY_DYNAMIC, false);
        ZEntityData *bd = z_entity_get(&s, beam);
        bd->collider.size = (ZVec2){2, 0.2f};
        z_entity_add_joint(bd, Z_JOINT_PIN);
        snprintf(bd->joint.target, sizeof bd->joint.target, "anchor");
        bd->joint.anchor = (ZVec2){-1, 0};        /* the beam's left end ... */
        bd->joint.target_anchor = (ZVec2){0, 0};  /* ... is pinned to the anchor's centre */
        float drift = 0, lowest = 0;
        for (int i = 0; i < 300; i++) {
            z_physics_update(&w, &s, 1.0f / 60.0f);
            ZEntityData *b = z_entity_get(&s, beam);
            float a = b->transform.rotation * Z_DEG2RAD;
            ZVec2 end = {b->transform.position.x - cosf(a), b->transform.position.y - sinf(a)};
            drift = fmaxf(drift, hypotf(end.x, end.y));
            lowest = fminf(lowest, b->transform.position.y);
        }
        CHECK(drift < 0.1f, "pinned end stays at the anchor, drift %f", drift);
        CHECK(lowest < -0.8f, "beam swung down, lowest y %f", lowest);
        z_scene_free(&s);
    }
    { /* connected bodies do not collide unless asked to */
        ZScene s; z_scene_init(&s, "t");
        ZEntity a = make_body(&s, "a", 0, 0, Z_BODY_STATIC, false);
        (void)a;
        ZEntity b = make_body(&s, "b", 0.1f, 0, Z_BODY_DYNAMIC, false);
        ZEntityData *bd = z_entity_get(&s, b);
        bd->body.gravity_scale = 0;
        z_entity_add_joint(bd, Z_JOINT_DISTANCE);
        snprintf(bd->joint.target, sizeof bd->joint.target, "a");
        bd->joint.length = 0.1f;
        for (int i = 0; i < 60; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(fabsf(z_entity_get(&s, b)->transform.position.x - 0.1f) < 0.05f, "overlapping connected bodies are left alone, x=%f", z_entity_get(&s, b)->transform.position.x);
        bd->joint.collide_connected = true;
        bd->joint.frequency = 0; bd->joint.type = Z_JOINT_ROPE; bd->joint.length = 10;
        for (int i = 0; i < 60; i++) z_physics_update(&w, &s, 1.0f / 60.0f);
        CHECK(z_entity_get(&s, b)->transform.position.x > 0.3f, "with collide_connected they push apart, x=%f", z_entity_get(&s, b)->transform.position.x);
        z_scene_free(&s);
    }
    { /* serialization and copy */
        ZScene s; z_scene_init(&s, "t");
        ZEntity e = make_body(&s, "swing", 1, 2, Z_BODY_DYNAMIC, true);
        ZEntityData *d = z_entity_get(&s, e);
        z_entity_add_joint(d, Z_JOINT_ROPE);
        snprintf(d->joint.target, sizeof d->joint.target, "Hook");
        d->joint.anchor = (ZVec2){0.1f, 0.2f}; d->joint.target_anchor = (ZVec2){0.3f, 0.4f};
        d->joint.length = 4.5f; d->joint.frequency = 1.5f; d->joint.damping = 0.6f; d->joint.collide_connected = true;
        z_scene_save(&s, "joint.zscene");
        ZScene l; z_scene_init(&l, "x");
        CHECK(z_scene_load(&l, "joint.zscene"), "load");
        const ZEntityData *ld = z_entity_get_const(&l, z_scene_find_name(&l, "swing"));
        CHECK((ld->mask & Z_COMP_JOINT) && ld->joint.type == Z_JOINT_ROPE && !strcmp(ld->joint.target, "Hook") && ld->joint.length == 4.5f &&
              ld->joint.frequency == 1.5f && ld->joint.damping == 0.6f && ld->joint.collide_connected && ld->joint.target_anchor.y == 0.4f, "joint round trip");
        ZEntity dup = z_entity_duplicate(&s, e);
        CHECK(z_entity_get(&s, dup)->joint.length == 4.5f, "duplicate keeps the joint");
        remove("joint.zscene");
        z_scene_free(&s); z_scene_free(&l);
    }
    z_physics_free(&w);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("joint tests passed\n");
    return 0;
}
