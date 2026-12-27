#include "zephyra/postfx.h"
#include "zephyra/render3d.h"

#include <stdio.h>

#include "zephyra/gl.h"
#include "zephyra/lighting.h"

static struct {
    bool ready;
    GLuint vao, prog_bright, prog_blur, prog_comp;
    GLint b_thr, blur_dir, blur_tex;
    GLint c_scene, c_bloom, c_bloom_k, c_vig, c_sat, c_con, c_bri, c_tint, c_scan, c_ab, c_pix, c_size;
    GLint b_tex;
    ZRenderTarget scene, half_a, half_b;
} P;

#define MAX_VIEWS 8
static ZRenderTarget g_view_rt[MAX_VIEWS];

static const char *VS =
    "#version 330 core\n"
    "out vec2 vUV;\n"
    "void main(){ vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); vUV = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n";

static const char *FS_BRIGHT =
    "#version 330 core\n"
    "in vec2 vUV; uniform sampler2D uTex; uniform float uThreshold; out vec4 oCol;\n"
    "void main(){ vec3 c = texture(uTex, vUV).rgb; float l = max(c.r, max(c.g, c.b)); oCol = vec4(c * smoothstep(uThreshold, uThreshold + 0.15, l), 1.0); }\n";

static const char *FS_BLUR =
    "#version 330 core\n"
    "in vec2 vUV; uniform sampler2D uTex; uniform vec2 uDir; out vec4 oCol;\n"
    "void main(){ vec3 s = texture(uTex, vUV).rgb * 0.227027;\n"
    "  s += (texture(uTex, vUV + uDir * 1.3846).rgb + texture(uTex, vUV - uDir * 1.3846).rgb) * 0.316216;\n"
    "  s += (texture(uTex, vUV + uDir * 3.2308).rgb + texture(uTex, vUV - uDir * 3.2308).rgb) * 0.070270;\n"
    "  oCol = vec4(s, 1.0); }\n";

static const char *FS_COMP =
    "#version 330 core\n"
    "in vec2 vUV; uniform sampler2D uScene; uniform sampler2D uBloom; uniform float uBloomK;\n"
    "uniform float uVignette, uSat, uCon, uBri, uScan, uAb, uPix; uniform vec4 uTint; uniform vec2 uSize; out vec4 oCol;\n"
    "void main(){\n"
    "  vec2 uv = vUV;\n"
    "  if (uPix > 0.5) uv = (floor(uv * uSize / uPix) + 0.5) * uPix / uSize;\n"
    "  vec2 dir = uv - 0.5;\n"
    "  vec3 c;\n"
    "  if (uAb > 0.0) c = vec3(texture(uScene, uv + dir * uAb).r, texture(uScene, uv).g, texture(uScene, uv - dir * uAb).b);\n"
    "  else c = texture(uScene, uv).rgb;\n"
    "  if (uBloomK > 0.0) c += texture(uBloom, uv).rgb * uBloomK;\n"
    "  c += uBri;\n"
    "  c = (c - 0.5) * uCon + 0.5;\n"
    "  float g = dot(c, vec3(0.299, 0.587, 0.114));\n"
    "  c = mix(vec3(g), c, uSat) * uTint.rgb;\n"
    "  if (uScan > 0.0) c *= 1.0 - uScan * (0.5 + 0.5 * sin(vUV.y * uSize.y * 3.14159));\n"
    "  float v = 1.0 - uVignette * smoothstep(0.25, 0.85, length(dir) * 1.41421);\n"
    "  oCol = vec4(c * v, 1.0);\n"
    "}\n";

static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024]; glGetShaderInfoLog(s, sizeof log, NULL, log); Z_ERROR("Post-processing shader: %s", log); }
    return s;
}

static GLuint program(const char *fs_src) {
    GLuint vs = compile(GL_VERTEX_SHADER, VS), fs = compile(GL_FRAGMENT_SHADER, fs_src), p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}

static void ensure(void) {
    if (P.ready) return;
    P.prog_bright = program(FS_BRIGHT);
    P.prog_blur = program(FS_BLUR);
    P.prog_comp = program(FS_COMP);
    P.b_tex = glGetUniformLocation(P.prog_bright, "uTex");
    P.b_thr = glGetUniformLocation(P.prog_bright, "uThreshold");
    P.blur_tex = glGetUniformLocation(P.prog_blur, "uTex");
    P.blur_dir = glGetUniformLocation(P.prog_blur, "uDir");
    P.c_scene = glGetUniformLocation(P.prog_comp, "uScene");
    P.c_bloom = glGetUniformLocation(P.prog_comp, "uBloom");
    P.c_bloom_k = glGetUniformLocation(P.prog_comp, "uBloomK");
    P.c_vig = glGetUniformLocation(P.prog_comp, "uVignette");
    P.c_sat = glGetUniformLocation(P.prog_comp, "uSat");
    P.c_con = glGetUniformLocation(P.prog_comp, "uCon");
    P.c_bri = glGetUniformLocation(P.prog_comp, "uBri");
    P.c_tint = glGetUniformLocation(P.prog_comp, "uTint");
    P.c_scan = glGetUniformLocation(P.prog_comp, "uScan");
    P.c_ab = glGetUniformLocation(P.prog_comp, "uAb");
    P.c_pix = glGetUniformLocation(P.prog_comp, "uPix");
    P.c_size = glGetUniformLocation(P.prog_comp, "uSize");
    glGenVertexArrays(1, &P.vao);
    P.ready = true;
}

