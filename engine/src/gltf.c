#include "zephyra/model.h"

#include <stdio.h>

/* ---------------------------------------------------------------- tiny JSON */

typedef enum JType { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct J { JType t; double num; char *str; struct J **items; char **keys; int count; } J;

static void skip_ws(const char **p) { while (**p == ' ' || **p == '\t' || **p == '\n' || **p == '\r') (*p)++; }

static J *j_new(JType t) { J *j = z_alloc(sizeof *j); j->t = t; return j; }

static void j_push(J *j, const char *key, J *v) {
    j->items = z_realloc(j->items, sizeof(J *) * (size_t)(j->count + 1));
    j->items[j->count] = v;
    if (j->t == J_OBJ) {
        j->keys = z_realloc(j->keys, sizeof(char *) * (size_t)(j->count + 1));
        size_t n = strlen(key);
        j->keys[j->count] = z_alloc(n + 1);
        memcpy(j->keys[j->count], key, n);
    }
    j->count++;
}

static char *parse_string(const char **p) {
    (*p)++;
    size_t cap = 32, n = 0;
    char *out = z_alloc(cap);
    while (**p && **p != '"') {
        char c = *(*p)++;
        if (c == '\\' && **p) {
            char e = *(*p)++;
            if (e == 'n') c = '\n'; else if (e == 't') c = '\t'; else if (e == 'r') c = '\r'; else if (e == 'u') { unsigned cp = 0; sscanf(*p, "%4x", &cp); *p += 4; c = cp < 128 ? (char)cp : '?'; } else c = e;
        }
        if (n + 2 > cap) { cap *= 2; out = z_realloc(out, cap); }
        out[n++] = c;
    }
    if (**p == '"') (*p)++;
    out[n] = 0;
    return out;
}

static J *parse_value(const char **p, int depth) {
    skip_ws(p);
    if (depth > 64 || !**p) return NULL;
    if (**p == '{') {
        J *o = j_new(J_OBJ);
        (*p)++;
        for (;;) {
            skip_ws(p);
            if (**p == '}') { (*p)++; break; }
            if (**p != '"') return o;
            char *k = parse_string(p);
            skip_ws(p);
            if (**p == ':') (*p)++;
            J *v = parse_value(p, depth + 1);
            if (v) j_push(o, k, v);
            z_free(k);
            skip_ws(p);
            if (**p == ',') (*p)++;
        }
        return o;
    }
    if (**p == '[') {
        J *a = j_new(J_ARR);
        (*p)++;
        for (;;) {
            skip_ws(p);
            if (**p == ']') { (*p)++; break; }
            J *v = parse_value(p, depth + 1);
            if (!v) break;
            j_push(a, NULL, v);
            skip_ws(p);
            if (**p == ',') (*p)++;
        }
        return a;
    }
    if (**p == '"') { J *s = j_new(J_STR); s->str = parse_string(p); return s; }
    if (!strncmp(*p, "true", 4)) { *p += 4; J *b = j_new(J_BOOL); b->num = 1; return b; }
    if (!strncmp(*p, "false", 5)) { *p += 5; return j_new(J_BOOL); }
    if (!strncmp(*p, "null", 4)) { *p += 4; return j_new(J_NULL); }
    char *end;
    double d = strtod(*p, &end);
    if (end == *p) return NULL;
    *p = end;
    J *n = j_new(J_NUM);
    n->num = d;
    return n;
}

static void j_free(J *j) {
    if (!j) return;
    for (int i = 0; i < j->count; i++) { j_free(j->items[i]); if (j->keys) z_free(j->keys[i]); }
    z_free(j->items); z_free(j->keys); z_free(j->str); z_free(j);
}

static const J *jget(const J *o, const char *key) {
    if (!o || o->t != J_OBJ) return NULL;
    for (int i = 0; i < o->count; i++) if (!strcmp(o->keys[i], key)) return o->items[i];
    return NULL;
}
static const J *jat(const J *a, int i) { return a && a->t == J_ARR && i >= 0 && i < a->count ? a->items[i] : NULL; }
static double jnum(const J *j, double def) { return j && j->t == J_NUM ? j->num : def; }
static int jint(const J *j, int def) { return (int)jnum(j, def); }
static const char *jstr(const J *j) { return j && j->t == J_STR ? j->str : NULL; }
static int jcount(const J *j) { return j && (j->t == J_ARR || j->t == J_OBJ) ? j->count : 0; }

/* -------------------------------------------------------------------- base64 */

static unsigned char *base64_decode(const char *s, size_t *out_len) {
    size_t n = strlen(s);
    unsigned char *out = z_alloc(n / 4 * 3 + 4);
    size_t o = 0;
    unsigned acc = 0;
    int bits = 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
        if (v < 0) continue;
        acc = (acc << 6) | (unsigned)v;
        bits += 6;
        if (bits >= 8) { bits -= 8; out[o++] = (unsigned char)(acc >> bits); }
    }
    *out_len = o;
    return out;
}

