/* Headless audio + animation checks (no device, no GL). */
#include <stdio.h>
#include "zephyra/audio.h"
#include "zephyra/animation.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

int main(void) {
    /* ---- audio ---- */
    z_audio_init_offline(48000);
    enum { N = 22050 };   /* 0.5 s at 44.1 kHz */
    static short pcm[N];
    for (int i = 0; i < N; i++) pcm[i] = (short)(sinf(2 * 3.14159265f * 440.0f * (float)i / 44100.0f) * 16000);
    CHECK(z_audio_write_wav("t_sine.wav", pcm, N, 44100), "write wav");
    const ZAudioClip *clip = z_audio_clip_get("t_sine.wav");
    CHECK(clip != NULL, "decode wav");
    if (clip) {
        printf("clip: %d frames, %.3f s (resampled 44100 -> 48000)\n", clip->frames, clip->duration);
        CHECK(clip->frames == 24000, "expected 24000 frames after resampling, got %d", clip->frames);
        int v = z_audio_play(clip, 0.5f, 1.0f, false);
        CHECK(v > 0 && z_audio_voice_playing(v), "voice should be playing");
        static float mix[2 * 4800];
        float peak = 0;
        z_audio_mix(mix, 4800);
        for (int i = 0; i < 2 * 4800; i++) if (fabsf(mix[i]) > peak) peak = fabsf(mix[i]);
        printf("peak after 0.1 s at volume 0.5: %.3f\n", peak);
        CHECK(peak > 0.2f && peak < 0.51f, "unexpected peak %f", peak);
        for (int k = 0; k < 5; k++) z_audio_mix(mix, 4800);   /* run past the end */
        CHECK(!z_audio_voice_playing(v), "one-shot voice should have ended");
        int lp = z_audio_play(clip, 1.0f, 1.0f, true);
        for (int k = 0; k < 20; k++) z_audio_mix(mix, 4800);
        CHECK(z_audio_voice_playing(lp), "looping voice must keep playing");
        z_audio_stop_all();
        CHECK(z_audio_active_voices() == 0, "stop_all");
    }
    CHECK(z_audio_clip_get("does_not_exist.wav") == NULL, "missing clip is NULL");

    /* ---- animation ---- */
    ZAnimClip c;
    z_anim_clip_default(&c);
    snprintf(c.texture, sizeof c.texture, "sheet.png");
    c.cols = 4; c.rows = 2; c.fps = 10; c.loop = true;
    CHECK(z_anim_clip_save(&c, "t.zanim"), "save anim");
    ZAnimClip l;
    CHECK(z_anim_clip_load(&l, "t.zanim") && l.cols == 4 && l.rows == 2 && l.fps == 10, "load anim");
    CHECK(z_anim_clip_length(&l) == 8, "all cells by default");
    CHECK(z_anim_sheet_cell_at(&l, 0.35f) == 3, "cell at 0.35s");
    CHECK(z_anim_sheet_cell_at(&l, 0.85f) == 0, "loop wraps (8 frames at 10 fps = 0.8s)");
    ZRect uv = z_anim_cell_uv(&l, 5);   /* second row, second column */
    CHECK(fabsf(uv.x - 0.25f) < 1e-5f && fabsf(uv.y - 0.5f) < 1e-5f && fabsf(uv.w - 0.25f) < 1e-5f, "uv of cell 5");
    l.frame_count = 3; l.frames[0] = 7; l.frames[1] = 2; l.frames[2] = 4; l.loop = false;
    CHECK(z_anim_sheet_cell_at(&l, 0.15f) == 2 && z_anim_sheet_cell_at(&l, 9.0f) == 4, "custom sequence + clamp");
    z_anim_clip_save(&l, "t2.zanim");

    ZScene s; z_scene_init(&s, "t");
    ZEntity e = z_entity_create(&s, "anim", 0);
    ZEntityData *d = z_entity_get(&s, e);
    z_entity_add_animator(d);
    snprintf(d->animator.clip, sizeof d->animator.clip, "t2.zanim");
    for (int i = 0; i < 30; i++) z_animators_update(&s, 1.0f / 60.0f);
    d = z_entity_get(&s, e);
    printf("animator time %.3f playing=%d\n", d->animator.time, d->animator.playing);
    CHECK(!d->animator.playing, "non-looping clip must stop (3 frames @10fps = 0.3s)");
    CHECK(fabsf(d->animator.time - 0.3f) < 1e-4f, "time clamps to clip duration");

    /* scene round trip keeps the new components */
    z_entity_add_audio(d);
    snprintf(d->audio.clip, sizeof d->audio.clip, "t_sine.wav");
    d->audio.volume = 0.7f; d->audio.loop = true; d->audio.play_on_start = false;
    CHECK(z_scene_save(&s, "t.zscene"), "save scene");
    ZScene s2; z_scene_init(&s2, "x");
    CHECK(z_scene_load(&s2, "t.zscene"), "load scene");
    ZEntityData *d2 = z_entity_get(&s2, z_entity_handle(&s2.slots[0], 0));
    CHECK(d2 && (d2->mask & Z_COMP_ANIMATOR) && (d2->mask & Z_COMP_AUDIO), "components survive save/load");
    CHECK(d2 && !strcmp(d2->animator.clip, "t2.zanim") && d2->audio.loop && !d2->audio.play_on_start && fabsf(d2->audio.volume - 0.7f) < 1e-5f, "values survive save/load");
    z_scene_free(&s); z_scene_free(&s2);

    z_audio_shutdown();
    printf(failures ? "%d FAILURES\n" : "audio+animation: all checks passed\n", failures);
    return failures != 0;
}
