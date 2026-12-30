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
typedef struct ZLogRecord {
    ZLogLevel level;
    uint64_t sequence;
    double time;
    const char *origin, *subsystem, *context, *message;
} ZLogRecord;
typedef void (*ZLogRecordCallback)(const ZLogRecord *record, void *user);
/* Configure callbacks before starting workers; records are valid during callback only. */
void z_log_set_record_callback(ZLogRecordCallback cb, void *user);
ZLogLevel z_log_effective_level(ZLogLevel level,const char *message);
void z_log_at(ZLogLevel level, const char *origin, const char *subsystem, const char *context, const char *fmt, ...);

#ifndef Z_LOG_ORIGIN
#define Z_LOG_ORIGIN "engine"
#endif
#define Z_TRACE(...) z_log_at(Z_LOG_TRACE, Z_LOG_ORIGIN, __FILE__, "", __VA_ARGS__)
#define Z_INFO(...)  z_log_at(Z_LOG_INFO, Z_LOG_ORIGIN, __FILE__, "", __VA_ARGS__)
#define Z_WARN(...)  z_log_at(Z_LOG_WARN, Z_LOG_ORIGIN, __FILE__, "", __VA_ARGS__)
#define Z_ERROR(...) z_log_at(Z_LOG_ERROR, Z_LOG_ORIGIN, __FILE__, "", __VA_ARGS__)

/* ------------------------------------------------------------------- memory */

void *z_alloc(size_t size);               /* zero-initialised, aborts on OOM */
void *z_realloc(void *p, size_t size);
void  z_free(void *p);

/* Reads a whole file. Returned buffer is NUL terminated; free with z_free. */
char *z_read_file(const char *path, size_t *out_size);
bool  z_write_file(const char *path, const void *data, size_t size);
/* Atomically replaces a filesystem file with a sibling temporary file. */
bool  z_replace_file(const char *temporary, const char *destination);
bool  z_file_exists(const char *path);

/* Asset archives (.zpak). Once mounted, z_read_file / z_file_exists look into the archives before the disk, so a
 * shipped game can keep every asset in one file. Names are paths such as "Assets/Sprites/hero.png". */
bool z_pak_mount(const char *pak_path);
void z_pak_unmount_all(void); /* close all decoder/scene stream readers first */
int  z_pak_mounted_count(void);

typedef struct ZPakWriter ZPakWriter;
/* Reversible packaging obfuscation only. Zero selects the original v1 format. */
ZPakWriter *z_pak_begin_masked(const char *path, uint32_t seed);
ZPakWriter *z_pak_begin(const char *out_path);                                   /* NULL if the file cannot be created */
bool z_pak_add(ZPakWriter *w, const char *name, const void *data, size_t size);
bool z_pak_end(ZPakWriter *w);                                                   /* writes the index and closes */
void z_pak_abort(ZPakWriter *w); /* discard an incomplete writer and its private temporary data */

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

/* ---- 3D ---- (right-handed, Y up, cameras and lights look down -Z) */
typedef struct ZVec3 { float x, y, z; } ZVec3;
static inline ZVec3 z_v3(float x, float y, float z) { return (ZVec3){x, y, z}; }
static inline ZVec3 z_v3_add(ZVec3 a, ZVec3 b) { return (ZVec3){a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline ZVec3 z_v3_sub(ZVec3 a, ZVec3 b) { return (ZVec3){a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline ZVec3 z_v3_mul(ZVec3 a, float s) { return (ZVec3){a.x * s, a.y * s, a.z * s}; }
static inline float z_v3_dot(ZVec3 a, ZVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline ZVec3 z_v3_cross(ZVec3 a, ZVec3 b) { return (ZVec3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static inline float z_v3_len(ZVec3 a) { return sqrtf(z_v3_dot(a, a)); }
static inline ZVec3 z_v3_norm(ZVec3 a) { float l = z_v3_len(a); return l > 1e-12f ? z_v3_mul(a, 1.0f / l) : (ZVec3){0, 0, 0}; }

ZMat4 z_mat4_trs3(ZVec3 pos, ZVec3 euler_deg, ZVec3 scale);   /* T * Rz * Ry * Rx * S */
ZMat4 z_mat4_perspective(float fov_y_rad, float aspect, float near_z, float far_z);
ZMat4 z_mat4_look_at(ZVec3 eye, ZVec3 target, ZVec3 up);
ZMat4 z_mat4_inverse(ZMat4 m);                                /* general 4x4 (identity when singular) */
ZVec3 z_mat4_point3(ZMat4 m, ZVec3 p);
ZVec3 z_mat4_dir3(ZMat4 m, ZVec3 d);                          /* rotation + scale only */
void  z_mat4_decompose(ZMat4 m, ZVec3 *pos, ZVec3 *euler_deg, ZVec3 *scale);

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
