#include "zephyra/lighting.h"

#include <stdio.h>

#include "zephyra/gl.h"
#include "zephyra/tilemap.h"

#define MAX_LIGHTS 32
#define MAX_POLY_PTS 12

/* ---------------------------------------------------------------- pure maths */

int z_shadow_volume(ZVec2 L, float reach, const ZVec2 *p, int n, ZVec2 (*out)[4]) {
    int q = 0;
    for (int i = 0; i < n; i++) {
        ZVec2 a = p[i], b = p[(i + 1) % n];
        ZVec2 e = z_v2_sub(b, a), normal = z_v2(e.y, -e.x);          /* outward for counter-clockwise winding */
        if (z_v2_dot(normal, z_v2_sub(L, a)) <= 0) continue;         /* edge faces away from the light */
        ZVec2 da = z_v2_sub(a, L), db = z_v2_sub(b, L);
        float la = z_v2_len(da), lb = z_v2_len(db);
        if (la < 1e-5f || lb < 1e-5f) continue;
        out[q][0] = a;
        out[q][1] = b;
        out[q][2] = z_v2_add(b, z_v2_mul(db, reach / lb));
        out[q][3] = z_v2_add(a, z_v2_mul(da, reach / la));
        q++;
    }
    return q;
}

bool z_scene_has_lights(const ZScene *s) {
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (d->alive && (d->mask & Z_COMP_LIGHT) && z_entity_active_in_hierarchy(s, z_entity_handle(d, i))) return true;
    }
    return false;
}

/* ------------------------------------------------------------------ occluders */

typedef struct Poly { ZVec2 p[MAX_POLY_PTS]; int n; ZRect box; } Poly;

static void finish_poly(Poly *pl) {
    float area = 0, minx = 1e30f, miny = 1e30f, maxx = -1e30f, maxy = -1e30f;
    for (int i = 0; i < pl->n; i++) {
        ZVec2 a = pl->p[i], b = pl->p[(i + 1) % pl->n];
        area += a.x * b.y - b.x * a.y;
        minx = fminf(minx, a.x); maxx = fmaxf(maxx, a.x); miny = fminf(miny, a.y); maxy = fmaxf(maxy, a.y);
    }
    if (area < 0) for (int i = 0; i < pl->n / 2; i++) { ZVec2 t = pl->p[i]; pl->p[i] = pl->p[pl->n - 1 - i]; pl->p[pl->n - 1 - i] = t; }   /* make it CCW */
    pl->box = (ZRect){minx, miny, maxx - minx, maxy - miny};
}

static void box_poly(Poly *pl, ZMat4 m, ZVec2 center, ZVec2 half) {
    static const float cx[4] = {-1, 1, 1, -1}, cy[4] = {-1, -1, 1, 1};
    pl->n = 4;
    for (int i = 0; i < 4; i++) pl->p[i] = z_mat4_point(m, z_v2(center.x + cx[i] * half.x, center.y + cy[i] * half.y));
    finish_poly(pl);
}

