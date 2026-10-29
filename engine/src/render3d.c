#include "zephyra/render3d.h"

#include <stdio.h>

#include "zephyra/gl.h"
#include "zephyra/mesh.h"
#include "zephyra/terrain.h"
#include "zephyra/model.h"
#include "zephyra/particles.h"

#define MAX_LIGHTS 8
#define SHADOW_SIZE 2048

/* ------------------------------------------------------------------ shaders */

#define SKIN_IN "layout(location=4) in vec4 aJoints; layout(location=5) in vec4 aWeights; uniform int uSkinned; uniform mat4 uBones[64];\n"
#define SKIN_POS "  vec4 lp = vec4(aPos, 1.0); vec3 ln = aNormal; vec3 lt = aTan.xyz;\n" \
                 "  if (uSkinned == 1) { mat4 sk = aWeights.x * uBones[int(aJoints.x)] + aWeights.y * uBones[int(aJoints.y)] + aWeights.z * uBones[int(aJoints.z)] + aWeights.w * uBones[int(aJoints.w)];\n" \
                 "    lp = sk * lp; ln = mat3(sk) * ln; lt = mat3(sk) * lt; }\n"
static const char *VS_MESH =
    "#version 330 core\n"
    "layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNormal; layout(location=2) in vec2 aUV; layout(location=3) in vec4 aTan;\n"
    SKIN_IN
    "uniform mat4 uModel; uniform mat4 uVP;\n"
    "out vec3 vPos; out vec3 vN; out vec2 vUV; out vec3 vT; out float vS;\n"
    "void main(){\n" SKIN_POS "  vec4 w = uModel * lp; vPos = w.xyz; mat3 nm = transpose(inverse(mat3(uModel)));\n"
    "  vN = normalize(nm * ln); vT = normalize(mat3(uModel) * lt); vS = aTan.w; vUV = aUV; gl_Position = uVP * w; }\n";

static const char *FS_MESH =
    "#version 330 core\n"
    "in vec3 vPos; in vec3 vN; in vec2 vUV; in vec3 vT; in float vS; out vec4 oCol;\n"
    "uniform vec4 uColor; uniform vec3 uEmissive; uniform float uMetal; uniform float uRough; uniform vec2 uUVScale;\n"
    "uniform sampler2D uTex; uniform int uHasTex; uniform sampler2D uNormalTex; uniform int uHasNormal; uniform int uUnlit;\n"
    "uniform vec3 uEye; uniform vec3 uAmbient; uniform vec3 uSky;\n"
    "uniform int uLightCount; uniform vec4 uLPos[8]; uniform vec4 uLDir[8]; uniform vec4 uLCol[8]; uniform vec4 uLSpot[8];\n"
    "uniform sampler2D uShadowMap; uniform mat4 uShadowVP; uniform int uShadowLight; uniform int uReceive; uniform float uShadowTexel;\n"
    "uniform samplerCube uPointShadow; uniform int uPointLight; uniform vec3 uPointPos; uniform float uPointRange;\n"
    "const float PI = 3.14159265;\n"
    "float shadowAt(vec3 wp, float ndl){\n"
    "  vec4 sp = uShadowVP * vec4(wp, 1.0); vec3 p = sp.xyz / sp.w * 0.5 + 0.5;\n"
    "  if (p.z > 1.0 || p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0) return 1.0;\n"
    "  float bias = max(0.0035 * (1.0 - ndl), 0.0007); float s = 0.0;\n"
    "  for (int x = -1; x <= 1; x++) for (int y = -1; y <= 1; y++) s += (p.z - bias > texture(uShadowMap, p.xy + vec2(x, y) * uShadowTexel).r) ? 0.0 : 1.0;\n"
    "  return s / 9.0; }\n"
    "float pointShadowAt(vec3 wp, float ndl){\n"
    "  vec3 fd = wp - uPointPos; float cur = length(fd) / uPointRange; if (cur >= 1.0) return 1.0;\n"
    "  float bias = 0.012 + 0.03 * (1.0 - ndl); float s = 0.0; float k = 0.012 * cur * 6.0;\n"
    "  vec3 o[5] = vec3[5](vec3(0.0), vec3(k, 0.0, 0.0), vec3(-k, 0.0, 0.0), vec3(0.0, k, 0.0), vec3(0.0, 0.0, k));\n"
    "  for (int i = 0; i < 5; i++) s += (cur - bias > texture(uPointShadow, fd + o[i]).r) ? 0.0 : 1.0;\n"
    "  return s / 5.0; }\n"
    "void main(){\n"
    "  vec4 tex = uHasTex == 1 ? texture(uTex, vUV * uUVScale) : vec4(1.0);\n"
    "  if (uUnlit == 1) { oCol = vec4(uColor.rgb * tex.rgb + uEmissive, uColor.a * tex.a); return; }\n"
    "  vec3 albedo = uColor.rgb * pow(tex.rgb, vec3(2.2)); float alpha = uColor.a * tex.a;\n"
    "  vec3 N = normalize(vN); if (!gl_FrontFacing) N = -N;\n"
    "  if (uHasNormal == 1) { vec3 T = normalize(vT - N * dot(N, vT)); vec3 B = cross(N, T) * vS;\n"
    "    vec3 tn = texture(uNormalTex, vUV * uUVScale).xyz * 2.0 - 1.0; N = normalize(mat3(T, B, N) * tn); }\n"
    "  vec3 V = normalize(uEye - vPos); float rough = clamp(uRough, 0.04, 1.0); float a = rough * rough; float a2 = a * a;\n"
    "  vec3 F0 = mix(vec3(0.04), albedo, uMetal); float NV = max(dot(N, V), 1e-4); vec3 Lo = vec3(0.0);\n"
    "  for (int i = 0; i < uLightCount; i++) {\n"
    "    vec3 L; float att = 1.0; float type = uLPos[i].w;\n"
    "    if (type > 1.5) L = normalize(uLPos[i].xyz);\n"
    "    else { vec3 d = uLPos[i].xyz - vPos; float dist = length(d); L = d / max(dist, 1e-4); float r = uLCol[i].w;\n"
    "      float f = clamp(1.0 - pow(dist / max(r, 1e-3), 4.0), 0.0, 1.0); att = f * f / (dist * dist + 1.0);\n"
    "      if (type > 0.5) att *= smoothstep(uLDir[i].w, uLSpot[i].x, dot(-L, uLDir[i].xyz)); }\n"
    "    float NL = max(dot(N, L), 0.0); if (NL <= 0.0 || att <= 0.0) continue;\n"
    "    float sh = 1.0; if (uReceive == 1) { if (i == uShadowLight) sh = shadowAt(vPos, NL); else if (i == uPointLight) sh = pointShadowAt(vPos, NL); }\n"
    "    vec3 H = normalize(V + L); float NH = max(dot(N, H), 0.0), VH = max(dot(V, H), 0.0);\n"
    "    float d = NH * NH * (a2 - 1.0) + 1.0; float D = a2 / (PI * d * d);\n"
    "    float k = (rough + 1.0) * (rough + 1.0) / 8.0; float G = (NL / (NL * (1.0 - k) + k)) * (NV / (NV * (1.0 - k) + k));\n"
    "    vec3 F = F0 + (1.0 - F0) * pow(1.0 - VH, 5.0);\n"
    "    vec3 spec = D * G * F / max(4.0 * NV * NL, 1e-4); vec3 kd = (1.0 - F) * (1.0 - uMetal);\n"
    "    Lo += (kd * albedo / PI + spec) * uLCol[i].rgb * att * NL * sh; }\n"
    "  float hemi = 0.65 + 0.35 * (N.y * 0.5 + 0.5);\n"
    "  vec3 R = reflect(-V, N); float ry = clamp(R.y, -1.0, 1.0);\n"
    "  vec3 env = ry >= 0.0 ? mix(uSky, uSky * vec3(0.45, 0.62, 1.0), pow(ry, 0.6)) : mix(uSky, uSky * 0.35, pow(-ry, 0.5));\n"
    "  vec3 Fa = F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - NV, 5.0);\n"
    "  vec3 ambient = uAmbient * hemi * albedo * (1.0 - uMetal) + env * Fa * (1.0 - rough * 0.75) * 0.9;\n"
    "  vec3 c = Lo + ambient + uEmissive;\n"
    "  c = (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); c = pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));\n"
    "  oCol = vec4(c, alpha); }\n";

