#ifndef ZEPHYRA_PLATFORM_INTERNAL_H
#define ZEPHYRA_PLATFORM_INTERNAL_H

#include "zephyra/platform.h"

bool z_gl_load(void *(*loader)(const char *name)); /* gl.c */

#define Z_EVENT_QUEUE_SIZE 512

typedef struct ZEventQueue {
    ZEvent ev[Z_EVENT_QUEUE_SIZE];
    int head, count;
} ZEventQueue;

void z_queue_push(ZEventQueue *q, const ZEvent *e);
bool z_queue_pop(ZEventQueue *q, ZEvent *out);
void z_input_apply(ZInput *in, const ZEvent *e);
void z_input_new_frame(ZInput *in);

#endif
