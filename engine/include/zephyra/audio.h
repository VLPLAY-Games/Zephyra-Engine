/* Zephyra Engine - audio: WAV/OGG decoding, software mixer, ALSA / winmm output. */
#ifndef ZEPHYRA_AUDIO_H
#define ZEPHYRA_AUDIO_H

#include "zephyra/core.h"

#ifdef __cplusplus
extern "C" {
#endif

struct ZScene;
/* Owner-thread listener override, scoped to one scene. NULL clears it. */
void z_audio_listener_set(const struct ZScene *,ZVec3 position,ZVec3 right,ZVec3 up);
bool z_audio_listener_get(const struct ZScene *,ZVec3 *position,ZVec3 *right,ZVec3 *up);
typedef struct ZAudioClip {
    char path[256];
    float *samples;     /* interleaved stereo float at the mixer sample rate */
    int frames;
    float duration;     /* seconds */
} ZAudioClip;

/* Optional <clip>.zaudio sidecars. Missing files use identity defaults; corrupt
 * files are rejected. Explicit low-level z_audio_play_ex parameters override them. */
typedef struct ZAudioAssetSettings { float volume,pitch,pan;bool loop,streaming;int bus,priority; } ZAudioAssetSettings;
void z_audio_asset_defaults(ZAudioAssetSettings *settings);
bool z_audio_asset_settings_valid(const ZAudioAssetSettings *settings);
bool z_audio_asset_settings_decode(ZAudioAssetSettings *settings,const char *text);
bool z_audio_asset_settings_encode(const ZAudioAssetSettings *settings,char *text,size_t size);
bool z_audio_asset_settings_load(ZAudioAssetSettings *settings,const char *clip);
int z_audio_play_asset(const char *path,float gain,int bus_override); /* -1 inherits bus */

/* Opens the default output device and starts the mixer thread. Returns false
 * when no device is available; the API stays usable (clips still decode) but
 * nothing is audible. */
bool z_audio_init(void);
/* Mixer without a device and without a thread: pull audio with z_audio_mix().
 * For tests and offline rendering. */
void z_audio_init_offline(int sample_rate);
void z_audio_shutdown(void);
bool z_audio_has_device(void);
int  z_audio_sample_rate(void);

/* Path-keyed clip cache. NULL when the file cannot be decoded (logged once). */
const ZAudioClip *z_audio_clip_get(const char *path);
void z_audio_clip_invalidate(const char *path);
void z_audio_clip_cache_clear(void);

/* Decodes WAV (8/16/24/32-bit PCM or float) or OGG Vorbis memory/file into a clip. */
bool z_audio_decode_file(const char *path, float **out_stereo, int *out_frames, int *out_rate);

/* Voices. Returns a voice id (> 0) or 0 when the clip is missing. */
int  z_audio_play(const ZAudioClip *clip, float volume, float pitch, bool loop);
void z_audio_stop(int voice);
void z_audio_stop_all(void);
bool z_audio_voice_playing(int voice);
int  z_audio_active_voices(void);
void z_audio_set_master_volume(float v);

/* ---- buses, panning, fades, music ---- */
typedef enum ZAudioBus { Z_BUS_SFX, Z_BUS_MUSIC, Z_BUS_UI, Z_BUS_VOICE, Z_BUS_EDITOR, Z_BUS_COUNT } ZAudioBus;

typedef struct ZAudioPlay {
    float volume, pitch, pan;   /* pan: -1 left .. 1 right */
    bool loop;
    int bus;                    /* ZAudioBus */
} ZAudioPlay;

/* Like z_audio_play with a bus and a pan (a zeroed struct is a default sound: volume 0 -> use z_audio_play_defaults). */
ZAudioPlay z_audio_play_defaults(void);
int  z_audio_play_ex(const ZAudioClip *clip, ZAudioPlay p);
void z_audio_set_bus_volume(int bus, float v);
float z_audio_bus_volume(int bus);
int  z_audio_bus_from_name(const char *name);            /* "sfx", "music", "ui", "voice", "editor" (any case); -1 if unknown */
void z_audio_voice_set_volume(int voice, float v);
void z_audio_voice_set_pan(int voice, float pan);
void z_audio_voice_fade(int voice, float target, float seconds, bool stop_at_end);   /* ramps the voice volume */
/* One music track at a time on the music bus; the old one fades out while the new one fades in. */
int  z_audio_music_play(const ZAudioClip *clip, float volume, float fade_seconds);
void z_audio_music_stop(float fade_seconds);
/* Distance model of positional sound: full volume inside min_dist, linear to silence at max_dist; pan from the
 * horizontal offset. */
void z_audio_spatial(ZVec2 listener, ZVec2 source, float min_dist, float max_dist, float *volume, float *pan);

/* 3D version: distance in 3D, pan from the direction to the source relative to the listener's right axis (front / back sources
 * pan to the centre, a source at the listener's side pans fully). */
void z_audio_spatial3(ZVec3 listener, ZVec3 listener_right, ZVec3 source, float min_dist, float max_dist, float *volume, float *pan);

/* Advanced mixer: control APIs are serialized on the host/control thread. The
 * device callback consumes a bounded SPSC command queue, never locks/allocates/does I/O.
 * Call init before starting producer threads; shutdown after stopping producers. */
typedef struct ZAudioBusFX {
    int parent; /* -1 master; parent index must be < this bus (cycle prevention) */
    float gain, low_db, mid_db, high_db, reverb_send;
} ZAudioBusFX;
typedef struct ZAudioStats { unsigned commands_dropped, underruns; int real_voices, virtual_voices; } ZAudioStats;
bool z_audio_bus_fx(int bus, ZAudioBusFX);
void z_audio_reverb(float wet, float decay, float damping);
/* Snapshots affect the four gameplay buses; editor preview stays independent. */
void z_audio_snapshot(const float volumes[Z_BUS_EDITOR],float seconds);
void z_audio_voice_priority(int voice,int priority);
void z_audio_real_voice_limit(int limit); /* 1..64; up to 256 logical voices */
/* Listener-local direction, +X right/+Y up/-Z forward. Built-in synthetic
 * spherical-head/pinna FIR HRTF, no measured HRIR data dependency. false = cheap pan. */
bool z_audio_voice_direction(int voice,ZVec3 direction,bool hrtf);
ZAudioStats z_audio_stats(void);
/* Control-thread fence; offline mode consumes commands, device mode waits up to
 * timeout_ms. Never call from the audio callback. False on a stalled device. */
bool z_audio_flush(unsigned timeout_ms);
/* Up to 8 concurrent streams, WAV PCM16 stereo/mono and OGG Vorbis. Streaming
 * works directly from loose files or an uncompressed zpak entry. Decoders run
 * on worker threads with a fixed 8192-frame stereo ring per stream. */
typedef struct ZAudioStream ZAudioStream;
ZAudioStream *z_audio_stream_open(const char *path,bool loop);
int z_audio_stream_play(ZAudioStream *,float volume,float fade_seconds);
int z_audio_stream_play_ex(ZAudioStream *,ZAudioPlay,float fade_seconds); /* streams support pitch 1 */
bool z_audio_stream_seek(ZAudioStream *,float seconds); /* stop/flush/rebuffer/resume */
void z_audio_stream_close(ZAudioStream *);
size_t z_audio_stream_buffer_bytes(void);
/* Events are immutable while instances play. Preload on the control thread.
 * Plain-text ZAUDIOEVENT 1 assets; relative clip paths resolve to asset directory. */
#define Z_AUDIO_EVENT_LAYERS 4
#define Z_AUDIO_EVENT_VARIANTS 8
typedef struct ZAudioEventLayer {
    const ZAudioClip *clips[Z_AUDIO_EVENT_VARIANTS]; int count, bus, priority;
    float volume, pitch_min, pitch_max;
} ZAudioEventLayer;
typedef struct ZAudioEvent {
    ZAudioEventLayer layers[Z_AUDIO_EVENT_LAYERS];int count, concurrency;
    float cooldown; uint32_t seed;
} ZAudioEvent;
typedef struct ZAudioEventState { double last_time;int voices[Z_AUDIO_EVENT_LAYERS*16];int count;bool started; } ZAudioEventState;
bool z_audio_event_load(ZAudioEvent *,const char *path);
/* gain/pitch are event parameters; returned count, not a bank-compatible handle. */
int z_audio_event_emit(ZAudioEvent *,ZAudioEventState *,double time,float gain,float pitch);
void z_audio_event_stop(ZAudioEventState *,float fade);

/* Renders `frames` stereo frames of the current mix (used by the device thread). */
void z_audio_mix(float *out_stereo, int frames);

/* Writes 16-bit mono PCM as a .wav file (tools, procedural sounds). */
bool z_audio_write_wav(const char *path, const short *mono, int frames, int sample_rate);

#ifdef __cplusplus
}
#endif
#endif
