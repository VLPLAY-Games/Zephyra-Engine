#include "zephyra/audio.h"
#include "audio_internal.h"

#include <stdio.h>

#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef CRITICAL_SECTION ZMutex;
static void mutex_init(ZMutex *m) { InitializeCriticalSection(m); }
static void mutex_lock(ZMutex *m) { EnterCriticalSection(m); }
static void mutex_unlock(ZMutex *m) { LeaveCriticalSection(m); }
#else
#include <pthread.h>
typedef pthread_mutex_t ZMutex;
static void mutex_init(ZMutex *m) { pthread_mutex_init(m, NULL); }
static void mutex_lock(ZMutex *m) { pthread_mutex_lock(m); }
static void mutex_unlock(ZMutex *m) { pthread_mutex_unlock(m); }
#endif

#define MAX_VOICES 64

typedef struct Voice {
    int id;
    const ZAudioClip *clip;
    double pos;      /* in frames */
    float volume, pitch, pan;
    bool loop, active;
    int bus;
    float fade_rate;     /* volume change per frame while fading */
    float fade_target;
    bool stop_at_target;
} Voice;

static struct {
    ZMutex lock;
    bool ready, device;
    int rate;
    float master;
    float bus_volume[Z_BUS_COUNT];
    int music_voice;
    Voice voices[MAX_VOICES];
    int next_id;
} A;

/* ------------------------------------------------------------------ decode */

