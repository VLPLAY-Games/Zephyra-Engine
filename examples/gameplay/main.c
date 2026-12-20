/* Run from the repository root. Optional argument: fixed number of frames. */
#include "zephyra/zephyra.h"
#include <stdio.h>
int main(int argc, char **argv) {
    int frames = argc > 1 ? atoi(argv[1]) : 0;
    ZWindow *window = z_window_create("Zephyra: input and animation 3D", 960, 640);
    if (!window)
        return 77;
    if (!z_renderer_init())
        return 1;
    z_window_set_vsync(window, true);
    ZInputSystem devices;
    bool pads = z_input_system_init(&devices, NULL);
    ZInputMap actions;
    z_input_map_init(&actions, z_window_input(window));
    if (pads)
        z_input_map_attach(&actions, &devices, 0);
    ZInputAction *move = z_input_action_add(&actions, "Move");
    move->type = Z_ACTION_VECTOR2;
    z_input_action_bind_vector(move, Z_BIND_KEY, Z_KEY_W, 0, 1);
    z_input_action_bind_vector(move, Z_BIND_KEY, Z_KEY_S, 0, -1);
    z_input_action_bind_vector(move, Z_BIND_KEY, Z_KEY_A, -1, 0);
    z_input_action_bind_vector(move, Z_BIND_KEY, Z_KEY_D, 1, 0);
    z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_POS, Z_PAD_LX, 1, 0);
    z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_NEG, Z_PAD_LX, -1, 0);
    z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_POS, Z_PAD_LY, 0, 1);
    z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_NEG, Z_PAD_LY, 0, -1);
    z_input_action_bind(z_input_action_add(&actions, "Run"), Z_BIND_KEY, Z_KEY_LSHIFT);
    z_input_action_bind(z_input_action_find(&actions, "Run"), Z_BIND_PAD_BUTTON, Z_PAD_L3);
    z_input_action_bind(z_input_action_add(&actions, "Wave"), Z_BIND_KEY, Z_KEY_SPACE);
    z_input_action_bind(z_input_action_find(&actions, "Wave"), Z_BIND_PAD_BUTTON, Z_PAD_A);
    z_input_defaults_capture(&actions);
    z_input_overrides_load(&actions, "/tmp/zephyra-example-bindings.override");
    ZScene scene;
    z_scene_init(&scene, "Gameplay systems");
    scene.lighting3d.ssao = false;
    ZEntity actor = z_entity_create(&scene, "Player", 0);
    ZEntityData *d = z_entity_get(&scene, actor);
    z_entity_add_mesh(d, "examples/gameplay/Character.gltf");
    snprintf(d->mesh.animator3d.controller, 256, "examples/gameplay/Locomotion.zanim3d");
    d->mesh.animator3d.root_mode = 2;
    d->mesh.unlit = true;
    ZEntity floor = z_entity_create(&scene, "Floor", 0);
    ZEntityData *fd = z_entity_get(&scene, floor);
    z_entity_add_mesh(fd, "primitive:plane");
    fd->transform.scale = z_v2(30, 1);
    fd->transform.scale_z = 30;
    fd->mesh.color = (ZColor){.15f, .2f, .23f, 1};
    ZEntity camera = z_entity_create(&scene, "Camera", 0);
    ZEntityData *cam = z_entity_get(&scene, camera);
    cam->mask |= Z_COMP_CAMERA;
    cam->camera.perspective = true;
    cam->camera.fov = 50;
    cam->camera.near_clip = .1f;
    cam->camera.far_clip = 100;
    cam->camera.clear_color = (ZColor){.025f, .035f, .055f, 1};
    cam->transform.z = 7;
    cam->transform.position = z_v2(0, 1);
    bool running = true;
    double previous = z_time_now();
    int frame = 0;
    unsigned steps = 0;
    while (running && (!frames || frame < frames)) {
        double now = z_time_now();
        float dt = (float)(now - previous);
        previous = now;
        if (dt > .05f)
            dt = .05f;
        z_window_new_frame(window);
        ZEvent ev;
        while (z_window_poll(window, &ev))
            if (ev.type == Z_EVENT_CLOSE)
                running = false;
        const ZInput *in = z_window_input(window);
        if (in->key_pressed[Z_KEY_ESCAPE])
            running = false;
        if (pads)
            z_input_system_update(&devices);
        z_input_map_update(&actions);
        if (in->key_pressed['R'])
            z_input_rebind_begin(&actions, "Wave", 0);
        if (actions.rebind.status == Z_REBIND_CONFLICT)
            z_input_rebind_accept(&actions, true);
        if (actions.rebind.status == Z_REBIND_DONE) {
            z_input_overrides_save(&actions, "/tmp/zephyra-example-bindings.override");
            actions.rebind.status = Z_REBIND_IDLE;
        }
        ZVec2 input = z_input_vector(&actions, "Move");
        float speed = z_v2_len(input) * (z_input_down(&actions, "Run") ? 2 : 1);
        if (speed > .01f)
            d->transform.rot_y = atan2f(input.x, input.y) * Z_RAD2DEG;
        z_anim3d_set_parameter(&scene, actor, "Speed", speed);
        if (z_input_pressed(&actions, "Wave"))
            z_anim3d_trigger(&scene, actor, "Wave");
        z_models_update(&scene, dt);
        ZAnim3DEmitted events[16];
        int count = z_anim3d_events(&scene, events, 16, NULL);
        for (int i = 0; i < count; i++) {
            steps += (unsigned)events[i].occurrences;
            z_input_rumble(&devices, 0, (ZRumble){.1f, .2f, 160, 320, 50});
        }
        cam->transform.position.x = d->transform.position.x;
        cam->transform.z = d->transform.z + 7;
        int w, h;
        z_window_size(window, &w, &h);
        z_rt_bind(NULL, w, h);
        z_scene_render_3d(&scene, camera, w, h);
        z_window_swap(window);
        if (frame % 30 == 0) {
            char title[160];
            snprintf(title, sizeof title,
                     "WASD/stick: move | Shift/L3: run | Space/A: wave | R: rebind | %s | events %u",
                     z_anim3d_state(&scene, actor), steps);
            z_window_set_title(window, title);
        }
        frame++;
    }
    z_scene_free(&scene);
    z_input_map_free(&actions);
    z_input_system_free(&devices);
    z_render3d_shutdown();
    z_renderer_shutdown();
    z_window_destroy(window);
    return 0;
}
