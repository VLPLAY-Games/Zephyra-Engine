#include "zephyra/assets.h"
#include "zephyra/renderer.h"
#include "zephyra/sprite2d.h"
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
typedef enum Mode { MODE_NONE, MODE_QUADS, MODE_LINES, MODE_TRIANGLES } Mode;

typedef struct EffectProgram {
    char path[256]; GLuint program;
    GLint vp,tex,time,params,region,normal,coverage;
} EffectProgram;

static struct {
    GLuint program, vao, vbo, ibo;
    GLint u_vp, u_tex, u_normal, u_coverage;
    ZTexture white;
    Vertex *verts;
    int count;
    Mode mode;
    GLuint bound_tex;
    ZMat4 vp;
    ZRenderStats stats;
    ZBlendMode blend;
    ZSpriteEffect effect;
    ZRect effect_region;
    GLuint effect_program, coverage_tex;
    EffectProgram *effect_binding;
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
    "in vec2 vUV; in vec4 vCol; uniform sampler2D uTex,uCoverage; uniform int uNormalPass; out vec4 oCol;\n"
    "void main(){ oCol = texture(uTex, vUV) * vCol; if(uNormalPass!=0)oCol=vec4(texture(uTex,vUV).rgb,texture(uCoverage,vUV).a*vCol.a); }\n";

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

bool z_image_info(const void *data, size_t size, int *w, int *h) {
    int channels;
    return data && size <= 0x7fffffff && stbi_info_from_memory(data,(int)size,w,h,&channels) != 0;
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
    path=z_asset_source(path);
    if(!path)return st;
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

/* Cooked mip levels use logical source paths, so the same loader works from
 * Library aliases, loose builds and archives. Missing chains retain GL-generated mips. */
static void upload_cooked_mips(const char *path, int width, int height) {
    path=z_asset_source(path);
    if(!path)return;
    int level=1;
    while(width>1||height>1){
        width=width>1?width/2:1;height=height>1?height/2:1;
        char mip[320];snprintf(mip,sizeof mip,"%s.mip%d.png",path,level);
        if(!z_file_exists(mip))break;
        int w,h;unsigned char *px=z_image_load_rgba(mip,&w,&h);
        if(!px)break;
        if(w!=width||h!=height){z_image_free(px);break;}
        glTexImage2D(GL_TEXTURE_2D,level,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,px);
        z_image_free(px);level++;
    }
}
static ZTexture load_with_import(const char *path) {
    int w, h;
    unsigned char *px = z_image_load_rgba(path, &w, &h);
    if (!px) { Z_ERROR("Texture '%s' cannot be loaded", path); return (ZTexture){0}; }
    ZTextureImport settings=z_texture_import_get(path);
    ZTexture t = z_texture_create_ex(px, w, h, settings);
    if(settings.mipmaps)upload_cooked_mips(path,w,h);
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
    R.u_normal=glGetUniformLocation(R.program,"uNormalPass");
    R.u_coverage=glGetUniformLocation(R.program,"uCoverage");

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
    z_sprite_effect_cache_clear();
    z_sprite2d_cache_clear();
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
    GLuint program=R.effect_program?R.effect_program:R.program;
    glUseProgram(program);
    glUniformMatrix4fv(R.effect_binding?R.effect_binding->vp:R.u_vp, 1, GL_FALSE, R.vp.m);
    glUniform1i(R.effect_binding?R.effect_binding->tex:R.u_tex, 0);
    if(R.effect_program){
        glUniform1f(R.effect_binding->time,R.effect.time);
        glUniform4fv(R.effect_binding->params,1,R.effect.params);
        const float region[4]={R.effect_region.x,R.effect_region.y,R.effect_region.w,R.effect_region.h};
        glUniform4fv(R.effect_binding->region,1,region);
    }
    glUniform1i(R.effect_binding?R.effect_binding->normal:R.u_normal,R.coverage_tex?1:0);
    glUniform1i(R.effect_binding?R.effect_binding->coverage:R.u_coverage,1);
    glActiveTexture(GL_TEXTURE0+1);glBindTexture(GL_TEXTURE_2D,R.coverage_tex);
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
        glDrawArrays(R.mode==MODE_LINES?GL_LINES:GL_TRIANGLES, 0, R.count);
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
    memset(&R.effect,0,sizeof R.effect);R.effect_program=0;R.effect_binding=NULL;R.coverage_tex=0;R.effect_region=(ZRect){0,0,1,1};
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
    int limit = mode == MODE_LINES ? MAX_LINES * 2 : MAX_QUADS * 4;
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

/* Fragment effects are state in the ordinary ordered batch, never reordered by shader. */
static EffectProgram effects[64];static int effect_count;
static const char *EFFECT_HEADER=
    "#version 330 core\n"
    "in vec2 vUV; in vec4 vCol; uniform sampler2D uTex; out vec4 oCol;\n"
    "uniform float uTime; uniform vec4 uParams; uniform vec4 uRegion; uniform int uNormalPass; uniform sampler2D uCoverage;\n"
    "vec4 z_sprite_sample(vec2 uv){ if(any(lessThan(uv,uRegion.xy))||any(greaterThan(uv,uRegion.xy+uRegion.zw)))return vec4(0);"
    "vec2 halfTexel=.5/vec2(textureSize(uTex,0)); vec2 p=clamp(uv,uRegion.xy+halfTexel,uRegion.xy+uRegion.zw-halfTexel); return (uNormalPass!=0?texture(uCoverage,p):texture(uTex,p))*vCol; }\n"
    "#line 1\n";
static GLuint effect_build(const char *path){
    size_t bytes=0;char *body=z_read_file(path,&bytes);if(!body)return 0;
    if(bytes>256*1024){z_free(body);return 0;}
    const char *tail="\nvoid main(){oCol=z_sprite_effect(z_sprite_sample(vUV),vUV,(vUV-uRegion.xy)/uRegion.zw,uTime,uParams); if(uNormalPass!=0)oCol.rgb=texture(uTex,vUV).rgb; }\n";
    size_t len=strlen(EFFECT_HEADER)+bytes+strlen(tail)+1;char *source=z_alloc(len);
    snprintf(source,len,"%s%s%s",EFFECT_HEADER,body,tail);z_free(body);
    GLuint fs=compile(GL_FRAGMENT_SHADER,source);z_free(source);GLint ok=0;glGetShaderiv(fs,GL_COMPILE_STATUS,&ok);
    if(!ok){glDeleteShader(fs);return 0;}GLuint vs=compile(GL_VERTEX_SHADER,VS),program=glCreateProgram();
    glAttachShader(program,vs);glAttachShader(program,fs);glLinkProgram(program);glDeleteShader(vs);glDeleteShader(fs);
    glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok){char log[1024];glGetProgramInfoLog(program,sizeof log,NULL,log);Z_ERROR("Sprite effect %s: %s",path,log);glDeleteProgram(program);return 0;}return program;
}
static EffectProgram *effect_entry(const char *path){
    if(!path||!path[0]||strlen(path)>=256)return NULL;
    for(int i=0;i<effect_count;i++)if(!strcmp(effects[i].path,path))return &effects[i];
    if(effect_count==64)return NULL;
    EffectProgram *e=&effects[effect_count++];snprintf(e->path,sizeof e->path,"%s",path);return e;
}
static void effect_locations(EffectProgram *e){
    if(!e||!e->program)return;
    e->vp=glGetUniformLocation(e->program,"uVP");e->tex=glGetUniformLocation(e->program,"uTex");
    e->time=glGetUniformLocation(e->program,"uTime");e->params=glGetUniformLocation(e->program,"uParams");
    e->region=glGetUniformLocation(e->program,"uRegion");e->normal=glGetUniformLocation(e->program,"uNormalPass");
    e->coverage=glGetUniformLocation(e->program,"uCoverage");
}
bool z_sprite_effect_reload(const char *path){
    EffectProgram *e=effect_entry(path);if(!e)return false;
    flush();GLuint program=effect_build(path);if(!program)return false;
    bool active=!strcmp(R.effect.shader,path);if(e->program)glDeleteProgram(e->program);e->program=program;effect_locations(e);if(active){R.effect_program=program;R.effect_binding=e;}return true;
}
void z_draw_set_sprite_effect(const ZSpriteEffect *effect,ZRect region){
    ZSpriteEffect next={0};if(effect)next=*effect;
    if(!next.shader[0]){next=(ZSpriteEffect){0};region=(ZRect){0,0,1,1};}
    if(!strcmp(next.shader,R.effect.shader)&&next.time==R.effect.time&&!memcmp(next.params,R.effect.params,sizeof next.params)&&!memcmp(&region,&R.effect_region,sizeof region))return;
    flush();R.effect=next;R.effect_region=region;R.effect_program=0;R.effect_binding=NULL;
    if(next.shader[0]){EffectProgram *e=NULL;for(int i=0;i<effect_count;i++)if(!strcmp(effects[i].path,next.shader))e=&effects[i];
        if(!e){e=effect_entry(next.shader);if(e){e->program=effect_build(next.shader);effect_locations(e);}}if(e&&e->program){R.effect_program=e->program;R.effect_binding=e;}}
}
void z_sprite_effect_cache_clear(void){
    flush();for(int i=0;i<effect_count;i++)if(effects[i].program)glDeleteProgram(effects[i].program);
    memset(effects,0,sizeof effects);effect_count=0;memset(&R.effect,0,sizeof R.effect);R.effect_program=0;R.effect_binding=NULL;
}
bool z_draw_sprite_mesh(const ZTexture *tex,ZMat4 model,const ZVec2 *positions,const ZVec2 *uv,int vc,const uint16_t *indices,int ic,ZColor c){
    if(!positions||!uv||!indices||vc<=0||vc>65536||ic<0||ic%3)return false;
    for(int i=0;i<vc;i++)if(!isfinite(positions[i].x)||!isfinite(positions[i].y)||!isfinite(uv[i].x)||!isfinite(uv[i].y))return false;
    for(int i=0;i<ic;i++)if(indices[i]>=vc)return false;
    for(int i=0;i<ic;i+=3){Vertex *v=reserve(MODE_TRIANGLES,tex?tex->id:R.white.id,3);
        for(int j=0;j<3;j++){int k=indices[i+j];ZVec2 p=z_mat4_point(model,positions[k]);v[j]=(Vertex){p.x,p.y,uv[k].x,uv[k].y,c.r,c.g,c.b,c.a};}R.stats.triangles++;}
    return true;
}

void z_draw_set_sprite_normal_source(const ZTexture *albedo){GLuint id=albedo?albedo->id:0;if(id==R.coverage_tex)return;flush();R.coverage_tex=id;}
