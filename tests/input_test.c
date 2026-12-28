/* Input actions: bindings, edges, analog dead zone, file round trip and the graph action nodes. */
#include <stdio.h>
#include "zephyra/script.h"

static int failures;
static ZInputDevice synthetic_pad = {.id = 1, .connected = true};
static void poll_synthetic(void *user, ZInputDevice out[Z_INPUT_PLAYERS]) {
    (void)user;
    memset(out, 0, sizeof(ZInputDevice) * Z_INPUT_PLAYERS);
    out[0] = synthetic_pad;
}
static void update_actions(ZInputMap *map) {
    z_input_system_update(map->system);
    z_input_map_update(map);
}
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

int main(void) {
    static ZInput in;
    ZInputMap m;
    z_input_map_init(&m, &in);
    ZInputSystem synthetic;
    ZInputBackend backend = {.poll = poll_synthetic};
    CHECK(z_input_system_init(&synthetic, &backend), "synthetic backend initialized");
    z_input_map_attach(&m, &synthetic, 0);
    ZInputAction *jump = z_input_action_add(&m, "Jump");
    z_input_action_bind(jump, Z_BIND_KEY, Z_KEY_SPACE);
    z_input_action_bind(jump, Z_BIND_PAD_BUTTON, Z_PAD_A);
    z_input_action_bind(jump, Z_BIND_PAD_BUTTON, Z_PAD_A);   /* duplicate ignored */
    CHECK(jump->binding_count == 2, "duplicate binding stored");
    ZInputAction *l = z_input_action_add(&m, "Left"), *r = z_input_action_add(&m, "Right");
    z_input_action_bind(l, Z_BIND_KEY, Z_KEY_LEFT); z_input_action_bind(l, Z_BIND_PAD_AXIS_NEG, Z_PAD_LX);
    z_input_action_bind(r, Z_BIND_KEY, Z_KEY_RIGHT); z_input_action_bind(r, Z_BIND_PAD_AXIS_POS, Z_PAD_LX);
    z_input_action_bind(z_input_action_add(&m, "Fire"), Z_BIND_MOUSE, Z_MOUSE_LEFT);
    CHECK(z_input_action_add(&m, "Jump") == jump, "adding an existing action returns it");

    update_actions(&m);
    CHECK(!z_input_down(&m, "Jump") && z_input_value(&m, "Nope") == 0, "idle");
    in.key_down[Z_KEY_SPACE] = true;
    update_actions(&m);
    CHECK(z_input_pressed(&m, "Jump") && z_input_down(&m, "Jump"), "pressed on the first frame");
    update_actions(&m);
    CHECK(!z_input_pressed(&m, "Jump") && z_input_down(&m, "Jump"), "held, no longer pressed");
    in.key_down[Z_KEY_SPACE] = false;
    update_actions(&m);
    CHECK(z_input_released(&m, "Jump") && !z_input_down(&m, "Jump"), "released edge");

    synthetic_pad.button[Z_PAD_A] = true;
    update_actions(&m);
    CHECK(z_input_down(&m, "Jump"), "pad button triggers the same action");
    synthetic_pad.button[Z_PAD_A] = false;

    synthetic_pad.axis[Z_PAD_LX] = 0.1f;
    update_actions(&m);
    CHECK(z_input_axis(&m, "Left", "Right") == 0, "inside the dead zone");
    synthetic_pad.axis[Z_PAD_LX] = 0.6f;
    update_actions(&m);
    float v = z_input_axis(&m, "Left", "Right");
    CHECK(v > 0.45f && v < 0.55f, "analog value rescaled past the dead zone, got %f", v);
    synthetic_pad.axis[Z_PAD_LX] = -1.0f;
    update_actions(&m);
    CHECK(z_input_axis(&m, "Left", "Right") < -0.99f, "full left");
    synthetic_pad.axis[Z_PAD_LX] = 0;
    in.key_down[Z_KEY_RIGHT] = true; in.mouse_down[Z_MOUSE_LEFT] = true;
    update_actions(&m);
    CHECK(z_input_axis(&m, "Left", "Right") == 1.0f && z_input_down(&m, "Fire"), "keyboard and mouse");
    in.key_down[Z_KEY_RIGHT] = false; in.mouse_down[Z_MOUSE_LEFT] = false;

    CHECK(z_key_from_name("Left Shift") == Z_KEY_LSHIFT && z_key_from_name("a") == Z_KEY_A && z_key_from_name("F5") == Z_KEY_F5 &&
          !strcmp(z_key_name(Z_KEY_F5), "F5") && !strcmp(z_key_name(Z_KEY_W), "W"), "key names");

    m.deadzone = 0.3f;
    CHECK(z_input_map_save(&m, "input_test.zinput"), "save");
    ZInputMap n;
    z_input_map_init(&n, &in);
    CHECK(z_input_map_load(&n, "input_test.zinput"), "load");
    CHECK(n.count == 4 && n.deadzone > 0.29f && n.deadzone < 0.31f, "round trip count=%d", n.count);
    ZInputAction *nj = z_input_action_find(&n, "Jump");
    CHECK(nj && nj->binding_count == 2 && nj->bindings[0].type == Z_BIND_KEY && nj->bindings[0].code == Z_KEY_SPACE &&
          nj->bindings[1].type == Z_BIND_PAD_BUTTON, "bindings round trip");
    /* The scripted keyboard case must not poll a physical or virtual joystick. */
    ZInputSystem keyboard_only = {0};
    z_input_map_attach(&n, &keyboard_only, 0);
    remove("input_test.zinput");

    { /* graph: Action Axis drives velocity, Action Pressed gates an impulse, raycast sees the floor */
        ZGraph g;
        z_graph_init(&g, "act");
        int upd = z_graph_add_node(&g, ZN_ON_UPDATE, 0, 0);
        int ax = z_graph_add_node(&g, ZN_ACTION_AXIS, 0, 0);
        snprintf(z_graph_find_node(&g, ax)->text, 128, "Left"); snprintf(z_graph_find_node(&g, ax)->text2, 128, "Right");
        int setv = z_graph_add_node(&g, ZN_SET_VEL_X, 0, 0);
        int ray = z_graph_add_node(&g, ZN_RAYCAST_DISTANCE, 0, 0);
        z_graph_find_node(&g, ray)->defaults[1] = -1; z_graph_find_node(&g, ray)->defaults[2] = 10;
        int setr = z_graph_add_node(&g, ZN_SET_VAR, 0, 0);
        z_graph_add_var(&g, "ground", -5);
        z_graph_find_node(&g, setr)->ivalue = 0;
        z_graph_connect(&g, upd, 0, setv, 0);
        z_graph_connect(&g, ax, 0, setv, 1);
        z_graph_connect(&g, setv, 0, setr, 0);
        z_graph_connect(&g, ray, 0, setr, 1);
        CHECK(z_graph_save(&g, "act.zgraph"), "write action graph");
        z_graph_free(&g);

        ZScene s; z_scene_init(&s, "t");
        ZEntity ground = z_entity_create(&s, "ground", 0);
        ZEntityData *gd = z_entity_get(&s, ground);
        gd->transform.position = (ZVec2){0, -3};
        z_entity_add_collider(gd); gd->collider.size = (ZVec2){40, 1};
        ZEntity p = z_entity_create(&s, "player", 0);
        ZEntityData *pd = z_entity_get(&s, p);
        pd->transform.position = (ZVec2){0, 1};
        z_entity_add_collider(pd); z_entity_add_rigidbody(pd);
        pd->body.gravity_scale = 0;
        pd->mask |= Z_COMP_SCRIPT;
        snprintf(pd->script.graph, sizeof pd->script.graph, "act.zgraph");
        ZRuntime rt;
        z_runtime_init(&rt, &s, &in);
        rt.actions = &n;
        in.key_down[Z_KEY_RIGHT] = true;
        z_input_map_update(&n);
        CHECK(z_input_value(&n,"Left")==0 && z_input_value(&n,"Right")==1,
              "keyboard axes left=%g right=%g left key=%d",z_input_value(&n,"Left"),z_input_value(&n,"Right"),in.key_down[Z_KEY_LEFT]);
        CHECK(z_input_axis(&n, "Left", "Right") == 1, "loaded Right action, axis=%g", z_input_axis(&n, "Left", "Right"));
        for (int i = 0; i < 30; i++) z_runtime_update(&rt, 1.0f / 60.0f);
        pd = z_entity_get(&s, p);
        CHECK(pd->transform.position.x > 0.4f, "Action Axis moved the player, x=%f, axis=%g, velocity=%g, t=%g", pd->transform.position.x, z_input_axis(&n, "Left", "Right"), pd->body.velocity.x, rt.time);
        CHECK(fabsf(pd->script.vars[0] - 3.5f) < 0.1f, "raycast distance to the floor surface (ground top -2.5 from y=1), got %f", pd->script.vars[0]);
        z_runtime_free(&rt);
        z_scene_free(&s);
        remove("act.zgraph");
    }
    z_input_map_free(&m); z_input_map_free(&n);
    z_input_system_free(&synthetic);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("input tests passed\n");
    return 0;
}