void z_postfx_shutdown(void) {
    for (int i = 0; i < MAX_VIEWS; i++) z_rt_destroy(&g_view_rt[i]);
    if (!P.ready) return;
    z_rt_destroy(&P.scene); z_rt_destroy(&P.half_a); z_rt_destroy(&P.half_b);
    glDeleteProgram(P.prog_bright); glDeleteProgram(P.prog_blur); glDeleteProgram(P.prog_comp);
    glDeleteVertexArrays(1, &P.vao);
    memset(&P, 0, sizeof P);
}

ZColor z_postfx_grade(const ZPostFX *fx, ZColor c) {
    float v[3] = {c.r + fx->brightness, c.g + fx->brightness, c.b + fx->brightness};
    for (int i = 0; i < 3; i++) v[i] = (v[i] - 0.5f) * fx->contrast + 0.5f;
    float g = v[0] * 0.299f + v[1] * 0.587f + v[2] * 0.114f;
    return (ZColor){(g + (v[0] - g) * fx->saturation) * fx->tint.r, (g + (v[1] - g) * fx->saturation) * fx->tint.g,
                    (g + (v[2] - g) * fx->saturation) * fx->tint.b, c.a};
}

static void bind_tex(int unit, GLuint id) {
    glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
    glBindTexture(GL_TEXTURE_2D, id);
}

