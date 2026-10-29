/* Audio buses, panning, fades, music crossfade, positional sound maths and the audio source component. */
#include <stdio.h>
#include "zephyra/audio.h"
#include "zephyra/script.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

static float peak(int ch, int frames) {
    static float buf[8192 * 2];
    z_audio_mix(buf, frames);
    float m = 0;
    for (int i = 0; i < frames; i++) m = fmaxf(m, fabsf(buf[i * 2 + ch]));
    return m;
}

int main(void) {
    z_audio_init_offline(8000);
    short pcm[8000];
    for (int i = 0; i < 8000; i++) pcm[i] = 16384;   /* constant 0.5 */
    z_audio_write_wav("dc.wav", pcm, 8000, 8000);
    const ZAudioClip *clip = z_audio_clip_get("dc.wav");
    CHECK(clip && clip->frames == 8000, "clip decodes");

    int v = z_audio_play(clip, 1.0f, 1.0f, true);
    float l = peak(0, 64), r = peak(1, 64);
    CHECK(fabsf(l - 0.5f) < 0.01f && fabsf(r - 0.5f) < 0.01f, "centre: both channels at 0.5 (%f, %f)", l, r);
    z_audio_voice_set_pan(v, -1.0f);
    l = peak(0, 64); r = peak(1, 64);
    CHECK(l > 0.69f && r < 0.01f, "hard left: %f / %f", l, r);
    z_audio_voice_set_pan(v, 1.0f);
    l = peak(0, 64); r = peak(1, 64);
    CHECK(r > 0.69f && l < 0.01f, "hard right: %f / %f", l, r);
    z_audio_stop(v);

    z_audio_set_bus_volume(Z_BUS_MUSIC, 0.5f);
    ZAudioPlay p = z_audio_play_defaults();
    p.bus = Z_BUS_MUSIC; p.loop = true;
    int m = z_audio_play_ex(clip, p);
    CHECK(fabsf(peak(0, 64) - 0.25f) < 0.01f, "music bus at half volume");
    z_audio_set_bus_volume(Z_BUS_MUSIC, 1.0f);
    z_audio_stop(m);
    CHECK(z_audio_bus_from_name("Music") == Z_BUS_MUSIC && z_audio_bus_from_name("ui") == Z_BUS_UI && z_audio_bus_from_name("x") == -1, "bus names");

    { /* fade out stops the voice */
        int f = z_audio_play(clip, 1.0f, 1.0f, true);
        z_audio_voice_fade(f, 0, 0.1f, true);   /* 800 frames */
        float early = peak(0, 100);
        CHECK(early > 0.3f && early < 0.5f, "fading: %f", early);
        peak(0, 1000);
        CHECK(!z_audio_voice_playing(f), "stopped at the end of the fade");
    }
    { /* music crossfade */
        int a = z_audio_music_play(clip, 1.0f, 0.1f);
        peak(0, 1000);
        CHECK(z_audio_voice_playing(a) && fabsf(peak(0, 16) - 0.5f) < 0.02f, "first track faded in");
        int b = z_audio_music_play(clip, 1.0f, 0.1f);
        float mid = peak(0, 400);   /* during the crossfade both are audible, sum is about constant */
        CHECK(mid > 0.4f && mid < 1.01f, "crossfade level %f", mid);
        peak(0, 1000);
        CHECK(!z_audio_voice_playing(a) && z_audio_voice_playing(b), "old track gone, new one playing");
        z_audio_music_stop(0.05f);
        peak(0, 1000);
        CHECK(!z_audio_voice_playing(b), "music stop");
    }
    { /* spatial maths */
        float vol, pan;
        z_audio_spatial((ZVec2){0, 0}, (ZVec2){1, 0}, 2, 12, &vol, &pan);
        CHECK(vol == 1.0f && pan > 0 && pan < 0.2f, "inside the min distance: vol %f pan %f", vol, pan);
        z_audio_spatial((ZVec2){0, 0}, (ZVec2){-7, 0}, 2, 12, &vol, &pan);
        CHECK(fabsf(vol - 0.5f) < 1e-5f && pan == -1.0f, "halfway, to the left: vol %f pan %f", vol, pan);
        z_audio_spatial((ZVec2){0, 0}, (ZVec2){0, 30}, 2, 12, &vol, &pan);
        CHECK(vol == 0.0f && pan == 0.0f, "beyond the max distance");
    }
    { /* 3D positional sound */
        float vol, pan;
        ZVec3 right = z_v3(1, 0, 0);
        z_audio_spatial3(z_v3(0, 0, 0), right, z_v3(5, 0, 0), 2, 12, &vol, &pan);
        CHECK(fabsf(vol - 0.7f) < 1e-4f && pan > 0.99f, "to the right: vol %f pan %f", vol, pan);
        z_audio_spatial3(z_v3(0, 0, 0), right, z_v3(0, 0, -6), 2, 12, &vol, &pan);
        CHECK(fabsf(pan) < 1e-4f && fabsf(vol - 0.6f) < 1e-4f, "straight ahead pans to the centre: %f", pan);
        z_audio_spatial3(z_v3(0, 0, 0), right, z_v3(0, 8, 0), 2, 12, &vol, &pan);
        CHECK(fabsf(pan) < 1e-4f && fabsf(vol - 0.4f) < 1e-4f, "above: distance counts in 3D: vol %f", vol);
        z_audio_spatial3(z_v3(0, 0, 0), right, z_v3(-0.5f, 0, 0), 2, 12, &vol, &pan);
        CHECK(vol == 1.0f && pan < 0 && pan > -1.0f, "inside the minimum distance the pan is softened: %f", pan);
        z_audio_spatial3(z_v3(0, 0, 0), right, z_v3(30, 0, 0), 2, 12, &vol, &pan);
        CHECK(vol == 0.0f, "out of range");
    }
    { /* component: round trip and runtime following the listener */
        ZScene s; z_scene_init(&s, "t");
        ZEntity cam = z_entity_create(&s, "cam", 0);
        ZEntityData *cd = z_entity_get(&s, cam);
        cd->mask |= Z_COMP_CAMERA; cd->camera.primary = true; cd->camera.ortho_size = 5;
        ZEntity src = z_entity_create(&s, "src", 0);
        ZEntityData *sd = z_entity_get(&s, src);
        z_entity_add_audio(sd);
        snprintf(sd->audio.clip, sizeof sd->audio.clip, "dc.wav");
        sd->audio.loop = true; sd->audio.spatial = true; sd->audio.min_dist = 2; sd->audio.max_dist = 12; sd->audio.bus = Z_BUS_VOICE;
        sd->transform.position = (ZVec2){7, 0};
        z_scene_save(&s, "audio.zscene");
        ZScene l; z_scene_init(&l, "x");
        CHECK(z_scene_load(&l, "audio.zscene"), "load");
        const ZAudioSource *ls = &z_entity_get_const(&l, z_scene_find_name(&l, "src"))->audio;
        CHECK(ls->spatial && ls->bus == Z_BUS_VOICE && ls->min_dist == 2 && ls->max_dist == 12 && ls->loop, "audio round trip");
        ZRuntime rt; z_runtime_init(&rt, &s, NULL);
        z_runtime_update(&rt, 0.016f);
        float r2 = peak(1, 64), l2 = peak(0, 64);
        CHECK(r2 > l2 && fabsf(r2 + l2 - 0) > 0.0f && r2 < 0.5f, "positional source is quieter and panned right: L %f R %f", l2, r2);
        z_audio_stop_all();
        z_runtime_free(&rt);
        z_scene_free(&s); z_scene_free(&l);
        remove("audio.zscene");
    }
    { /* MP3: twelve silent MPEG-1 Layer III frames (128 kbps, 44.1 kHz) decode to 12 * 1152 stereo frames */
        unsigned char mp3[417 * 12];
        memset(mp3, 0, sizeof mp3);
        for (int f = 0; f < 12; f++) { mp3[f * 417] = 0xFF; mp3[f * 417 + 1] = 0xFB; mp3[f * 417 + 2] = 0x90; mp3[f * 417 + 3] = 0x00; }
        z_write_file("silence.mp3", mp3, sizeof mp3);
        float *pcm2 = NULL;
        int fr = 0, rate = 0;
        CHECK(z_audio_decode_file("silence.mp3", &pcm2, &fr, &rate), "MP3 decodes");
        CHECK(rate == 44100 && fr >= 11 * 1152 && fr <= 12 * 1152, "MP3 length %d frames at %d Hz", fr, rate);
        z_free(pcm2);
        remove("silence.mp3");
    }
    z_audio_shutdown();
    remove("dc.wav");
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("audio mixer tests passed\n");
    return 0;
}