/* ------------------------------------------------------------------- loader */

typedef struct Buf { unsigned char *data; size_t size; } Buf;

typedef struct Ctx {
    bool cpu_only;
    const J *root;
    Buf *bufs; int nbufs;
    char dir[256];
    const unsigned char *glb_bin; size_t glb_bin_size;
} Ctx;

static unsigned char *load_uri(const Ctx *c, const char *uri, size_t *size) {
    if (!strncmp(uri, "data:", 5)) {
        const char *comma = strchr(uri, ',');
        return comma ? base64_decode(comma + 1, size) : NULL;
    }
    char path[600];
    snprintf(path, sizeof path, "%s%s", c->dir, uri);
    for (char *q = path; *q; q++) if (*q == '%' && q[1] == '2' && q[2] == '0') { *q = ' '; memmove(q + 1, q + 3, strlen(q + 3) + 1); }
    return (unsigned char *)z_read_file(path, size);
}

static const unsigned char *view_data(const Ctx *c, int view, size_t *size, int *stride) {
    const J *v = jat(jget(c->root, "bufferViews"), view);
    if (!v) return NULL;
    int b = jint(jget(v, "buffer"), 0);
    if (b < 0 || b >= c->nbufs || !c->bufs[b].data) return NULL;
    size_t off = (size_t)jnum(jget(v, "byteOffset"), 0), len = (size_t)jnum(jget(v, "byteLength"), 0);
    if (off + len > c->bufs[b].size) return NULL;
    if (size) *size = len;
    if (stride) *stride = jint(jget(v, "byteStride"), 0);
    return c->bufs[b].data + off;
}

static int comp_count(const char *t) {
    static const struct { const char *n; int c; } k[] = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT2", 4}, {"MAT3", 9}, {"MAT4", 16}};
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) if (!strcmp(t, k[i].n)) return k[i].c;
    return 0;
}

/* Reads an accessor as floats (integers converted, normalised ones scaled). Returns the element count; *out is z_alloc'd. */
static int read_accessor(const Ctx *c, int acc, float **out, int *comps_out) {
    const J *a = jat(jget(c->root, "accessors"), acc);
    if (!a) return 0;
    int count = jint(jget(a, "count"), 0), ctype = jint(jget(a, "componentType"), 5126), comps = comp_count(jstr(jget(a, "type")) ? jstr(jget(a, "type")) : "");
    bool norm = jget(a, "normalized") && jget(a, "normalized")->num != 0;
    if (!count || !comps) return 0;
    float *dst = z_alloc(sizeof(float) * (size_t)count * (size_t)comps);
    int csize = ctype == 5126 || ctype == 5125 ? 4 : ctype == 5122 || ctype == 5123 ? 2 : 1;
    const J *bv = jget(a, "bufferView");
    if (bv) {
        size_t vs;
        int stride;
        const unsigned char *base = view_data(c, jint(bv, 0), &vs, &stride);
        if (!base) { z_free(dst); return 0; }
        base += (size_t)jnum(jget(a, "byteOffset"), 0);
        int elem = csize * comps, step = stride > 0 ? stride : elem;
        for (int i = 0; i < count; i++) {
            const unsigned char *e = base + (size_t)i * (size_t)step;
            for (int k = 0; k < comps; k++) {
                const unsigned char *q = e + k * csize;
                float v;
                switch (ctype) {
                case 5126: memcpy(&v, q, 4); break;
                case 5125: { uint32_t u; memcpy(&u, q, 4); v = (float)u; break; }
                case 5123: { uint16_t u; memcpy(&u, q, 2); v = norm ? (float)u / 65535.0f : (float)u; break; }
                case 5122: { int16_t u; memcpy(&u, q, 2); v = norm ? fmaxf((float)u / 32767.0f, -1.0f) : (float)u; break; }
                case 5121: v = norm ? (float)*q / 255.0f : (float)*q; break;
                default: v = norm ? fmaxf((float)(signed char)*q / 127.0f, -1.0f) : (float)(signed char)*q; break;
                }
                dst[i * comps + k] = v;
            }
        }
    }
    *out = dst;
    if (comps_out) *comps_out = comps;
    return count;
}

