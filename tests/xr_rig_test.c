#include "zephyra/xr_rig.h"
#include <stdio.h>
#include <stdlib.h>
#define REQUIRE(x)                                                                                                     \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                            \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)
static bool near(float a, float b) { return fabsf(a - b) < .002f; }
static ZXrPose tracked(float x, float y, float z) {
    ZXrPose p = {0};
    p.position = z_v3(x, y, z);
    p.rotation[3] = 1;
    p.position_valid = p.orientation_valid = p.tracked = true;
    return p;
}
static ZXrFrame frame(void) {
    ZXrFrame f = {0};
    f.running = f.focused = true;
    f.head = tracked(.2f, 1.6f, .1f);
    for (int h = 0; h < 2; h++) {
        f.hands[h].active = true;
        f.hands[h].grip = tracked(h ? .3f : -.3f, 1.2f, -.2f);
        f.hands[h].aim = f.hands[h].grip;
        strcpy(f.hands[h].profile, "/interaction_profiles/khr/simple_controller");
    }
    return f;
}
static void rig_test(void) {
    ZXrRig r;
    z_xr_rig_init(&r);
    ZXrFrame f = frame();
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(near(r.head.position.y, 1.6f));
    REQUIRE(z_xr_rig_recenter(&r, z_v3(4, 0, 5), 0));
    REQUIRE(near(r.head.position.x, 4) && near(r.head.position.z, 5));
    ZVec3 before = r.head.position;
    z_xr_rig_turn(&r, 1, .02f);
    REQUIRE(near(r.head.position.x, before.x) && near(r.head.position.z, before.z));
    float yaw = r.yaw;
    z_xr_rig_turn(&r, 1, .02f);
    REQUIRE(near(yaw, r.yaw));
    z_xr_rig_turn(&r, 0, .02f);
    z_xr_rig_turn(&r, 1, .02f);
    REQUIRE(!near(yaw, r.yaw));
    REQUIRE(z_v3_len(z_xr_rig_movement(&r, (ZVec2){0, 1}, .02f)) > 0);
    REQUIRE(z_v3_len(z_xr_rig_movement(&r, (ZVec2){NAN, 0}, .02f)) == 0);
    ZVec3 dir;
    float distance;
    REQUIRE(z_xr_audio_direction(&r, z_v3_add(r.head.position, z_v3(0, 0, -2)), &dir, &distance));
    REQUIRE(near(distance, 2));
    f.focused = false;
    z_xr_rig_update(&r, &f, .01f);
    yaw = r.yaw;
    z_xr_rig_turn(&r, 1, .02f);
    REQUIRE(near(yaw, r.yaw));
    REQUIRE(!z_xr_audio_direction(&r, z_v3(0, 0, 0), &dir, &distance));
    f = frame();
    z_xr_rig_init(&r);
    z_xr_rig_update(&r, &f, .01f);
    r.comfort.snap_turn = false;
    z_xr_rig_turn(&r, 1, .02f);
    REQUIRE(r.yaw < 0);
}
static void reference_test(void) {
    ZXrRig r;
    z_xr_rig_init(&r);
    ZXrFrame f = frame();
    z_xr_rig_update(&r, &f, .01f);
    ZVec3 head = r.head.position;
    f.reference_changed = true;
    f.reference_delta = tracked(1, 0, 0);
    f.head.position.x -= 1;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(near(r.head.position.x, head.x) && near(r.head.position.y, head.y));
    memset(&f.reference_delta, 0, sizeof f.reference_delta);
    f.head.position.x -= 2;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(near(r.head.position.x, head.x));
    f.reference_changed = false;
    f.head.rotation[1] = sinf(Z_PI * .25f);
    f.head.rotation[3] = cosf(Z_PI * .25f);
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(z_xr_rig_recenter(&r, z_v3(0, 0, 0), 0));
    ZVec3 direction;
    float distance;
    REQUIRE(z_xr_audio_direction(&r, z_v3_add(r.head.position, z_v3(0, 0, -1)), &direction, &distance));
    REQUIRE(near(direction.z, -1) && near(direction.x, 0));
}
static void interaction_test(void) {
    ZXrRig r;
    z_xr_rig_init(&r);
    ZXrFrame f = frame();
    f.hands[0].grip = tracked(0, 0, 0);
    f.hands[0].aim = tracked(0, 0, 0);
    z_xr_rig_update(&r, &f, .01f);
    ZXrCanvas c = {z_v3(-1, 1, -2), z_v3(1, 0, 0), z_v3(0, -1, 0), .01f, 200, 200};
    ZVec2 pixel;
    float distance;
    REQUIRE(z_xr_ui_pointer(&r, 0, &c, &pixel, &distance));
    REQUIRE(near(pixel.x, 100) && near(pixel.y, 100) && near(distance, 2));
    c.origin.z = 2;
    REQUIRE(!z_xr_ui_pointer(&r, 0, &c, &pixel, &distance));
    ZScene s;
    z_scene_init(&s, "XR grab");
    ZEntity e = z_entity_create(&s, "cube", Z_NULL_ENTITY);
    ZEntityData *d = z_entity_get(&s, e);
    z_entity_add_body3d(d);
    d->body3d.type = Z_BODY_DYNAMIC;
    z_entity_set_world_position3(&s, e, z_v3(.1f, 0, 0));
    REQUIRE(z_xr_rig_grab(&r, 0, &s, e));
    REQUIRE(d->body3d.type == Z_BODY_KINEMATIC);
    REQUIRE(!z_xr_rig_grab(&r, 1, &s, e));
    f.hands[0].grip.position.x = 1;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(near(z_entity_world_position3(&s, e).x, 1.1f));
    f.focused = false;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(d->body3d.type == Z_BODY_DYNAMIC && r.grabbed[0] == Z_NULL_ENTITY);
    f.focused = true;
    f.hands[0].grip.position.x = 1;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(z_xr_rig_grab(&r, 0, &s, e));
    z_entity_destroy(&s, e);
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(r.grabbed[0] == Z_NULL_ENTITY);
    z_scene_free(&s);
}
static void ui_test(void) {
    ZXrRig r;
    z_xr_rig_init(&r);
    ZXrFrame f = frame();
    f.hands[0].aim = tracked(0, 0, 0);
    f.hands[1].aim = tracked(0, 0, 0);
    z_xr_rig_update(&r, &f, .01f);
    ZScene scene;
    z_scene_init(&scene, "XR UI");
    ZEntity e = z_entity_create(&scene, "button", Z_NULL_ENTITY);
    ZEntityData *d = z_entity_get(&scene, e);
    z_entity_add_ui(d, Z_UI_BUTTON);
    d->ui.anchor = Z_ANCHOR_TOP_LEFT;
    d->ui.pivot = z_v2(0, 0);
    d->ui.offset = z_v2(0, 0);
    d->ui.size = z_v2(200, 200);
    ZXrCanvas c = {z_v3(-1, 1, -2), z_v3(1, 0, 0), z_v3(0, -1, 0), .01f, 200, 200};
    ZEntity clicked[2];
    f.hands[0].select = true;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(z_xr_ui_update(&r, 0, &c, &scene, clicked, 2) == 0);
    f.hands[0].select = false;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(z_xr_ui_update(&r, 0, &c, &scene, clicked, 2) == 1 && clicked[0] == e);
    f.hands[1].select = true;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(z_xr_ui_update(&r, 1, &c, &scene, clicked, 2) == 0);
    f.focused = false;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(z_xr_ui_update(&r, 1, &c, &scene, clicked, 2) == 0 && !d->ui.pressed);
    z_xr_rig_detach(&r);
    z_scene_free(&scene);
}
static void input_test(void) {
    ZXrInputAdapter adapter = {0};
    ZInputBackend backend = z_xr_input_backend(&adapter);
    ZInputSystem system;
    REQUIRE(z_input_system_init(&system, &backend));
    ZInputMap map;
    z_input_map_init(&map, NULL);
    z_input_map_attach(&map, &system, 1);
    ZInputAction *a = z_input_action_add(&map, "fire");
    REQUIRE(z_input_action_bind(a, Z_BIND_PAD_BUTTON, Z_PAD_A));
    ZXrFrame f = frame();
    f.hands[1].select = true;
    z_xr_input_update(&adapter, &system, &f);
    z_input_map_update(&map);
    REQUIRE(z_input_pressed(&map, "fire"));
    uint64_t id = z_input_player_device(&system, 1)->id;
    strcpy(f.hands[1].profile, "/interaction_profiles/oculus/touch_controller");
    z_xr_input_update(&adapter, &system, &f);
    REQUIRE(z_input_player_device(&system, 1)->id != id);
    f.focused = false;
    z_xr_input_update(&adapter, &system, &f);
    z_input_map_update(&map);
    REQUIRE(z_input_released(&map, "fire") && !z_input_down(&map, "fire"));
    f = frame();
    f.hands[0].active = false;
    f.hands[1].select = true;
    z_xr_input_update(&adapter, &system, &f);
    z_input_map_update(&map);
    REQUIRE(z_input_pressed(&map, "fire"));
    REQUIRE(z_input_player_device(&system, 0) == NULL);
    REQUIRE(z_input_player_device(&system, 1) != NULL);
    REQUIRE(z_xr_input_default_actions(&map));
    f.hands[1].stick = (ZVec2){-.8f, -.7f};
    system.deadzone = 0;
    z_xr_input_update(&adapter, &system, &f);
    z_input_map_update(&map);
    ZVec2 motion = z_input_vector(&map, "move");
    REQUIRE(motion.x < -.5f && motion.y < -.5f);
    z_input_map_free(&map);
    z_input_system_free(&system);
}
static void teleport_test(void) {
    ZVec3 v[] = {{0, 0, 0}, {0, 0, 10}, {10, 0, 10}, {10, 0, 0}, {20, 0, 0}, {20, 0, 10}, {30, 0, 10}, {30, 0, 0}};
    int t[] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
    ZNavBuild config = z_poly_nav_defaults();
    ZPolyNav *nav = z_poly_nav_build(v, 8, t, 4, NULL, NULL, 0, config);
    REQUIRE(nav);
    ZXrRig r;
    z_xr_rig_init(&r);
    ZXrFrame f = frame();
    f.head.position = z_v3(2, 1.6f, 2);
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(z_xr_rig_teleport(&r, nav, z_v3(5, 0, 5), NULL));
    REQUIRE(near(r.head.position.x, 5) && near(r.head.position.z, 5));
    REQUIRE(r.fade > 0);
    ZVec3 before = r.origin;
    REQUIRE(!z_xr_rig_teleport(&r, nav, z_v3(22, 0, 2), NULL));
    REQUIRE(near(r.origin.x, before.x));
    REQUIRE(!z_xr_rig_teleport(&r, nav, z_v3(5, 20, 5), NULL));
    /* LOCAL seated origin must retain its explicit eye-height offset. */
    z_xr_rig_init(&r);
    f = frame();
    f.head.position = z_v3(2, 0, 2);
    r.origin.y = 1.2f;
    z_xr_rig_update(&r, &f, .01f);
    REQUIRE(z_xr_rig_teleport(&r, nav, z_v3(5, 0, 5), NULL));
    REQUIRE(near(r.head.position.y, 1.2f));
    z_poly_nav_free(nav);
}
int main(void) {
    rig_test();
    reference_test();
    interaction_test();
    ui_test();
    input_test();
    teleport_test();
    puts("XR rig/input/navmesh/interaction checks passed");
    return 0;
}