static void set_linear(ZRenderTarget *rt) {
    glBindTexture(GL_TEXTURE_2D, rt->color.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
}

static void fullscreen(void) { glBindVertexArray(P.vao); glDrawArrays(GL_TRIANGLES, 0, 3); }

static void draw_camera_scene(const ZScene *s, const ZEntityData *cd, ZEntity cam, int w, int h) {
#ifndef ZEPHYRA_NO_3D_RENDERER
    if (cd && cd->camera.perspective) { z_scene_render_3d(s, cam, w, h); return; }
#endif
#ifndef ZEPHYRA_NO_2D_RENDERER
    if (cd) z_renderer_clear(cd->camera.clear_color);
    ZMat4 vp = z_camera_view_proj(s, cam, h > 0 ? (float)w / (float)h : 1.0f);
    z_scene_render_lit(s, vp, w, h);
#endif
}

void z_scene_render_final(const ZScene *s, ZEntity cam, int w, int h) {
    const ZEntityData *cd = z_entity_get_const(s, cam);
    bool three_d = cd && cd->camera.perspective;
#if defined(ZEPHYRA_NO_3D_RENDERER) || defined(ZEPHYRA_NO_2D_RENDERER)
#ifdef ZEPHYRA_NO_3D_RENDERER
    bool unavailable = three_d;
#else
    bool unavailable = !three_d;
#endif
    if (unavailable) {
        static bool reported;
        if (!reported) Z_ERROR("Camera requires an excluded renderer. Rebuild with the Mixed profile.");
        reported = true;
        z_renderer_clear((ZColor){0,0,0,1});
        return;
    }
#endif
    if (!cd || !cd->camera.fx.enabled || w < 2 || h < 2) {
        draw_camera_scene(s, cd, cam, w, h);
        return;
    }
    const ZPostFX *fx = &cd->camera.fx;
    ensure();
    GLint fbo = 0, vpt[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    glGetIntegerv(GL_VIEWPORT, vpt);

    z_rt_set_depth(&P.scene, three_d);
    z_rt_resize(&P.scene, w, h);                 /* 1. the scene, lit, into our own target */
    z_rt_bind(&P.scene, w, h);
    draw_camera_scene(s, cd, cam, w, h);

    bool bloom = !three_d && fx->bloom && fx->bloom_intensity > 0; /* 3D bloom runs in linear HDR before tone mapping. */
    glDisable(GL_BLEND);
    if (bloom) {                                 /* 2. bright pass + blur at half resolution */
        int hw = w / 2 > 1 ? w / 2 : 1, hh = h / 2 > 1 ? h / 2 : 1;
        bool fresh = !P.half_a.fbo;
        z_rt_resize(&P.half_a, hw, hh);
        z_rt_resize(&P.half_b, hw, hh);
        if (fresh || P.half_a.color.width != hw) { set_linear(&P.half_a); set_linear(&P.half_b); }
        z_rt_bind(&P.half_a, hw, hh);
        glUseProgram(P.prog_bright);
        bind_tex(0, P.scene.color.id);
        glUniform1i(P.b_tex, 0);
        glUniform1f(P.b_thr, fx->bloom_threshold);
        fullscreen();
        for (int pass = 0; pass < 2; pass++) {
            z_rt_bind(&P.half_b, hw, hh);
            glUseProgram(P.prog_blur);
            bind_tex(0, P.half_a.color.id);
            glUniform1i(P.blur_tex, 0);
            glUniform2f(P.blur_dir, 1.0f / (float)hw, 0);
            fullscreen();
            z_rt_bind(&P.half_a, hw, hh);
            bind_tex(0, P.half_b.color.id);
            glUniform2f(P.blur_dir, 0, 1.0f / (float)hh);
            fullscreen();
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);   /* 3. composite into the caller's target */
    glViewport(vpt[0], vpt[1], vpt[2], vpt[3]);
    glUseProgram(P.prog_comp);
    bind_tex(0, P.scene.color.id);
    bind_tex(1, bloom ? P.half_a.color.id : P.scene.color.id);
    glUniform1i(P.c_scene, 0);
    glUniform1i(P.c_bloom, 1);
    glUniform1f(P.c_bloom_k, bloom ? fx->bloom_intensity : 0.0f);
    glUniform1f(P.c_vig, fx->vignette);
    glUniform1f(P.c_sat, fx->saturation);
    glUniform1f(P.c_con, fx->contrast);
    glUniform1f(P.c_bri, fx->brightness);
    glUniform4f(P.c_tint, fx->tint.r, fx->tint.g, fx->tint.b, fx->tint.a);
    glUniform1f(P.c_scan, fx->scanlines);
    glUniform1f(P.c_ab, fx->aberration);
    glUniform1f(P.c_pix, fx->pixelate);
    glUniform2f(P.c_size, (float)w, (float)h);
    fullscreen();
    bind_tex(1, 0);
    bind_tex(0, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glEnable(GL_BLEND);
}

/* ------------------------------------------------------------ extra views */

ZRect z_camera_viewport_pixels(const ZCamera *c, int w, int h) {
    ZRect v = c->viewport_enabled ? c->viewport : (ZRect){0, 0, 1, 1};
    int x = (int)floorf(z_clamp(v.x, 0, 1) * (float)w), y = (int)floorf(z_clamp(v.y, 0, 1) * (float)h);
    int rw = (int)floorf(z_clamp(v.w, 0, 1 - z_clamp(v.x, 0, 1)) * (float)w), rh = (int)floorf(z_clamp(v.h, 0, 1 - z_clamp(v.y, 0, 1)) * (float)h);
    return (ZRect){(float)x, (float)y, (float)rw, (float)rh};
}

static void draw_view(const ZScene *s, ZEntity cam, int slot, int w, int h) {
    const ZCamera *c = &z_entity_get_const(s, cam)->camera;
    ZRect r = z_camera_viewport_pixels(c, w, h);
    int rw = (int)r.w, rh = (int)r.h;
    if (rw < 2 || rh < 2) return;
    GLint fbo = 0, vpt[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    glGetIntegerv(GL_VIEWPORT, vpt);
    z_rt_set_depth(&g_view_rt[slot], true);
    z_rt_resize(&g_view_rt[slot], rw, rh);
    z_rt_bind(&g_view_rt[slot], rw, rh);
    z_scene_render_final(s, cam, rw, rh);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
    glViewport(vpt[0], vpt[1], vpt[2], vpt[3]);
    z_renderer_begin(z_mat4_ortho(0, (float)w, 0, (float)h, -1, 1));
    z_draw_sprite(&g_view_rt[slot].color, z_mat4_trs(z_v2(r.x + r.w * 0.5f, r.y + r.h * 0.5f), 0, z_v2(1, 1)), z_v2(r.w, r.h), Z_COLOR_WHITE,
                  (ZRect){0, 0, 1, 1}, false, true);
    if (c->border) z_draw_rect_outline(z_mat4_trs(z_v2(r.x + r.w * 0.5f, r.y + r.h * 0.5f), 0, z_v2(1, 1)), z_v2(r.w, r.h), (ZColor){1, 1, 1, 0.9f});
    z_renderer_end();
}

void z_scene_render_cameras(const ZScene *s, int w, int h) {
    ZEntity primary = z_scene_primary_camera(s);
    const ZEntityData *pd = z_entity_get_const(s, primary);
    bool primary_view = pd && pd->camera.viewport_enabled;
    if (!primary) { z_renderer_clear((ZColor){0, 0, 0, 1}); return; }
    if (primary_view) z_renderer_clear((ZColor){0, 0, 0, 1});
    else z_scene_render_final(s, primary, w, h);

    ZEntity order[MAX_VIEWS];
    int n = 0;
    for (int i = 0; i < s->count && n < MAX_VIEWS; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_CAMERA) || !d->camera.viewport_enabled) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        if (e == primary && !primary_view) continue;
        order[n++] = e;
    }
    for (int i = 1; i < n; i++) {   /* insertion sort by depth, stable */
        ZEntity key = order[i];
        int j = i - 1;
        while (j >= 0 && z_entity_get_const(s, order[j])->camera.depth > z_entity_get_const(s, key)->camera.depth) { order[j + 1] = order[j]; j--; }
        order[j + 1] = key;
    }
    for (int i = 0; i < n; i++) draw_view(s, order[i], i, w, h);
}
