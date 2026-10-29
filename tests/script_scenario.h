/* Shared by the interpreter test and the compiled-script harness. */
#include <stdio.h>
#include "zephyra/script.h"

static void run_scenario(void) {
    ZScene s; z_scene_init(&s, "t");
    ZEntity ground = z_entity_create(&s, "ground", 0);
    ZEntityData *g = z_entity_get(&s, ground);
    g->transform.position = (ZVec2){0, -3};
    z_entity_add_collider(g); g->collider.size = (ZVec2){40, 1};
    z_entity_add_rigidbody(g); g->body.type = Z_BODY_STATIC;

    ZEntity p = z_entity_create(&s, "player", 0);
    ZEntityData *d = z_entity_get(&s, p);
    z_entity_add_collider(d);
    z_entity_add_rigidbody(d);
    d->mask |= Z_COMP_SCRIPT;
    snprintf(d->script.graph, sizeof d->script.graph, "test.zgraph");

    static ZInput in;
    memset(&in, 0, sizeof in);
    ZRuntime rt;
    z_runtime_init(&rt, &s, &in);
    in.key_down[Z_KEY_RIGHT] = true;
    for (int i = 0; i < 180; i++) {
        memset(in.key_pressed, 0, sizeof in.key_pressed);
        if (i == 10) in.key_pressed[Z_KEY_SPACE] = true;
        z_runtime_update(&rt, 1.0f / 60.0f);
    }
    d = z_entity_get(&s, p);
    printf("RESULT x=%.3f y=%.3f rot=%.2f counter=%.0f marks=%.0f late=%.0f fn=%.0f\n", d->transform.position.x, d->transform.position.y,
           d->transform.rotation, d->script.vars[1], d->script.vars[2], d->script.vars[3], d->script.vars[4]);
    z_runtime_free(&rt);
    z_scene_free(&s);
}