static const char *FS_DEPTH = "#version 330 core\nvoid main(){}\n";
static const char *VS_DEPTH =
    "#version 330 core\nlayout(location=0) in vec3 aPos; layout(location=1) in vec3 aNormal; layout(location=3) in vec4 aTan;\n" SKIN_IN
    "uniform mat4 uModel; uniform mat4 uVP;\nvoid main(){\n" SKIN_POS "  gl_Position = uVP * uModel * lp; }\n";

static const char *VS_PSHADOW =
    "#version 330 core\nlayout(location=0) in vec3 aPos; layout(location=1) in vec3 aNormal; layout(location=3) in vec4 aTan;\n" SKIN_IN
    "uniform mat4 uModel; uniform mat4 uVP; out vec3 vW;\n"
    "void main(){\n" SKIN_POS "  vec4 w = uModel * lp; vW = w.xyz; gl_Position = uVP * w; }\n";
static const char *FS_PSHADOW =
    "#version 330 core\nin vec3 vW; uniform vec3 uLight; uniform float uRange; out vec4 oCol;\nvoid main(){ oCol = vec4(length(vW - uLight) / uRange, 0.0, 0.0, 1.0); }\n";

static const char *VS_BILL =
    "#version 330 core\nlayout(location=0) in vec3 aPos; layout(location=1) in vec2 aUV; layout(location=2) in vec4 aCol;\n"
    "uniform mat4 uVP; out vec2 vUV; out vec4 vCol;\nvoid main(){ vUV = aUV; vCol = aCol; gl_Position = uVP * vec4(aPos, 1.0); }\n";
static const char *FS_BILL =
    "#version 330 core\nin vec2 vUV; in vec4 vCol; uniform sampler2D uTex; uniform int uHasTex; out vec4 oCol;\n"
    "void main(){ float soft = 1.0 - smoothstep(0.35, 0.5, length(vUV - 0.5)); vec4 t = uHasTex == 1 ? texture(uTex, vUV) : vec4(1.0, 1.0, 1.0, soft);\n"
    "  oCol = t * vCol; if (oCol.a < 0.003) discard; }\n";

static const char *VS_SKY =
    "#version 330 core\nout vec2 vP;\n"
    "void main(){ vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); vP = p * 2.0 - 1.0; gl_Position = vec4(vP, 1.0, 1.0); }\n";
static const char *FS_SKY =
    "#version 330 core\nin vec2 vP; out vec4 oCol; uniform mat4 uInvVP; uniform vec3 uHorizon; uniform vec3 uEye;\n"
    "void main(){ vec4 f = uInvVP * vec4(vP, 1.0, 1.0); vec3 dir = normalize(f.xyz / f.w - uEye);\n"
    "  vec3 zenith = uHorizon * vec3(0.45, 0.62, 1.0); vec3 ground = uHorizon * 0.35;\n"
    "  float t = clamp(dir.y, -1.0, 1.0); vec3 c = t >= 0.0 ? mix(uHorizon, zenith, pow(t, 0.6)) : mix(uHorizon, ground, pow(-t, 0.5));\n"
    "  oCol = vec4(c, 1.0); }\n";

