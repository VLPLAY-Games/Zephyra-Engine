#include "zephyra/zephyra.h"
#include <stdio.h>
static int failures;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            printf("FAIL line %d: %s\n", __LINE__, #x);                                                                \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < .002f)
typedef struct Fake {
    ZInputDevice pads[4];
    int rumble_calls, shutdown;
    ZRumble last;
} Fake;
static void poll(void *u, ZInputDevice out[4]) { memcpy(out, ((Fake *)u)->pads, sizeof(((Fake *)u)->pads)); }
static bool rumble(void *u, int slot, ZRumble v) {
    Fake *f = u;
    CHECK(slot == 1 || slot == 0);
    f->rumble_calls++;
    f->last = v;
    return true;
}
static void close_backend(void *u) { ((Fake *)u)->shutdown++; }
int main(void) {
    Fake f = {0};
    ZInputBackend b = {&f, NULL, poll, rumble, close_backend};
    ZInputSystem s;
    CHECK(z_input_system_init(&s, &b));
    f.pads[0] = (ZInputDevice){.id = 123, .connected = true, .rumble = true};
    f.pads[1] = (ZInputDevice){.id = 456, .connected = true, .rumble = true};
    z_input_system_update(&s);
    CHECK(s.devices[0].added && s.devices[1].added);
    CHECK(s.devices[0].player == 0 && s.devices[1].player == 1);
    CHECK(z_input_assign_player(&s, 456, 0));
    CHECK(z_input_player_device(&s, 0)->id == 456 && z_input_player_device(&s, 1)->id == 123);
    z_input_system_update(&s);
    CHECK(!s.devices[0].added && z_input_player_device(&s, 0)->id == 456);
    CHECK(z_input_rumble(&s, 0, (ZRumble){2, -1, 160, 320, 100000}));
    CHECK(f.last.low == 1 && f.last.high == 0 && f.last.milliseconds == 60000);
    ZVec2 v = z_input_deadzone(z_v2(.6f, .6f), .2f, 1, 1, true);
    CHECK(v.x > .56f && v.x < .58f && NEAR(v.x, v.y));
    CHECK(z_input_deadzone(z_v2(.1f, .1f), .2f, 1, 1, true).x == 0);
    v = z_input_deadzone(z_v2(1, 1), .2f, 1, 2, true);
    CHECK(NEAR(z_v2_len(v), 1));
    CHECK(z_input_deadzone(z_v2(NAN, 0), 0, 1, 1, true).x == 0);
    ZInput in = {0};
    ZInputMap m;
    z_input_map_init(&m, &in);
    z_input_map_attach(&m, &s, 0);
    ZInputAction *move = z_input_action_add(&m, "Move");
    move->type = Z_ACTION_VECTOR2;
    CHECK(z_input_action_bind_vector(move, Z_BIND_KEY, Z_KEY_W, 0, 1));
    CHECK(z_input_action_bind_vector(move, Z_BIND_KEY, Z_KEY_S, 0, -1));
    CHECK(z_input_action_bind_vector(move, Z_BIND_KEY, Z_KEY_A, -1, 0));
    CHECK(z_input_action_bind_vector(move, Z_BIND_KEY, Z_KEY_D, 1, 0));
    CHECK(z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_POS, Z_PAD_LX, 1, 0));
    CHECK(z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_NEG, Z_PAD_LX, -1, 0));
    CHECK(z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_POS, Z_PAD_LY, 0, 1));
    CHECK(z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_NEG, Z_PAD_LY, 0, -1));
    in.key_down[Z_KEY_W] = in.key_down[Z_KEY_D] = true;
    z_input_map_update(&m);
    v = z_input_vector(&m, "Move");
    CHECK(NEAR(v.x, .7071f) && NEAR(v.y, .7071f));
    in.key_down[Z_KEY_S] = true;
    z_input_map_update(&m);
    v = z_input_vector(&m, "Move");
    CHECK(NEAR(v.x, 1) && v.y == 0);
    memset(&in, 0, sizeof in);
    f.pads[1].axis[Z_PAD_LX] = .6f;
    z_input_system_update(&s);
    z_input_map_update(&m);
    CHECK(NEAR(z_input_vector(&m, "Move").x, .5f));
    ZInputAction *look = z_input_action_add(&m, "Look");
    look->type = Z_ACTION_VECTOR2;
    CHECK(z_input_action_bind_vector(look, Z_BIND_MOUSE_DELTA_X, 0, .01f, 0));
    CHECK(z_input_action_bind_vector(look, Z_BIND_MOUSE_DELTA_Y, 0, 0, -.01f));
    in.mouse_x = 25;
    in.mouse_y = -40;
    z_input_map_update(&m);
    CHECK(NEAR(z_input_vector(&m, "Look").x, .25f) && NEAR(z_input_vector(&m, "Look").y, .4f));
    z_input_map_update(&m);
    CHECK(z_input_vector(&m, "Look").x == 0);
    ZInputAction *jump = z_input_action_add(&m, "Jump");
    z_input_action_bind(jump, Z_BIND_PAD_BUTTON, Z_PAD_A);
    f.pads[1].button[Z_PAD_A] = true;
    z_input_system_update(&s);
    z_input_map_update(&m);
    CHECK(z_input_pressed(&m, "Jump"));
    f.pads[1].connected = false;
    z_input_system_update(&s);
    z_input_map_update(&m);
    CHECK(s.devices[1].removed && z_input_released(&m, "Jump") && z_input_vector(&m, "Move").x == 0);
    z_input_system_update(&s);
    CHECK(!s.devices[1].removed);
    CHECK(!z_input_rumble(&s, 0, (ZRumble){1, 1, 0, 0, 100}));
    int ui = z_input_context_add(&m, "UI", 100, true);
    ZInputAction *confirm = z_input_action_add(&m, "Confirm");
    confirm->context = ui;
    z_input_action_bind(confirm, Z_BIND_KEY, Z_KEY_SPACE);
    z_input_action_bind(jump, Z_BIND_KEY, Z_KEY_SPACE);
    in.key_down[Z_KEY_SPACE] = true;
    z_input_map_update(&m);
    CHECK(z_input_pressed(&m, "Confirm") && !z_input_down(&m, "Jump"));
    z_input_context_enable(&m, ui, false);
    z_input_map_update(&m);
    CHECK(z_input_released(&m, "Confirm") && z_input_pressed(&m, "Jump"));
    in.key_down[Z_KEY_SPACE] = false;
    z_input_map_update(&m);
    ZInputAction *fire = z_input_action_add(&m, "Fire");
    z_input_action_bind(fire, Z_BIND_KEY, 'F');
    z_input_defaults_capture(&m);
    CHECK(z_input_rebind_begin(&m, "Fire", 0));
    in.key_down[Z_KEY_SPACE] = true;
    z_input_map_update(&m);
    CHECK(m.rebind.status == Z_REBIND_CONFLICT && !z_input_down(&m, "Fire"));
    CHECK(z_input_rebind_accept(&m, true));
    CHECK(fire->bindings[0].code == Z_KEY_SPACE && jump->binding_count == 1);
    CHECK(z_input_overrides_save(&m, "bindings.override"));
    z_input_defaults_restore(&m);
    CHECK(fire->bindings[0].code == 'F' && jump->binding_count == 2);
    CHECK(z_input_overrides_load(&m, "bindings.override"));
    CHECK(fire->bindings[0].code == Z_KEY_SPACE && jump->binding_count == 1);
    CHECK(z_input_map_save(&m, "actions-v2.zinput"));
    ZInputMap n;
    z_input_map_init(&n, &in);
    CHECK(z_input_map_load(&n, "actions-v2.zinput"));
    CHECK(n.context_count == 2 && n.contexts[ui].priority == 100 && !n.contexts[ui].enabled);
    CHECK(n.actions[0].type == Z_ACTION_VECTOR2 && n.actions[0].scales[0].y == 1);
    z_write_file("bad-input.zinput", "ZINPUT 2\ncontext 0 1 0 \"Default\"\naction \"Broken\"\nbind 9 0 1 0\n",
                 strlen("ZINPUT 2\ncontext 0 1 0 \"Default\"\naction \"Broken\"\nbind 9 0 1 0\n"));
    int count = n.count;
    CHECK(!z_input_map_load(&n, "bad-input.zinput") && n.count == count);
    CHECK(z_input_rebind_begin(&m, "Fire", 0));
    z_input_map_update(&m);
    CHECK(m.rebind.status == Z_REBIND_WAITING);
    /* held key ignored */
    in.key_down[Z_KEY_ESCAPE] = true;
    z_input_map_update(&m);
    CHECK(m.rebind.status == Z_REBIND_CANCELLED);
    z_input_map_free(&m);
    z_input_map_free(&n);
    z_input_system_free(&s);
    CHECK(f.shutdown == 1 && f.rumble_calls == 2);
    remove("bindings.override");
    remove("actions-v2.zinput");
    remove("bad-input.zinput");
    printf("input system: %d failures\n", failures);
    return failures ? 1 : 0;
}