static bool decode_wav(const unsigned char *d, size_t n, float **out, int *frames, int *rate) {
    if (n < 44 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return false;
    int fmt = 0, ch = 0, bits = 0, sr = 0;
    const unsigned char *data = NULL;
    size_t data_len = 0;
    for (size_t p = 12; p + 8 <= n;) {
        uint32_t len = d[p + 4] | (d[p + 5] << 8) | (d[p + 6] << 16) | ((uint32_t)d[p + 7] << 24);
        if (!memcmp(d + p, "fmt ", 4) && p + 8 + 16 <= n) {
            fmt = d[p + 8] | (d[p + 9] << 8);
            ch = d[p + 10] | (d[p + 11] << 8);
            sr = d[p + 12] | (d[p + 13] << 8) | (d[p + 14] << 16) | (d[p + 15] << 24);
            bits = d[p + 22] | (d[p + 23] << 8);
            if (fmt == 0xFFFE && len >= 26) fmt = d[p + 8 + 24] | (d[p + 8 + 25] << 8);   /* WAVE_FORMAT_EXTENSIBLE */
        } else if (!memcmp(d + p, "data", 4)) {
            data = d + p + 8;
            data_len = p + 8 + len <= n ? len : n - p - 8;
            break;
        }
        p += 8 + len + (len & 1);
    }
    if (!data || ch < 1 || ch > 2 || sr <= 0) return false;
    if (!((fmt == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && bits == 32))) return false;
    int bps = bits / 8, count = (int)(data_len / (size_t)(bps * ch));
    float *buf = z_alloc(sizeof(float) * 2 * (size_t)(count ? count : 1));
    for (int i = 0; i < count; i++) {
        float s[2] = {0, 0};
        for (int c = 0; c < ch; c++) {
            const unsigned char *q = data + ((size_t)i * (size_t)ch + (size_t)c) * (size_t)bps;
            float v;
            if (fmt == 3) { float f; memcpy(&f, q, 4); v = f; }
            else if (bits == 8) v = ((int)q[0] - 128) / 128.0f;
            else if (bits == 16) v = (short)(q[0] | (q[1] << 8)) / 32768.0f;
            else if (bits == 24) v = ((int)((q[0] << 8) | (q[1] << 16) | ((uint32_t)q[2] << 24)) >> 8) / 8388608.0f;
            else v = (int)(q[0] | (q[1] << 8) | (q[2] << 16) | ((uint32_t)q[3] << 24)) / 2147483648.0f;
            s[c] = v;
        }
        buf[i * 2] = s[0];
        buf[i * 2 + 1] = ch == 2 ? s[1] : s[0];
    }
    *out = buf; *frames = count; *rate = sr;
    return true;
}

static bool decode_ogg(const unsigned char *d, size_t n, float **out, int *frames, int *rate) {
    int err = 0;
    stb_vorbis *v = stb_vorbis_open_memory(d, (int)n, &err, NULL);
    if (!v) return false;
    stb_vorbis_info info = stb_vorbis_get_info(v);
    int total = (int)stb_vorbis_stream_length_in_samples(v);
    float *buf = z_alloc(sizeof(float) * 2 * (size_t)(total ? total : 1));
    int got = 0;
    float tmp[4096 * 2];
    if (info.channels < 1 || info.channels > 2) { stb_vorbis_close(v); z_free(buf); return false; }
    while (got < total) {
        int r = stb_vorbis_get_samples_float_interleaved(v, info.channels, tmp, 4096 * info.channels);
        if (r <= 0) break;
        for (int i = 0; i < r && got < total; i++, got++) {
            buf[got * 2] = tmp[i * info.channels];
            buf[got * 2 + 1] = tmp[i * info.channels + (info.channels - 1)];
        }
    }
    stb_vorbis_close(v);
    *out = buf; *frames = got; *rate = (int)info.sample_rate;
    return true;
}

void z_audio_spatial3(ZVec3 l, ZVec3 right, ZVec3 src, float min_dist, float max_dist, float *volume, float *pan) {
    ZVec3 d = z_v3_sub(src, l);
    float dist = z_v3_len(d);
    if (max_dist <= min_dist) max_dist = min_dist + 0.001f;
    if (volume) *volume = dist <= min_dist ? 1.0f : dist >= max_dist ? 0.0f : 1.0f - (dist - min_dist) / (max_dist - min_dist);
    if (pan) *pan = dist > 1e-4f ? z_clamp(z_v3_dot(z_v3_mul(d, 1.0f / dist), right) * fminf(1.0f, dist / fmaxf(min_dist, 0.5f)), -1, 1) : 0.0f;
}

bool z_decode_mp3(const unsigned char *d, size_t n, float **out, int *frames, int *rate);   /* audio_mp3.c */

bool z_audio_decode_file(const char *path, float **out, int *frames, int *rate) {
    size_t n;
    unsigned char *d = (unsigned char *)z_read_file(path, &n);
    if (!d) return false;
    bool ok = decode_wav(d, n, out, frames, rate) || decode_ogg(d, n, out, frames, rate) || z_decode_mp3(d, n, out, frames, rate);
    z_free(d);
    return ok;
}

bool z_audio_write_wav(const char *path, const short *mono, int frames, int sr) {
    unsigned char h[44];
    uint32_t data = (uint32_t)frames * 2, riff = 36 + data, rate = (uint32_t)sr, brate = rate * 2;
    memcpy(h, "RIFF", 4); memcpy(h + 4, &riff, 4); memcpy(h + 8, "WAVEfmt ", 8);
    uint32_t sixteen = 16; memcpy(h + 16, &sixteen, 4);
    uint16_t fmt = 1, ch = 1, align = 2, bits = 16;
    memcpy(h + 20, &fmt, 2); memcpy(h + 22, &ch, 2); memcpy(h + 24, &rate, 4); memcpy(h + 28, &brate, 4);
    memcpy(h + 32, &align, 2); memcpy(h + 34, &bits, 2); memcpy(h + 36, "data", 4); memcpy(h + 40, &data, 4);
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fwrite(h, 1, 44, f);
    fwrite(mono, 2, (size_t)frames, f);
    fclose(f);
    return true;
}

/* -------------------------------------------------------------- clip cache */

typedef struct CacheEntry { ZAudioClip clip; bool ok; } CacheEntry;
static CacheEntry **g_cache;
static int g_cache_count, g_cache_cap;

static void resample_into(ZAudioClip *clip, const float *src, int frames, int src_rate) {
    int rate = A.rate ? A.rate : 48000;
    if (src_rate == rate) {
        clip->samples = z_alloc(sizeof(float) * 2 * (size_t)(frames ? frames : 1));
        memcpy(clip->samples, src, sizeof(float) * 2 * (size_t)frames);
        clip->frames = frames;
    } else {
        int out = (int)((double)frames * rate / src_rate);
        clip->samples = z_alloc(sizeof(float) * 2 * (size_t)(out ? out : 1));
        for (int i = 0; i < out; i++) {
            double p = (double)i * src_rate / rate;
            int i0 = (int)p, i1 = i0 + 1 < frames ? i0 + 1 : i0;
            float t = (float)(p - i0);
            for (int c = 0; c < 2; c++) clip->samples[i * 2 + c] = src[i0 * 2 + c] * (1 - t) + src[i1 * 2 + c] * t;
        }
        clip->frames = out;
    }
    clip->duration = (float)clip->frames / (float)rate;
}

static CacheEntry *cache_find(const char *path) {
    for (int i = 0; i < g_cache_count; i++) if (!strcmp(g_cache[i]->clip.path, path)) return g_cache[i];
    return NULL;
}

static void cache_load(CacheEntry *e) {
    float *pcm; int frames, rate;
    e->ok = z_audio_decode_file(e->clip.path, &pcm, &frames, &rate);
    if (!e->ok) { Z_ERROR("Audio '%s': cannot decode (supported: WAV, OGG)", e->clip.path); return; }
    resample_into(&e->clip, pcm, frames, rate);
    z_free(pcm);
}

const ZAudioClip *z_audio_clip_get(const char *path) {
    if (!path || !path[0]) return NULL;
    CacheEntry *e = cache_find(path);
    if (!e) {
        if (g_cache_count == g_cache_cap) {
            g_cache_cap = g_cache_cap ? g_cache_cap * 2 : 32;
            g_cache = z_realloc(g_cache, sizeof *g_cache * (size_t)g_cache_cap);
        }
        e = z_alloc(sizeof *e);
        snprintf(e->clip.path, sizeof e->clip.path, "%s", path);
        cache_load(e);
        g_cache[g_cache_count++] = e;
    }
    return e->ok ? &e->clip : NULL;
}

void z_audio_clip_invalidate(const char *path) {
    CacheEntry *e = cache_find(path);
    if (!e) return;
    z_audio_stop_all();   /* voices may still point into the old samples */
    mutex_lock(&A.lock);
    z_free(e->clip.samples);
    e->clip.samples = NULL;
    mutex_unlock(&A.lock);
    cache_load(e);
}

void z_audio_clip_cache_clear(void) {
    z_audio_stop_all();
    mutex_lock(&A.lock);
    for (int i = 0; i < g_cache_count; i++) { z_free(g_cache[i]->clip.samples); z_free(g_cache[i]); }
    g_cache_count = 0;
    mutex_unlock(&A.lock);
}

/* -------------------------------------------------------------------- mixer */

static void ensure_lock(void) {
    if (!A.ready) { mutex_init(&A.lock); A.ready = true; A.master = 1.0f; for (int i = 0; i < Z_BUS_COUNT; i++) A.bus_volume[i] = 1.0f; }
}

ZAudioPlay z_audio_play_defaults(void) { return (ZAudioPlay){1.0f, 1.0f, 0.0f, false, Z_BUS_SFX}; }

int z_audio_play_ex(const ZAudioClip *clip, ZAudioPlay p) {
    if (!clip || !clip->samples || clip->frames <= 0) return 0;
    ensure_lock();
    mutex_lock(&A.lock);
    Voice *slot = NULL;
    for (int i = 0; i < MAX_VOICES; i++) if (!A.voices[i].active) { slot = &A.voices[i]; break; }
    if (!slot) slot = &A.voices[0];   /* steal the first voice when all are busy */
    *slot = (Voice){++A.next_id, clip, 0, p.volume, p.pitch > 0.01f ? p.pitch : 1.0f, z_clamp(p.pan, -1, 1), p.loop, true,
                    p.bus >= 0 && p.bus < Z_BUS_COUNT ? p.bus : Z_BUS_SFX, 0, 0, false};
    int id = slot->id;
    mutex_unlock(&A.lock);
    return id;
}

int z_audio_play(const ZAudioClip *clip, float volume, float pitch, bool loop) {
    ZAudioPlay p = z_audio_play_defaults();
    p.volume = volume; p.pitch = pitch; p.loop = loop;
    return z_audio_play_ex(clip, p);
}

void z_audio_set_bus_volume(int bus, float v) { ensure_lock(); if (bus >= 0 && bus < Z_BUS_COUNT) A.bus_volume[bus] = z_clamp(v, 0, 2); }
float z_audio_bus_volume(int bus) { ensure_lock(); return bus >= 0 && bus < Z_BUS_COUNT ? A.bus_volume[bus] : 0; }

int z_audio_bus_from_name(const char *name) {
    static const char *names[Z_BUS_COUNT] = {"sfx", "music", "ui", "voice"};
    for (int i = 0; i < Z_BUS_COUNT; i++) {
        const char *a = name, *b = names[i];
        while (*a && *b && (*a | 32) == *b) { a++; b++; }
        if (!*a && !*b) return i;
    }
    return -1;
}

static Voice *voice_by_id(int id) {
    for (int i = 0; i < MAX_VOICES; i++) if (A.voices[i].active && A.voices[i].id == id) return &A.voices[i];
    return NULL;
}

void z_audio_voice_set_volume(int id, float v) {
    ensure_lock();
    mutex_lock(&A.lock);
    Voice *vc = voice_by_id(id);
    if (vc) { vc->volume = fmaxf(v, 0); vc->fade_rate = 0; }
    mutex_unlock(&A.lock);
}

void z_audio_voice_set_pan(int id, float pan) {
    ensure_lock();
    mutex_lock(&A.lock);
    Voice *vc = voice_by_id(id);
    if (vc) vc->pan = z_clamp(pan, -1, 1);
    mutex_unlock(&A.lock);
}

void z_audio_voice_fade(int id, float target, float seconds, bool stop_at_end) {
    ensure_lock();
    mutex_lock(&A.lock);
    Voice *vc = voice_by_id(id);
    if (vc) {
        float frames = seconds * (float)(A.rate > 0 ? A.rate : 48000);
        if (frames < 1) { vc->volume = fmaxf(target, 0); vc->fade_rate = 0; if (stop_at_end && target <= 0) vc->active = false; }
        else { vc->fade_target = fmaxf(target, 0); vc->fade_rate = (vc->fade_target - vc->volume) / frames; vc->stop_at_target = stop_at_end; }
    }
    mutex_unlock(&A.lock);
}

int z_audio_music_play(const ZAudioClip *clip, float volume, float fade) {
    ensure_lock();
    mutex_lock(&A.lock);
    int old = A.music_voice;
    mutex_unlock(&A.lock);
    if (old) z_audio_voice_fade(old, 0, fade, true);
    ZAudioPlay p = z_audio_play_defaults();
    p.volume = fade > 0 ? 0.0f : volume; p.loop = true; p.bus = Z_BUS_MUSIC;
    int id = z_audio_play_ex(clip, p);
    if (id && fade > 0) z_audio_voice_fade(id, volume, fade, false);
    mutex_lock(&A.lock);
    A.music_voice = id;
    mutex_unlock(&A.lock);
    return id;
}

void z_audio_music_stop(float fade) {
    ensure_lock();
    mutex_lock(&A.lock);
    int old = A.music_voice;
    A.music_voice = 0;
    mutex_unlock(&A.lock);
    if (old) z_audio_voice_fade(old, 0, fade, true);
}

void z_audio_spatial(ZVec2 listener, ZVec2 source, float min_dist, float max_dist, float *volume, float *pan) {
    ZVec2 d = z_v2_sub(source, listener);
    float dist = z_v2_len(d);
    if (max_dist <= min_dist) max_dist = min_dist + 0.001f;
    if (volume) *volume = dist <= min_dist ? 1.0f : dist >= max_dist ? 0.0f : 1.0f - (dist - min_dist) / (max_dist - min_dist);
    if (pan) *pan = z_clamp(d.x / (0.5f * (min_dist + max_dist)), -1, 1);
}

void z_audio_stop(int id) {
    ensure_lock();
    mutex_lock(&A.lock);
    for (int i = 0; i < MAX_VOICES; i++) if (A.voices[i].active && A.voices[i].id == id) A.voices[i].active = false;
    mutex_unlock(&A.lock);
}

void z_audio_stop_all(void) {
    ensure_lock();
    mutex_lock(&A.lock);
    for (int i = 0; i < MAX_VOICES; i++) A.voices[i].active = false;
    mutex_unlock(&A.lock);
}

bool z_audio_voice_playing(int id) {
    ensure_lock();
    bool r = false;
    mutex_lock(&A.lock);
    for (int i = 0; i < MAX_VOICES; i++) if (A.voices[i].active && A.voices[i].id == id) r = true;
    mutex_unlock(&A.lock);
    return r;
}

int z_audio_active_voices(void) {
    ensure_lock();
    int n = 0;
    mutex_lock(&A.lock);
    for (int i = 0; i < MAX_VOICES; i++) n += A.voices[i].active;
    mutex_unlock(&A.lock);
    return n;
}

void z_audio_set_master_volume(float v) { ensure_lock(); A.master = z_clamp(v, 0, 2); }
bool z_audio_has_device(void) { return A.device; }
int z_audio_sample_rate(void) { return A.rate; }

void z_audio_mix(float *out, int frames) {
    ensure_lock();
    memset(out, 0, sizeof(float) * 2 * (size_t)frames);
    mutex_lock(&A.lock);
    for (int v = 0; v < MAX_VOICES; v++) {
        Voice *vc = &A.voices[v];
        if (!vc->active) continue;
        const ZAudioClip *c = vc->clip;
        for (int i = 0; i < frames; i++) {
            int i0 = (int)vc->pos;
            if (i0 >= c->frames) {
                if (vc->loop) { vc->pos -= c->frames; i0 = (int)vc->pos; }
                else { vc->active = false; break; }
            }
            int i1 = i0 + 1 < c->frames ? i0 + 1 : (vc->loop ? 0 : i0);
            if (vc->fade_rate != 0) {
                vc->volume += vc->fade_rate;
                if ((vc->fade_rate > 0 && vc->volume >= vc->fade_target) || (vc->fade_rate < 0 && vc->volume <= vc->fade_target)) {
                    vc->volume = vc->fade_target;
                    vc->fade_rate = 0;
                    if (vc->stop_at_target) { vc->active = false; break; }
                }
            }
            float t = (float)(vc->pos - i0), g = vc->volume * A.bus_volume[vc->bus];
            float ang = (vc->pan + 1.0f) * 0.78539816f;   /* equal-power pan, centre = unity gain */
            float gl = g * cosf(ang) * 1.41421356f, gr = g * sinf(ang) * 1.41421356f;
            out[i * 2] += (c->samples[i0 * 2] * (1 - t) + c->samples[i1 * 2] * t) * gl;
            out[i * 2 + 1] += (c->samples[i0 * 2 + 1] * (1 - t) + c->samples[i1 * 2 + 1] * t) * gr;
            vc->pos += vc->pitch;
        }
    }
    float m = A.master;
    mutex_unlock(&A.lock);
    for (int i = 0; i < frames * 2; i++) {   /* master gain + soft clip */
        float s = out[i] * m;
        out[i] = s > 1.0f ? 1.0f : s < -1.0f ? -1.0f : s;
    }
}

bool z_audio_init(void) {
    ensure_lock();
    int rate = 48000;
    A.device = z_audio_device_open(&rate, z_audio_mix);
    A.rate = rate;
    if (A.device) Z_INFO("Audio: output device opened at %d Hz", rate);
    else Z_WARN("Audio: no output device available; running silent");
    return A.device;
}

void z_audio_init_offline(int rate) { ensure_lock(); A.rate = rate; A.device = false; }

void z_audio_shutdown(void) {
    if (A.device) z_audio_device_close();
    A.device = false;
    z_audio_clip_cache_clear();
}