static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024]; glGetShaderInfoLog(s, sizeof log, NULL, log); Z_ERROR("3D shader: %s", log); }
    return s;
}

static GLuint program(const char *vs, const char *fs) {
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs), p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    return p;
}

static struct {
    bool ready;
    GLuint mesh, depth, sky, vao, pshadow, bill, bill_vao, bill_vbo;
    ZRenderTarget shadow;
    GLuint pcube, pdepth, pfbo;
    struct { char path[256]; ZTexture tex; } *tex;
    int tex_count, tex_cap;
} R3;

#define U(prog, name) glGetUniformLocation(prog, name)

static void ensure(void) {
    if (R3.ready) return;
    R3.mesh = program(VS_MESH, FS_MESH);
    R3.depth = program(VS_DEPTH, FS_DEPTH);
    R3.sky = program(VS_SKY, FS_SKY);
    R3.pshadow = program(VS_PSHADOW, FS_PSHADOW);
    R3.bill = program(VS_BILL, FS_BILL);
    glGenVertexArrays(1, &R3.bill_vao);
    glGenBuffers(1, &R3.bill_vbo);
    glBindVertexArray(R3.bill_vao);
    glBindBuffer(GL_ARRAY_BUFFER, R3.bill_vbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 9, (const void *)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 9, (const void *)(sizeof(float) * 3));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(float) * 9, (const void *)(sizeof(float) * 5));
    glBindVertexArray(0);
    glGenVertexArrays(1, &R3.vao);
    R3.ready = true;
}

static const ZTexture *get_tex(const char *path) {
    if (!path[0]) return NULL;
    for (int i = 0; i < R3.tex_count; i++) if (!strcmp(R3.tex[i].path, path)) return R3.tex[i].tex.id ? &R3.tex[i].tex : NULL;
    if (R3.tex_count == R3.tex_cap) { R3.tex_cap = R3.tex_cap ? R3.tex_cap * 2 : 32; R3.tex = z_realloc(R3.tex, sizeof *R3.tex * (size_t)R3.tex_cap); }
    int w, h;
    unsigned char *px = z_image_load_rgba(path, &w, &h);
    memset(&R3.tex[R3.tex_count], 0, sizeof R3.tex[0]);
    snprintf(R3.tex[R3.tex_count].path, 256, "%s", path);
    if (px) {
        R3.tex[R3.tex_count].tex = z_texture_create_ex(px, w, h, (ZTextureImport){true, true, true});
        z_image_free(px);
    } else Z_ERROR("Texture '%s' cannot be loaded", path);
    R3.tex_count++;
    return R3.tex[R3.tex_count - 1].tex.id ? &R3.tex[R3.tex_count - 1].tex : NULL;
}

void z_render3d_shutdown(void) {
    if (!R3.ready) return;
    for (int i = 0; i < R3.tex_count; i++) z_texture_destroy(&R3.tex[i].tex);
    z_free(R3.tex);
    z_rt_destroy(&R3.shadow);
    glDeleteProgram(R3.mesh); glDeleteProgram(R3.depth); glDeleteProgram(R3.sky); glDeleteProgram(R3.pshadow); glDeleteProgram(R3.bill); glDeleteVertexArrays(1, &R3.bill_vao); glDeleteBuffers(1, &R3.bill_vbo);
    if (R3.pcube) { glDeleteTextures(1, &R3.pcube); glDeleteTextures(1, &R3.pdepth); glDeleteFramebuffers(1, &R3.pfbo); }
    glDeleteVertexArrays(1, &R3.vao);
    z_mesh_cache_clear();
    z_model_cache_clear();
    z_terrain_cache_clear();
    memset(&R3, 0, sizeof R3);
}

/* --------------------------------------------------------------------- scene */

typedef struct Item { ZEntity e; const ZEntityData *d; const ZMesh *mesh; ZMat4 model; float dist; ZMeshRenderer mr; const ZTexture *tex, *ntex; ZMat4 *bones; int nbones; } Item;

static int cmp_far_first(const void *a, const void *b) { float x = ((const Item *)a)->dist, y = ((const Item *)b)->dist; return x < y ? 1 : x > y ? -1 : 0; }