static Poly *collect_occluders(const ZScene *s, int *count) {
    int cap = 64, n = 0;
    Poly *out = z_alloc(sizeof(Poly) * (size_t)cap);
#define PUSH() do { if (n == cap) { cap *= 2; out = z_realloc(out, sizeof(Poly) * (size_t)cap); } } while (0)
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive) continue;
        ZEntity e = z_entity_handle(d, i);
        bool coll = (d->mask & Z_COMP_COLLIDER) && d->collider.casts_shadow;
        bool tiles = (d->mask & Z_COMP_TILEMAP) && d->tilemap.casts_shadow && d->tilemap.tiles;
        if (!coll && !tiles) continue;
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        ZMat4 m = z_entity_world_matrix(s, e);
        if (coll) {
            PUSH();
            Poly *pl = &out[n];
            if (d->collider.shape == Z_SHAPE_BOX) {
                box_poly(pl, m, d->collider.offset, z_v2_mul(d->collider.size, 0.5f));
            } else {
                pl->n = MAX_POLY_PTS;
                for (int k = 0; k < pl->n; k++) {
                    float a = (float)k / (float)pl->n * 2 * Z_PI;
                    pl->p[k] = z_mat4_point(m, z_v2(d->collider.offset.x + cosf(a) * d->collider.radius, d->collider.offset.y + sinf(a) * d->collider.radius));
                }
                finish_poly(pl);
            }
            n++;
        }
        if (tiles) {
            const ZTilemap *t = &d->tilemap;
            int cnt = z_tilemap_collision_rects(t, NULL, 0);
            ZRect *rects = z_alloc(sizeof(ZRect) * (size_t)(cnt + 1));
            z_tilemap_collision_rects(t, rects, cnt);
            float cs = t->cell_size > 0 ? t->cell_size : 1.0f;
            for (int k = 0; k < cnt; k++) {
                PUSH();
                box_poly(&out[n++], m, z_v2((rects[k].x + rects[k].w * 0.5f) * cs, (rects[k].y + rects[k].h * 0.5f) * cs), z_v2(rects[k].w * cs * 0.5f, rects[k].h * cs * 0.5f));
            }
            z_free(rects);
        }
    }
#undef PUSH
    *count = n;
    return out;
}

/* --------------------------------------------------------------- GL resources */

static struct {
    GLuint prog, vao;
    GLint u_vp, u_center, u_radius, u_color, u_falloff, u_dir, u_cos_half, u_cos_inner, u_spot, u_normals, u_use_normals, u_screen;
    ZRenderTarget lightmap, scratch, normals;
    bool use_normals;
    int screen_w, screen_h;
    bool ready;
} L;

static const char *VS =
    "#version 330 core\n"
    "uniform mat4 uVP; uniform vec2 uCenter; uniform float uRadius; out vec2 vLocal;\n"
    "void main(){ vec2 c = vec2(float(gl_VertexID & 1) * 2.0 - 1.0, float((gl_VertexID >> 1) & 1) * 2.0 - 1.0);\n"
    "  vLocal = c; gl_Position = uVP * vec4(uCenter + c * uRadius, 0.0, 1.0); }\n";
static const char *FS =
    "#version 330 core\n"
    "in vec2 vLocal; uniform vec4 uColor; uniform float uFalloff; uniform vec2 uDir; uniform float uCosHalf; uniform float uCosInner; uniform int uSpot;\n"
    "uniform sampler2D uNormals; uniform int uUseNormals; uniform vec2 uScreen;\n"
    "out vec4 oCol;\n"
    "void main(){ float d = length(vLocal); if (d >= 1.0) discard;\n"
    "  float a = pow(1.0 - d, uFalloff);\n"
    "  if (uSpot == 1) { float c = d > 1e-4 ? dot(vLocal / d, uDir) : 1.0; a *= smoothstep(uCosHalf, uCosInner, c); }\n"
    "  if (uUseNormals == 1) { vec3 n = texture(uNormals, gl_FragCoord.xy / uScreen).rgb * 2.0 - 1.0;\n"
    "    vec3 l = normalize(vec3(-vLocal, 0.45)); a *= clamp(dot(normalize(n), l) / l.z, 0.0, 2.0); }\n"
    "  oCol = vec4(uColor.rgb * a, 1.0); }\n";

static GLuint compile(GLenum type, const char *src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[512]; glGetShaderInfoLog(sh, sizeof log, NULL, log); Z_ERROR("Light shader: %s", log); }
    return sh;
}

