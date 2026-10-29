#include "zephyra/core.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static ZLogCallback g_log_cb;
static void *g_log_user;

void z_log_set_callback(ZLogCallback cb, void *user) {
    g_log_cb = cb;
    g_log_user = user;
}

void z_log(ZLogLevel level, const char *fmt, ...) {
    static const char *names[] = {"TRACE", "INFO", "WARN", "ERROR"};
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    fprintf(level >= Z_LOG_WARN ? stderr : stdout, "[%s] %s\n", names[level], msg);
    if (g_log_cb) g_log_cb(level, msg, g_log_user);
}

void *z_alloc(size_t size) {
    void *p = calloc(1, size ? size : 1);
    if (!p) { fprintf(stderr, "Out of memory (%zu bytes)\n", size); abort(); }
    return p;
}

void *z_realloc(void *p, size_t size) {
    p = realloc(p, size ? size : 1);
    if (!p) { fprintf(stderr, "Out of memory (%zu bytes)\n", size); abort(); }
    return p;
}

void z_free(void *p) { free(p); }

char *z_read_file(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = z_alloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = 0;
    if (out_size) *out_size = got;
    return buf;
}

bool z_write_file(const char *path, const void *data, size_t size) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    size_t put = fwrite(data, 1, size, f);
    fclose(f);
    return put == size;
}

bool z_file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

double z_time_now(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq;
    LARGE_INTEGER t;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

void z_sleep_ms(int ms) {
    if (ms <= 0) return;
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
#endif
}

/* --------------------------------------------------------------------- math */

ZMat4 z_mat4_identity(void) {
    ZMat4 r = {{0}};
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

ZMat4 z_mat4_mul(ZMat4 a, ZMat4 b) {
    ZMat4 r;
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    return r;
}

ZMat4 z_mat4_ortho(float l, float r, float b, float t, float n, float f) {
    ZMat4 m = z_mat4_identity();
    m.m[0] = 2.0f / (r - l);
    m.m[5] = 2.0f / (t - b);
    m.m[10] = -2.0f / (f - n);
    m.m[12] = -(r + l) / (r - l);
    m.m[13] = -(t + b) / (t - b);
    m.m[14] = -(f + n) / (f - n);
    return m;
}

ZMat4 z_mat4_trs(ZVec2 pos, float rot, ZVec2 scale) {
    float c = cosf(rot), s = sinf(rot);
    ZMat4 m = z_mat4_identity();
    m.m[0] = c * scale.x;  m.m[1] = s * scale.x;
    m.m[4] = -s * scale.y; m.m[5] = c * scale.y;
    m.m[12] = pos.x;       m.m[13] = pos.y;
    return m;
}

ZMat4 z_mat4_inverse_affine(ZMat4 m) {
    float a = m.m[0], b = m.m[4], c = m.m[1], d = m.m[5];
    float det = a * d - b * c;
    float id = det != 0.0f ? 1.0f / det : 0.0f;
    ZMat4 r = z_mat4_identity();
    r.m[0] = d * id;  r.m[4] = -b * id;
    r.m[1] = -c * id; r.m[5] = a * id;
    r.m[12] = -(r.m[0] * m.m[12] + r.m[4] * m.m[13]);
    r.m[13] = -(r.m[1] * m.m[12] + r.m[5] * m.m[13]);
    return r;
}

ZVec2 z_mat4_point(ZMat4 m, ZVec2 p) {
    return (ZVec2){m.m[0] * p.x + m.m[4] * p.y + m.m[12], m.m[1] * p.x + m.m[5] * p.y + m.m[13]};
}
