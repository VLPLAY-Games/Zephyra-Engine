/* ALSA output through dlopen: no build-time dependency on alsa-lib. */
#ifdef __linux__
#include "audio_internal.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>

typedef struct snd_pcm snd_pcm_t;
static int (*p_open)(snd_pcm_t **, const char *, int, int);
static int (*p_set_params)(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned);
static long (*p_writei)(snd_pcm_t *, const void *, unsigned long);
static int (*p_recover)(snd_pcm_t *, int, int);
static int (*p_close)(snd_pcm_t *);
static int (*p_drain)(snd_pcm_t *);

static void *g_lib;
static snd_pcm_t *g_pcm;
static pthread_t g_thread;
static _Atomic int g_run;
static ZAudioFill g_fill;

#define PERIOD 512

static void *thread_main(void *arg) {
    (void)arg;
    float mix[PERIOD * 2];
    short out[PERIOD * 2];
    while (g_run) {
        g_fill(mix, PERIOD);
        for (int i = 0; i < PERIOD * 2; i++) out[i] = (short)(mix[i] * 32767.0f);
        long r = p_writei(g_pcm, out, PERIOD);
        if(r<0&&p_recover(g_pcm,(int)r,1)<0){z_audio_device_report_loss();z_sleep_ms(10); }
    }
    return NULL;
}

bool z_audio_device_open(int *rate, ZAudioFill fill) {
    g_lib = dlopen("libasound.so.2", RTLD_NOW);
    if (!g_lib) return false;
    p_open = dlsym(g_lib, "snd_pcm_open");
    p_set_params = dlsym(g_lib, "snd_pcm_set_params");
    p_writei = dlsym(g_lib, "snd_pcm_writei");
    p_recover = dlsym(g_lib, "snd_pcm_recover");
    p_close = dlsym(g_lib, "snd_pcm_close");
    p_drain = dlsym(g_lib, "snd_pcm_drop");
    if (!p_open || !p_set_params || !p_writei || !p_recover || !p_close) { dlclose(g_lib); return false; }
    /* SND_PCM_STREAM_PLAYBACK = 0, SND_PCM_FORMAT_S16_LE = 2, SND_PCM_ACCESS_RW_INTERLEAVED = 3 */
    if (p_open(&g_pcm, "default", 0, 0) < 0) { dlclose(g_lib); return false; }
    if (p_set_params(g_pcm, 2, 3, 2, (unsigned)*rate, 1, 60000) < 0) { p_close(g_pcm); dlclose(g_lib); return false; }
    g_fill = fill;
    g_run = 1;
    if (pthread_create(&g_thread, NULL, thread_main, NULL) != 0) { p_close(g_pcm); dlclose(g_lib); return false; }
    return true;
}

void z_audio_device_close(void) {
    g_run = 0;
    pthread_join(g_thread, NULL);
    if (p_drain) p_drain(g_pcm);
    p_close(g_pcm);
    dlclose(g_lib);
}
#endif