static void ensure_gl(void) {
    if (L.ready) return;
    GLuint vs = compile(GL_VERTEX_SHADER, VS), fs = compile(GL_FRAGMENT_SHADER, FS);
    L.prog = glCreateProgram();
    glAttachShader(L.prog, vs);
    glAttachShader(L.prog, fs);
    glLinkProgram(L.prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    L.u_vp = glGetUniformLocation(L.prog, "uVP");
    L.u_center = glGetUniformLocation(L.prog, "uCenter");
    L.u_radius = glGetUniformLocation(L.prog, "uRadius");
    L.u_color = glGetUniformLocation(L.prog, "uColor");
    L.u_falloff = glGetUniformLocation(L.prog, "uFalloff");
    L.u_dir = glGetUniformLocation(L.prog, "uDir");
    L.u_cos_half = glGetUniformLocation(L.prog, "uCosHalf");
    L.u_cos_inner = glGetUniformLocation(L.prog, "uCosInner");
    L.u_spot = glGetUniformLocation(L.prog, "uSpot");
    L.u_normals = glGetUniformLocation(L.prog, "uNormals");
    L.u_use_normals = glGetUniformLocation(L.prog, "uUseNormals");
    L.u_screen = glGetUniformLocation(L.prog, "uScreen");
    glGenVertexArrays(1, &L.vao);
    L.ready = true;
}

void z_lighting_shutdown(void) {
    if (!L.ready) return;
    z_rt_destroy(&L.lightmap);
    z_rt_destroy(&L.scratch);
    z_rt_destroy(&L.normals);
    glDeleteProgram(L.prog);
    glDeleteVertexArrays(1, &L.vao);
    memset(&L, 0, sizeof L);
}

/* --------------------------------------------------------------------- passes */

typedef struct LightInfo { ZVec2 pos; float radius, angle_rad; const ZLight *l; } LightInfo;

static void draw_light(ZMat4 vp, const LightInfo *li) {
    const ZLight *l = li->l;
    ZColor c = l->color;
    glUseProgram(L.prog);
    glUniformMatrix4fv(L.u_vp, 1, GL_FALSE, vp.m);
    glUniform2f(L.u_center, li->pos.x, li->pos.y);
    glUniform1f(L.u_radius, li->radius);
    glUniform4f(L.u_color, c.r * l->intensity, c.g * l->intensity, c.b * l->intensity, 1.0f);
    glUniform1f(L.u_falloff, l->falloff > 0.05f ? l->falloff : 0.05f);
    glUniform2f(L.u_dir, cosf(li->angle_rad), sinf(li->angle_rad));
    float half = l->cone * 0.5f * Z_DEG2RAD, inner = fmaxf(0.0f, half - l->cone_soft * Z_DEG2RAD);
    glUniform1f(L.u_cos_half, cosf(half));
    glUniform1f(L.u_cos_inner, cosf(inner) > cosf(half) + 1e-4f ? cosf(inner) : cosf(half) + 1e-4f);
    glUniform1i(L.u_spot, l->type == Z_LIGHT_SPOT);
    glUniform1i(L.u_use_normals, L.use_normals);
    if (L.use_normals) {
        glActiveTexture(GL_TEXTURE0 + 1);
        glBindTexture(GL_TEXTURE_2D, L.normals.color.id);
        glUniform1i(L.u_normals, 1);
        glUniform2f(L.u_screen, (float)L.screen_w, (float)L.screen_h);
        glActiveTexture(GL_TEXTURE0);
    }
    glBindVertexArray(L.vao);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_BLEND);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
    glUseProgram(0);
}

static void fullscreen(const ZTexture *tex, ZBlendMode mode) {
    z_renderer_begin(z_mat4_ortho(-1, 1, -1, 1, -1, 1));
    z_draw_set_blend(mode);
    z_draw_sprite(tex, z_mat4_identity(), z_v2(2, 2), Z_COLOR_WHITE, (ZRect){0, 0, 1, 1}, false, true);
    z_renderer_end();
}