static void quat_to_mat(const float *q, ZVec3 t, ZVec3 s, ZMat4 *m) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    *m = z_mat4_identity();
    m->m[0] = (1 - 2 * (y * y + z * z)) * s.x; m->m[1] = (2 * (x * y + z * w)) * s.x; m->m[2] = (2 * (x * z - y * w)) * s.x;
    m->m[4] = (2 * (x * y - z * w)) * s.y; m->m[5] = (1 - 2 * (x * x + z * z)) * s.y; m->m[6] = (2 * (y * z + x * w)) * s.y;
    m->m[8] = (2 * (x * z + y * w)) * s.z; m->m[9] = (2 * (y * z - x * w)) * s.z; m->m[10] = (1 - 2 * (x * x + y * y)) * s.z;
    m->m[12] = t.x; m->m[13] = t.y; m->m[14] = t.z;
}

static void mat_to_quat(ZMat4 m, ZVec3 *t, ZVec3 *s, float *q) {
    *t = z_v3(m.m[12], m.m[13], m.m[14]);
    *s = z_v3(z_v3_len(z_v3(m.m[0], m.m[1], m.m[2])), z_v3_len(z_v3(m.m[4], m.m[5], m.m[6])), z_v3_len(z_v3(m.m[8], m.m[9], m.m[10])));
    float r00 = m.m[0] / s->x, r10 = m.m[1] / s->x, r20 = m.m[2] / s->x, r01 = m.m[4] / s->y, r11 = m.m[5] / s->y, r21 = m.m[6] / s->y, r02 = m.m[8] / s->z, r12 = m.m[9] / s->z, r22 = m.m[10] / s->z;
    float tr = r00 + r11 + r22;
    if (tr > 0) { float k = sqrtf(tr + 1) * 2; q[3] = 0.25f * k; q[0] = (r21 - r12) / k; q[1] = (r02 - r20) / k; q[2] = (r10 - r01) / k; }
    else if (r00 > r11 && r00 > r22) { float k = sqrtf(1 + r00 - r11 - r22) * 2; q[3] = (r21 - r12) / k; q[0] = 0.25f * k; q[1] = (r01 + r10) / k; q[2] = (r02 + r20) / k; }
    else if (r11 > r22) { float k = sqrtf(1 + r11 - r00 - r22) * 2; q[3] = (r02 - r20) / k; q[0] = (r01 + r10) / k; q[1] = 0.25f * k; q[2] = (r12 + r21) / k; }
    else { float k = sqrtf(1 + r22 - r00 - r11) * 2; q[3] = (r10 - r01) / k; q[0] = (r02 + r20) / k; q[1] = (r12 + r21) / k; q[2] = 0.25f * k; }
}

bool z_model_is_path(const char *p) {
    size_t n = strlen(p);
    return (n > 5 && !strcasecmp(p + n - 5, ".gltf")) || (n > 4 && !strcasecmp(p + n - 4, ".glb"));
}

static ZTexture *load_texture(ZModel *m, const Ctx *c, int tex_index) {
    if (c->cpu_only) return NULL;
    const J *tex = jat(jget(c->root, "textures"), tex_index);
    const J *img = jat(jget(c->root, "images"), jint(jget(tex, "source"), -1));
    if (!img) return NULL;
    size_t size = 0;
    unsigned char *data = NULL;
    bool owned = false;
    if (jget(img, "uri")) { data = load_uri(c, jstr(jget(img, "uri")) ? jstr(jget(img, "uri")) : "", &size); owned = true; }
    else if (jget(img, "bufferView")) { const unsigned char *v = view_data(c, jint(jget(img, "bufferView"), 0), &size, NULL); data = (unsigned char *)v; }
    if (!data) return NULL;
    int w, h;
    unsigned char *px = z_image_decode_rgba(data, size, &w, &h);
    if (owned) z_free(data);
    if (!px) return NULL;
    m->textures = z_realloc(m->textures, sizeof(ZTexture) * (size_t)(m->texture_count + 1));
    m->textures[m->texture_count] = z_texture_create_ex(px, w, h, (ZTextureImport){true, true, true});
    z_image_free(px);
    return &m->textures[m->texture_count++];   /* pointers into the array are fixed up after loading */
}

