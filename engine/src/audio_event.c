#include "zephyra/audio.h"
#include "zephyra/assets.h"
#include "text_asset.h"
#include <stdio.h>
/* ZAUDIOEVENT 1 <layers> <concurrency 1..16> <cooldown seconds> <seed>
 * layer <bus> <priority> <volume> <pitch_min> <pitch_max> <variants>
 * clip "relative/path.wav"  (one line per variant) */
bool z_audio_event_load(ZAudioEvent *out, const char *path) {
    if (!out || !path)
        return false;
    size_t size = 0;
    char *text = z_read_file(path, &size);
    if (!text)
        return false;
    ZAudioEvent event = {0};
    int version = 0, used = 0;
    bool ok = size < 65536 &&
              sscanf(text, "ZAUDIOEVENT %d %d %d %f %u%n", &version, &event.count, &event.concurrency, &event.cooldown,
                     &event.seed, &used) == 5 &&
              version == 1 && event.count > 0 && event.count <= 4 && event.concurrency > 0 && event.concurrency <= 16 &&
              isfinite(event.cooldown) && event.cooldown >= 0;
    char *p = text + used;
    const char *logical = z_asset_source(path);
    if (!logical)
        logical = path;
    const char *slash = strrchr(logical, '/');
    size_t prefix = slash ? (size_t)(slash - logical) + 1 : 0;
    for (int l = 0; l < event.count && ok; l++) {
        ZAudioEventLayer *e = &event.layers[l];
        used = 0;
        ok = sscanf(p, " layer %d %d %f %f %f %d%n", &e->bus, &e->priority, &e->volume, &e->pitch_min, &e->pitch_max,
                    &e->count, &used) == 6 &&
             e->bus >= 0 && e->bus < Z_BUS_COUNT && isfinite(e->volume) && e->volume >= 0 && e->volume <= 16 &&
             isfinite(e->pitch_min) && isfinite(e->pitch_max) && e->pitch_min >= 0.01f && e->pitch_max <= 16 &&
             e->pitch_min <= e->pitch_max && e->count >= 1 && e->count <= 8;
        p += used;
        for (int i = 0; i < e->count && ok; i++) {
            char clip[256] = {0}, full[512];
            used = 0;
            while (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t')
                p++;
            char *end = strchr(p, '\n');
            char save = 0;
            if (end) {
                save = *end;
                *end = 0;
            }
            ok = z_asset_quotes_valid(p, 255, 255) && sscanf(p, "clip \"%255[^\"]\"%n", clip, &used) == 1 && used > 0;
            if (end)
                *end = save;
            if (!ok)
                break;
            p += used;
            if (prefix + strlen(clip) >= sizeof full) {
                ok = false;
                break;
            }
            if (!strncmp(clip, "Assets/", 7) || !strncmp(clip, "asset:", 6))
                snprintf(full, sizeof full, "%s", clip);
            else {
                memcpy(full, logical, prefix);
                strcpy(full + prefix, clip);
            }
            e->clips[i] = z_audio_clip_get(full);
            if (!e->clips[i])
                ok = false;
        }
    }
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    ok = ok && !*p;
    z_free(text);
    if (ok)
        *out = event;
    return ok;
}
int z_audio_event_emit(ZAudioEvent *e, ZAudioEventState *s, double time, float gain, float pitch) {
    if (!e || !s || e->count < 1 || e->count > 4 || e->concurrency < 1 || e->concurrency > 16 || !isfinite(time) ||
        !isfinite(gain) || gain < 0 || !isfinite(pitch) || pitch <= 0)
        return 0;
    if (s->started && time - s->last_time < e->cooldown)
        return 0;
    if (s->count < 0 || s->count > 64)
        return 0;
    int active = 0, group = -1;
    for (int g = 0; g < 16; g++) {
        bool playing = false;
        for (int l = 0; l < 4; l++) {
            int index = g * 4 + l;
            if (!z_audio_voice_playing(s->voices[index]))
                s->voices[index] = 0;
            else
                playing = true;
        }
        if (playing)
            active++;
        else if (group < 0)
            group = g;
    }
    if (active >= e->concurrency || group < 0)
        return 0;
    int emitted = 0;
    for (int i = 0; i < e->count; i++) {
        ZAudioEventLayer *l = &e->layers[i];
        if (l->count < 1 || l->count > 8)
            continue;
        e->seed = e->seed * 1664525u + 1013904223u;
        unsigned variant = e->seed % (unsigned)l->count;
        e->seed = e->seed * 1664525u + 1013904223u;
        float t = (float)(e->seed >> 8) / 16777215;
        ZAudioPlay p = z_audio_play_defaults();
        p.volume = l->volume * gain;
        p.pitch = pitch * (l->pitch_min + (l->pitch_max - l->pitch_min) * t);
        p.bus = l->bus;
        int id = z_audio_play_ex(l->clips[variant], p);
        if (id) {
            z_audio_voice_priority(id, l->priority);
            int index = group * 4 + i;
            s->voices[index] = id;
            if (s->count <= index)
                s->count = index + 1;
            emitted++;
        }
    }
    if (emitted) {
        s->last_time = time;
        s->started = true;
    }
    return emitted;
}
void z_audio_event_stop(ZAudioEventState *s, float fade) {
    if (!s)
        return;
    for (int i = 0; i < s->count; i++)
        z_audio_voice_fade(s->voices[i], 0, fade, true);
    memset(s->voices, 0, sizeof s->voices);
    s->count = 0;
}
