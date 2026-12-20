/* Generate a complete project in the CURRENT (empty) directory, then optionally
 * run it in a window. Usage: ai_audio_example [--generate | frame-count]. */
#include "zephyra/zephyra.h"
#include <stdio.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p, 0755)
#endif
static ZVec3 verts[16];
static int indices[24], nv, nt;
static void floor_mesh(ZScene *s, const char *name, float x, float y, float width, float depth) {
    int b = nv;
    verts[nv++] = z_v3(x, y, 0);
    verts[nv++] = z_v3(x, y, depth);
    verts[nv++] = z_v3(x + width, y, depth);
    verts[nv++] = z_v3(x + width, y, 0);
    int t[] = {b, b + 1, b + 2, b, b + 2, b + 3};
    memcpy(indices + nt * 3, t, sizeof t);
    nt += 2;
    ZEntity e = z_entity_create(s, name, 0);
    ZEntityData *d = z_entity_get(s, e);
    z_entity_add_mesh(d, "primitive:plane");
    d->mesh.unlit = true;
    d->mesh.color = (ZColor){0.08f + y * .02f, 0.12f + y * .02f, 0.18f + y * .02f, 1};
    d->transform.position = z_v2(x + width * .5f, y);
    d->transform.z = depth * .5f;
    d->transform.scale.x = width;
    d->transform.scale_z = depth;
}
static bool generate(ZScene *s) {
    MKDIR("Assets");
    z_scene_init(s, "AI and audio");
    s->lighting3d.ssao = false;
    floor_mesh(s, "Lower floor", 0, 0, 24, 20);
    floor_mesh(s, "Bridge", 0, 4, 14, 10);
    floor_mesh(s, "Island", 28, 0, 8, 20);
    ZNavLink link = {z_v3(22, 0, 10), z_v3(30, 0, 10), 1, 1, 2, true, 77};
    ZPolyNav *nav = z_poly_nav_build(verts, nv, indices, nt, NULL, &link, 1, z_poly_nav_defaults());
    if (!nav)
        return false;
    bool ok = z_poly_nav_save(nav, "Assets/World.znav");
    z_poly_nav_free(nav);
    if (!ok)
        return false;
    ZBehaviorTree tree = {.count = 1, .nodes = {{Z_BT_ACTION, -1, -1, 1, 0}}};
    if (!z_ai_tree_save(&tree, "Assets/Travel.zbt"))
        return false;
    for (int i = 0; i < 24; i++) {
        char name[64];
        snprintf(name, sizeof name, "Agent %02d", i);
        ZEntity e = z_entity_create(s, name, 0);
        ZEntityData *d = z_entity_get(s, e);
        z_entity_add_mesh(d, "primitive:capsule");
        d->mesh.unlit = true;
        d->mesh.color = (ZColor){0.2f + (i % 3) * .25f, 0.7f, 0.6f, 1};
        d->transform.scale = z_v2(.5f, .5f);
        d->transform.scale_z = .5f;
        d->transform.position = z_v2(2 + (i % 6) * .9f, 0.1f);
        d->transform.z = 12 + (i / 6) * 1.2f;
        z_entity_add_ai(d);
        strcpy(d->ai.behavior, "Assets/Travel.zbt");
        strcpy(d->ai.navigation, "Assets/World.znav");
        d->ai.destination = z_v3(32, 0, 8 + (i % 4));
    }
    ZEntity e = z_entity_create(s, "Camera", 0);
    ZEntityData *d = z_entity_get(s, e);
    d->mask |= Z_COMP_CAMERA;
    d->camera.primary = true;
    d->camera.perspective = true;
    d->camera.fov = 55;
    d->camera.near_clip = .1f;
    d->camera.far_clip = 120;
    d->camera.clear_color = (ZColor){.025f, .035f, .055f, 1};
    d->transform.position = z_v2(18, 26);
    d->transform.z = 40;
    d->transform.rot_x = -38;
    // Procedural original music: generated in bounded blocks, not one full-track allocation.
    short block[48000];
    for (int i = 0; i < 48000; i++)
        block[i] = (short)((sinf(2 * Z_PI * 110 * i / 48000) + .5f * sinf(2 * Z_PI * 165 * i / 48000)) * 1800);
    if (!z_audio_write_wav("Assets/Music.wav", block, 48000, 48000))
        return false;
    // Make a 60-second WAV by extending the source PCM on disk.
    FILE *f = fopen("Assets/Music.wav", "r+b");
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    for (int i = 1; i < 60; i++)
        fwrite(block, 2, 48000, f);
    unsigned data = 60 * 48000 * 2, riff = data + 36;
    fseek(f, 4, SEEK_SET);
    fwrite(&riff, 4, 1, f);
    fseek(f, 40, SEEK_SET);
    fwrite(&data, 4, 1, f);
    fclose(f);
    e = z_entity_create(s, "Streaming music", 0);
    d = z_entity_get(s, e);
    z_entity_add_audio(d);
    strcpy(d->audio.clip, "Assets/Music.wav");
    d->audio.streaming = true;
    d->audio.loop = true;
    d->audio.volume = .25f;
    d->audio.bus = Z_BUS_MUSIC;
    for (int i = 0; i < 4800; i++)
        block[i] = (short)(sinf(2 * Z_PI * 660 * i / 48000) * 5000 * (1 - i / 4800.0f));
    z_audio_write_wav("Assets/Arrival.wav", block, 4800, 48000);
    const char *event = "ZAUDIOEVENT 1 1 8 0.1 42\nlayer 0 20 0.3 0.9 1.1 1\nclip \"Arrival.wav\"\n";
    z_write_file("Assets/Arrival.zaudioevent", event, strlen(event));
    ZProjectSettings project;
    z_project_settings_default(&project);
    strcpy(project.name, "AI Audio");
    strcpy(project.start_scene, "Assets/Main.zscene");
    project.width = 1280;
    project.height = 720;
    strcpy(project.product, "AI Audio");
    project.pack_assets = true;
    z_project_settings_save(&project, "AI-Audio.zproject");
    return z_scene_save(s, "Assets/Main.zscene");
}
#ifndef Z_AI_AUDIO_GENERATOR_ONLY
int main(int argc, char **argv) {
    ZScene scene;
    if (!generate(&scene)) {
        fprintf(stderr, "Project generation failed\n");
        return 1;
    }
    if (argc > 1 && !strcmp(argv[1], "--generate")) {
        z_scene_free(&scene);
        puts("Generated Assets/Main.zscene and AI-Audio.zproject");
        return 0;
    }
    int frames = argc > 1 ? atoi(argv[1]) : 0;
    ZWindow *window = z_window_create("Zephyra AI and audio", 1280, 720);
    if (!window)
        return 77;
    if (!z_renderer_init())
        return 1;
    z_window_set_vsync(window, true);
    z_audio_init();
    z_audio_reverb(.3f, .6f, .2f);
    z_audio_bus_fx(Z_BUS_SFX, (ZAudioBusFX){-1, 1, 0, 0, 0, .2f});
    ZAudioEvent arrival;
    ZAudioEventState sounds = {0};
    bool loaded = z_audio_event_load(&arrival, "Assets/Arrival.zaudioevent");
    ZRuntime rt;
    z_runtime_init(&rt, &scene, z_window_input(window));
    double last = z_time_now();
    int frame = 0;
    bool running = true;
    int reached = 0;
    while (running && (!frames || frame < frames)) {
        double now = z_time_now();
        float dt = z_clamp((float)(now - last), 0, .05f);
        last = now;
        z_window_new_frame(window);
        ZEvent ev;
        while (z_window_poll(window, &ev))
            if (ev.type == Z_EVENT_CLOSE)
                running = false;
        if (z_window_input(window)->key_pressed[Z_KEY_ESCAPE])
            running = false;
        z_runtime_update(&rt, dt);
        int current = 0;
        for (int i = 0; i < scene.count; i++)
            if (scene.slots[i].alive && (scene.slots[i].mask & Z_COMP_AI) && scene.slots[i].transform.position.x > 28)
                current++;
        if (current > reached && loaded) {
            z_audio_event_emit(&arrival, &sounds, rt.time, 1, 1);
            z_ai_runtime_noise(rt.ai,
                               (ZAINoise){z_v3(30, 0, 10), z_scene_find_name(&scene, "Agent 00"), 20, 1, 1, rt.time});
        }
        reached = current;
        int w, h;
        z_window_size(window, &w, &h);
        z_rt_bind(NULL, w, h);
        z_scene_render_3d(&scene, z_scene_primary_camera(&scene), w, h);
        z_window_swap(window);
        frame++;
    }
    z_audio_event_stop(&sounds, 0);
    z_runtime_free(&rt);
    z_scene_free(&scene);
    z_audio_shutdown();
    z_render3d_shutdown();
    z_mesh_cache_clear();
    z_renderer_shutdown();
    z_window_destroy(window);
    return 0;
}

#endif