void z_model_free(ZModel *m) {
    if (!m) return;
    for (int i = 0; i < m->part_count; i++) z_mesh_free(m->parts[i].mesh);
    for (int i = 0; i < m->texture_count; i++) z_texture_destroy(&m->textures[i]);
    for (int i = 0; i < m->anim_count; i++) {
        for (int k = 0; k < m->anims[i].channel_count; k++) { z_free(m->anims[i].channels[k].times); z_free(m->anims[i].channels[k].values); }
        z_free(m->anims[i].channels);
    }
    z_free(m->parts); z_free(m->nodes); z_free(m->skins); z_free(m->anims); z_free(m->textures); z_free(m);
}

static ZModel *model_load(const char *path, bool cpu_only) {
    size_t size;
    unsigned char *file = (unsigned char *)z_read_file(path, &size);
    if (!file) return NULL;
    Ctx c;
    memset(&c, 0, sizeof c); c.cpu_only = cpu_only;
    const char *slash = strrchr(path, '/');
    if (slash) { size_t n = (size_t)(slash - path) + 1; if (n >= sizeof c.dir) n = sizeof c.dir - 1; memcpy(c.dir, path, n); }
    const char *json = (const char *)file;
    if (size >= 12 && !memcmp(file, "glTF", 4)) {   /* binary container: JSON chunk then BIN chunk */
        size_t pos = 12;
        json = NULL;
        while (pos + 8 <= size) {
            uint32_t len, type;
            memcpy(&len, file + pos, 4); memcpy(&type, file + pos + 4, 4);
            if (pos + 8 + len > size) break;
            if (type == 0x4E4F534Au) { char *j = z_alloc(len + 1); memcpy(j, file + pos + 8, len); json = j; }
            else if (type == 0x004E4942u) { c.glb_bin = file + pos + 8; c.glb_bin_size = len; }
            pos += 8 + ((len + 3) & ~3u);
        }
        if (!json) { z_free(file); return NULL; }
    }
    const char *cur = json;
    J *root = parse_value(&cur, 0);
    if (json != (const char *)file) z_free((void *)json);
    if (!root || root->t != J_OBJ) { j_free(root); z_free(file); return NULL; }
    c.root = root;
    const J *bufs = jget(root, "buffers");
    c.nbufs = jcount(bufs);
    c.bufs = z_alloc(sizeof(Buf) * (size_t)(c.nbufs + 1));
    for (int i = 0; i < c.nbufs; i++) {
        const J *b = jat(bufs, i);
        if (jget(b, "uri")) c.bufs[i].data = load_uri(&c, jstr(jget(b, "uri")) ? jstr(jget(b, "uri")) : "", &c.bufs[i].size);
        else if (c.glb_bin) { c.bufs[i].data = z_alloc(c.glb_bin_size + 1); memcpy(c.bufs[i].data, c.glb_bin, c.glb_bin_size); c.bufs[i].size = c.glb_bin_size; }
    }

    ZModel *m = z_alloc(sizeof *m);
    snprintf(m->path, sizeof m->path, "%s", path);
    /* nodes */
    const J *nodes = jget(root, "nodes");
    m->node_count = jcount(nodes);
    m->nodes = z_alloc(sizeof(ZModelNode) * (size_t)(m->node_count + 1));
    for (int i = 0; i < m->node_count; i++) m->nodes[i].parent = -1;
    for (int i = 0; i < m->node_count; i++) {
        const J *n = jat(nodes, i);
        ZModelNode *nd = &m->nodes[i];
        snprintf(nd->name, sizeof nd->name, "%s", jstr(jget(n, "name")) ? jstr(jget(n, "name")) : "");
        nd->t = z_v3(0, 0, 0); nd->s = z_v3(1, 1, 1); nd->r[0] = nd->r[1] = nd->r[2] = 0; nd->r[3] = 1;
        const J *mat = jget(n, "matrix");
        if (mat && jcount(mat) == 16) {
            ZMat4 mm;
            for (int k = 0; k < 16; k++) mm.m[k] = (float)jnum(jat(mat, k), 0);
            mat_to_quat(mm, &nd->t, &nd->s, nd->r);
        }
        const J *t = jget(n, "translation"), *r = jget(n, "rotation"), *s = jget(n, "scale");
        if (jcount(t) == 3) nd->t = z_v3((float)jnum(jat(t, 0), 0), (float)jnum(jat(t, 1), 0), (float)jnum(jat(t, 2), 0));
        if (jcount(r) == 4) for (int k = 0; k < 4; k++) nd->r[k] = (float)jnum(jat(r, k), k == 3 ? 1 : 0);
        if (jcount(s) == 3) nd->s = z_v3((float)jnum(jat(s, 0), 1), (float)jnum(jat(s, 1), 1), (float)jnum(jat(s, 2), 1));
        const J *ch = jget(n, "children");
        for (int k = 0; k < jcount(ch); k++) { int ci = jint(jat(ch, k), -1); if (ci >= 0 && ci < m->node_count) m->nodes[ci].parent = i; }
    }
    /* skins */
    const J *skins = jget(root, "skins");
    m->skin_count = jcount(skins);
    m->skins = z_alloc(sizeof(ZModelSkin) * (size_t)(m->skin_count + 1));
    for (int i = 0; i < m->skin_count; i++) {
        const J *sk = jat(skins, i), *joints = jget(sk, "joints");
        ZModelSkin *ms = &m->skins[i];
        ms->joint_count = jcount(joints) > Z_MODEL_MAX_JOINTS ? Z_MODEL_MAX_JOINTS : jcount(joints);
        for (int k = 0; k < ms->joint_count; k++) { ms->joints[k] = jint(jat(joints, k), 0); ms->inverse_bind[k] = z_mat4_identity(); }
        float *ib;
        int comps;
        if (jget(sk, "inverseBindMatrices") && read_accessor(&c, jint(jget(sk, "inverseBindMatrices"), 0), &ib, &comps) >= ms->joint_count && comps == 16) {
            for (int k = 0; k < ms->joint_count; k++) memcpy(ms->inverse_bind[k].m, ib + k * 16, sizeof(float) * 16);
            z_free(ib);
        }
    }
    /* mesh parts: one per primitive of every node that references a mesh */
    const J *meshes = jget(root, "meshes"), *materials = jget(root, "materials");
    for (int ni = 0; ni < m->node_count; ni++) {
        const J *n = jat(nodes, ni);
        const J *mj = jat(meshes, jint(jget(n, "mesh"), -1));
        if (!mj) continue;
        int skin = jget(n, "skin") ? jint(jget(n, "skin"), -1) : -1;
        const J *prims = jget(mj, "primitives");
        for (int pi = 0; pi < jcount(prims); pi++) {
            const J *pr = jat(prims, pi), *at = jget(pr, "attributes");
            if (jint(jget(pr, "mode"), 4) != 4 || !jget(at, "POSITION")) continue;
            float *pos = NULL, *nrm = NULL, *uv = NULL, *jts = NULL, *wts = NULL, *tmp = NULL;
            int comps, nv = read_accessor(&c, jint(jget(at, "POSITION"), 0), &pos, &comps);
            if (!nv || comps != 3) { z_free(pos); continue; }
            if (jget(at, "NORMAL") && read_accessor(&c, jint(jget(at, "NORMAL"), 0), &nrm, &comps) != nv) { z_free(nrm); nrm = NULL; }
            if (jget(at, "TEXCOORD_0") && read_accessor(&c, jint(jget(at, "TEXCOORD_0"), 0), &uv, &comps) != nv) { z_free(uv); uv = NULL; }
            if (skin >= 0 && jget(at, "JOINTS_0") && jget(at, "WEIGHTS_0")) {
                if (read_accessor(&c, jint(jget(at, "JOINTS_0"), 0), &jts, &comps) != nv) { z_free(jts); jts = NULL; }
                if (read_accessor(&c, jint(jget(at, "WEIGHTS_0"), 0), &wts, &comps) != nv) { z_free(wts); wts = NULL; }
            }
            uint32_t *idx;
            int ni_count;
            if (jget(pr, "indices") && read_accessor(&c, jint(jget(pr, "indices"), 0), &tmp, &comps) > 0) {
                ni_count = jint(jget(jat(jget(root, "accessors"), jint(jget(pr, "indices"), 0)), "count"), 0);
                idx = z_alloc(sizeof(uint32_t) * (size_t)ni_count);
                for (int k = 0; k < ni_count; k++) idx[k] = (uint32_t)tmp[k];
                z_free(tmp);
            } else { ni_count = nv; idx = z_alloc(sizeof(uint32_t) * (size_t)nv); for (int k = 0; k < nv; k++) idx[k] = (uint32_t)k; }
            ni_count -= ni_count % 3;
            if (uv) for (int k = 0; k < nv; k++) {}   /* glTF uv origin is top-left like our images: no flip needed */
            ZMesh *mesh = z_mesh_create(pos, nrm, uv, nv, idx, ni_count);
            mesh->skin_joints = jts; mesh->skin_weights = wts;
            snprintf(mesh->path, sizeof mesh->path, "%s#%d.%d", path, ni, pi);
            z_free(pos); z_free(nrm); z_free(uv); z_free(idx);
            m->parts = z_realloc(m->parts, sizeof(ZModelPart) * (size_t)(m->part_count + 1));
            ZModelPart *part = &m->parts[m->part_count++];
            memset(part, 0, sizeof *part);
            part->mesh = mesh; part->node = ni; part->skin = jts && wts ? skin : -1;
            part->mat.color = Z_COLOR_WHITE; part->mat.roughness = 0.8f; part->mat.metallic = 0.0f; part->mat.uv_scale = (ZVec2){1, 1};
            part->mat.cast_shadow = part->mat.receive_shadow = true;
            const J *mat = jat(materials, jint(jget(pr, "material"), -1));
            if (mat) {
                const J *pbr = jget(mat, "pbrMetallicRoughness"), *bc = jget(pbr, "baseColorFactor"), *em = jget(mat, "emissiveFactor");
                if (jcount(bc) == 4) part->mat.color = (ZColor){(float)jnum(jat(bc, 0), 1), (float)jnum(jat(bc, 1), 1), (float)jnum(jat(bc, 2), 1), (float)jnum(jat(bc, 3), 1)};
                part->mat.metallic = (float)jnum(jget(pbr, "metallicFactor"), 1.0);
                part->mat.roughness = (float)jnum(jget(pbr, "roughnessFactor"), 1.0);
                if (jcount(em) == 3) part->mat.emissive = (ZColor){(float)jnum(jat(em, 0), 0), (float)jnum(jat(em, 1), 0), (float)jnum(jat(em, 2), 0), 1.0f};
                part->mat.double_sided = jget(mat, "doubleSided") && jget(mat, "doubleSided")->num != 0;
                const J *bt = jget(pbr, "baseColorTexture"), *nt = jget(mat, "normalTexture");
                if (bt) part->color_tex = (ZTexture *)(intptr_t)(jint(jget(bt, "index"), -1) + 1);   /* resolved below (indices into a texture table) */
                if (nt) part->normal_tex = (ZTexture *)(intptr_t)(jint(jget(nt, "index"), -1) + 1);
            }
        }
    }
    /* textures: decode lazily-referenced ones once */
    int ntex = jcount(jget(root, "textures"));
    ZTexture **table = z_alloc(sizeof(ZTexture *) * (size_t)(ntex + 1));
    int *slot = z_alloc(sizeof(int) * (size_t)(ntex + 1));
    for (int i = 0; i < ntex; i++) slot[i] = -1;
    for (int i = 0; i < m->part_count; i++) {
        ZTexture **fields[2] = {&m->parts[i].color_tex, &m->parts[i].normal_tex};
        for (int f = 0; f < 2; f++) {
            int idx = (int)(intptr_t)*fields[f] - 1;
            *fields[f] = NULL;
            if (idx < 0 || idx >= ntex) continue;
            if (slot[idx] < 0) { ZTexture *t = load_texture(m, &c, idx); slot[idx] = t ? m->texture_count - 1 : -2; }
            if (slot[idx] >= 0) *fields[f] = (ZTexture *)(intptr_t)(slot[idx] + 1);
        }
    }
    for (int i = 0; i < m->part_count; i++) {   /* now that the array no longer moves, turn slots into pointers */
        ZTexture **fields[2] = {&m->parts[i].color_tex, &m->parts[i].normal_tex};
        for (int f = 0; f < 2; f++) if (*fields[f]) *fields[f] = &m->textures[(int)(intptr_t)*fields[f] - 1];
    }
    z_free(table); z_free(slot);
    /* animations */
    const J *anims = jget(root, "animations");
    m->anim_count = jcount(anims);
    m->anims = z_alloc(sizeof(ZModelAnim) * (size_t)(m->anim_count + 1));
    for (int i = 0; i < m->anim_count; i++) {
        const J *an = jat(anims, i), *samplers = jget(an, "samplers"), *chans = jget(an, "channels");
        ZModelAnim *ma = &m->anims[i];
        snprintf(ma->name, sizeof ma->name, "%s", jstr(jget(an, "name")) ? jstr(jget(an, "name")) : "");
        if (!ma->name[0]) snprintf(ma->name, sizeof ma->name, "Animation%d", i);
        ma->channels = z_alloc(sizeof(ZModelChannel) * (size_t)(jcount(chans) + 1));
        for (int k = 0; k < jcount(chans); k++) {
            const J *ch = jat(chans, k), *tg = jget(ch, "target"), *sm = jat(samplers, jint(jget(ch, "sampler"), -1));
            const char *path = jstr(jget(tg, "path"));
            if (!sm || !path || !jget(tg, "node")) continue;
            int pidx = !strcmp(path, "translation") ? 0 : !strcmp(path, "rotation") ? 1 : !strcmp(path, "scale") ? 2 : -1;
            if (pidx < 0) continue;
            float *times, *vals;
            int c1, c2, nt = read_accessor(&c, jint(jget(sm, "input"), 0), &times, &c1), nvv = read_accessor(&c, jint(jget(sm, "output"), 0), &vals, &c2);
            const char *interp = jstr(jget(sm, "interpolation"));
            bool cubic = interp && !strcmp(interp, "CUBICSPLINE");
            if (!nt || !nvv || (cubic ? nvv != nt * 3 : nvv != nt)) { z_free(times); z_free(vals); continue; }
            ZModelChannel *mc = &ma->channels[ma->channel_count++];
            mc->node = jint(jget(tg, "node"), 0); mc->path = pidx; mc->linear = !(interp && !strcmp(interp, "STEP")); mc->count = nt;
            mc->times = times;
            int stride = pidx == 1 ? 4 : 3;
            mc->values = z_alloc(sizeof(float) * (size_t)nt * (size_t)stride);
            for (int q = 0; q < nt; q++) memcpy(mc->values + q * stride, vals + (cubic ? q * 3 + 1 : q) * stride, sizeof(float) * (size_t)stride);
            z_free(vals);
            if (times[nt - 1] > ma->duration) ma->duration = times[nt - 1];
        }
    }
    /* bounds at the bind pose */
    ZMat4 *world = z_alloc(sizeof(ZMat4) * (size_t)(m->node_count + 1));
    z_model_pose(m, -1, 0, false, world);
    m->bounds_min = z_v3(1e30f, 1e30f, 1e30f); m->bounds_max = z_v3(-1e30f, -1e30f, -1e30f);
    for (int i = 0; i < m->part_count; i++) {
        const ZMesh *me = m->parts[i].mesh;
        ZMat4 pw = m->parts[i].skin >= 0 ? z_mat4_identity() : world[m->parts[i].node];
        for (int k = 0; k < 8; k++) {
            ZVec3 p = z_mat4_point3(pw, z_v3((k & 1) ? me->bounds_max.x : me->bounds_min.x, (k & 2) ? me->bounds_max.y : me->bounds_min.y, (k & 4) ? me->bounds_max.z : me->bounds_min.z));
            for (int a = 0; a < 3; a++) { (&m->bounds_min.x)[a] = fminf((&m->bounds_min.x)[a], (&p.x)[a]); (&m->bounds_max.x)[a] = fmaxf((&m->bounds_max.x)[a], (&p.x)[a]); }
        }
    }
    if (!m->part_count) m->bounds_min = m->bounds_max = z_v3(0, 0, 0);
    z_free(world);
    for (int i = 0; i < c.nbufs; i++) z_free(c.bufs[i].data);
    z_free(c.bufs);
    j_free(root);
    z_free(file);
    if (!m->part_count) { z_model_free(m); return NULL; }
    return m;
}

