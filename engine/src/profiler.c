#include "zephyra/profiler.h"

#define STACK_MAX 16

typedef struct Open { int scope; double start; } Open;

static struct {
    bool on, in_frame;
    double frame_start, last_frame_ms;
    ZProfScope cur[Z_PROF_MAX_SCOPES], done[Z_PROF_MAX_SCOPES];
    int cur_count, done_count;
    Open stack[STACK_MAX];
    int depth;
    float history[Z_PROF_HISTORY];
    int hist_count, hist_head;
} P;

void z_prof_set_enabled(bool on) { P.on = on; }
bool z_prof_enabled(void) { return P.on; }

void z_prof_frame_begin(void) {
    if (!P.on) return;
    P.in_frame = true;
    P.cur_count = 0;
    P.depth = 0;
    P.frame_start = z_time_now();
}

void z_prof_frame_end(void) {
    if (!P.on || !P.in_frame) return;
    P.in_frame = false;
    P.last_frame_ms = (z_time_now() - P.frame_start) * 1000.0;
    memcpy(P.done, P.cur, sizeof(ZProfScope) * (size_t)P.cur_count);
    P.done_count = P.cur_count;
    P.history[P.hist_head] = (float)P.last_frame_ms;
    P.hist_head = (P.hist_head + 1) % Z_PROF_HISTORY;
    if (P.hist_count < Z_PROF_HISTORY) P.hist_count++;
}

void z_prof_begin(const char *name) {
    if (!P.on || !P.in_frame || P.depth >= STACK_MAX) { if (P.on) P.depth++; return; }
    int idx = -1;
    for (int i = 0; i < P.cur_count; i++)
        if (P.cur[i].depth == P.depth && (P.cur[i].name == name || !strcmp(P.cur[i].name, name))) { idx = i; break; }
    if (idx < 0 && P.cur_count < Z_PROF_MAX_SCOPES) {
        idx = P.cur_count++;
        P.cur[idx] = (ZProfScope){name, 0, P.depth, 0};
    }
    P.stack[P.depth].scope = idx;
    P.stack[P.depth].start = z_time_now();
    P.depth++;
}

void z_prof_end(void) {
    if (!P.on) return;
    if (P.depth > 0) P.depth--;
    if (P.depth >= STACK_MAX || !P.in_frame) return;
    int idx = P.stack[P.depth].scope;
    if (idx < 0) return;
    P.cur[idx].ms += (z_time_now() - P.stack[P.depth].start) * 1000.0;
    P.cur[idx].calls++;
}

int z_prof_scope_count(void) { return P.done_count; }
ZProfScope z_prof_scope(int i) { return i >= 0 && i < P.done_count ? P.done[i] : (ZProfScope){"", 0, 0, 0}; }
double z_prof_frame_ms(void) { return P.last_frame_ms; }

int z_prof_history(float *out, int max) {
    int n = P.hist_count < max ? P.hist_count : max;
    for (int i = 0; i < n; i++) out[i] = P.history[(P.hist_head - n + i + Z_PROF_HISTORY * 2) % Z_PROF_HISTORY];
    return n;
}
