#include "zephyra/audio.h"
#include "audio_internal.h"

#include <stdio.h>

#include <stdatomic.h>
#include <limits.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif

/* stb_vorbis redefines __forceinline under MinGW. Parse the Windows SDK first. */
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
#undef L
#undef C
#undef R

#define MAX_VOICES 256
#define REAL_VOICES 64
#define COMMANDS 1024
#define HRTF_TAPS 128
#define STREAM_FRAMES 8192
struct ZAudioStream {
    FILE *file;
    stb_vorbis *vorbis;
    long start;
    uint64_t frames, position;
    int rate, channels;
    bool loop, pcm;
    _Atomic bool run, eof;
    _Atomic unsigned read, write;
    float ring[STREAM_FRAMES * 2];
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
    int voice;
    float gain;
    ZAudioPlay settings;
    bool thread_started;
    unsigned char scratch[4096];
};
typedef struct Voice {
    int id;
    const ZAudioClip *clip;
    ZAudioStream *stream;
    double pos;
    float volume, pitch, pan;
    bool loop, active;
    int bus, priority;
    float fade_rate, fade_target;
    bool stop_at_target, hrtf;
    float ir[2][HRTF_TAPS], history[HRTF_TAPS];
    unsigned history_pos;
} Voice;
typedef struct BusState {
    ZAudioBusFX fx;
    float volume, target, step, low[2], high[2], gains[3];
} BusState;
typedef enum CommandKind {
    PLAY,
    STOP,
    STOP_ALL,
    VOLUME,
    PAN,
    FADE,
    BUS,
    MASTER,
    FX,
    REVERB,
    SNAPSHOT,
    PRIORITY,
    LIMIT,
    DIRECTION,
    FENCE
} CommandKind;
typedef struct Command {
    CommandKind kind;
    int id, index;
    float a, b, c;
    bool flag;
    Voice voice;
    ZAudioBusFX fx;
    float values[Z_BUS_COUNT];
} Command;
static struct {
    bool ready, device;
    _Atomic bool device_lost;
    int rate, next_id, music_voice, real_limit;
    float eq_low, eq_high;
    float master, reverb_wet, reverb_decay, reverb_damping, reverb_low[2];
    float delays[2][4][4096];
    unsigned delay_pos[4];
    Voice voices[MAX_VOICES];
    BusState buses[Z_BUS_COUNT];
    Command commands[COMMANDS];
    _Atomic unsigned write, read, ack, dropped, underruns;
    _Atomic int published[MAX_VOICES], priorities[MAX_VOICES], real_count, virtual_count;
    float control_buses[Z_BUS_COUNT];
    ZAudioStream *streams[8];
} A;
static void ensure_lock(void) {
    if (A.ready)
        return;
    A.ready = true;
    A.rate = 48000;
    A.master = 1;
    A.real_limit = 64;
    A.eq_low = 1 - expf(-2 * Z_PI * 200 / A.rate);
    A.eq_high = 1 - expf(-2 * Z_PI * 4000 / A.rate);
    for (int i = 0; i < Z_BUS_COUNT; i++) {
        A.buses[i].volume = A.buses[i].target = A.control_buses[i] = 1;
        A.buses[i].fx = (ZAudioBusFX){-1, 1, 0, 0, 0, 0};
        for (int k = 0; k < 3; k++)
            A.buses[i].gains[k] = 1;
    }
}
static bool submit(Command c) {
    unsigned w = atomic_load_explicit(&A.write, memory_order_relaxed),
             r = atomic_load_explicit(&A.read, memory_order_acquire);
    if (w - r == COMMANDS) {
        atomic_fetch_add(&A.dropped, 1);
        return false;
    }
    A.commands[w % COMMANDS] = c;
    atomic_store_explicit(&A.write, w + 1, memory_order_release);
    return true;
}
static int slot_of(int id) {
    if (id <= 0)
        return -1;
    for (int i = 0; i < MAX_VOICES; i++)
        if (atomic_load(&A.published[i]) == id)
            return i;
    return -1;
}
static void finish_voice(Voice *v, int slot) {
    v->active = false;
    int expected = v->id;
    atomic_compare_exchange_strong(&A.published[slot], &expected, 0);
}
/* ------------------------------------------------------------------ decode */

static bool decode_wav(const unsigned char *d, size_t n, float **out, int *frames, int *rate) {
    if (n < 44 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4))
        return false;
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
            if (fmt == 0xFFFE && len >= 26)
                fmt = d[p + 8 + 24] | (d[p + 8 + 25] << 8); /* WAVE_FORMAT_EXTENSIBLE */
        } else if (!memcmp(d + p, "data", 4)) {
            data = d + p + 8;
            data_len = p + 8 + len <= n ? len : n - p - 8;
            break;
        }
        p += 8 + len + (len & 1);
    }
    if (!data || ch < 1 || ch > 2 || sr <= 0)
        return false;
    if (!((fmt == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && bits == 32)))
        return false;
    int bps = bits / 8, count = (int)(data_len / (size_t)(bps * ch));
    float *buf = z_alloc(sizeof(float) * 2 * (size_t)(count ? count : 1));
    for (int i = 0; i < count; i++) {
        float s[2] = {0, 0};
        for (int c = 0; c < ch; c++) {
            const unsigned char *q = data + ((size_t)i * (size_t)ch + (size_t)c) * (size_t)bps;
            float v;
            if (fmt == 3) {
                float f;
                memcpy(&f, q, 4);
                v = f;
            } else if (bits == 8)
                v = ((int)q[0] - 128) / 128.0f;
            else if (bits == 16)
                v = (short)(q[0] | (q[1] << 8)) / 32768.0f;
            else if (bits == 24)
                v = ((int)((q[0] << 8) | (q[1] << 16) | ((uint32_t)q[2] << 24)) >> 8) / 8388608.0f;
            else
                v = (int)(q[0] | (q[1] << 8) | (q[2] << 16) | ((uint32_t)q[3] << 24)) / 2147483648.0f;
            s[c] = v;
        }
        buf[i * 2] = s[0];
        buf[i * 2 + 1] = ch == 2 ? s[1] : s[0];
    }
    *out = buf;
    *frames = count;
    *rate = sr;
    return true;
}