static int collect(const ZScene *s, ZVec3 eye, Item **out) {
    int n = 0, cap = 64;
    Item *it = z_alloc(sizeof(Item) * (size_t)cap);
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & (Z_COMP_MESH | Z_COMP_TERRAIN))) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        if ((d->mask & Z_COMP_MESH) && z_model_is_path(d->mesh.mesh)) {   /* glTF: one item per primitive, posed by the clip */
            const ZModel *md = z_model_get(d->mesh.mesh);
            if (!md) continue;
            ZMat4 *world_nodes = z_alloc(sizeof(ZMat4) * (size_t)(md->node_count + 1));
            z_model_pose(md, d->mesh.anim[0] ? z_model_anim_index(md, d->mesh.anim) : -1, d->mesh.anim_time, d->mesh.anim_loop, world_nodes);
            ZMat4 ew = z_entity_world_matrix(s, e);
            ZMat4 *skin_mats[8] = {0};
            for (int pi = 0; pi < md->part_count; pi++) {
                const ZModelPart *pt = &md->parts[pi];
                if (n == cap) { cap *= 2; it = z_realloc(it, sizeof(Item) * (size_t)cap); }
                ZMeshRenderer mr = pt->mat;
                mr.color.r *= d->mesh.color.r; mr.color.g *= d->mesh.color.g; mr.color.b *= d->mesh.color.b; mr.color.a *= d->mesh.color.a;
                mr.emissive.r += d->mesh.emissive.r * d->mesh.emissive.a; mr.emissive.g += d->mesh.emissive.g * d->mesh.emissive.a; mr.emissive.b += d->mesh.emissive.b * d->mesh.emissive.a;
                mr.emissive.a = 1.0f;
                mr.cast_shadow = d->mesh.cast_shadow; mr.receive_shadow = d->mesh.receive_shadow; mr.unlit = d->mesh.unlit; mr.double_sided |= d->mesh.double_sided;
                if (d->mesh.uv_scale.x > 0) mr.uv_scale = d->mesh.uv_scale;
                Item item;
                memset(&item, 0, sizeof item);
                item.e = e; item.d = d; item.mesh = pt->mesh; item.mr = mr; item.tex = pt->color_tex; item.ntex = pt->normal_tex;
                if (pt->skin >= 0 && pt->skin < 8) {
                    if (!skin_mats[pt->skin]) {
                        skin_mats[pt->skin] = z_alloc(sizeof(ZMat4) * Z_MODEL_MAX_JOINTS);
                        z_model_skin_matrices(md, pt->skin, world_nodes, skin_mats[pt->skin]);
                    }
                    item.bones = skin_mats[pt->skin]; item.nbones = md->skins[pt->skin].joint_count;
                    item.model = ew;
                } else item.model = z_mat4_mul(ew, world_nodes[pt->node]);
                ZVec3 c = z_mat4_point3(item.model, z_v3(0, 0, 0));
                item.dist = z_v3_len(z_v3_sub(c, eye));
                it[n++] = item;
            }
            z_free(world_nodes);
            continue;
        }
        const ZMesh *m;
        ZMeshRenderer mr;
        const ZTexture *tex = NULL;
        if (d->mask & Z_COMP_TERRAIN) {
            m = z_terrain_mesh(&d->terrain);
            tex = z_terrain_color_texture(&d->terrain);
            memset(&mr, 0, sizeof mr);
            mr.color = Z_COLOR_WHITE; mr.roughness = d->terrain.roughness; mr.uv_scale = (ZVec2){1, 1}; mr.cast_shadow = mr.receive_shadow = true;
        } else { m = z_mesh_get(d->mesh.mesh); mr = d->mesh; }
        if (!m) continue;
        if (n == cap) { cap *= 2; it = z_realloc(it, sizeof(Item) * (size_t)cap); }
        ZMat4 model = z_entity_world_matrix(s, e);
        ZVec3 c = z_mat4_point3(model, z_v3((m->bounds_min.x + m->bounds_max.x) * 0.5f, (m->bounds_min.y + m->bounds_max.y) * 0.5f, (m->bounds_min.z + m->bounds_max.z) * 0.5f));
        it[n++] = (Item){e, d, m, model, z_v3_len(z_v3_sub(c, eye)), mr, tex, NULL, NULL, 0};
    }
    *out = it;
    return n;
}

typedef struct LightU { int point_light; ZVec3 point_pos; float point_range; bool has_point_shadow; float pos[MAX_LIGHTS][4], dir[MAX_LIGHTS][4], col[MAX_LIGHTS][4], spot[MAX_LIGHTS][4]; int count, shadow_light; ZVec3 ambient; ZMat4 shadow_vp; bool has_shadow; } LightU;

static void gather_lights(const ZScene *s, LightU *L, ZMat4 *shadow_view_out, ZEntity *shadow_entity) {
    memset(L, 0, sizeof *L);
    L->shadow_light = -1;
    L->point_light = -1;
    L->shadow_vp = z_mat4_identity();
    *shadow_entity = Z_NULL_ENTITY;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_LIGHT)) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        const ZLight *l = &d->light;
        float k = l->intensity;
        if (l->type == Z_LIGHT_GLOBAL) { L->ambient = z_v3_add(L->ambient, z_v3(l->color.r * k, l->color.g * k, l->color.b * k)); continue; }
        if (L->count >= MAX_LIGHTS) continue;
        ZMat4 w = z_entity_world_matrix(s, e);
        ZVec3 fwd = z_v3_norm(z_mat4_dir3(w, z_v3(0, 0, -1))), pos = z_v3(w.m[12], w.m[13], w.m[14]);
        int n = L->count++;
        if (l->type == Z_LIGHT_DIRECTIONAL) {
            ZVec3 to = z_v3_mul(fwd, -1.0f);
            L->pos[n][0] = to.x; L->pos[n][1] = to.y; L->pos[n][2] = to.z; L->pos[n][3] = 2;
        } else {
            L->pos[n][0] = pos.x; L->pos[n][1] = pos.y; L->pos[n][2] = pos.z; L->pos[n][3] = l->type == Z_LIGHT_SPOT ? 1.0f : 0.0f;
            float half = l->cone * 0.5f * Z_DEG2RAD, inner = fmaxf(0, half - l->cone_soft * Z_DEG2RAD);
            L->dir[n][0] = fwd.x; L->dir[n][1] = fwd.y; L->dir[n][2] = fwd.z; L->dir[n][3] = cosf(half);
            L->spot[n][0] = cosf(inner) > cosf(half) + 1e-4f ? cosf(inner) : cosf(half) + 1e-4f;
        }
        L->col[n][0] = l->color.r * k; L->col[n][1] = l->color.g * k; L->col[n][2] = l->color.b * k; L->col[n][3] = l->radius > 0 ? l->radius : 10.0f;
        if (l->shadows && L->shadow_light < 0 && (l->type == Z_LIGHT_DIRECTIONAL || l->type == Z_LIGHT_SPOT)) { L->shadow_light = n; *shadow_entity = e; }
        else if (l->shadows && L->point_light < 0 && l->type == Z_LIGHT_POINT) { L->point_light = n; L->point_pos = pos; L->point_range = l->radius > 0 ? l->radius : 10.0f; }
    }
    (void)shadow_view_out;
}

