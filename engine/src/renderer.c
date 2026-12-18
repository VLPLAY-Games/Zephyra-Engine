#include "zephyra/renderer.h"
#include "zephyra/gl.h"

#include <stdio.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_HDR
#define STBI_ONLY_TGA
#include "stb_image.h"

#define MAX_QUADS 8192
#define MAX_LINES 16384

typedef struct Vertex { float x, y, u, v, r, g, b, a; } Vertex;
typedef enum Mode { MODE_NONE, MODE_QUADS, MODE_LINES } Mode;

static struct {
    GLuint program, vao, vbo, ibo;
    GLint u_vp, u_tex;
    ZTexture white;
    Vertex *verts;
    int count;
    Mode mode;
    GLuint bound_tex;
    ZMat4 vp;
    ZRenderStats stats;
    ZBlendMode blend;
    ZRect view;
    bool in_frame;
    bool ready;
} R;

static const char *VS =
    "#version 330 core\n"
    "layout(location=0) in vec2 aPos; layout(location=1) in vec2 aUV; layout(location=2) in vec4 aCol;\n"
    "uniform mat4 uVP; out vec2 vUV; out vec4 vCol;\n"
    "void main(){ vUV=aUV; vCol=aCol; gl_Position=uVP*vec4(aPos,0.0,1.0); }\n";
static const char *FS =
    "#version 330 core\n"
    "in vec2 vUV; in vec4 vCol; uniform sampler2D uTex; out vec4 oCol;\n"
    "void main(){ oCol = texture(uTex, vUV) * vCol; }\n";

static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        Z_ERROR("Shader compile error: %s", log);
    }
    return s;
}

/* ------------------------------------------------------------------ textures */

unsigned char *z_image_load_rgba(const char *path, int *w, int *h) {
    int n;
    size_t size;
    char *data = z_read_file(path, &size);
    if (!data) return NULL;
    unsigned char *px = stbi_load_from_memory((const unsigned char *)data, (int)size, w, h, &n, 4);
    z_free(data);
    return px;
}

unsigned char *z_image_decode_rgba(const void *data, size_t size, int *w, int *h) {
    int n;
    return stbi_load_from_memory((const unsigned char *)data, (int)size, w, h, &n, 4);
}

void z_image_free(unsigned char *pixels) { stbi_image_free(pixels); }

ZTexture z_texture_create(const void *rgba, int w, int h, bool filter) {
    ZTexture t = {0, w, h};
    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

ZTexture z_texture_create_ex(const void *rgba, int w, int h, ZTextureImport st) {
    ZTexture t = z_texture_create(rgba, w, h, st.linear);
    glBindTexture(GL_TEXTURE_2D, t.id);
    if (st.mipmaps) {
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, st.linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST);
    }
    if (st.repeat) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    return t;
}

