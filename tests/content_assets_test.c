#include "zephyra/zephyra.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                            \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)
int main(void) {
    CHECK(z_assets_load("Assets/.zassets"));
    ZSpriteAtlas atlas;
    CHECK(z_sprite_atlas_load(&atlas, "Assets/atlas.zatlas"));
    CHECK(atlas.count == 1 && atlas.width == 1);
    ZSkeleton2D *skel = z_alloc(sizeof *skel);
    CHECK(z_skeleton2d_load(skel, "Assets/skeleton.zskel2d"));
    CHECK(skel->bone_count == 1 && skel->index_count == 3);
    z_free(skel);
    z_audio_init_offline(22050);
    ZAudioEvent event;
    CHECK(z_audio_event_load(&event, "Assets/Audio/event.zaudioevent"));
    CHECK(event.count == 1);
    const ZAudioClip *clip = z_audio_clip_get("Assets/silence.wav");
    CHECK(clip && clip->duration > .09f);
    CHECK(z_audio_bus_from_name("editor") == Z_BUS_EDITOR);
    /* Gameplay snapshots still accept their original four floats and leave preview gain alone. */
    z_audio_set_bus_volume(Z_BUS_EDITOR, .35f);
    float snapshot[4] = {0, 0, 0, 0};
    z_audio_snapshot(snapshot, 0);
    CHECK(z_audio_flush(100));
    CHECK(fabsf(z_audio_bus_volume(Z_BUS_EDITOR) - .35f) < .001f);
    float samples[1024], mix[1024];
    for (int i = 0; i < 1024; ++i)
        samples[i] = .5f;
    ZAudioClip tone = {0};
    tone.samples = samples;
    tone.frames = 512;
    tone.duration = 512.f / 22050;
    ZAudioPlay play = z_audio_play_defaults();
    play.bus = Z_BUS_EDITOR;
    play.loop = true;
    int voice = z_audio_play_ex(&tone, play);
    CHECK(voice);
    z_audio_mix(mix, 512);
    float energy = 0;
    for (int i = 0; i < 1024; ++i)
        energy += mix[i] * mix[i];
    CHECK(energy > 1);
    z_audio_stop(voice);
    CHECK(z_audio_flush(100));
    ZFont *font = z_font_get("Assets/font.zfont", 32);
    CHECK(font);
    char family[128], style[128];
    CHECK(z_font_face_name(font, false, family, sizeof family));
    CHECK(z_font_face_name(font, true, style, sizeof style));
    CHECK(strstr(family, "Roboto"));
    CHECK(z_font_glyph_total(font) > 100);
    CHECK(z_font_has_codepoint(font, 'A'));
    CHECK(!z_font_has_codepoint(font, 0x10ffff));
    ZTextLayout *layout = z_text_layout(font, "Hello العربية 中文", 400);
    CHECK(layout && z_text_glyph_count(layout) > 8);
    z_text_free(layout);
    z_font_cache_clear();
    z_audio_shutdown();
    z_assets_clear();
    printf("Content templates: native atlas, skeleton, audio event, font %s / %s, editor bus verified\n", family,
           style);
    return 0;
}