static void set_mat(GLuint prog, const char *name, ZMat4 m) { glUniformMatrix4fv(U(prog, name), 1, GL_FALSE, m.m); }

static void set_skin(GLuint prog, const Item *it) {
    glUniform1i(U(prog, "uSkinned"), it->bones != NULL);
    if (it->bones) glUniformMatrix4fv(U(prog, "uBones[0]"), it->nbones, GL_FALSE, it->bones[0].m);
}

static void render_shadow(const ZScene *s, LightU *L, ZEntity light, Item *items, int n) {
    const ZEntityData *ld = z_entity_get_const(s, light);
    ZMat4 w = z_entity_world_matrix(s, light);
    ZVec3 fwd = z_v3_norm(z_mat4_dir3(w, z_v3(0, 0, -1))), pos = z_v3(w.m[12], w.m[13], w.m[14]);
    ZVec3 bmin = z_v3(1e30f, 1e30f, 1e30f), bmax = z_v3(-1e30f, -1e30f, -1e30f);
    int casters = 0;
    for (int i = 0; i < n; i++) {
        if (!items[i].mr.cast_shadow || items[i].mr.color.a < 0.99f) continue;
        casters++;
        for (int c = 0; c < 8; c++) {
            ZVec3 p = z_mat4_point3(items[i].model, z_v3((c & 1) ? items[i].mesh->bounds_max.x : items[i].mesh->bounds_min.x, (c & 2) ? items[i].mesh->bounds_max.y : items[i].mesh->bounds_min.y,
                                                         (c & 4) ? items[i].mesh->bounds_max.z : items[i].mesh->bounds_min.z));
            for (int k = 0; k < 3; k++) { (&bmin.x)[k] = fminf((&bmin.x)[k], (&p.x)[k]); (&bmax.x)[k] = fmaxf((&bmax.x)[k], (&p.x)[k]); }
        }
    }
    if (!casters) { L->shadow_light = -1; return; }
    ZVec3 center = z_v3_mul(z_v3_add(bmin, bmax), 0.5f);
    float radius = z_v3_len(z_v3_sub(bmax, bmin)) * 0.5f + 0.5f;
    ZMat4 view, proj;
    ZVec3 up = fabsf(fwd.y) > 0.95f ? z_v3(0, 0, 1) : z_v3(0, 1, 0);
    if (ld->light.type == Z_LIGHT_DIRECTIONAL) {
        ZVec3 eye = z_v3_sub(center, z_v3_mul(fwd, radius * 2.0f));
        view = z_mat4_look_at(eye, center, up);
        proj = z_mat4_ortho(-radius, radius, -radius, radius, 0.1f, radius * 4.0f);
    } else {
        view = z_mat4_look_at(pos, z_v3_add(pos, fwd), up);
        float fov = fmaxf(ld->light.cone, 20.0f) * Z_DEG2RAD + 0.1f;
        proj = z_mat4_perspective(fminf(fov, 3.0f), 1.0f, 0.1f, ld->light.radius > 0 ? ld->light.radius : 30.0f);
    }
    L->shadow_vp = z_mat4_mul(proj, view);
    L->has_shadow = true;

    if (!R3.shadow.fbo) {   /* depth-only target */
        memset(&R3.shadow, 0, sizeof R3.shadow);
        glGenFramebuffers(1, &R3.shadow.fbo);
        glGenTextures(1, &R3.shadow.depth);
        glBindTexture(GL_TEXTURE_2D, R3.shadow.depth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SHADOW_SIZE, SHADOW_SIZE, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        float border[4] = {1, 1, 1, 1};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
        glBindFramebuffer(GL_FRAMEBUFFER, R3.shadow.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, R3.shadow.depth, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) Z_ERROR("Shadow framebuffer incomplete");
    }
    glBindFramebuffer(GL_FRAMEBUFFER, R3.shadow.fbo);
    glViewport(0, 0, SHADOW_SIZE, SHADOW_SIZE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);   /* back faces into the map: less acne on lit surfaces */
    glUseProgram(R3.depth);
    set_mat(R3.depth, "uVP", L->shadow_vp);
    for (int i = 0; i < n; i++) {
        if (!items[i].mr.cast_shadow || items[i].mr.color.a < 0.99f) continue;
        set_mat(R3.depth, "uModel", items[i].model);
        set_skin(R3.depth, &items[i]);
        z_mesh_draw(items[i].mesh);
    }
    glCullFace(GL_BACK);
}

#define PSHADOW_SIZE 1024

static void render_point_shadow(LightU *L, Item *items, int n) {
    if (!R3.pcube) {
        glGenTextures(1, &R3.pcube);
        glBindTexture(GL_TEXTURE_CUBE_MAP, R3.pcube);
        for (int f = 0; f < 6; f++) glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f, 0, GL_R32F, PSHADOW_SIZE, PSHADOW_SIZE, 0, GL_RED, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        glGenTextures(1, &R3.pdepth);
        glBindTexture(GL_TEXTURE_2D, R3.pdepth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, PSHADOW_SIZE, PSHADOW_SIZE, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glGenFramebuffers(1, &R3.pfbo);
    }
    static const float dirs[6][6] = {{1, 0, 0, 0, -1, 0}, {-1, 0, 0, 0, -1, 0}, {0, 1, 0, 0, 0, 1}, {0, -1, 0, 0, 0, -1}, {0, 0, 1, 0, -1, 0}, {0, 0, -1, 0, -1, 0}};
    ZMat4 proj = z_mat4_perspective(90.0f * Z_DEG2RAD, 1.0f, 0.05f, L->point_range);
    glBindFramebuffer(GL_FRAMEBUFFER, R3.pfbo);
    glViewport(0, 0, PSHADOW_SIZE, PSHADOW_SIZE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glUseProgram(R3.pshadow);
    glUniform3f(U(R3.pshadow, "uLight"), L->point_pos.x, L->point_pos.y, L->point_pos.z);
    glUniform1f(U(R3.pshadow, "uRange"), L->point_range);
    for (int f = 0; f < 6; f++) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f, R3.pcube, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, R3.pdepth, 0);
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        ZVec3 d = z_v3(dirs[f][0], dirs[f][1], dirs[f][2]), up = z_v3(dirs[f][3], dirs[f][4], dirs[f][5]);
        set_mat(R3.pshadow, "uVP", z_mat4_mul(proj, z_mat4_look_at(L->point_pos, z_v3_add(L->point_pos, d), up)));
        for (int i = 0; i < n; i++) {
            if (!items[i].mr.cast_shadow || items[i].mr.color.a < 0.99f) continue;
            set_mat(R3.pshadow, "uModel", items[i].model);
            set_skin(R3.pshadow, &items[i]);
            z_mesh_draw(items[i].mesh);
        }
    }
    L->has_point_shadow = true;
}

static void draw_item(const Item *it, GLuint prog) {
    const ZMeshRenderer *m = &it->mr;
    set_mat(prog, "uModel", it->model);
    glUniform4f(U(prog, "uColor"), m->color.r, m->color.g, m->color.b, m->color.a);
    glUniform3f(U(prog, "uEmissive"), m->emissive.r * m->emissive.a, m->emissive.g * m->emissive.a, m->emissive.b * m->emissive.a);
    glUniform1f(U(prog, "uMetal"), m->metallic);
    glUniform1f(U(prog, "uRough"), m->roughness);
    glUniform2f(U(prog, "uUVScale"), m->uv_scale.x != 0 ? m->uv_scale.x : 1, m->uv_scale.y != 0 ? m->uv_scale.y : 1);
    glUniform1i(U(prog, "uUnlit"), m->unlit);
    glUniform1i(U(prog, "uReceive"), m->receive_shadow);
    const ZTexture *t = it->tex ? it->tex : get_tex(m->texture), *nt = it->ntex ? it->ntex : get_tex(m->normal_map);
    set_skin(prog, it);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, t ? t->id : 0);
    glUniform1i(U(prog, "uHasTex"), t != NULL);
    glActiveTexture(GL_TEXTURE0 + 1);
    glBindTexture(GL_TEXTURE_2D, nt ? nt->id : 0);
    glUniform1i(U(prog, "uHasNormal"), nt != NULL);
    glActiveTexture(GL_TEXTURE0);
    if (m->double_sided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
    z_mesh_draw(it->mesh);
}

void z_render3d_scene(const ZScene *s, const ZRenderView3D *v, int w, int h) {
    ensure();
    GLint fbo = 0, vp4[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    glGetIntegerv(GL_VIEWPORT, vp4);

    Item *items;
    int n = collect(s, v->eye, &items);
    LightU L;
    ZMat4 unused;
    ZEntity shadow_e;
    gather_lights(s, &L, &unused, &shadow_e);
    if (v->default_light && L.count == 0) {   /* an unlit scene would be black: use a soft sun */
        ZVec3 to = z_v3_norm(z_v3(0.45f, 0.8f, 0.5f));
        L.pos[0][0] = to.x; L.pos[0][1] = to.y; L.pos[0][2] = to.z; L.pos[0][3] = 2;
        L.col[0][0] = L.col[0][1] = L.col[0][2] = 2.6f;
        L.count = 1;
        L.ambient = z_v3_add(L.ambient, z_v3(0.3f, 0.33f, 0.4f));
    }
    if (L.shadow_light >= 0 && shadow_e) render_shadow(s, &L, shadow_e, items, n);
    else L.shadow_light = -1;
    if (L.point_light >= 0) render_point_shadow(&L, items, n);

    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
    glViewport(vp4[0], vp4[1], vp4[2], vp4[3]);
    glClearColor(v->clear.r, v->clear.g, v->clear.b, 1.0f);
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_BLEND);

    if (v->sky) {
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glUseProgram(R3.sky);
        set_mat(R3.sky, "uInvVP", z_mat4_inverse(z_mat4_mul(v->proj, v->view)));
        glUniform3f(U(R3.sky, "uHorizon"), v->clear.r, v->clear.g, v->clear.b);
        glUniform3f(U(R3.sky, "uEye"), v->eye.x, v->eye.y, v->eye.z);
        glBindVertexArray(R3.vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
    }

    GLuint P = R3.mesh;
    glUseProgram(P);
    set_mat(P, "uVP", z_mat4_mul(v->proj, v->view));
    glUniform3f(U(P, "uEye"), v->eye.x, v->eye.y, v->eye.z);
    glUniform3f(U(P, "uAmbient"), L.ambient.x, L.ambient.y, L.ambient.z);
    glUniform3f(U(P, "uSky"), v->clear.r, v->clear.g, v->clear.b);
    glUniform1i(U(P, "uLightCount"), L.count);
    glUniform4fv(U(P, "uLPos[0]"), MAX_LIGHTS, &L.pos[0][0]);
    glUniform4fv(U(P, "uLDir[0]"), MAX_LIGHTS, &L.dir[0][0]);
    glUniform4fv(U(P, "uLCol[0]"), MAX_LIGHTS, &L.col[0][0]);
    glUniform4fv(U(P, "uLSpot[0]"), MAX_LIGHTS, &L.spot[0][0]);
    glUniform1i(U(P, "uShadowLight"), L.shadow_light);
    set_mat(P, "uShadowVP", L.shadow_vp);
    glUniform1f(U(P, "uShadowTexel"), 1.0f / SHADOW_SIZE);
    glUniform1i(U(P, "uTex"), 0);
    glUniform1i(U(P, "uNormalTex"), 1);
    glUniform1i(U(P, "uShadowMap"), 2);
    glUniform1i(U(P, "uPointShadow"), 3);
    glUniform1i(U(P, "uPointLight"), L.has_point_shadow ? L.point_light : -1);
    glUniform3f(U(P, "uPointPos"), L.point_pos.x, L.point_pos.y, L.point_pos.z);
    glUniform1f(U(P, "uPointRange"), L.point_range > 0 ? L.point_range : 1.0f);
    glActiveTexture(GL_TEXTURE0 + 3);
    glBindTexture(GL_TEXTURE_CUBE_MAP, L.has_point_shadow ? R3.pcube : 0);
    glActiveTexture(GL_TEXTURE0 + 2);
    glBindTexture(GL_TEXTURE_2D, L.has_shadow ? R3.shadow.depth : 0);
    glActiveTexture(GL_TEXTURE0);

    for (int pass = 0; pass < 2; pass++) {   /* 0 = opaque, 1 = transparent back to front */
        if (pass == 1) {
            Item *tr = z_alloc(sizeof(Item) * (size_t)(n + 1));
            int tn = 0;
            for (int i = 0; i < n; i++) if (items[i].mr.color.a < 0.99f) tr[tn++] = items[i];
            qsort(tr, (size_t)tn, sizeof(Item), cmp_far_first);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            for (int i = 0; i < tn; i++) draw_item(&tr[i], P);
            z_free(tr);
        } else {
            for (int i = 0; i < n; i++) if (items[i].mr.color.a >= 0.99f) draw_item(&items[i], P);
        }
    }
    {   /* 3D particles: camera-facing quads, depth tested, no depth writes */
        ZVec3 right = z_v3_norm(z_v3(v->view.m[0], v->view.m[4], v->view.m[8])), up = z_v3_norm(z_v3(v->view.m[1], v->view.m[5], v->view.m[9]));
        glUseProgram(R3.bill);
        set_mat(R3.bill, "uVP", z_mat4_mul(v->proj, v->view));
        glUniform1i(U(R3.bill, "uTex"), 0);
        glEnable(GL_BLEND);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        for (int i = 0; i < s->count; i++) {
            const ZEntityData *d = &s->slots[i];
            if (!d->alive || !(d->mask & Z_COMP_PARTICLES) || !d->particles.mode3d) continue;
            ZEntity e = z_entity_handle(d, i);
            if (!z_entity_active_in_hierarchy(s, e)) continue;
            ZParticleQuad *q;
            int qn = z_particles_quads3d(s, e, &q);
            if (!qn) continue;
            float *vb = z_alloc(sizeof(float) * 9 * 6 * (size_t)qn);
            static const float cx[4] = {-1, 1, 1, -1}, cy[4] = {-1, -1, 1, 1};
            static const int tri[6] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < qn; k++)
                for (int t = 0; t < 6; t++) {
                    int c = tri[t];
                    float cs = cosf(q[k].rot), sn = sinf(q[k].rot), rx = cx[c] * cs - cy[c] * sn, ry = cx[c] * sn + cy[c] * cs, h = q[k].size * 0.5f;
                    float *o = vb + ((size_t)k * 6 + (size_t)t) * 9;
                    o[0] = q[k].pos.x + (right.x * rx + up.x * ry) * h; o[1] = q[k].pos.y + (right.y * rx + up.y * ry) * h; o[2] = q[k].pos.z + (right.z * rx + up.z * ry) * h;
                    o[3] = (cx[c] + 1) * 0.5f; o[4] = 1.0f - (cy[c] + 1) * 0.5f;
                    o[5] = q[k].color.r; o[6] = q[k].color.g; o[7] = q[k].color.b; o[8] = q[k].color.a;
                }
            const ZTexture *pt = get_tex(d->particles.texture);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, pt ? pt->id : 0);
            glUniform1i(U(R3.bill, "uHasTex"), pt != NULL);
            glBlendFunc(GL_SRC_ALPHA, d->particles.additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
            glBindVertexArray(R3.bill_vao);
            glBindBuffer(GL_ARRAY_BUFFER, R3.bill_vbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(float) * 9 * 6 * (size_t)qn), vb, GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLES, 0, qn * 6);
            glBindVertexArray(0);
            z_free(vb); z_free(q);
        }
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_TRUE);
    }
    for (int i = 0; i < n; i++) {   /* skin matrix arrays are shared between the parts of one entity */
        if (!items[i].bones) continue;
        ZMat4 *b = items[i].bones;
        for (int k = i; k < n; k++) if (items[k].bones == b) items[k].bones = NULL;
        z_free(b);
    }
    z_free(items);

    glActiveTexture(GL_TEXTURE0 + 3); glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glActiveTexture(GL_TEXTURE0 + 2); glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0 + 1); glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    (void)w; (void)h;
}

