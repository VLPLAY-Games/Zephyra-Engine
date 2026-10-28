/* winmm waveOut output with double buffering (untested on this machine). */
#ifdef _WIN32
#include "audio_internal.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

#define PERIOD 512
#define NBUF 4

static HWAVEOUT g_out;
static WAVEHDR g_hdr[NBUF];
static short g_buf[NBUF][PERIOD * 2];
static HANDLE g_thread;
static volatile LONG g_run;
static ZAudioFill g_fill;

static DWORD WINAPI thread_main(LPVOID arg) {
    (void)arg;
    float mix[PERIOD * 2];
    while (g_run) {
        bool worked = false;
        for (int b = 0; b < NBUF; b++) {
            if (!(g_hdr[b].dwFlags & WHDR_DONE) && (g_hdr[b].dwFlags & WHDR_PREPARED)) continue;
            g_fill(mix, PERIOD);
            for (int i = 0; i < PERIOD * 2; i++) g_buf[b][i] = (short)(mix[i] * 32767.0f);
            if (g_hdr[b].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(g_out, &g_hdr[b], sizeof(WAVEHDR));
            g_hdr[b].lpData = (LPSTR)g_buf[b];
            g_hdr[b].dwBufferLength = sizeof g_buf[b];
            g_hdr[b].dwFlags = 0;
            waveOutPrepareHeader(g_out, &g_hdr[b], sizeof(WAVEHDR));
            waveOutWrite(g_out, &g_hdr[b], sizeof(WAVEHDR));
            worked = true;
        }
        if (!worked) Sleep(4);
    }
    return 0;
}

bool z_audio_device_open(int *rate, ZAudioFill fill) {
    WAVEFORMATEX fmt = {WAVE_FORMAT_PCM, 2, (DWORD)*rate, (DWORD)*rate * 4, 4, 16, 0};
    if (waveOutOpen(&g_out, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) return false;
    g_fill = fill;
    g_run = 1;
    g_thread = CreateThread(NULL, 0, thread_main, NULL, 0, NULL);
    return g_thread != NULL;
}

void z_audio_device_close(void) {
    g_run = 0;
    WaitForSingleObject(g_thread, 1000);
    CloseHandle(g_thread);
    waveOutReset(g_out);
    for (int b = 0; b < NBUF; b++) if (g_hdr[b].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(g_out, &g_hdr[b], sizeof(WAVEHDR));
    waveOutClose(g_out);
}
#endif
