#include "zephyra/core.h"

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#include "minimp3.h"

bool z_decode_mp3(const unsigned char *d, size_t n, float **out, int *frames, int *rate) {
    mp3dec_t dec;
    mp3dec_init(&dec);
    mp3dec_frame_info_t info;
    float pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    size_t cap = 1 << 16, got = 0;
    float *buf = z_alloc(sizeof(float) * 2 * cap);
    int sr = 0, valid = 0;
    size_t pos = 0;
    while (pos < n) {
        int samples = mp3dec_decode_frame(&dec, d + pos, (int)(n - pos), pcm, &info);
        if (info.frame_bytes <= 0) break;
        pos += (size_t)info.frame_bytes;
        if (samples <= 0 || info.channels < 1 || info.channels > 2) continue;
        if (!sr) sr = info.hz;
        valid++;
        if (got + (size_t)samples > cap) { while (got + (size_t)samples > cap) cap *= 2; buf = z_realloc(buf, sizeof(float) * 2 * cap); }
        for (int i = 0; i < samples; i++) {
            buf[(got + (size_t)i) * 2] = pcm[i * info.channels];
            buf[(got + (size_t)i) * 2 + 1] = pcm[i * info.channels + info.channels - 1];
        }
        got += (size_t)samples;
    }
    if (valid < 2 && got == 0) { z_free(buf); return false; }
    *out = buf; *frames = (int)got; *rate = sr ? sr : 44100;
    return true;
}

