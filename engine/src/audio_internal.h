#ifndef ZEPHYRA_AUDIO_INTERNAL_H
#define ZEPHYRA_AUDIO_INTERNAL_H
#include "zephyra/audio.h"

/* Platform output backends. `fill` is called from the device thread. */
typedef void (*ZAudioFill)(float *stereo, int frames);
bool z_audio_device_open(int *sample_rate, ZAudioFill fill);
void z_audio_device_close(void);
void z_audio_device_report_loss(void);
#endif