void z_scene_render_lit(const ZScene *s, ZMat4 vp, int w, int h) {
    if (!z_scene_has_lights(s) || w < 2 || h < 2) {
        z_renderer_begin(vp);
        z_scene_render_pass(s, Z_PASS_ALL);
        z_renderer_end();
        return;
    }
    ensure_gl();
    GLint fbo = 0, viewport[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    glGetIntegerv(GL_VIEWPORT, viewport);

    z_renderer_begin(vp);                       /* 1. everything that reacts to light */
    z_scene_render_pass(s, Z_PASS_LIT);
    z_renderer_end();

    L.use_normals = z_scene_has_normal_maps(s);   /* normal-mapped sprites: a normals target the lights sample */
    L.screen_w = w; L.screen_h = h;
    if (L.use_normals) {
        z_rt_resize(&L.normals, w, h);
        z_rt_bind(&L.normals, w, h);
        z_renderer_clear((ZColor){0.5f, 0.5f, 1.0f, 1.0f});
        z_renderer_begin(vp);
        z_scene_render_pass(s, Z_PASS_NORMALS);
        z_renderer_end();
    }
    z_rt_resize(&L.lightmap, w, h);             /* 2. light map */
    z_rt_resize(&L.scratch, w, h);
    ZColor ambient = {0, 0, 0, 1};
    LightInfo lights[MAX_LIGHTS];
    int nl = 0;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_LIGHT)) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        const ZLight *l = &d->light;
        if (l->type == Z_LIGHT_GLOBAL) {
            ambient.r += l->color.r * l->intensity; ambient.g += l->color.g * l->intensity; ambient.b += l->color.b * l->intensity;
            continue;
        }
        if (nl >= MAX_LIGHTS || l->radius <= 0) continue;
        ZMat4 m = z_entity_world_matrix(s, e);
        float sc = fmaxf(hypotf(m.m[0], m.m[1]), hypotf(m.m[4], m.m[5]));
        lights[nl++] = (LightInfo){z_v2(m.m[12], m.m[13]), l->radius * sc, atan2f(m.m[1], m.m[0]) + l->angle * Z_DEG2RAD, l};
    }
    int npoly = 0;
    Poly *polys = nl ? collect_occluders(s, &npoly) : NULL;

    z_rt_bind(&L.lightmap, w, h);
    z_renderer_clear(ambient);
    for (int i = 0; i < nl; i++) {
        const LightInfo *li = &lights[i];
        if (!li->l->shadows || npoly == 0) { draw_light(vp, li); continue; }
        int samples = li->l->softness > 0.001f ? 7 : 1;   /* soft shadows: average hard shadows from points on the light's disc */
        ZLight part = *li->l;
        part.intensity /= (float)samples;
        for (int sm = 0; sm < samples; sm++) {
            LightInfo sample = *li;
            sample.l = &part;
            if (sm > 0) {
                float a = (float)(sm - 1) / 6.0f * 2.0f * Z_PI;
                sample.pos = z_v2_add(li->pos, z_v2(cosf(a) * li->l->softness, sinf(a) * li->l->softness));
            }
            z_rt_bind(&L.scratch, w, h);        /* shadowed light: light + shadow volumes in a scratch target */
            z_renderer_clear((ZColor){0, 0, 0, 1});
            draw_light(vp, &sample);
            z_renderer_begin(vp);
            z_draw_set_blend(Z_BLEND_SHADOW);
            for (int k = 0; k < npoly; k++) {
                const Poly *pl = &polys[k];
                if (pl->box.x > li->pos.x + li->radius || pl->box.x + pl->box.w < li->pos.x - li->radius ||
                    pl->box.y > li->pos.y + li->radius || pl->box.y + pl->box.h < li->pos.y - li->radius) continue;
                ZVec2 quads[MAX_POLY_PTS][4];
                int nq = z_shadow_volume(sample.pos, li->radius * 3.0f, pl->p, pl->n, quads);
                for (int q = 0; q < nq; q++) z_draw_quad_points(NULL, quads[q], (ZColor){0, 0, 0, 1});
            }
            z_renderer_end();
            z_rt_bind(&L.lightmap, w, h);
            fullscreen(&L.scratch.color, Z_BLEND_ADD);
        }
    }
    z_free(polys);

    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);     /* 3. multiply the light map onto the picture */
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    fullscreen(&L.lightmap.color, Z_BLEND_MULTIPLY);

    z_renderer_begin(vp);                       /* 4. emissive things on top */
    z_scene_render_pass(s, Z_PASS_UNLIT);
    z_renderer_end();
}