ZTextureImport z_texture_import_get(const char *path) {
    ZTextureImport st = {false, false, false};
    char side[300];
    snprintf(side, sizeof side, "%s.zimport", path);
    char *txt = z_read_file(side, NULL);
    if (!txt) return st;
    char *save = NULL;
    for (char *line = strtok_r(txt, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        char key[32], val[32];
        if (sscanf(line, "%31s %31s", key, val) != 2) continue;
        bool on = strcmp(val, "1") == 0 || strcmp(val, "linear") == 0 || strcmp(val, "repeat") == 0 || strcmp(val, "on") == 0;
        if (strcmp(key, "filter") == 0) st.linear = on;
        else if (strcmp(key, "wrap") == 0) st.repeat = on;
        else if (strcmp(key, "mipmaps") == 0) st.mipmaps = on;
    }
    z_free(txt);
    return st;
}

bool z_texture_import_save(const char *path, const ZTextureImport *st) {
    char side[300], buf[96];
    snprintf(side, sizeof side, "%s.zimport", path);
    if (!st->linear && !st->repeat && !st->mipmaps) { remove(side); return true; }   /* defaults need no file */
    int n = snprintf(buf, sizeof buf, "filter %s\nwrap %s\nmipmaps %d\n", st->linear ? "linear" : "nearest", st->repeat ? "repeat" : "clamp", st->mipmaps);
    return z_write_file(side, buf, (size_t)n);
}

ZTexture z_texture_load(const char *path, bool filter) {
    int w, h;
    unsigned char *px = z_image_load_rgba(path, &w, &h);
    if (!px) { Z_ERROR("Texture '%s' cannot be loaded", path); return (ZTexture){0}; }
    ZTexture t = z_texture_create(px, w, h, filter);
    stbi_image_free(px);
    return t;
}

void z_texture_destroy(ZTexture *t) {
    if (t->id) glDeleteTextures(1, &t->id);
    *t = (ZTexture){0};
}

static ZTexture load_with_import(const char *path) {
    int w, h;
    unsigned char *px = z_image_load_rgba(path, &w, &h);
    if (!px) { Z_ERROR("Texture '%s' cannot be loaded", path); return (ZTexture){0}; }
    ZTexture t = z_texture_create_ex(px, w, h, z_texture_import_get(path));
    stbi_image_free(px);
    return t;
}

typedef struct CacheEntry { char path[256]; ZTexture tex; bool failed; } CacheEntry;
static CacheEntry **g_cache;
static int g_cache_count, g_cache_cap;

static CacheEntry *cache_find(const char *path) {
    for (int i = 0; i < g_cache_count; i++)
        if (strcmp(g_cache[i]->path, path) == 0) return g_cache[i];
    return NULL;
}

const ZTexture *z_texture_cache_get(const char *path) {
    if (!path || !path[0]) return NULL;
    CacheEntry *e = cache_find(path);
    if (!e) {
        if (g_cache_count == g_cache_cap) {
            g_cache_cap = g_cache_cap ? g_cache_cap * 2 : 64;
            g_cache = z_realloc(g_cache, (size_t)g_cache_cap * sizeof *g_cache);
        }
        e = z_alloc(sizeof *e);
        snprintf(e->path, sizeof e->path, "%s", path);
        e->tex = load_with_import(path);
        e->failed = e->tex.id == 0;
        g_cache[g_cache_count++] = e;
    }
    return e->failed ? NULL : &e->tex;
}

void z_texture_cache_invalidate(const char *path) {
    CacheEntry *e = cache_find(path);
    if (!e) return;
    z_texture_destroy(&e->tex);
    e->tex = load_with_import(path);
    e->failed = e->tex.id == 0;
}

void z_texture_cache_clear(void) {
    for (int i = 0; i < g_cache_count; i++) { z_texture_destroy(&g_cache[i]->tex); z_free(g_cache[i]); }
    z_free(g_cache);
    g_cache = NULL; g_cache_count = g_cache_cap = 0;
}

/* ------------------------------------------------------------ render targets */

bool z_rt_create(ZRenderTarget *rt, int w, int h) {
    bool want_depth = rt->has_depth;
    memset(rt, 0, sizeof *rt);
    rt->has_depth = want_depth;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    rt->color = z_texture_create(NULL, w, h, true);
    glGenFramebuffers(1, &rt->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, rt->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt->color.id, 0);
    if (want_depth) {
        glGenTextures(1, &rt->depth);
        glBindTexture(GL_TEXTURE_2D, rt->depth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, rt->depth, 0);
    }
    bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!ok) Z_ERROR("Framebuffer incomplete");
    return ok;
}

void z_rt_destroy(ZRenderTarget *rt) {
    if (rt->fbo) glDeleteFramebuffers(1, &rt->fbo);
    if (rt->depth) glDeleteTextures(1, &rt->depth);
    z_texture_destroy(&rt->color);
    rt->fbo = 0;
    rt->depth = 0;
}

void z_rt_set_depth(ZRenderTarget *rt, bool on) {
    if (rt->has_depth == on) return;
    int w = rt->color.width, h = rt->color.height;
    bool live = rt->fbo != 0;
    if (live) z_rt_destroy(rt);
    rt->has_depth = on;
    if (live) z_rt_create(rt, w, h);
}

void z_rt_resize(ZRenderTarget *rt, int w, int h) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (rt->fbo && rt->color.width == w && rt->color.height == h) return;
    bool dp = rt->has_depth;
    z_rt_destroy(rt);
    rt->has_depth = dp;
    z_rt_create(rt, w, h);
}

void z_rt_bind(const ZRenderTarget *rt, int fw, int fh) {
    glBindFramebuffer(GL_FRAMEBUFFER, rt ? rt->fbo : 0);
    glViewport(0, 0, rt ? rt->color.width : fw, rt ? rt->color.height : fh);
}

/* ------------------------------------------------------------------ renderer */

