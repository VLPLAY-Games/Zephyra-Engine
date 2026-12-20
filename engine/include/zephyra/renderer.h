/* Zephyra Engine - 2D batch renderer, textures and render targets. */
#ifndef ZEPHYRA_RENDERER_H
#define ZEPHYRA_RENDERER_H

#include "zephyra/core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZTexture { uint32_t id; int width, height; } ZTexture;

/* Decodes an image file to 8-bit RGBA (top row first); free with z_image_free. NULL on failure. */
unsigned char *z_image_load_rgba(const char *path, int *width, int *height);
bool z_image_info(const void *data, size_t size, int *width, int *height);
unsigned char *z_image_decode_rgba(const void *data, size_t size, int *width, int *height);   /* PNG / JPEG / BMP / TGA from memory */
void z_image_free(unsigned char *pixels);
/* Linear RGB floats, including Radiance .hdr; release with z_image_free. */
float *z_image_load_rgbf(const char *path, int *width, int *height);

ZTexture z_texture_create(const void *rgba, int width, int height, bool filter);
ZTexture z_texture_load(const char *path, bool filter); /* id == 0 on failure */
void     z_texture_destroy(ZTexture *t);

/* Per-texture import settings stored next to the image as `<image>.zimport` (text). Defaults: point filter, clamp. */
typedef struct ZTextureImport { bool linear, repeat, mipmaps; } ZTextureImport;
ZTextureImport z_texture_import_get(const char *image_path);
bool z_texture_import_save(const char *image_path, const ZTextureImport *s);
ZTexture z_texture_create_ex(const void *rgba, int width, int height, ZTextureImport settings);

/* Path-keyed texture cache. Returns NULL (and logs once) when loading fails.
 * Pixel-art friendly: set nearest = true to use point filtering. */
const ZTexture *z_texture_cache_get(const char *path);
void z_texture_cache_invalidate(const char *path); /* reload on next get */
void z_texture_cache_clear(void);

typedef struct ZRenderTarget { uint32_t fbo; ZTexture color; uint32_t depth; bool has_depth; } ZRenderTarget;

bool z_rt_create(ZRenderTarget *rt, int width, int height);
void z_rt_resize(ZRenderTarget *rt, int width, int height); /* no-op if unchanged */
void z_rt_destroy(ZRenderTarget *rt);
/* Gives the target a 24-bit depth buffer (needed by 3D rendering); recreates it if it already exists. */
void z_rt_set_depth(ZRenderTarget *rt, bool on);
/* Binds rt (or the default framebuffer when NULL) and sets the viewport. */
void z_rt_bind(const ZRenderTarget *rt, int fallback_width, int fallback_height);

/* World-space bounds of the view of the current z_renderer_begin (conservative AABB). */
bool z_renderer_view_bounds(ZRect *out);

/* Clips drawing to a pixel rectangle of the current target (origin bottom-left, like OpenGL). Flushes first. */
void z_draw_set_scissor(bool enable, int x, int y, int w, int h);

typedef enum ZBlendMode {
    Z_BLEND_ALPHA, Z_BLEND_ADDITIVE,
    Z_BLEND_MULTIPLY,   /* dst *= src (applying a light map) */
    Z_BLEND_SHADOW,     /* dst *= 1 - src.a (cuts light out, used for shadow volumes) */
    Z_BLEND_ADD         /* dst += src */
} ZBlendMode;
/* Flushes pending geometry when the mode changes. Reset to alpha by z_renderer_begin. */
void z_draw_set_blend(ZBlendMode mode);

typedef struct ZRenderStats { int draw_calls, quads, lines, triangles; } ZRenderStats;

bool z_renderer_init(void);
void z_renderer_shutdown(void);
void z_renderer_clear(ZColor c);
void z_renderer_begin(ZMat4 view_proj);
void z_renderer_end(void);
ZRenderStats z_renderer_stats(void);   /* stats of the last begin/end pair */

/* model maps the unit quad [-0.5,0.5]^2 scaled by `size` into world space. */
void z_draw_sprite(const ZTexture *tex, ZMat4 model, ZVec2 size, ZColor color, ZRect uv, bool flip_x, bool flip_y);
/* Filled quad with explicit corners (any shape), flat colour or textured with uv 0..1 over the corners. */
void z_draw_quad_points(const ZTexture *tex, const ZVec2 p[4], ZColor color);
void z_draw_line(ZVec2 a, ZVec2 b, ZColor color);
void z_draw_rect_outline(ZMat4 model, ZVec2 size, ZColor color);
void z_draw_circle_outline(ZVec2 center, float radius, ZColor color, int segments);

#ifdef __cplusplus
}
#endif
#endif