ZRenderView3D z_render3d_view_from_camera(const ZScene *s, ZEntity cam, float aspect) {
    ZRenderView3D v;
    memset(&v, 0, sizeof v);
    const ZEntityData *d = z_entity_get_const(s, cam);
    ZMat4 world = z_entity_world_matrix(s, cam);
    v.proj = z_mat4_mul(z_camera_view_proj(s, cam, aspect), z_mat4_identity());
    v.view = z_mat4_inverse_affine(world);
    /* z_camera_view_proj already contains the view; split it back out for the shader (proj = vp * inverse(view)) */
    v.proj = z_mat4_mul(z_camera_view_proj(s, cam, aspect), world);
    v.eye = z_v3(world.m[12], world.m[13], world.m[14]);
    v.clear = d ? d->camera.clear_color : (ZColor){0.4f, 0.5f, 0.7f, 1};
    v.sky = true;
    return v;
}

void z_scene_render_3d(const ZScene *s, ZEntity cam, int w, int h) {
    ZRenderView3D v = z_render3d_view_from_camera(s, cam, h > 0 ? (float)w / (float)h : 1.0f);
    z_render3d_scene(s, &v, w, h);
}

/* ------------------------------------------------------------------- picking */

bool z_entity_mesh_bounds(const ZScene *s, ZEntity e, ZVec3 *bmin, ZVec3 *bmax) {
    const ZEntityData *d = z_entity_get_const(s, e);
    if (!d || !(d->mask & Z_COMP_MESH)) return false;
    ZMat4 w = z_entity_world_matrix(s, e);
    if (z_model_is_path(d->mesh.mesh)) {
        const ZModel *md = z_model_get(d->mesh.mesh);
        if (!md) return false;
        ZVec3 lo = z_v3(1e30f, 1e30f, 1e30f), hi = z_v3(-1e30f, -1e30f, -1e30f);
        for (int c = 0; c < 8; c++) {
            ZVec3 p = z_mat4_point3(w, z_v3((c & 1) ? md->bounds_max.x : md->bounds_min.x, (c & 2) ? md->bounds_max.y : md->bounds_min.y, (c & 4) ? md->bounds_max.z : md->bounds_min.z));
            for (int k = 0; k < 3; k++) { (&lo.x)[k] = fminf((&lo.x)[k], (&p.x)[k]); (&hi.x)[k] = fmaxf((&hi.x)[k], (&p.x)[k]); }
        }
        if (bmin) *bmin = lo;
        if (bmax) *bmax = hi;
        return true;
    }
    const ZMesh *m = z_mesh_get(d->mesh.mesh);
    if (!m) return false;
    ZVec3 lo = z_v3(1e30f, 1e30f, 1e30f), hi = z_v3(-1e30f, -1e30f, -1e30f);
    for (int c = 0; c < 8; c++) {
        ZVec3 p = z_mat4_point3(w, z_v3((c & 1) ? m->bounds_max.x : m->bounds_min.x, (c & 2) ? m->bounds_max.y : m->bounds_min.y, (c & 4) ? m->bounds_max.z : m->bounds_min.z));
        for (int k = 0; k < 3; k++) { (&lo.x)[k] = fminf((&lo.x)[k], (&p.x)[k]); (&hi.x)[k] = fmaxf((&hi.x)[k], (&p.x)[k]); }
    }
    if (bmin) *bmin = lo;
    if (bmax) *bmax = hi;
    return true;
}