bool z_renderer_init(void) {
    GLuint vs = compile(GL_VERTEX_SHADER, VS), fs = compile(GL_FRAGMENT_SHADER, FS);
    R.program = glCreateProgram();
    glAttachShader(R.program, vs);
    glAttachShader(R.program, fs);
    glLinkProgram(R.program);
    GLint ok = 0;
    glGetProgramiv(R.program, GL_LINK_STATUS, &ok);
    if (!ok) { char log[1024]; glGetProgramInfoLog(R.program, sizeof log, NULL, log); Z_ERROR("Shader link error: %s", log); return false; }
    glDeleteShader(vs);
    glDeleteShader(fs);
    R.u_vp = glGetUniformLocation(R.program, "uVP");
    R.u_tex = glGetUniformLocation(R.program, "uTex");

    R.verts = z_alloc(sizeof(Vertex) * MAX_QUADS * 4);
    static unsigned short idx[MAX_QUADS * 6];
    for (int i = 0; i < MAX_QUADS; i++) {
        unsigned short b = (unsigned short)(i * 4), *p = idx + i * 6;
        p[0] = b; p[1] = b + 1; p[2] = b + 2; p[3] = b + 2; p[4] = b + 3; p[5] = b;
    }
    glGenVertexArrays(1, &R.vao);
    glGenBuffers(1, &R.vbo);
    glGenBuffers(1, &R.ibo);
    glBindVertexArray(R.vao);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(Vertex) * MAX_QUADS * 4), NULL, GL_STREAM_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, R.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void *)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void *)(4 * sizeof(float)));
    glBindVertexArray(0);

    const unsigned char white[4] = {255, 255, 255, 255};
    R.white = z_texture_create(white, 1, 1, false);
    R.ready = true;
    return true;
}

void z_renderer_shutdown(void) {
    if (!R.ready) return;
    z_texture_cache_clear();
    z_texture_destroy(&R.white);
    glDeleteBuffers(1, &R.vbo);
    glDeleteBuffers(1, &R.ibo);
    glDeleteVertexArrays(1, &R.vao);
    glDeleteProgram(R.program);
    z_free(R.verts);
    memset(&R, 0, sizeof R);
}

void z_renderer_clear(ZColor c) {
    glClearColor(c.r, c.g, c.b, c.a);
    glClear(GL_COLOR_BUFFER_BIT);
}

static void flush(void) {
    if (!R.count) return;
    glUseProgram(R.program);
    glUniformMatrix4fv(R.u_vp, 1, GL_FALSE, R.vp.m);
    glUniform1i(R.u_tex, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, R.bound_tex);
    switch (R.blend) {
    case Z_BLEND_ADDITIVE: glBlendFunc(GL_SRC_ALPHA, GL_ONE); break;
    case Z_BLEND_MULTIPLY: glBlendFunc(GL_DST_COLOR, GL_ZERO); break;
    case Z_BLEND_SHADOW: glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA); break;
    case Z_BLEND_ADD: glBlendFunc(GL_ONE, GL_ONE); break;
    default: glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
    }
    glBindVertexArray(R.vao);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(sizeof(Vertex) * (size_t)R.count), R.verts);
    if (R.mode == MODE_QUADS) {
        glDrawElements(GL_TRIANGLES, R.count / 4 * 6, GL_UNSIGNED_SHORT, (void *)0);
    } else {
        glDrawArrays(GL_LINES, 0, R.count);
    }
    R.stats.draw_calls++;
    R.count = 0;
}

void z_draw_set_scissor(bool enable, int x, int y, int w, int h) {
    flush();
    if (!enable) { glDisable(GL_SCISSOR_TEST); return; }
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, w < 0 ? 0 : w, h < 0 ? 0 : h);
}

void z_draw_set_blend(ZBlendMode m) {
    if (m == R.blend) return;
    flush();
    R.blend = m;
}

bool z_renderer_view_bounds(ZRect *out) {
    if (!R.in_frame) return false;
    *out = R.view;
    return true;
}