static bool decode_ogg(const unsigned char *d, size_t n, float **out, int *frames, int *rate) {
    int err = 0;
    stb_vorbis *v = stb_vorbis_open_memory(d, (int)n, &err, NULL);
    if (!v)
        return false;
    stb_vorbis_info info = stb_vorbis_get_info(v);
    int total = (int)stb_vorbis_stream_length_in_samples(v);
    float *buf = z_alloc(sizeof(float) * 2 * (size_t)(total ? total : 1));
    int got = 0;
    float tmp[4096 * 2];
    if (info.channels < 1 || info.channels > 2) {
        stb_vorbis_close(v);
        z_free(buf);
        return false;
    }
    while (got < total) {
        int r = stb_vorbis_get_samples_float_interleaved(v, info.channels, tmp, 4096 * info.channels);
        if (r <= 0)
            break;
        for (int i = 0; i < r && got < total; i++, got++) {
            buf[got * 2] = tmp[i * info.channels];
            buf[got * 2 + 1] = tmp[i * info.channels + (info.channels - 1)];
        }
    }
    stb_vorbis_close(v);
    *out = buf;
    *frames = got;
    *rate = (int)info.sample_rate;
    return true;
}

void z_audio_spatial3(ZVec3 l, ZVec3 right, ZVec3 src, float min_dist, float max_dist, float *volume, float *pan) {
    ZVec3 d = z_v3_sub(src, l);
    float dist = z_v3_len(d);
    if (max_dist <= min_dist)
        max_dist = min_dist + 0.001f;
    if (volume)
        *volume = dist <= min_dist ? 1.0f : dist >= max_dist ? 0.0f : 1.0f - (dist - min_dist) / (max_dist - min_dist);
    if (pan)
        *pan =
            dist > 1e-4f
                ? z_clamp(z_v3_dot(z_v3_mul(d, 1.0f / dist), right) * fminf(1.0f, dist / fmaxf(min_dist, 0.5f)), -1, 1)
                : 0.0f;
}

bool z_decode_mp3(const unsigned char *d, size_t n, float **out, int *frames, int *rate); /* audio_mp3.c */

bool z_audio_decode_file(const char *path, float **out, int *frames, int *rate) {
    size_t n;
    unsigned char *d = (unsigned char *)z_read_file(path, &n);
    if (!d)
        return false;
    bool ok = decode_wav(d, n, out, frames, rate) || decode_ogg(d, n, out, frames, rate) ||
              z_decode_mp3(d, n, out, frames, rate);
    z_free(d);
    return ok;
}

bool z_audio_write_wav(const char *path, const short *mono, int frames, int sr) {
    unsigned char h[44];
    uint32_t data = (uint32_t)frames * 2, riff = 36 + data, rate = (uint32_t)sr, brate = rate * 2;
    memcpy(h, "RIFF", 4);
    memcpy(h + 4, &riff, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    uint32_t sixteen = 16;
    memcpy(h + 16, &sixteen, 4);
    uint16_t fmt = 1, ch = 1, align = 2, bits = 16;
    memcpy(h + 20, &fmt, 2);
    memcpy(h + 22, &ch, 2);
    memcpy(h + 24, &rate, 4);
    memcpy(h + 28, &brate, 4);
    memcpy(h + 32, &align, 2);
    memcpy(h + 34, &bits, 2);
    memcpy(h + 36, "data", 4);
    memcpy(h + 40, &data, 4);
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    fwrite(h, 1, 44, f);
    fwrite(mono, 2, (size_t)frames, f);
    fclose(f);
    return true;
}

/* -------------------------------------------------------------- clip cache */

typedef struct CacheEntry {
    ZAudioClip clip;
    bool ok;
} CacheEntry;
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
            for (int c = 0; c < 2; c++)
                clip->samples[i * 2 + c] = src[i0 * 2 + c] * (1 - t) + src[i1 * 2 + c] * t;
        }
        clip->frames = out;
    }
    clip->duration = (float)clip->frames / (float)rate;
}

static CacheEntry *cache_find(const char *path) {
    for (int i = 0; i < g_cache_count; i++)
        if (!strcmp(g_cache[i]->clip.path, path))
            return g_cache[i];
    return NULL;
}

static void cache_load(CacheEntry *e) {
    float *pcm;
    int frames, rate;
    e->ok = z_audio_decode_file(e->clip.path, &pcm, &frames, &rate);
    if (!e->ok) {
        Z_ERROR("Audio '%s': cannot decode (supported: WAV, OGG)", e->clip.path);
        return;
    }
    resample_into(&e->clip, pcm, frames, rate);
    z_free(pcm);
}

const ZAudioClip *z_audio_clip_get(const char *path) {
    if (!path || !path[0])
        return NULL;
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
    if (!e)
        return;
    z_audio_stop_all();
    if (!z_audio_flush(1000))
        return;

    z_free(e->clip.samples);
    e->clip.samples = NULL;

    cache_load(e);
}

