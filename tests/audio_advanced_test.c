#include "zephyra/audio.h"
#include "zephyra/script.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            fprintf(stderr, "FAIL %d %s\n", __LINE__, #c);                                                             \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)
#ifdef Z_TEST_ALLOC_WRAP
static bool tracking;
static int allocations;
void *__real_z_alloc(size_t);
void *__real_z_realloc(void *, size_t);
void *__wrap_z_alloc(size_t n) {
    if (tracking)
        allocations++;
    return __real_z_alloc(n);
}
void *__wrap_z_realloc(void *p, size_t n) {
    if (tracking)
        allocations++;
    return __real_z_realloc(p, n);
}
#endif
static float buffer[48000 * 2];
static float energy(int frames, int ch) {
    float e = 0;
    for (int i = 0; i < frames; i++)
        e += buffer[i * 2 + ch] * buffer[i * 2 + ch];
    return e;
}
int main(int argc, char **argv) {
    CHECK(argc == 2);
    z_audio_init_offline(48000);
    short samples[48000];
    for (int i = 0; i < 48000; i++)
        samples[i] = (short)(sinf(2 * Z_PI * 220 * i / 48000) * 6000);
    CHECK(z_audio_write_wav("advanced.wav", samples, 48000, 48000));
    const ZAudioClip *clip = z_audio_clip_get("advanced.wav");
    CHECK(clip);
    int default_pitch=z_audio_play(clip,.1f,0,false);z_audio_mix(buffer,48000);z_audio_mix(buffer,1);CHECK(!z_audio_voice_playing(default_pitch));
    // Logical voices continue to advance while virtual. Priority controls the real budget.
    z_audio_real_voice_limit(1);
    int low = z_audio_play(clip, 0.1f, 1, false), high = z_audio_play(clip, 0.1f, 1, true);
    z_audio_voice_priority(high, 10);
#ifdef Z_TEST_ALLOC_WRAP
    tracking = true;
#endif
    z_audio_mix(buffer, 24000);
#ifdef Z_TEST_ALLOC_WRAP
    tracking = false;
    CHECK(allocations == 0);
#endif

    ZAudioStats stats = z_audio_stats();
    CHECK(stats.real_voices == 1 && stats.virtual_voices == 1);
    z_audio_mix(buffer, 24000);
    z_audio_mix(buffer, 1);
    CHECK(!z_audio_voice_playing(low) && z_audio_voice_playing(high));
    z_audio_stop_all();
    CHECK(!z_audio_voice_playing(high));
    CHECK(z_audio_flush(100));
    // Stable IDs cannot stop or modify a reused slot.
    int fresh = z_audio_play(clip, 0.2f, 1, true);
    z_audio_stop(high);
    z_audio_voice_set_volume(high, 0);
    z_audio_mix(buffer, 128);
    CHECK(energy(128, 0) > 0 && z_audio_voice_playing(fresh));
    z_audio_stop_all();
    CHECK(z_audio_flush(100));
    // HRTF carries interaural delay/shadow; reversing direction swaps channel energy.
    float impulse[512 * 2] = {0};
    impulse[0] = impulse[1] = 0.25f;
    ZAudioClip pulse = {.samples = impulse, .frames = 512};
    int v = z_audio_play(&pulse, 1, 1, false);
    CHECK(z_audio_voice_direction(v, z_v3(1, 0, 0), true));
    z_audio_mix(buffer, 256);
    float left = energy(256, 0), right = energy(256, 1);
    CHECK(right > left * 1.4f);
    int first_l = -1, first_r = -1;
    for (int i = 0; i < 256; i++) {
        if (first_l < 0 && fabsf(buffer[i * 2]) > 0.00001f)
            first_l = i;
        if (first_r < 0 && fabsf(buffer[i * 2 + 1]) > 0.00001f)
            first_r = i;
    }
    CHECK(first_l > first_r);
    z_audio_stop_all();
    v = z_audio_play(&pulse, 1, 1, false);
    CHECK(z_audio_voice_direction(v, z_v3(-1, 0, 0), true));
    z_audio_mix(buffer, 256);
    CHECK(energy(256, 0) > energy(256, 1) * 1.4f);
    z_audio_stop_all();
    CHECK(z_audio_flush(100));
    // Hierarchical routing cannot contain cycles. EQ changes low-frequency energy.
    CHECK(!z_audio_bus_fx(0, (ZAudioBusFX){0, 1, 0, 0, 0, 0}));
    CHECK(z_audio_bus_fx(Z_BUS_MUSIC, (ZAudioBusFX){Z_BUS_SFX, 1, -18, 0, 0, 0}));
    z_audio_set_bus_volume(Z_BUS_SFX, 0);
    ZAudioPlay play = z_audio_play_defaults();
    play.bus = Z_BUS_MUSIC;
    play.loop = true;
    z_audio_play_ex(clip, play);
    z_audio_mix(buffer, 256);
    CHECK(energy(256, 0) < 1e-10f);
    z_audio_set_bus_volume(Z_BUS_SFX, 1);
    z_audio_mix(buffer, 1024);
    CHECK(energy(1024, 0) > 0.01f);
    float snapshot[] = {0, 0, 0, 0};
    z_audio_snapshot(snapshot, 0.01f);
    z_audio_mix(buffer, 1024);
    CHECK(fabsf(buffer[2046]) < 0.00001f);
    z_audio_stop_all();
    for (int i = 0; i < Z_BUS_COUNT; i++) {
        z_audio_set_bus_volume(i, 1);
        CHECK(z_audio_bus_fx(i, (ZAudioBusFX){-1, 1, 0, 0, 0, i == 0 ? 1 : 0}));
    }
    z_audio_reverb(1, 0.7f, 0.2f);
    z_audio_play(&pulse, 1, 1, false);
    z_audio_mix(buffer, 4800);
    float tail = 0;
    for (int i = 2000; i < 9600; i++)
        tail += fabsf(buffer[i]);
    CHECK(tail > 0.01f);
    z_audio_reverb(0, 0, 0);
    CHECK(z_audio_flush(100));
    // Background streaming from an archive, independent of the main asset cursor.
    size_t size = 0;
    char *wav = z_read_file("advanced.wav", &size);
    CHECK(wav);
    ZPakWriter *pak = z_pak_begin("music.zpak");
    CHECK(pak && z_pak_add(pak, "Music/track.wav", wav, size) && z_pak_end(pak));
    z_free(wav);
    CHECK(z_pak_mount("music.zpak"));
    ZAudioStream *stream = z_audio_stream_open("Music/track.wav", true);
    CHECK(stream);
    CHECK(z_audio_stream_buffer_bytes() == 65536);
    int music = z_audio_stream_play(stream, 0.5f, 0);
    CHECK(music);
    z_audio_mix(buffer, 1024);
    CHECK(energy(1024, 0) > 0.01f);
    CHECK(z_audio_stream_seek(stream, 0.5f));
    z_audio_mix(buffer, 1024);
    CHECK(energy(1024, 0) > 0.01f);
    CHECK(!z_audio_stream_seek(stream, 999));
    z_audio_stream_close(stream);
    z_pak_unmount_all();
    char ogg_path[1024];
    snprintf(ogg_path, sizeof ogg_path, "%s/tests/assets/stream.ogg", argv[1]);
    stream = z_audio_stream_open(ogg_path, false);
    CHECK(stream);
    CHECK(z_audio_stream_play(stream, .5f, 0));
    z_audio_mix(buffer, 2048);
    CHECK(energy(2048, 0) > .01f);
    CHECK(z_audio_stream_seek(stream, .7f));
    z_audio_mix(buffer, 2048);
    CHECK(energy(2048, 0) > .01f);
    z_audio_stream_close(stream);
    // Events: variants, layer routing, pitch parameter, cooldown and instance concurrency.
    const char *asset =
        "ZAUDIOEVENT 1 1 1 0.2 42\nlayer 0 10 0.2 0.9 1.1 2\nclip \"advanced.wav\"\nclip \"advanced.wav\"\n";
    CHECK(z_write_file("impact.zaudioevent", asset, strlen(asset)));
    ZAudioEvent event;
    ZAudioEventState state = {0};
    CHECK(z_audio_event_load(&event, "impact.zaudioevent"));
    CHECK(z_audio_event_emit(&event, &state, 1, 1, 1) == 1);
    CHECK(z_audio_event_emit(&event, &state, 1.1, 1, 1) == 0);
    CHECK(z_audio_event_emit(&event, &state, 2, 1, 1) == 0);
    z_audio_mix(buffer, 48000);
    z_audio_mix(buffer, 48000);
    CHECK(z_audio_event_emit(&event, &state, 3, 1, 1) == 1);
    z_audio_event_stop(&state, 0);
    CHECK(z_audio_flush(100));
    // Queue overload is bounded and observable; processing restores capacity.
    for (int i = 0; i < 1100; i++)
        z_audio_set_master_volume(1);
    CHECK(z_audio_stats().commands_dropped > 0);
    z_audio_mix(NULL, 0);
    CHECK(z_audio_flush(100));
    // Advanced source settings survive scene files and old defaults remain valid.
    ZScene scene, copy;
    z_scene_init(&scene, "audio");
    ZEntity e = z_entity_create(&scene, "music", 0);
    ZEntityData *d = z_entity_get(&scene, e);
    z_entity_add_audio(d);
    strcpy(d->audio.clip, "advanced.wav");
    d->audio.use_asset_defaults = false; /* explicit per-source streaming override */
    d->audio.streaming = true;
    d->audio.hrtf = true;
    CHECK(z_scene_save(&scene, "advanced.zscene"));
    z_scene_init(&copy, "copy");
    CHECK(z_scene_load(&copy, "advanced.zscene"));
    d = z_entity_get(&copy, z_scene_find_name(&copy, "music"));
    CHECK(d->audio.streaming && d->audio.hrtf && !d->audio.stream);
    ZRuntime rt;
    z_runtime_init(&rt, &copy, NULL);
    z_runtime_update(&rt, 0.016f);
    CHECK(d->audio.stream && d->audio.voice);
    ZScene clone;
    z_scene_init(&clone, "clone");
    z_scene_copy(&clone, &copy);
    CHECK(!z_entity_get(&clone, z_scene_find_name(&clone, "music"))->audio.stream);
    z_scene_free(&clone);
    z_runtime_free(&rt);
    CHECK(!d->audio.stream);
    z_scene_free(&scene);
    z_scene_free(&copy);
    // Shutdown also drains a saturated control queue before joining decoders/freeing clips.
    stream = z_audio_stream_open("advanced.wav", true);
    CHECK(stream);
    CHECK(z_audio_stream_play(stream, .2f, 0));
    for (int i = 0; i < 1100; i++)
        z_audio_set_master_volume(1);
    z_audio_shutdown();
    remove("advanced.wav");
    remove("music.zpak");
    remove("impact.zaudioevent");
    remove("advanced.zscene");
    puts("advanced audio tests passed");
    return 0;
}
