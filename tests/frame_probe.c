/* Linux host test only. Link around the player swap to time actual presents. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include "zephyra/zephyra.h"

void __real_z_window_swap(ZWindow *);
static double startup_begin;
__attribute__((constructor)) static void probe_begin(void) { startup_begin = z_time_now(); }
static int ascending(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

void __wrap_z_window_swap(ZWindow *window) {
    enum { warmup = 10, samples = 60 };
    static double ms[samples], previous, sum;
    static int count;
    __real_z_window_swap(window);
    double now = z_time_now();
    if (count == 0) { printf("STARTUP_PROBE first present %.3f ms\n", (now-startup_begin)*1000); fflush(stdout); }
    if (count >= warmup) {
        ms[count - warmup] = 1000 * (now - previous);
        sum += ms[count - warmup];
    }
    previous = now;
    if (++count == warmup + samples) {
        int w, h;
        struct rusage usage = {0};
        z_window_size(window, &w, &h);
        getrusage(RUSAGE_SELF, &usage);
        qsort(ms, samples, sizeof(double), ascending);
        printf("FRAME_PROBE %dx%d %.2f FPS mean %.3f ms p95 %.3f ms peak %ld KiB RSS\n",
               w, h, samples * 1000 / sum, sum / samples, ms[56], usage.ru_maxrss);
        fflush(stdout);
        /* End the measurement process before teardown changes peak memory. */
        _Exit(0);
    }
}