ZModel *z_model_load(const char *path) { return model_load(path, false); }
ZModel *z_model_load_cpu(const char *path) { return model_load(path, true); }

/* ---------------------------------------------------------------------- pose */

static void sample_channel(const ZModelChannel *ch, float t, float *out) {
    int stride = ch->path == 1 ? 4 : 3;
    if (t <= ch->times[0] || ch->count == 1) { memcpy(out, ch->values, sizeof(float) * (size_t)stride); return; }
    if (t >= ch->times[ch->count - 1]) { memcpy(out, ch->values + (ch->count - 1) * stride, sizeof(float) * (size_t)stride); return; }
    int i = 0;
    while (i + 1 < ch->count && ch->times[i + 1] <= t) i++;
    float span = ch->times[i + 1] - ch->times[i], f = span > 1e-9f ? (t - ch->times[i]) / span : 0;
    const float *a = ch->values + i * stride, *b = a + stride;
    if (!ch->linear) { memcpy(out, a, sizeof(float) * (size_t)stride); return; }
    if (ch->path == 1) {   /* shortest-path normalised lerp of quaternions */
        float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], sg = d < 0 ? -1.0f : 1.0f, l = 0;
        for (int k = 0; k < 4; k++) { out[k] = a[k] * (1 - f) + b[k] * f * sg; l += out[k] * out[k]; }
        l = sqrtf(l) > 1e-9f ? 1.0f / sqrtf(l) : 1;
        for (int k = 0; k < 4; k++) out[k] *= l;
    } else for (int k = 0; k < 3; k++) out[k] = a[k] + (b[k] - a[k]) * f;
}

