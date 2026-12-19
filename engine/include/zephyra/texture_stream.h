/* Render-thread API. Disk IO / decoding / resizing run on one bounded worker.
 * GL uploads and LRU eviction happen in begin(); request() never waits for IO.
 * NULL means use a neutral fallback until residency is available. */
#ifndef ZEPHYRA_TEXTURE_STREAM_H
#define ZEPHYRA_TEXTURE_STREAM_H
#include "zephyra/renderer.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZTextureStreamStats { size_t resident_bytes,budget_bytes; int resident,pending,uploads,evictions,failed; } ZTextureStreamStats;
/* Defaults: 256 MiB GPU residency, one upload (at most 2048² RGBA + mips) per begin.
 * Budget is clamped to >= 32 MiB. Source images are limited to 8192² / 256 MiB. */
void z_texture_stream_budget(size_t bytes);
void z_texture_stream_begin(void);
const ZTexture *z_texture_stream_request(const char *path,int projected_pixels);
ZTextureStreamStats z_texture_stream_stats(void);
/* Joins the worker and deletes GL textures. Also retries failed files. */
void z_texture_stream_clear(void);
#ifdef __cplusplus
}
#endif
#endif
