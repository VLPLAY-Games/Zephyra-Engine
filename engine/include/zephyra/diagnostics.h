#ifndef ZEPHYRA_DIAGNOSTICS_H
#define ZEPHYRA_DIAGNOSTICS_H
#include "zephyra/render_graph.h"
#include "zephyra/script.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZMemorySnapshot {
    size_t live_bytes, peak_bytes, allocations;
} ZMemorySnapshot;
ZMemorySnapshot z_memory_snapshot(void);
bool z_memory_tracking_enabled(void);
void z_memory_tag(const char *tag); /* current thread; literal must outlive allocation */
int z_memory_tag_count(void);
const char *z_memory_tag_at(int index, ZMemorySnapshot *snapshot);
void z_memory_allocated(void *p, size_t size);
void z_memory_freed(void *p);
#define Z_DEBUG_MAX_DRAWS 2048
typedef struct ZDebugDraw {
    int pass, indices, instances;
} ZDebugDraw;
typedef struct ZDebugFrame {
    ZRenderGraph graph;
    double gpu_ms[Z_RG_MAX_PASSES];
    bool gpu_ready;
    ZDebugDraw draws[Z_DEBUG_MAX_DRAWS];
    int draw_count, dropped_draws;
} ZDebugFrame;
void z_debug_capture(bool enabled, bool freeze);
bool z_debug_capturing(void);
void z_debug_graph_begin(const ZRenderGraph *graph);
void z_debug_pass_begin(int index);
void z_debug_pass_end(int index);
void z_debug_draw(int indices, int instances);
void z_debug_graph_end(void);
const ZDebugFrame *z_debug_frame(void);
void z_debug_shutdown(void);
typedef struct ZDebugQuery {
    ZVec3 origin, end;
    int hits, kind;
} ZDebugQuery;
void z_debug_query(int kind, ZVec3 origin, ZVec3 end, int hits);
int z_debug_query_count(void);
ZDebugQuery z_debug_query_at(int index);
/* Shared command registry. Editor supplies explicit context; runtime Debug only. */
enum { Z_STAT_FPS=1, Z_STAT_RENDER=2, Z_STAT_MEMORY=4, Z_STAT_CPU=8, Z_STAT_GPU=16, Z_STAT_ALL=31 };
typedef struct ZCommandContext {
    ZScene *scene;
    ZRuntime *runtime;
    bool editor;
    unsigned stats;
    bool clear_log;
    bool vsync_change, vsync;
} ZCommandContext;
int z_command_count(void);
const char *z_command_name(int index);
const char *z_command_help(int index);
int z_command_suggest(const char *input, int *indices, int capacity, bool *arguments);
bool z_command_execute(ZCommandContext *context, const char *line, char *output, size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