void z_model_pose(const ZModel *m, int anim, float time, bool loop, ZMat4 *out) {
    ZVec3 *T = z_alloc(sizeof(ZVec3) * (size_t)(m->node_count * 2 + 1)), *S = T + m->node_count;
    float *R = z_alloc(sizeof(float) * 4 * (size_t)(m->node_count + 1));
    for (int i = 0; i < m->node_count; i++) { T[i] = m->nodes[i].t; S[i] = m->nodes[i].s; memcpy(R + i * 4, m->nodes[i].r, sizeof(float) * 4); }
    if (anim >= 0 && anim < m->anim_count) {
        const ZModelAnim *a = &m->anims[anim];
        if (a->duration > 0) time = loop ? fmodf(time, a->duration) : fminf(time, a->duration);
        if (time < 0) time = 0;
        for (int k = 0; k < a->channel_count; k++) {
            const ZModelChannel *ch = &a->channels[k];
            if (ch->node < 0 || ch->node >= m->node_count) continue;
            float v[4];
            sample_channel(ch, time, v);
            if (ch->path == 0) T[ch->node] = z_v3(v[0], v[1], v[2]);
            else if (ch->path == 2) S[ch->node] = z_v3(v[0], v[1], v[2]);
            else memcpy(R + ch->node * 4, v, sizeof v);
        }
    }
    bool *done = z_alloc((size_t)m->node_count + 1);
    for (int pass = 0; pass < m->node_count; pass++) {   /* parents before children whatever the node order */
        bool any = false;
        for (int i = 0; i < m->node_count; i++) {
            if (done[i]) continue;
            int p = m->nodes[i].parent;
            if (p >= 0 && !done[p]) continue;
            ZMat4 local;
            quat_to_mat(R + i * 4, T[i], S[i], &local);
            out[i] = p >= 0 ? z_mat4_mul(out[p], local) : local;
            done[i] = true; any = true;
        }
        if (!any) break;
    }
    z_free(done); z_free(T); z_free(R);
}

