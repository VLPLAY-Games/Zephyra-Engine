#include "zephyra/xr_render.h"
#include "zephyra/gl.h"
struct ZXrStereo {
    GLuint fbo[2], depth[2], queries[4], fade_program, fade_vao;
    unsigned width[2], height[2];
    uint64_t history[2];
    bool pending[2], was_valid;
    unsigned query_slot;
    int64_t previous_time;
    ZXrTiming timing;
};
static uint64_t next_history = 0x5852000000000000ULL;
static GLuint fade_program(void) {
    const char *sources[] = {
        "#version 330 core\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2-1,0,1);}",
        "#version 330 core\nuniform float opacity;out vec4 color;void main(){color=vec4(0,0,0,opacity);}"};
    GLuint program = glCreateProgram();
    for (unsigned i = 0; i < 2; i++) {
        GLuint shader = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        glShaderSource(shader, 1, &sources[i], NULL);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            glDeleteShader(shader);
            glDeleteProgram(program);
            return 0;
        }
        glAttachShader(program, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(program);
        return 0;
    }
    return program;
}
static void draw_fade(ZXrStereo *s, const ZXrRig *rig) {
    if (rig->fade <= 0 || rig->comfort.fade_seconds <= 0)
        return;
    GLint mask = 1;
    glGetIntegerv(0x0B72, &mask);
    bool depth = glIsEnabled(GL_DEPTH_TEST), cull = glIsEnabled(GL_CULL_FACE);
    glUseProgram(s->fade_program);
    glBindVertexArray(s->fade_vao);
    glUniform1f(glGetUniformLocation(s->fade_program, "opacity"), z_clamp(rig->fade / rig->comfort.fade_seconds, 0, 1));
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthMask(mask);
    if (depth)
        glEnable(GL_DEPTH_TEST);
    if (cull)
        glEnable(GL_CULL_FACE);
}
ZXrStereo *z_xr_stereo_create(void) {
    ZXrStereo *s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->fade_program = fade_program();
    glGenVertexArrays(1, &s->fade_vao);
    if (!s->fade_program || !s->fade_vao) {
        z_xr_stereo_destroy(s);
        return NULL;
    }
    s->history[0] = ++next_history;
    s->history[1] = ++next_history;
    glGenFramebuffers(2, s->fbo);
    glGenTextures(2, s->depth);
    if (g_glQueryCounter && g_glGetQueryObjectui64v)
        glGenQueries(4, s->queries);
    return s;
}
void z_xr_stereo_destroy(ZXrStereo *s) {
    if (!s)
        return;
    glDeleteProgram(s->fade_program);
    glDeleteVertexArrays(1, &s->fade_vao);
    glDeleteFramebuffers(2, s->fbo);
    glDeleteTextures(2, s->depth);
    if (s->queries[0])
        glDeleteQueries(4, s->queries);
    free(s);
}
ZXrTiming z_xr_stereo_timing(const ZXrStereo *s) { return s ? s->timing : (ZXrTiming){0}; }
ZXrPose z_xr_world_pose(const ZXrRig *r, ZXrPose p) {
    if (!r)
        return p;
    float c = cosf(r->yaw), s = sinf(r->yaw), a = sinf(r->yaw * .5f), b = cosf(r->yaw * .5f), q[4];
    memcpy(q, p.rotation, sizeof q);
    p.position = z_v3_add(
        r->origin, z_v3(c * p.position.x + s * p.position.z, p.position.y, -s * p.position.x + c * p.position.z));
    p.rotation[0] = b * q[0] + a * q[2];
    p.rotation[1] = b * q[1] + a * q[3];
    p.rotation[2] = b * q[2] - a * q[0];
    p.rotation[3] = b * q[3] - a * q[1];
    return p;
}
static ZVec3 rotate(const float q[4], ZVec3 v) {
    ZVec3 a = z_v3(q[0], q[1], q[2]), t = z_v3_mul(z_v3_cross(a, v), 2);
    return z_v3_add(v, z_v3_add(z_v3_mul(t, q[3]), z_v3_cross(a, t)));
}
ZMat4 z_xr_projection(const ZXrView *v, float near_z, float far_z) {
    ZMat4 m = {{0}};
    if (!v || !isfinite(near_z) || !isfinite(far_z) || near_z <= 0 || far_z <= near_z)
        return m;
    float l = tanf(v->left), r = tanf(v->right), u = tanf(v->up), d = tanf(v->down);
    if (!isfinite(l) || !isfinite(r) || !isfinite(u) || !isfinite(d) || r <= l || u <= d)
        return m;
    m.m[0] = 2 / (r - l);
    m.m[5] = 2 / (u - d);
    m.m[8] = (r + l) / (r - l);
    m.m[9] = (u + d) / (u - d);
    m.m[10] = -(far_z + near_z) / (far_z - near_z);
    m.m[11] = -1;
    m.m[14] = -2 * far_z * near_z / (far_z - near_z);
    return m;
}
void z_xr_render_defaults(ZRenderPipelineSettings *p) {
    if (!p)
        return;
    z_render_pipeline_defaults(p);
    p->post.aa = Z_AA_MSAA;
    p->post.msaa_samples = 4;
    p->post.motion_blur = p->post.dof = p->post.ssr = false;
}
static bool target(ZXrStereo *s, unsigned e, ZXrImage image) {
    glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[e]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, image.texture, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s->depth[e]);
    if (s->width[e] != image.width || s->height[e] != image.height) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, (int)image.width, (int)image.height, 0, GL_DEPTH_COMPONENT,
                     GL_UNSIGNED_INT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        s->width[e] = image.width;
        s->height[e] = image.height;
        s->was_valid = false;
    }
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, s->depth[e], 0);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}
bool z_xr_stereo_render(ZXrStereo *s, ZXr *xr, const ZXrFrame *frame, const ZXrRig *rig, const ZScene *scene,
                        const ZRenderPipeline *policy, float near_z, float far_z, float time, bool reset,
                        ZXrCanvasRenderer *ui, const ZXrCanvas *canvas, int mw, int mh) {
    if (!s || !xr || !frame || !rig || !scene || !frame->running)
        return false;
    if (!frame->should_render || !frame->views_valid || !frame->head.tracked) {
        s->was_valid = false;
        return z_xr_end(xr);
    }
    ZMat4 projections[2];
    for (unsigned e = 0; e < 2; e++) {
        projections[e] = z_xr_projection(&frame->views[e], near_z, far_z);
        if (projections[e].m[0] == 0) {
            z_xr_end(xr);
            return false;
        }
    }
    GLint draw, read, viewport[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(GL_VIEWPORT, viewport);
    bool srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB), scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_SCISSOR_TEST);
    double start = z_time_now();
    unsigned slot = s->query_slot++ % 2;
    if (s->pending[slot]) {
        GLuint ready = 0;
        glGetQueryObjectuiv(s->queries[slot * 2 + 1], GL_QUERY_RESULT_AVAILABLE, &ready);
        if (ready) {
            uint64_t a, b;
            g_glGetQueryObjectui64v(s->queries[slot * 2], GL_QUERY_RESULT, &a);
            g_glGetQueryObjectui64v(s->queries[slot * 2 + 1], GL_QUERY_RESULT, &b);
            s->timing.gpu_ms = (b - a) * 1e-6;
            s->timing.gpu_valid = true;
            s->pending[slot] = false;
        }
    }
    bool query = s->queries[0] && !s->pending[slot];
    if (query)
        g_glQueryCounter(s->queries[slot * 2], 0x8E28);
    bool ok = true, owned[2] = {false, false};
    ZRenderPipeline defaults;
    if (!policy) {
        z_render_pipeline_init(&defaults);
        z_xr_render_defaults(&defaults.settings);
        policy = &defaults;
    }
    for (unsigned e = 0; e < 2; e++) {
        ZXrImage image;
        if (!z_xr_acquire(xr, e, &image)) {
            ok = false;
            break;
        }
        owned[e] = true;
        if (!target(s, e, image)) {
            ok = false;
            break;
        }
        glViewport(0, 0, (int)image.width, (int)image.height);
        ZXrPose p = z_xr_world_pose(rig, frame->views[e].pose);
        ZRenderView3D v = {0};
        v.eye = p.position;
        v.detail_eye = rig->head.position;
        v.stable_detail_eye = true;
        v.view = z_mat4_look_at(p.position, z_v3_add(p.position, rotate(p.rotation, z_v3(0, 0, -1))),
                                rotate(p.rotation, z_v3(0, 1, 0)));
        v.proj = projections[e];
        v.clear = (ZColor){.1f, .14f, .2f, 1};
        v.sky = true;
        v.pipeline = policy;
        v.exposure = 1;
        v.time = time;
        v.history_id = s->history[e];
        v.reset_history = reset || !s->was_valid || frame->reference_changed;
        z_render3d_scene(scene, &v, (int)image.width, (int)image.height);
        s->timing.eyes[e] = z_render3d_stats();
        if (ui && canvas && !z_xr_canvas_draw(ui, canvas, z_mat4_mul(v.proj, v.view))) {
            ok = false;
            break;
        }
        draw_fade(s, rig);
        if (e == 0 && mw > 0 && mh > 0) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, s->fbo[e]);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
            glBlitFramebuffer(0, 0, (int)image.width, (int)image.height, 0, 0, mw, mh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        }
        /* Detach before release: the runtime owns texture use after release. */
        glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[e]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        if (!z_xr_release(xr, e)) {
            ok = false;
            break;
        }
        owned[e] = false;
    }
    if (query) {
        g_glQueryCounter(s->queries[slot * 2 + 1], 0x8E28);
        s->pending[slot] = true;
    }
    for (unsigned e = 0; e < 2; e++)
        if (owned[e]) {
            glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[e]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
            if (!z_xr_release(xr, e))
                ok = false;
        }
    if (ok)
        ok = z_xr_end_projection(xr, frame);
    else
        z_xr_end(xr);
    s->was_valid = ok;
    s->timing.cpu_ms = (z_time_now() - start) * 1000;
    s->timing.budget_ms = frame->period * 1e-6;
    s->timing.frames++;
    if (s->timing.cpu_ms > s->timing.budget_ms || (s->timing.gpu_valid && s->timing.gpu_ms > s->timing.budget_ms))
        s->timing.over_budget++;
    if (s->previous_time && frame->predicted_time - s->previous_time > frame->period * 3 / 2)
        s->timing.display_gaps++;
    s->previous_time = frame->predicted_time;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    if (srgb)
        glEnable(GL_FRAMEBUFFER_SRGB);
    if (scissor)
        glEnable(GL_SCISSOR_TEST);
    return ok;
}