ZEntity z_scene_pick_mesh(const ZScene *s, ZVec3 origin, ZVec3 dir, float *out) {
    ZEntity best = Z_NULL_ENTITY;
    float bd = 1e30f;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & (Z_COMP_MESH | Z_COMP_TERRAIN))) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        if (d->mask & Z_COMP_TERRAIN) {
            ZMat4 w = z_entity_world_matrix(s, e);
            float t;
            if (z_terrain_raycast(&d->terrain, w, z_mat4_inverse(w), origin, dir, 2000.0f, &t, NULL) && t < bd) { bd = t; best = e; }
            continue;
        }
        if (z_model_is_path(d->mesh.mesh)) {   /* models are picked by their bounding box */
            ZVec3 lo, hi;
            if (!z_entity_mesh_bounds(s, e, &lo, &hi)) continue;
            float t0 = 0, t1 = 1e30f;
            bool hit = true;
            for (int k = 0; k < 3 && hit; k++) {
                float o = (&origin.x)[k], dd = (&dir.x)[k];
                if (fabsf(dd) < 1e-8f) { if (o < (&lo.x)[k] || o > (&hi.x)[k]) hit = false; continue; }
                float ta = ((&lo.x)[k] - o) / dd, tb = ((&hi.x)[k] - o) / dd;
                if (ta > tb) { float tt = ta; ta = tb; tb = tt; }
                t0 = fmaxf(t0, ta); t1 = fminf(t1, tb);
                if (t0 > t1) hit = false;
            }
            if (hit && t0 < bd) { bd = t0; best = e; }
            continue;
        }
        const ZMesh *m = z_mesh_get(d->mesh.mesh);
        if (!m) continue;
        ZMat4 inv = z_mat4_inverse(z_entity_world_matrix(s, e));
        ZVec3 lo = z_mat4_point3(inv, origin), ld = z_mat4_dir3(inv, dir);   /* the direction is not renormalised: t stays in world units */
        float t = z_mesh_raycast(m, lo, ld);
        if (t > 0 && t < bd) { bd = t; best = e; }
    }
    if (out) *out = bd;
    return best;
}
