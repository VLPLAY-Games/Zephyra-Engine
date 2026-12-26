#include <math.h>
#include "audio_internal.h"
#include <switch.h>
#include <stdatomic.h>

static Thread worker;
static atomic_bool running;
static ZAudioFill mixer;
static s16 pcm[3][2048] __attribute__((aligned(4096)));
static AudioOutBuffer buffers[3];

static bool submit(AudioOutBuffer *b) {
    float samples[2048];
    mixer(samples, 1024);
    s16 *dst = b->buffer;
    for (int i = 0; i < 2048; ++i)
        dst[i] = (s16)(fmaxf(-1, fminf(1, samples[i])) * 32767);
    return R_SUCCEEDED(audoutAppendAudioOutBuffer(b));
}

static void pump(void *arg) {
    for (int i = 0; i < 3; ++i)
        if (!submit(&buffers[i])) goto lost;
    while (atomic_load(&running)) {
        AudioOutBuffer *b = NULL;
        u32 count = 0;
        Result rc = audoutWaitPlayFinish(&b, &count, 100000000);
        if (rc == KERNELRESULT(TimedOut)) continue;
        if (R_FAILED(rc) || !count || !b || !submit(b)) goto lost;
    }
    return;
lost:
    z_audio_device_report_loss();
}

bool z_audio_device_open(int *rate, ZAudioFill fill) {
    if (R_FAILED(audoutInitialize())) return false;
    if (audoutGetChannelCount() != 2 || R_FAILED(audoutStartAudioOut())) goto fail;
    *rate = audoutGetSampleRate();
    mixer = fill;
    for (int i = 0; i < 3; ++i)
        buffers[i] = (AudioOutBuffer){.buffer = pcm[i], .buffer_size = sizeof pcm[i], .data_size = sizeof pcm[i]};
    if (R_FAILED(threadCreate(&worker, pump, NULL, NULL, 0x40000, 0x2c, -2))) goto stop;
    atomic_store(&running, true);
    if (R_SUCCEEDED(threadStart(&worker))) return true;
    atomic_store(&running, false);
    threadClose(&worker);
stop:
    audoutStopAudioOut();
fail:
    audoutExit();
    return false;
}

void z_audio_device_close(void) {
    atomic_store(&running, false);
    threadWaitForExit(&worker);
    threadClose(&worker);
    audoutStopAudioOut();
    audoutExit();
}
