/* Zephyra Engine - audio: WAV/OGG decoding, software mixer, ALSA / winmm output. */
#ifndef ZEPHYRA_AUDIO_H
#define ZEPHYRA_AUDIO_H

#include "zephyra/core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZAudioClip {
    char path[256];
    float *samples;     /* interleaved stereo float at the mixer sample rate */
    int frames;
    float duration;     /* seconds */
} ZAudioClip;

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

/* Renders `frames` stereo frames of the current mix (used by the device thread). */
void z_audio_mix(float *out_stereo, int frames);

/* Writes 16-bit mono PCM as a .wav file (tools, procedural sounds). */
bool z_audio_write_wav(const char *path, const short *mono, int frames, int sample_rate);

#ifdef __cplusplus
}
#endif
#endif