void z_audio_clip_cache_clear(void) {
    z_audio_stop_all();
    if (!z_audio_flush(1000))
        return;
    for (int i = 0; i < g_cache_count; i++) {
        z_free(g_cache[i]->clip.samples);
        z_free(g_cache[i]);
    }
    g_cache_count = 0;
}

/* Commands are produced by one control thread, consumed only by the mixer. */
ZAudioPlay z_audio_play_defaults(void) { return (ZAudioPlay){1, 1, 0, false, Z_BUS_SFX}; }
static int play_voice(Voice v) {
    ensure_lock();
    int slot = -1, lowest = INT_MAX;
    for (int i = 0; i < MAX_VOICES; i++) {
        if (!atomic_load(&A.published[i])) {
            slot = i;
            break;
        }
        int p = atomic_load(&A.priorities[i]);
        if (p < lowest) {
            lowest = p;
            slot = i;
        }
    }
    if (slot < 0 || A.next_id == INT_MAX || (atomic_load(&A.published[slot]) && lowest > v.priority))
        return 0;
    v.id = ++A.next_id;
    v.active = true;
    Command c = {.kind = PLAY, .index = slot, .voice = v};
    // Publish before queue release; consumer CAS cannot erase a newly reused handle.
    int old = atomic_exchange(&A.published[slot], v.id);
    atomic_store(&A.priorities[slot], v.priority);
    if (!submit(c)) {
        atomic_store(&A.published[slot], old);
        return 0;
    }
    return v.id;
}
int z_audio_play_ex(const ZAudioClip *c, ZAudioPlay p) {
    if (!c || !c->samples || c->frames <= 0 || !isfinite(p.volume) || !isfinite(p.pitch) || !isfinite(p.pan))
        return 0;
    Voice v = {0};
    v.clip = c;
    v.volume = z_clamp(p.volume, 0, 16);
    v.pitch = p.pitch>0.01f?z_clamp(p.pitch,0.01f,16):1.0f; /* legacy zero/default pitch */
    v.pan = z_clamp(p.pan, -1, 1);
    v.loop = p.loop;
    v.bus = p.bus >= 0 && p.bus < Z_BUS_COUNT ? p.bus : Z_BUS_SFX;
    return play_voice(v);
}
int z_audio_play(const ZAudioClip *c, float volume, float pitch, bool loop) {
    ZAudioPlay p = {volume, pitch, 0, loop, Z_BUS_SFX};
    return z_audio_play_ex(c, p);
}
void z_audio_stop(int id) {
    ensure_lock();
    int slot = slot_of(id);
    if (slot >= 0 && submit((Command){.kind = STOP, .id = id})) {
        int expected = id;
        atomic_compare_exchange_strong(&A.published[slot], &expected, 0);
    }
}
void z_audio_stop_all(void) {
    ensure_lock();
    if (submit((Command){.kind = STOP_ALL}))
        for (int i = 0; i < MAX_VOICES; i++)
            atomic_store(&A.published[i], 0);
}
bool z_audio_voice_playing(int id) {
    ensure_lock();
    return slot_of(id) >= 0;
}
int z_audio_active_voices(void) {
    ensure_lock();
    int count = 0;
    for (int i = 0; i < MAX_VOICES; i++)
        count += atomic_load(&A.published[i]) > 0;
    return count;
}
void z_audio_voice_set_volume(int id, float v) {
    ensure_lock();
    if (isfinite(v))
        submit((Command){.kind = VOLUME, .id = id, .a = z_clamp(v, 0, 16)});
}
void z_audio_voice_set_pan(int id, float p) {
    ensure_lock();
    if (isfinite(p))
        submit((Command){.kind = PAN, .id = id, .a = z_clamp(p, -1, 1)});
}
void z_audio_voice_fade(int id, float target, float seconds, bool stop) {
    ensure_lock();
    if (isfinite(target) && isfinite(seconds))
        submit((Command){
            .kind = FADE, .id = id, .a = z_clamp(target, 0, 16), .b = z_clamp(seconds, 0, 3600), .flag = stop});
}
void z_audio_voice_priority(int id, int priority) {
    ensure_lock();
    int i = slot_of(id);
    if (i >= 0 && submit((Command){.kind = PRIORITY, .id = id, .index = priority}))
        atomic_store(&A.priorities[i], priority);
}
void z_audio_real_voice_limit(int limit) {
    ensure_lock();
    if (limit > 0 && limit <= 64)
        submit((Command){.kind = LIMIT, .index = limit});
}
void z_audio_set_master_volume(float v) {
    ensure_lock();
    if (isfinite(v))
        submit((Command){.kind = MASTER, .a = z_clamp(v, 0, 2)});
}
void z_audio_set_bus_volume(int bus, float v) {
    ensure_lock();
    if (bus >= 0 && bus < Z_BUS_COUNT && isfinite(v) &&
        submit((Command){.kind = BUS, .index = bus, .a = z_clamp(v, 0, 2)}))
        A.control_buses[bus] = z_clamp(v, 0, 2);
}
float z_audio_bus_volume(int bus) {
    ensure_lock();
    return bus >= 0 && bus < Z_BUS_COUNT ? A.control_buses[bus] : 0;
}
int z_audio_bus_from_name(const char *name) {
    static const char *names[] = {"sfx", "music", "ui", "voice", "editor"};
    if (!name)
        return -1;
    for (int i = 0; i < Z_BUS_COUNT; i++) {
        const char *a = name, *b = names[i];
        while (*a && *b && (*a | 32) == *b) {
            a++;
            b++;
        }
        if (!*a && !*b)
            return i;
    }
    return -1;
}
bool z_audio_bus_fx(int bus, ZAudioBusFX fx) {
    ensure_lock();
    if (bus < 0 || bus >= Z_BUS_COUNT || fx.parent < -1 || fx.parent >= bus || !isfinite(fx.gain) ||
        !isfinite(fx.low_db) || !isfinite(fx.mid_db) || !isfinite(fx.high_db) || !isfinite(fx.reverb_send))
        return false;
    fx.gain = z_clamp(fx.gain, 0, 2);
    fx.low_db = z_clamp(fx.low_db, -24, 24);
    fx.mid_db = z_clamp(fx.mid_db, -24, 24);
    fx.high_db = z_clamp(fx.high_db, -24, 24);
    fx.reverb_send = z_clamp(fx.reverb_send, 0, 1);
    return submit((Command){.kind = FX, .index = bus, .fx = fx});
}
void z_audio_reverb(float wet, float decay, float damping) {
    ensure_lock();
    if (isfinite(wet) && isfinite(decay) && isfinite(damping))
        submit((Command){
            .kind = REVERB, .a = z_clamp(wet, 0, 1), .b = z_clamp(decay, 0, 0.98f), .c = z_clamp(damping, 0, 0.99f)});
}
void z_audio_snapshot(const float volumes[Z_BUS_EDITOR], float seconds) {
    ensure_lock();
    if (!volumes || !isfinite(seconds))
        return;
    Command c = {.kind = SNAPSHOT, .a = z_clamp(seconds, 0, 3600)};
    for (int i = 0; i < Z_BUS_EDITOR; i++) {
        if (!isfinite(volumes[i]))
            return;
        c.values[i] = z_clamp(volumes[i], 0, 2);
    }
    if (submit(c))
        for (int i = 0; i < Z_BUS_EDITOR; i++)
            A.control_buses[i] = c.values[i];
}
bool z_audio_voice_direction(int id, ZVec3 dir, bool hrtf) {
    ensure_lock();
    float len = z_v3_len(dir);
    if (!isfinite(len) || len < 1e-5f)
        return false;
    dir = z_v3_mul(dir, 1 / len);
    Command c = {.kind = DIRECTION, .id = id, .flag = hrtf};
    c.voice.pan = dir.x;
    if (hrtf) {
        // Synthetic spherical-head ITD (head radius 8.75 cm) and exponential
        // contralateral head shadow, plus elevation/front-back pinna reflection.
        float az = asinf(z_clamp(fabsf(dir.x), 0, 1));
        float itd = 0.0875f / 343 * (az + sinf(az)) * A.rate;
        for (int ear = 0; ear < 2; ear++) {
            bool far_ear = ear == 0 ? dir.x > 0 : dir.x < 0;
            int delay = far_ear ? (int)roundf(itd) : 0;
            delay = delay > 90 ? 90 : delay;
            float shadow = far_ear ? 0.72f * fabsf(dir.x) : 0;
            float amp = far_ear ? 1 - 0.35f * fabsf(dir.x) : 1;
            float h = amp * (1 - shadow);
            for (int k = delay; k < HRTF_TAPS; k++) {
                c.voice.ir[ear][k] = h;
                h *= shadow;
            }
            int reflection = delay + 4 + (int)((1 - dir.y) * 5 + (dir.z + 1) * 3);
            if (reflection < HRTF_TAPS)
                c.voice.ir[ear][reflection] -= 0.18f * amp;
        }
    }
    return submit(c);
}
ZAudioStats z_audio_stats(void) {
    return (ZAudioStats){atomic_load(&A.dropped), atomic_load(&A.underruns), atomic_load(&A.real_count),
                         atomic_load(&A.virtual_count)};
}
int z_audio_music_play(const ZAudioClip *clip, float volume, float fade) {
    ensure_lock();
    if (A.music_voice)
        z_audio_voice_fade(A.music_voice, 0, fade, true);
    ZAudioPlay p = z_audio_play_defaults();
    p.volume = fade > 0 ? 0 : volume;
    p.bus = Z_BUS_MUSIC;
    p.loop = true;
    int id = z_audio_play_ex(clip, p);
    if (id && fade > 0)
        z_audio_voice_fade(id, volume, fade, false);
    A.music_voice = id;
    return id;
}
void z_audio_music_stop(float fade) {
    if (A.music_voice)
        z_audio_voice_fade(A.music_voice, 0, fade, true);
    A.music_voice = 0;
}
void z_audio_spatial(ZVec2 listener, ZVec2 source, float min, float max, float *volume, float *pan) {
    ZVec2 d = z_v2_sub(source, listener);
    float dist = z_v2_len(d);
    if (max <= min)
        max = min + 0.001f;
    if (volume)
        *volume = dist <= min ? 1 : dist >= max ? 0 : 1 - (dist - min) / (max - min);
    if (pan)
        *pan = z_clamp(d.x / fmaxf(0.0001f, 0.5f * (min + max)), -1, 1);
}
static void consume(unsigned end) {
    unsigned r = atomic_load_explicit(&A.read, memory_order_relaxed);
    while (r != end) {
        const Command *c = &A.commands[r % COMMANDS];
        Voice *v = NULL;
        for (int i = 0; i < MAX_VOICES; i++)
            if (A.voices[i].active && A.voices[i].id == c->id) {
                v = &A.voices[i];
                break;
            }
        switch (c->kind) {
        case PLAY:
            A.voices[c->index] = c->voice;
            break;
        case STOP:
            if (v)
                finish_voice(v, (int)(v - A.voices));
            break;
        case STOP_ALL:
            for (int i = 0; i < MAX_VOICES; i++)
                if (A.voices[i].active)
                    finish_voice(&A.voices[i], i);
            break;
        case VOLUME:
            if (v) {
                v->volume = c->a;
                v->fade_rate = 0;
            }
            break;
        case PAN:
            if (v)
                v->pan = c->a;
            break;
        case FADE:
            if (v) {
                v->fade_target = c->a;
                v->stop_at_target = c->flag;
                if (c->b * A.rate < 1) {
                    v->volume = c->a;
                    v->fade_rate = 0;
                    if (c->flag && c->a == 0)
                        finish_voice(v, (int)(v - A.voices));
                } else
                    v->fade_rate = (c->a - v->volume) / (c->b * A.rate);
            }
            break;
        case PRIORITY:
            if (v)
                v->priority = c->index;
            break;
        case MASTER:
            A.master = c->a;
            break;
        case BUS:
            A.buses[c->index].volume = A.buses[c->index].target = c->a;
            A.buses[c->index].step = 0;
            break;
        case FX:
            A.buses[c->index].fx = c->fx;
            A.buses[c->index].gains[0] = powf(10, c->fx.low_db / 20);
            A.buses[c->index].gains[1] = powf(10, c->fx.mid_db / 20);
            A.buses[c->index].gains[2] = powf(10, c->fx.high_db / 20);
            break;
        case REVERB:
            A.reverb_wet = c->a;
            A.reverb_decay = c->b;
            A.reverb_damping = c->c;
            break;
        case SNAPSHOT:
            for (int i = 0; i < Z_BUS_EDITOR; i++) {
                BusState *b = &A.buses[i];
                b->target = c->values[i];
                b->step = c->a > 0 ? (b->target - b->volume) / (c->a * A.rate) : 0;
                if (c->a <= 0)
                    b->volume = b->target;
            }
            break;
        case LIMIT:
            A.real_limit = c->index;
            break;
        case DIRECTION:
            if (v) {
                v->hrtf = c->flag;
                v->pan = c->voice.pan;
                memcpy(v->ir, c->voice.ir, sizeof v->ir);
            }
            break;
        case FENCE:
            break;
        }
        ++r;
        atomic_store_explicit(&A.read, r, memory_order_release);
    }
}
void z_audio_mix(float *out, int frames) {
    if (frames < 0 || (!out && frames))
        return;
    ensure_lock();
    unsigned end = atomic_load_explicit(&A.write, memory_order_acquire);
    consume(end);
    int selected[REAL_VOICES], real = 0, total = 0;
    float scores[REAL_VOICES];
    for (int i = 0; i < MAX_VOICES; i++) {
        Voice *v = &A.voices[i];
        if (!v->active)
            continue;
        total++;
        float score = (float)v->priority * 32 + v->volume;
        int k = real;
        if (k >= A.real_limit) {
            if (score <= scores[k - 1])
                continue;
            k--;
        }
        while (k > 0 && scores[k - 1] < score) {
            if (k < A.real_limit) {
                scores[k] = scores[k - 1];
                selected[k] = selected[k - 1];
            }
            k--;
        }
        scores[k] = score;
        selected[k] = i;
        if (real < A.real_limit)
            real++;
    }
    bool audible[MAX_VOICES] = {0};
    for (int i = 0; i < real; i++)
        audible[selected[i]] = true;
    atomic_store(&A.real_count, real);
    atomic_store(&A.virtual_count, total - real);
    for (int frame = 0; frame < frames; frame++) {
        float buses[Z_BUS_COUNT][2] = {{0}};
        for (int vi = 0; vi < MAX_VOICES; vi++) {
            Voice *v = &A.voices[vi];
            if (!v->active)
                continue;
            float l = 0, r = 0;
            if (v->stream) {
                ZAudioStream *s = v->stream;
                unsigned rd = atomic_load_explicit(&s->read, memory_order_relaxed),
                         wr = atomic_load_explicit(&s->write, memory_order_acquire);
                if (rd == wr) {
                    if (atomic_load(&s->eof))
                        finish_voice(v, vi);
                    else
                        atomic_fetch_add(&A.underruns, 1);
                    continue;
                }
                l = s->ring[(rd % STREAM_FRAMES) * 2];
                r = s->ring[(rd % STREAM_FRAMES) * 2 + 1];
                atomic_store_explicit(&s->read, rd + 1, memory_order_release);
            } else {
                const ZAudioClip *c = v->clip;
                if (v->pos >= c->frames) {
                    if (v->loop)
                        v->pos = fmod(v->pos, c->frames);
                    else {
                        finish_voice(v, vi);
                        continue;
                    }
                }
                int i0 = (int)v->pos, i1 = i0 + 1 < c->frames ? i0 + 1 : v->loop ? 0 : i0;
                float t = (float)(v->pos - i0);
                l = c->samples[i0 * 2] * (1 - t) + c->samples[i1 * 2] * t;
                r = c->samples[i0 * 2 + 1] * (1 - t) + c->samples[i1 * 2 + 1] * t;
                v->pos += v->pitch;
            }
            if (v->fade_rate != 0) {
                v->volume += v->fade_rate;
                if ((v->fade_rate > 0 && v->volume >= v->fade_target) ||
                    (v->fade_rate < 0 && v->volume <= v->fade_target)) {
                    v->volume = v->fade_target;
                    v->fade_rate = 0;
                    if (v->stop_at_target) {
                        finish_voice(v, vi);
                        continue;
                    }
                }
            }
            if (!audible[vi])
                continue;
            if (v->hrtf) {
                v->history[v->history_pos] = (l + r) * 0.5f;
                l = r = 0;
                for (int k = 0; k < HRTF_TAPS; k++) {
                    float h = v->history[(v->history_pos - (unsigned)k) & (HRTF_TAPS - 1)];
                    l += h * v->ir[0][k];
                    r += h * v->ir[1][k];
                }
                v->history_pos = (v->history_pos + 1) & (HRTF_TAPS - 1);
            } else {
                float angle = (v->pan + 1) * 0.78539816f;
                l *= cosf(angle) * 1.41421356f;
                r *= sinf(angle) * 1.41421356f;
            }
            buses[v->bus][0] += l * v->volume;
            buses[v->bus][1] += r * v->volume;
        }
        float mixed[2] = {0}, send[2] = {0};
        for (int bi = Z_BUS_COUNT - 1; bi >= 0; bi--) {
            BusState *b = &A.buses[bi];
            if (b->step) {
                b->volume += b->step;
                if ((b->step > 0 && b->volume >= b->target) || (b->step < 0 && b->volume <= b->target)) {
                    b->volume = b->target;
                    b->step = 0;
                }
            }
            for (int ch = 0; ch < 2; ch++) {
                float x = buses[bi][ch];
                // Complementary one-pole three-band EQ (200 Hz / 4 kHz).
                float low_a = A.eq_low, high_a = A.eq_high;
                b->low[ch] += low_a * (x - b->low[ch]);
                b->high[ch] += high_a * (x - b->high[ch]);
                float eq = b->low[ch] * b->gains[0] + (b->high[ch] - b->low[ch]) * b->gains[1] +
                           (x - b->high[ch]) * b->gains[2];
                x = eq * b->volume * b->fx.gain;
                send[ch] += x * b->fx.reverb_send;
                if (b->fx.parent >= 0)
                    buses[b->fx.parent][ch] += x;
                else
                    mixed[ch] += x;
            }
        }
        for (int ch = 0; ch < 2; ch++) {
            float tail = 0;
            for (int k = 0; k < 4; k++) {
                unsigned length = (unsigned)(A.rate * (0.0297f + k * 0.0063f + ch * 0.0017f));
                length = length < 1 ? 1 : length > 4096 ? 4096 : length;
                unsigned at = A.delay_pos[k] % length;
                float delayed = A.delays[ch][k][at];
                tail += delayed * 0.25f;
                A.delays[ch][k][at] = send[ch] + delayed * A.reverb_decay;
            }
            A.reverb_low[ch] = (1 - A.reverb_damping) * tail + A.reverb_damping * A.reverb_low[ch];
            float x = (mixed[ch] + A.reverb_low[ch] * A.reverb_wet) * A.master;
            out[frame * 2 + ch] = isfinite(x) ? z_clamp(x, -1, 1) : 0;
        }
        for (int k = 0; k < 4; k++)
            A.delay_pos[k]++;
    }
    atomic_store_explicit(&A.ack, end, memory_order_release);
}
bool z_audio_flush(unsigned ms) {
    ensure_lock();
    if (!submit((Command){.kind = FENCE}))
        return false;
    unsigned end = atomic_load(&A.write);
    if (!A.device) {
        z_audio_mix(NULL, 0);
        return true;
    }
    for (unsigned i = 0; i <= ms; i++) {
        if (atomic_load_explicit(&A.ack, memory_order_acquire) == end)
            return true;
        z_sleep_ms(1);
    }
    return false;
}
bool z_audio_init(void) {
    ensure_lock();
    if (A.device)
        return true;
    int rate = A.rate;
    A.device = z_audio_device_open(&rate, z_audio_mix);
    A.rate = rate;
    if (A.device)
        Z_INFO("Audio: output device opened at %d Hz", rate);
    else
        Z_WARN("Audio: no output device; silent/offline mode");
    return A.device;
}
void z_audio_init_offline(int rate) {
    ensure_lock();
    if (A.device)
        return;
    A.rate = rate >= 8000 && rate <= 192000 ? rate : 48000;
    A.eq_low = 1 - expf(-2 * Z_PI * 200 / A.rate);
    A.eq_high = 1 - expf(-2 * Z_PI * 4000 / A.rate);
}
void z_audio_device_report_loss(void) { atomic_store(&A.device_lost, true); }
bool z_audio_has_device(void) { return A.device && !atomic_load(&A.device_lost); }
int z_audio_sample_rate(void) {
    ensure_lock();
    return A.rate;
}
/* Decoder workers own their stdio/codec and produce fixed-size ring buffers. */
extern FILE *z_asset_fopen_section(const char *, uint64_t *);
static unsigned u16le(const unsigned char *p) { return p[0] | ((unsigned)p[1] << 8); }
static uint32_t u32le(const unsigned char *p) {
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static bool stream_pcm_header(ZAudioStream *s, uint64_t size) {
    unsigned char h[16];
    long origin = ftell(s->file);
    if (size < 12 || fread(h, 1, 12, s->file) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
        return false;
    uint64_t at = 12;
    bool format = false;
    while (at + 8 <= size) {
        if (fread(h, 1, 8, s->file) != 8)
            return false;
        uint32_t len = u32le(h + 4);
        at += 8;
        if (len > size - at)
            return false;
        if (!memcmp(h, "fmt ", 4)) {
            if (len < 16 || fread(h, 1, 16, s->file) != 16)
                return false;
            s->channels = (int)u16le(h + 2);
            s->rate = (int)u32le(h + 4);
            format = u16le(h) == 1 && u16le(h + 14) == 16 && s->channels >= 1 && s->channels <= 2 && s->rate >= 8000 &&
                     s->rate <= 192000;
        } else if (!memcmp(h, "data", 4) && format) {
            s->start = ftell(s->file);
            s->frames = len / (s->channels * 2);
            s->pcm = true;
            return s->frames > 0;
        }
        at += len + (len & 1);
        if (at > size || at > LONG_MAX - (uint64_t)origin || fseek(s->file, origin + (long)at, SEEK_SET))
            return false;
    }
    return false;
}
typedef struct DecodeCursor {
    float data[2048];
    int at, count;
    float current[2], next[2];
    double phase;
    bool initialized;
} DecodeCursor;
static bool source_frame(ZAudioStream *s, DecodeCursor *d, float out[2]) {
    if (d->at >= d->count) {
        d->at = d->count = 0;
        for (int attempt = 0; attempt < 2; attempt++) {
            if (s->pcm) {
                uint64_t remain = s->frames - s->position;
                size_t count = remain > 1024 ? 1024 : (size_t)remain;
                size_t got = fread(s->scratch, (size_t)s->channels * 2, count, s->file);
                s->position += got;
                d->count = (int)got;
                for (int i = 0; i < (int)got; i++) {
                    float l = (int16_t)u16le(&s->scratch[i * s->channels * 2]) / 32768.0f;
                    float r = s->channels == 2 ? (int16_t)u16le(&s->scratch[i * 4 + 2]) / 32768.0f : l;
                    d->data[i * 2] = l;
                    d->data[i * 2 + 1] = r;
                }
            } else {
                float tmp[2048];
                int got = stb_vorbis_get_samples_float_interleaved(s->vorbis, s->channels, tmp, 1024 * s->channels);
                d->count = got;
                for (int i = 0; i < got; i++) {
                    d->data[i * 2] = tmp[i * s->channels];
                    d->data[i * 2 + 1] = tmp[i * s->channels + s->channels - 1];
                }
            }
            if (d->count || !s->loop)
                break;
            if (s->pcm) {
                s->position = 0;
                if (fseek(s->file, s->start, SEEK_SET))
                    break;
            } else if (!stb_vorbis_seek_start(s->vorbis))
                break;
        }
        if (!d->count)
            return false;
    }
    out[0] = d->data[d->at * 2];
    out[1] = d->data[d->at * 2 + 1];
    d->at++;
    return true;
}
#ifdef _WIN32
static DWORD WINAPI decoder_main(LPVOID user)
#else
static void *decoder_main(void *user)
#endif
{
    ZAudioStream *s = user;
    DecodeCursor d = {0};
    bool done = false;
    if (source_frame(s, &d, d.current)) {
        if (!source_frame(s, &d, d.next)) {
            d.next[0] = d.current[0];
            d.next[1] = d.current[1];
            done = true;
        }
        d.initialized = true;
    }
    while (atomic_load(&s->run) && d.initialized) {
        unsigned wr = atomic_load_explicit(&s->write, memory_order_relaxed),
                 rd = atomic_load_explicit(&s->read, memory_order_acquire);
        if (wr - rd >= STREAM_FRAMES) {
            z_sleep_ms(1);
            continue;
        }
        s->ring[(wr % STREAM_FRAMES) * 2] = d.current[0] + (d.next[0] - d.current[0]) * (float)d.phase;
        s->ring[(wr % STREAM_FRAMES) * 2 + 1] = d.current[1] + (d.next[1] - d.current[1]) * (float)d.phase;
        atomic_store_explicit(&s->write, wr + 1, memory_order_release);
        d.phase += (double)s->rate / A.rate;
        while (d.phase >= 1) {
            d.phase -= 1;
            if (done) {
                d.initialized = false;
                break;
            }
            memcpy(d.current, d.next, sizeof d.current);
            if (!source_frame(s, &d, d.next)) {
                memcpy(d.next, d.current, sizeof d.next);
                done = true;
            }
        }
    }
    atomic_store_explicit(&s->eof, true, memory_order_release);
    return 0;
}
static bool start_worker(ZAudioStream *s) {
    atomic_store(&s->run, true);
    atomic_store(&s->eof, false);
#ifdef _WIN32
    s->thread = CreateThread(NULL, 0, decoder_main, s, 0, NULL);
    s->thread_started = s->thread != NULL;
#else
    s->thread_started = pthread_create(&s->thread, NULL, decoder_main, s) == 0;
#endif
    return s->thread_started;
}
static void stop_worker(ZAudioStream *s) {
    atomic_store(&s->run, false);
    if (!s->thread_started)
        return;
#ifdef _WIN32
    WaitForSingleObject(s->thread, INFINITE);
    CloseHandle(s->thread);
#else
    pthread_join(s->thread, NULL);
#endif
    s->thread_started = false;
}
ZAudioStream *z_audio_stream_open(const char *path, bool loop) {
    ensure_lock();
    int slot = -1;
    for (int i = 0; i < 8; i++)
        if (!A.streams[i]) {
            slot = i;
            break;
        }
    if (slot < 0)
        return NULL;
    uint64_t size = 0;
    FILE *f = z_asset_fopen_section(path, &size);
    if (!f || size > INT_MAX) {
        if (f)
            fclose(f);
        return NULL;
    }
    ZAudioStream *s = z_alloc(sizeof *s);
    s->file = f;
    s->loop = loop;
    long start = ftell(f);
    int error = 0;
    s->vorbis = stb_vorbis_open_file_section(f, 0, &error, NULL, (unsigned)size);
    if (s->vorbis) {
        stb_vorbis_info info = stb_vorbis_get_info(s->vorbis);
        s->rate = (int)info.sample_rate;
        s->channels = info.channels;
        s->frames = stb_vorbis_stream_length_in_samples(s->vorbis);
        if (s->channels < 1 || s->channels > 2 || s->rate < 8000 || s->rate > 192000)
            goto fail;
    } else {
        if (fseek(f, start, SEEK_SET) || !stream_pcm_header(s, size))
            goto fail;
    }
    if (!start_worker(s))
        goto fail;
    A.streams[slot] = s;
    // Initial prebuffer is allowed to wait on the control thread, never the callback.
    for (int i = 0; i < 1000 && !atomic_load(&s->eof) && atomic_load(&s->write) < 2048; i++)
        z_sleep_ms(1);
    return s;
fail:
    if (s->vorbis)
        stb_vorbis_close(s->vorbis);
    fclose(f);
    z_free(s);
    return NULL;
}
int z_audio_stream_play(ZAudioStream *s, float volume, float fade) {
    ZAudioPlay p=z_audio_play_defaults();p.volume=volume;p.bus=Z_BUS_MUSIC;
    return z_audio_stream_play_ex(s,p,fade);
}
int z_audio_stream_play_ex(ZAudioStream *s,ZAudioPlay p,float fade) {
    float volume=p.volume;
    if(!isfinite(p.pitch)||p.pitch!=1||!isfinite(p.pan)||p.bus<0||p.bus>=Z_BUS_COUNT)return 0;
    if (!s || !isfinite(volume) || !isfinite(fade) || z_audio_voice_playing(s->voice))
        return 0;
    Voice v = {0};
    v.stream = s;
    v.volume = fade > 0 ? 0 : z_clamp(volume, 0, 16);
    v.pitch = 1;
    v.bus = p.bus;
    v.pan=z_clamp(p.pan,-1,1);
    v.priority = 100;
    int id = play_voice(v);
    s->voice = id;
    s->gain = z_clamp(volume, 0, 16);
    s->settings=p;
    if (id && fade > 0)
        z_audio_voice_fade(id, volume, fade, false);
    return id;
}
bool z_audio_stream_seek(ZAudioStream *s, float seconds) {
    if (!s || !isfinite(seconds) || seconds < 0)
        return false;
    double frame = (double)seconds * s->rate;
    if (frame >= s->frames || frame > UINT_MAX)
        return false;
    bool playing = z_audio_voice_playing(s->voice);
    z_audio_stop(s->voice);
    if (!z_audio_flush(1000))
        return false;
    stop_worker(s);
    bool ok;
    if (s->pcm) {
        s->position = (uint64_t)frame;
        ok = s->position <= (uint64_t)(LONG_MAX - s->start) / (s->channels * 2) &&
             !fseek(s->file, s->start + (long)s->position * s->channels * 2, SEEK_SET);
    } else
        ok = stb_vorbis_seek(s->vorbis, (unsigned)frame) != 0;
    atomic_store(&s->read, 0);
    atomic_store(&s->write, 0);
    if (!ok || !start_worker(s))
        return false;
    for (int i = 0; i < 1000 && !atomic_load(&s->eof) && atomic_load(&s->write) < 2048; i++)
        z_sleep_ms(1);
    if (playing) {
        s->settings.volume=s->gain;
        z_audio_stream_play_ex(s,s->settings,0.01f);
    }
    return true;
}
void z_audio_stream_close(ZAudioStream *s) {
    if (!s)
        return;
    bool owned = false;
    for (int i = 0; i < 8; i++)
        if (A.streams[i] == s)
            owned = true;
    if (!owned)
        return;
    z_audio_stop(s->voice);
    if (!z_audio_flush(1000))
        return;
    stop_worker(s);
    if (s->vorbis)
        stb_vorbis_close(s->vorbis);
    fclose(s->file);
    for (int i = 0; i < 8; i++)
        if (A.streams[i] == s)
            A.streams[i] = NULL;
    z_free(s);
}
size_t z_audio_stream_buffer_bytes(void) { return sizeof(((ZAudioStream *)0)->ring); }
void z_audio_shutdown(void) {
    z_audio_listener_set(NULL,z_v3(0,0,0),z_v3(1,0,0),z_v3(0,1,0));
    if (A.device)
        z_audio_device_close();
    A.device = false;
    z_audio_mix(NULL, 0); /* drain a full command ring before close/fence cleanup */
    for (int i = 0; i < 8; i++)
        if (A.streams[i])
            z_audio_stream_close(A.streams[i]);
    z_audio_clip_cache_clear();
    z_free(g_cache);
    g_cache = NULL;
    g_cache_cap = 0;
    memset(&A, 0, sizeof A);
}

static const struct ZScene *listener_scene;
static ZVec3 listener_position,listener_right,listener_up;
void z_audio_listener_set(const struct ZScene *scene,ZVec3 position,ZVec3 right,ZVec3 up){
    listener_scene=scene;listener_position=position;listener_right=z_v3_norm(right);listener_up=z_v3_norm(up);
}
bool z_audio_listener_get(const struct ZScene *scene,ZVec3 *position,ZVec3 *right,ZVec3 *up){
    if(!scene||scene!=listener_scene||!position||!right||!up)return false;
    *position=listener_position;*right=listener_right;*up=listener_up;return true;
}