void z_renderer_begin(ZMat4 vp) {
    R.blend = Z_BLEND_ALPHA;
    R.vp = vp;
    {   /* AABB of the NDC square in world space */
        ZMat4 inv = z_mat4_inverse_affine(vp);
        float minx = 1e30f, miny = 1e30f, maxx = -1e30f, maxy = -1e30f;
        for (int i = 0; i < 4; i++) {
            ZVec2 p = z_mat4_point(inv, z_v2((i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f));
            if (p.x < minx) minx = p.x;
            if (p.y < miny) miny = p.y;
            if (p.x > maxx) maxx = p.x;
            if (p.y > maxy) maxy = p.y;
        }
        R.view = (ZRect){minx, miny, maxx - minx, maxy - miny};
        R.in_frame = true;
    }
    R.count = 0;
    R.mode = MODE_NONE;
    R.bound_tex = R.white.id;
    memset(&R.stats, 0, sizeof R.stats);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
}

void z_renderer_end(void) {
    flush();
    glDisable(GL_SCISSOR_TEST);
    R.in_frame = false;
    R.mode = MODE_NONE;
    glBindVertexArray(0);
    glUseProgram(0);
}

ZRenderStats z_renderer_stats(void) { return R.stats; }

static Vertex *reserve(Mode mode, GLuint tex, int n) {
    int limit = mode == MODE_QUADS ? MAX_QUADS * 4 : MAX_LINES * 2;
    if (mode != R.mode || tex != R.bound_tex || R.count + n > limit) {
        flush();
        R.mode = mode;
        R.bound_tex = tex;
    }
    Vertex *v = R.verts + R.count;
    R.count += n;
    return v;
}

void z_draw_sprite(const ZTexture *tex, ZMat4 model, ZVec2 size, ZColor c, ZRect uv, bool fx, bool fy) {
    Vertex *v = reserve(MODE_QUADS, tex ? tex->id : R.white.id, 4);
    float hx = size.x * 0.5f, hy = size.y * 0.5f;
    static const float cx[4] = {-1, 1, 1, -1}, cy[4] = {-1, -1, 1, 1};
    static const float su[4] = {0, 1, 1, 0}, sv[4] = {0, 0, 1, 1};
    for (int i = 0; i < 4; i++) {
        ZVec2 p = z_mat4_point(model, z_v2(cx[i] * hx, cy[i] * hy));
        float u = fx ? 1 - su[i] : su[i], t = fy ? 1 - sv[i] : sv[i];
        /* image row 0 is the top, world +Y is up, so flip V by default */
        v[i] = (Vertex){p.x, p.y, uv.x + u * uv.w, uv.y + (1 - t) * uv.h, c.r, c.g, c.b, c.a};
    }
    R.stats.quads++;
}

void z_draw_quad_points(const ZTexture *tex, const ZVec2 p[4], ZColor c) {
    Vertex *v = reserve(MODE_QUADS, tex ? tex->id : R.white.id, 4);
    static const float u[4] = {0, 1, 1, 0}, t[4] = {0, 0, 1, 1};
    for (int i = 0; i < 4; i++) v[i] = (Vertex){p[i].x, p[i].y, u[i], t[i], c.r, c.g, c.b, c.a};
    R.stats.quads++;
}

void z_draw_line(ZVec2 a, ZVec2 b, ZColor c) {
    Vertex *v = reserve(MODE_LINES, R.white.id, 2);
    v[0] = (Vertex){a.x, a.y, 0.5f, 0.5f, c.r, c.g, c.b, c.a};
    v[1] = (Vertex){b.x, b.y, 0.5f, 0.5f, c.r, c.g, c.b, c.a};
    R.stats.lines++;
}

void z_draw_rect_outline(ZMat4 m, ZVec2 size, ZColor c) {
    float hx = size.x * 0.5f, hy = size.y * 0.5f;
    ZVec2 p[4] = {z_mat4_point(m, z_v2(-hx, -hy)), z_mat4_point(m, z_v2(hx, -hy)),
                  z_mat4_point(m, z_v2(hx, hy)), z_mat4_point(m, z_v2(-hx, hy))};
    for (int i = 0; i < 4; i++) z_draw_line(p[i], p[(i + 1) % 4], c);
}

void z_draw_circle_outline(ZVec2 c, float r, ZColor col, int seg) {
    if (seg < 8) seg = 8;
    ZVec2 prev = z_v2(c.x + r, c.y);
    for (int i = 1; i <= seg; i++) {
        float a = (float)i / (float)seg * 2.0f * Z_PI;
        ZVec2 p = z_v2(c.x + cosf(a) * r, c.y + sinf(a) * r);
        z_draw_line(prev, p, col);
        prev = p;
    }
}

float *z_image_load_rgbf(const char *path, int *w, int *h) { int channels; return stbi_loadf(path, w, h, &channels, 3); }
