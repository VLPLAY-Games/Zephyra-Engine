/* Zephyra Engine - core types, logging, math. Pure C11. */
#ifndef ZEPHYRA_CORE_H
#define ZEPHYRA_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ZEPHYRA_VERSION_MAJOR 0
#define ZEPHYRA_VERSION_MINOR 1
#define ZEPHYRA_VERSION_STRING "0.1.0"

#define Z_PI 3.14159265358979323846f
#define Z_DEG2RAD (Z_PI / 180.0f)
#define Z_RAD2DEG (180.0f / Z_PI)
#define Z_ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

/* ------------------------------------------------------------------ logging */

typedef enum ZLogLevel { Z_LOG_TRACE, Z_LOG_INFO, Z_LOG_WARN, Z_LOG_ERROR } ZLogLevel;
typedef void (*ZLogCallback)(ZLogLevel level, const char *message, void *user);

void z_log(ZLogLevel level, const char *fmt, ...);
void z_log_set_callback(ZLogCallback cb, void *user);

#define Z_TRACE(...) z_log(Z_LOG_TRACE, __VA_ARGS__)
#define Z_INFO(...)  z_log(Z_LOG_INFO, __VA_ARGS__)
#define Z_WARN(...)  z_log(Z_LOG_WARN, __VA_ARGS__)
#define Z_ERROR(...) z_log(Z_LOG_ERROR, __VA_ARGS__)

/* ------------------------------------------------------------------- memory */

void *z_alloc(size_t size);               /* zero-initialised, aborts on OOM */
void *z_realloc(void *p, size_t size);
void  z_free(void *p);

/* Reads a whole file. Returned buffer is NUL terminated; free with z_free. */
char *z_read_file(const char *path, size_t *out_size);
bool  z_write_file(const char *path, const void *data, size_t size);
bool  z_file_exists(const char *path);

/* Asset archives (.zpak). Once mounted, z_read_file / z_file_exists look into the archives before the disk, so a
 * shipped game can keep every asset in one file. Names are paths such as "Assets/Sprites/hero.png". */
bool z_pak_mount(const char *pak_path);
void z_pak_unmount_all(void);
int  z_pak_mounted_count(void);

typedef struct ZPakWriter ZPakWriter;
ZPakWriter *z_pak_begin(const char *out_path);                                   /* NULL if the file cannot be created */
bool z_pak_add(ZPakWriter *w, const char *name, const void *data, size_t size);
bool z_pak_end(ZPakWriter *w);                                                   /* writes the index and closes */

/* ------------------------------------------------------------------- timing */

double z_time_now(void); /* seconds, monotonic */
void   z_sleep_ms(int ms);

/* --------------------------------------------------------------------- math */

typedef struct ZVec2  { float x, y; } ZVec2;
typedef struct ZColor { float r, g, b, a; } ZColor;
typedef struct ZRect  { float x, y, w, h; } ZRect;
/* Column-major 4x4, same layout OpenGL expects. */
typedef struct ZMat4  { float m[16]; } ZMat4;

#define Z_COLOR_WHITE ((ZColor){1, 1, 1, 1})

static inline ZVec2 z_v2(float x, float y) { return (ZVec2){x, y}; }
static inline ZVec2 z_v2_add(ZVec2 a, ZVec2 b) { return (ZVec2){a.x + b.x, a.y + b.y}; }
static inline ZVec2 z_v2_sub(ZVec2 a, ZVec2 b) { return (ZVec2){a.x - b.x, a.y - b.y}; }
static inline ZVec2 z_v2_mul(ZVec2 a, float s) { return (ZVec2){a.x * s, a.y * s}; }
static inline float z_v2_dot(ZVec2 a, ZVec2 b) { return a.x * b.x + a.y * b.y; }
static inline float z_v2_len(ZVec2 a) { return sqrtf(a.x * a.x + a.y * a.y); }
static inline ZVec2 z_v2_rotate(ZVec2 a, float rad) {
    float c = cosf(rad), s = sinf(rad);
    return (ZVec2){a.x * c - a.y * s, a.x * s + a.y * c};
}
static inline float z_clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float z_lerp(float a, float b, float t) { return a + (b - a) * t; }

ZMat4 z_mat4_identity(void);
ZMat4 z_mat4_mul(ZMat4 a, ZMat4 b);
ZMat4 z_mat4_ortho(float l, float r, float b, float t, float n, float f);
ZMat4 z_mat4_trs(ZVec2 pos, float rot_rad, ZVec2 scale);
ZMat4 z_mat4_inverse_affine(ZMat4 m); /* valid for 2D TRS matrices */
ZVec2 z_mat4_point(ZMat4 m, ZVec2 p);

#ifdef __cplusplus
}
#endif
#endif
