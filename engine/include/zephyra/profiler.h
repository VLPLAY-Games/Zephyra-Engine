/* Zephyra Engine - frame profiler: nested CPU scopes, a per-frame table and a history of frame times. */
#ifndef ZEPHYRA_PROFILER_H
#define ZEPHYRA_PROFILER_H

#include "zephyra/core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Z_PROF_MAX_SCOPES 96
#define Z_PROF_HISTORY 180

typedef struct ZProfScope { const char *name; double ms; int depth; int calls; uint64_t thread; } ZProfScope;

void z_prof_set_enabled(bool on);            /* off = near zero cost */
bool z_prof_enabled(void);
void z_prof_frame_begin(void);
void z_prof_frame_end(void);                 /* publishes the finished frame */
void z_prof_begin(const char *name);         /* name must be a string literal (compared by pointer, then text) */
void z_prof_end(void);

/* Last finished frame: scopes in the order they first started (same name + depth are merged). */
int  z_prof_scope_count(void);
ZProfScope z_prof_scope(int index);
double z_prof_frame_ms(void);                /* wall time of the last frame */
int  z_prof_history(float *out_ms, int max); /* oldest first; returns the count */

#if defined(NDEBUG) && !defined(ZEPHYRA_EDITOR_DIAGNOSTICS)
#define Z_PROF(name) for(int _zp=0;!_zp;_zp=1)
#else
#define Z_PROF(name) for (int _zp = (z_prof_begin(name), 0); !_zp; _zp = (z_prof_end(), 1))
#endif

#ifdef __cplusplus
}
#endif
#endif
