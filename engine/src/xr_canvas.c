#include "zephyra/xr_rig.h"
#include "zephyra/renderer.h"
#include "zephyra/gl.h"
#include <stdio.h>
/* Names absent from the deliberately small engine GL enum list. */
enum {
    CURRENT_PROGRAM = 0x8B8D,
    VERTEX_ARRAY = 0x85B5,
    ARRAY_BINDING = 0x8894,
    ACTIVE_TEXTURE = 0x84E0,
    TEXTURE_BINDING = 0x8069,
    SCISSOR_BOX = 0x0C10,
    DEPTH_WRITEMASK = 0x0B72,
    DEPTH_FUNCTION = 0x0B74,
    COLOR_WRITEMASK = 0x0C23,
    CLEAR_COLOR = 0x0C22,
    BLEND_SRC_RGB = 0x80C9,
    BLEND_DST_RGB = 0x80C8,
    BLEND_SRC_ALPHA = 0x80CB,
    BLEND_DST_ALPHA = 0x80CA,
    STENCIL_TEST = 0x0B90
};
typedef struct State {
    GLint program, vao, array, active, texture, draw, read, viewport[4], scissor[4], depthmask, depthfunc, color[4],
        blend[4];
    GLfloat clear[4];
    bool depth, cull, scissor_on, blend_on, stencil;
} State;
struct ZXrCanvasRenderer {
    ZRenderTarget target;
    GLuint program, vao;
};
static void save(State *s) {
    glGetIntegerv(CURRENT_PROGRAM, &s->program);
    glGetIntegerv(VERTEX_ARRAY, &s->vao);
    glGetIntegerv(ARRAY_BINDING, &s->array);
    glGetIntegerv(ACTIVE_TEXTURE, &s->active);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(TEXTURE_BINDING, &s->texture);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &s->draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &s->read);
    glGetIntegerv(GL_VIEWPORT, s->viewport);
    glGetIntegerv(SCISSOR_BOX, s->scissor);
    glGetIntegerv(DEPTH_WRITEMASK, &s->depthmask);
    glGetIntegerv(DEPTH_FUNCTION, &s->depthfunc);
    glGetIntegerv(COLOR_WRITEMASK, s->color);
    glGetFloatv(CLEAR_COLOR, s->clear);
    glGetIntegerv(BLEND_SRC_RGB, &s->blend[0]);
    glGetIntegerv(BLEND_DST_RGB, &s->blend[1]);
    glGetIntegerv(BLEND_SRC_ALPHA, &s->blend[2]);
    glGetIntegerv(BLEND_DST_ALPHA, &s->blend[3]);
    s->depth = glIsEnabled(GL_DEPTH_TEST);
    s->cull = glIsEnabled(GL_CULL_FACE);
    s->scissor_on = glIsEnabled(GL_SCISSOR_TEST);
    s->blend_on = glIsEnabled(GL_BLEND);
    s->stencil = glIsEnabled(STENCIL_TEST);
}
static void enable(GLenum flag, bool on) {
    if (on)
        glEnable(flag);
    else
        glDisable(flag);
}
static void restore(const State *s) {
    glUseProgram(s->program);
    glBindVertexArray(s->vao);
    glBindBuffer(GL_ARRAY_BUFFER, s->array);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s->texture);
    glActiveTexture(s->active);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s->draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, s->read);
    glViewport(s->viewport[0], s->viewport[1], s->viewport[2], s->viewport[3]);
    glScissor(s->scissor[0], s->scissor[1], s->scissor[2], s->scissor[3]);
    glDepthMask(s->depthmask);
    glDepthFunc(s->depthfunc);
    glColorMask(s->color[0], s->color[1], s->color[2], s->color[3]);
    glClearColor(s->clear[0], s->clear[1], s->clear[2], s->clear[3]);
    glBlendFuncSeparate(s->blend[0], s->blend[1], s->blend[2], s->blend[3]);
    enable(GL_DEPTH_TEST, s->depth);
    enable(GL_CULL_FACE, s->cull);
    enable(GL_SCISSOR_TEST, s->scissor_on);
    enable(GL_BLEND, s->blend_on);
    enable(STENCIL_TEST, s->stencil);
}
static bool valid(const ZXrCanvas *c) {
    if (!c || c->width < 1 || c->height < 1 || c->width > 4096 || c->height > 4096 || !isfinite(c->meters_per_pixel) ||
        c->meters_per_pixel <= 0)
        return false;
    float values[] = {c->origin.x, c->origin.y, c->origin.z, c->right.x, c->right.y,
                      c->right.z,  c->down.x,   c->down.y,   c->down.z};
    for (unsigned i = 0; i < Z_ARRAY_LEN(values); i++)
        if (!isfinite(values[i]))
            return false;
    return fabsf(z_v3_len(c->right) - 1) < .001f && fabsf(z_v3_len(c->down) - 1) < .001f &&
           fabsf(z_v3_dot(c->right, c->down)) < .001f;
}
static GLuint shader(GLenum type, const char *source, char *error, size_t capacity) {
    GLuint shader = glCreateShader(type);
    if (!shader)
        return 0;
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    GLint status = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (!status) {
        if (error && capacity) {
            char log[512];
            glGetShaderInfoLog(shader, sizeof log, NULL, log);
            snprintf(error, capacity, "XR Canvas shader: %s", log);
        }
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}
ZXrCanvasRenderer *z_xr_canvas_create(char *error, size_t capacity) {
    if (error && capacity)
        *error = 0;
    if (!glCreateShader) {
        if (error && capacity)
            snprintf(error, capacity, "XR Canvas needs a current initialized GL context");
        return NULL;
    }
    static const char *vs =
        "#version 330 core\nuniform mat4 vp;uniform vec3 origin,right,down;out vec2 uv;\n"
        "void main(){vec2 p[6]=vec2[6](vec2(0,0),vec2(0,1),vec2(1,0),vec2(1,0),vec2(0,1),vec2(1,1));"
        "vec2 q=p[gl_VertexID];uv=vec2(q.x,1-q.y);gl_Position=vp*vec4(origin+right*q.x+down*q.y,1);}";
    static const char *fs =
        "#version 330 core\nin vec2 uv;uniform sampler2D canvas;out vec4 color;void main(){color=texture(canvas,uv);}";
    GLuint vertex = shader(GL_VERTEX_SHADER, vs, error, capacity);
    if (!vertex)
        return NULL;
    GLuint fragment = shader(GL_FRAGMENT_SHADER, fs, error, capacity);
    if (!fragment) {
        glDeleteShader(vertex);
        return NULL;
    }
    ZXrCanvasRenderer *r = calloc(1, sizeof *r);
    if (!r) {
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        return NULL;
    }
    r->program = glCreateProgram();
    glAttachShader(r->program, vertex);
    glAttachShader(r->program, fragment);
    glLinkProgram(r->program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint linked = 0;
    glGetProgramiv(r->program, GL_LINK_STATUS, &linked);
    if (!linked) {
        if (error && capacity) {
            char log[512];
            glGetProgramInfoLog(r->program, sizeof log, NULL, log);
            snprintf(error, capacity, "XR Canvas program: %s", log);
        }
        z_xr_canvas_destroy(r);
        return NULL;
    }
    glGenVertexArrays(1, &r->vao);
    if (!r->vao) {
        z_xr_canvas_destroy(r);
        return NULL;
    }
    return r;
}
void z_xr_canvas_destroy(ZXrCanvasRenderer *r) {
    if (!r)
        return;
    z_rt_destroy(&r->target);
    if (r->program)
        glDeleteProgram(r->program);
    if (r->vao)
        glDeleteVertexArrays(1, &r->vao);
    free(r);
}
bool z_xr_canvas_update(ZXrCanvasRenderer *r, const ZXrCanvas *c, const ZScene *scene) {
    ZRect bounds;
    if (!r || !scene || !valid(c) || z_renderer_view_bounds(&bounds))
        return false;
    State state;
    save(&state);
    if (r->target.color.width != c->width || r->target.color.height != c->height) {
        ZRenderTarget target = {0};
        if (!z_rt_create(&target, c->width, c->height)) {
            restore(&state);
            return false;
        }
        z_rt_destroy(&r->target);
        r->target = target;
    }
    z_rt_bind(&r->target, 0, 0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(STENCIL_TEST);
    glColorMask(1, 1, 1, 1);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    z_ui_render(scene, c->width, c->height);
    restore(&state);
    return true;
}
bool z_xr_canvas_draw(ZXrCanvasRenderer *r, const ZXrCanvas *c, ZMat4 vp) {
    ZRect bounds;
    if (!r || !valid(c) || !r->target.color.id || r->target.color.width != c->width ||
        r->target.color.height != c->height || z_renderer_view_bounds(&bounds))
        return false;
    for (unsigned i = 0; i < 16; i++)
        if (!isfinite(vp.m[i]))
            return false;
    State state;
    save(&state);
    glUseProgram(r->program);
    glBindVertexArray(r->vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, r->target.color.id);
    glUniform1i(glGetUniformLocation(r->program, "canvas"), 0);
    glUniformMatrix4fv(glGetUniformLocation(r->program, "vp"), 1, GL_FALSE, vp.m);
    glUniform3f(glGetUniformLocation(r->program, "origin"), c->origin.x, c->origin.y, c->origin.z);
    float w = c->width * c->meters_per_pixel, h = c->height * c->meters_per_pixel;
    glUniform3f(glGetUniformLocation(r->program, "right"), c->right.x * w, c->right.y * w, c->right.z * w);
    glUniform3f(glGetUniformLocation(r->program, "down"), c->down.x * h, c->down.y * h, c->down.z * h);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(STENCIL_TEST);
    glColorMask(1, 1, 1, 1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    restore(&state);
    return true;
}

/* Bridge keeps native GL declarations out of the backend loader TU. */
void z_xr_gl_version(int *major, int *minor) {
    glGetIntegerv(0x821B, major);
    glGetIntegerv(0x821C, minor);
}