void z_model_skin_matrices(const ZModel *m, int skin, const ZMat4 *node_world, ZMat4 *out) {
    const ZModelSkin *sk = &m->skins[skin];
    for (int i = 0; i < sk->joint_count; i++) out[i] = z_mat4_mul(node_world[sk->joints[i]], sk->inverse_bind[i]);
}

int z_model_anim_index(const ZModel *m, const char *name) {
    for (int i = 0; i < m->anim_count; i++) if (!strcmp(m->anims[i].name, name)) return i;
    return -1;
}

/* --------------------------------------------------------------------- cache */

typedef struct Entry { char path[256]; ZModel *m; } Entry;
static Entry g_cache[32];
static int g_count;

const ZModel *z_model_get(const char *path) {
    if (!path || !path[0]) return NULL;
    for (int i = 0; i < g_count; i++) if (!strcmp(g_cache[i].path, path)) return g_cache[i].m;
    if (g_count >= 32) return NULL;
    Entry *e = &g_cache[g_count++];
    snprintf(e->path, sizeof e->path, "%s", path);
    e->m = z_model_load(path);
    if (!e->m) Z_ERROR("Model '%s' cannot be loaded", path);
    return e->m;
}

void z_model_cache_clear(void) {
    for (int i = 0; i < g_count; i++) z_model_free(g_cache[i].m);
    g_count = 0;
}

void z_models_update(ZScene *scene, float dt) {
    for (int i = 0; i < scene->count; i++) {
        ZEntityData *d = &scene->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_MESH) || !d->mesh.anim[0] || !d->mesh.anim_playing) continue;
        d->mesh.anim_time += dt * d->mesh.anim_speed;
        if (!d->mesh.anim_loop) {
            const ZModel *m = z_model_is_path(d->mesh.mesh) ? z_model_get(d->mesh.mesh) : NULL;
            int a = m ? z_model_anim_index(m, d->mesh.anim) : -1;
            if (a >= 0 && d->mesh.anim_time >= m->anims[a].duration) { d->mesh.anim_time = m->anims[a].duration; d->mesh.anim_playing = false; }
        }
    }
}
