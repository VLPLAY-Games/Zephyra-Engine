#include "zephyra/mesh.h"
#include "zephyra/diagnostics.h"

#include <stdio.h>

#include "zephyra/gl.h"

static const char *k_prims[] = {"cube", "sphere", "plane", "quad", "cylinder", "capsule", "cone"};
int z_mesh_primitive_count(void) { return (int)Z_ARRAY_LEN(k_prims); }
const char *z_mesh_primitive_name(int i) { return i >= 0 && i < z_mesh_primitive_count() ? k_prims[i] : ""; }

/* ------------------------------------------------------------------ builder */

typedef struct Builder { ZVertex3 *v; uint32_t *i; int nv, ni, capv, capi; } Builder;

static void b_vert(Builder *b, float x, float y, float z, float nx, float ny, float nz, float u, float v) {
    if (b->nv == b->capv) { b->capv = b->capv ? b->capv * 2 : 256; b->v = z_realloc(b->v, sizeof(ZVertex3) * (size_t)b->capv); }
    ZVertex3 *q = &b->v[b->nv++];
    memset(q, 0, sizeof *q);
    q->pos[0] = x; q->pos[1] = y; q->pos[2] = z;
    q->normal[0] = nx; q->normal[1] = ny; q->normal[2] = nz;
    q->uv[0] = u; q->uv[1] = v;
}

static void b_tri(Builder *b, int a, int c, int d) {
    if (b->ni + 3 > b->capi) { b->capi = b->capi ? b->capi * 2 : 512; b->i = z_realloc(b->i, sizeof(uint32_t) * (size_t)b->capi); }
    b->i[b->ni++] = (uint32_t)a; b->i[b->ni++] = (uint32_t)c; b->i[b->ni++] = (uint32_t)d;
}

static void compute_tangents(ZMesh *m) {
    ZVec3 *tan = z_alloc(sizeof(ZVec3) * (size_t)m->vertex_count * 2), *bit = tan + m->vertex_count;
    for (int t = 0; t + 2 < m->index_count; t += 3) {
        ZVertex3 *a = &m->verts[m->indices[t]], *b = &m->verts[m->indices[t + 1]], *c = &m->verts[m->indices[t + 2]];
        ZVec3 e1 = z_v3(b->pos[0] - a->pos[0], b->pos[1] - a->pos[1], b->pos[2] - a->pos[2]);
        ZVec3 e2 = z_v3(c->pos[0] - a->pos[0], c->pos[1] - a->pos[1], c->pos[2] - a->pos[2]);
        float du1 = b->uv[0] - a->uv[0], dv1 = b->uv[1] - a->uv[1], du2 = c->uv[0] - a->uv[0], dv2 = c->uv[1] - a->uv[1];
        float det = du1 * dv2 - du2 * dv1;
        if (fabsf(det) < 1e-12f) continue;
        float r = 1.0f / det;
        ZVec3 T = z_v3_mul(z_v3_sub(z_v3_mul(e1, dv2), z_v3_mul(e2, dv1)), r), B = z_v3_mul(z_v3_sub(z_v3_mul(e2, du1), z_v3_mul(e1, du2)), r);
        for (int k = 0; k < 3; k++) {
            uint32_t vi = m->indices[t + k];
            tan[vi] = z_v3_add(tan[vi], T);
            bit[vi] = z_v3_add(bit[vi], B);
        }
    }
    for (int i = 0; i < m->vertex_count; i++) {
        ZVertex3 *v = &m->verts[i];
        ZVec3 n = z_v3(v->normal[0], v->normal[1], v->normal[2]), t = tan[i];
        t = z_v3_sub(t, z_v3_mul(n, z_v3_dot(n, t)));   /* Gram-Schmidt */
        if (z_v3_len(t) < 1e-8f) {   /* no UVs: any perpendicular vector */
            t = fabsf(n.y) < 0.9f ? z_v3_cross(n, z_v3(0, 1, 0)) : z_v3_cross(n, z_v3(1, 0, 0));
        }
        t = z_v3_norm(t);
        v->tangent[0] = t.x; v->tangent[1] = t.y; v->tangent[2] = t.z;
        v->tangent[3] = z_v3_dot(z_v3_cross(n, t), bit[i]) < 0 ? -1.0f : 1.0f;
    }
    z_free(tan);
}

static void finish_bounds(ZMesh *m) {
    m->bounds_min = z_v3(1e30f, 1e30f, 1e30f);
    m->bounds_max = z_v3(-1e30f, -1e30f, -1e30f);
    for (int i = 0; i < m->vertex_count; i++)
        for (int k = 0; k < 3; k++) {
            float v = m->verts[i].pos[k];
            if (v < (&m->bounds_min.x)[k]) (&m->bounds_min.x)[k] = v;
            if (v > (&m->bounds_max.x)[k]) (&m->bounds_max.x)[k] = v;
        }
    if (!m->vertex_count) m->bounds_min = m->bounds_max = z_v3(0, 0, 0);
    uint64_t hash=UINT64_C(14695981039346656037);
    const unsigned char *data=(const unsigned char *)m->verts;
    for(size_t i=0;i<sizeof(ZVertex3)*(size_t)m->vertex_count;i++) { hash^=data[i]; hash*=UINT64_C(1099511628211); }
    data=(const unsigned char *)m->indices;
    for(size_t i=0;i<sizeof(uint32_t)*(size_t)m->index_count;i++) { hash^=data[i]; hash*=UINT64_C(1099511628211); }
    m->content_hash=hash;
}

static ZMesh *from_builder(Builder *b, const char *name) {
    ZMesh *m = z_alloc(sizeof *m);
    snprintf(m->path, sizeof m->path, "%s", name);
    m->verts = b->v; m->indices = b->i; m->vertex_count = b->nv; m->index_count = b->ni;
    compute_tangents(m);
    finish_bounds(m);
    return m;
}

static void add_face(Builder *b, ZVec3 c, ZVec3 u, ZVec3 v, ZVec3 n) {   /* quad centred at c with half-axes u, v and normal n */
    int base = b->nv;
    b_vert(b, c.x - u.x - v.x, c.y - u.y - v.y, c.z - u.z - v.z, n.x, n.y, n.z, 0, 0);
    b_vert(b, c.x + u.x - v.x, c.y + u.y - v.y, c.z + u.z - v.z, n.x, n.y, n.z, 1, 0);
    b_vert(b, c.x + u.x + v.x, c.y + u.y + v.y, c.z + u.z + v.z, n.x, n.y, n.z, 1, 1);
    b_vert(b, c.x - u.x + v.x, c.y - u.y + v.y, c.z - u.z + v.z, n.x, n.y, n.z, 0, 1);
    b_tri(b, base, base + 1, base + 2);
    b_tri(b, base, base + 2, base + 3);
}

static void build_sphere(Builder *b, float r, float y_off, int seg, int rings, bool upper_only, bool lower_only) {
    int base = b->nv;
    int r0 = lower_only ? rings / 2 : 0, r1 = upper_only ? rings / 2 : rings;
    int cols = seg + 1;
    for (int ri = r0; ri <= r1; ri++) {
        float phi = (float)ri / (float)rings * Z_PI, y = cosf(phi), rr = sinf(phi);
        for (int s = 0; s <= seg; s++) {
            float th = (float)s / (float)seg * 2 * Z_PI, x = cosf(th) * rr, z = sinf(th) * rr;
            b_vert(b, x * r, y * r + y_off, z * r, x, y, z, (float)s / (float)seg, (float)ri / (float)rings);
        }
    }
    for (int ri = 0; ri < r1 - r0; ri++)
        for (int s = 0; s < seg; s++) {
            int a = base + ri * cols + s, c = a + cols;
            b_tri(b, a, a + 1, c);
            b_tri(b, a + 1, c + 1, c);
        }
}

static void build_cylinder(Builder *b, float r, float h, int seg, bool caps, float top_r) {
    int base = b->nv;
    for (int s = 0; s <= seg; s++) {
        float th = (float)s / (float)seg * 2 * Z_PI, x = cosf(th), z = sinf(th);
        float slope = r - top_r, ny = slope / sqrtf(slope * slope + h * h), nl = 1.0f / sqrtf(1 + ny * ny);
        b_vert(b, x * r, -h * 0.5f, z * r, x * nl, ny * nl, z * nl, (float)s / (float)seg, 0);
        b_vert(b, x * top_r, h * 0.5f, z * top_r, x * nl, ny * nl, z * nl, (float)s / (float)seg, 1);
    }
    for (int s = 0; s < seg; s++) {
        int a = base + s * 2;
        b_tri(b, a, a + 1, a + 2);
        b_tri(b, a + 1, a + 3, a + 2);
    }
    if (!caps) return;
    for (int cap = 0; cap < 2; cap++) {
        float y = cap ? h * 0.5f : -h * 0.5f, rad = cap ? top_r : r, ny = cap ? 1.0f : -1.0f;
        if (rad <= 1e-5f) continue;
        int c = b->nv;
        b_vert(b, 0, y, 0, 0, ny, 0, 0.5f, 0.5f);
        for (int s = 0; s <= seg; s++) {
            float th = (float)s / (float)seg * 2 * Z_PI;
            b_vert(b, cosf(th) * rad, y, sinf(th) * rad, 0, ny, 0, 0.5f + cosf(th) * 0.5f, 0.5f + sinf(th) * 0.5f);
        }
        for (int s = 0; s < seg; s++) { if (cap) b_tri(b, c, c + 2 + s, c + 1 + s); else b_tri(b, c, c + 1 + s, c + 2 + s); }
    }
}

static ZMesh *make_primitive(const char *name) {
    Builder b = {0};
    if (!strcmp(name, "cube")) {
        add_face(&b, z_v3(0, 0, 0.5f), z_v3(0.5f, 0, 0), z_v3(0, 0.5f, 0), z_v3(0, 0, 1));
        add_face(&b, z_v3(0, 0, -0.5f), z_v3(-0.5f, 0, 0), z_v3(0, 0.5f, 0), z_v3(0, 0, -1));
        add_face(&b, z_v3(0.5f, 0, 0), z_v3(0, 0, -0.5f), z_v3(0, 0.5f, 0), z_v3(1, 0, 0));
        add_face(&b, z_v3(-0.5f, 0, 0), z_v3(0, 0, 0.5f), z_v3(0, 0.5f, 0), z_v3(-1, 0, 0));
        add_face(&b, z_v3(0, 0.5f, 0), z_v3(0.5f, 0, 0), z_v3(0, 0, -0.5f), z_v3(0, 1, 0));
        add_face(&b, z_v3(0, -0.5f, 0), z_v3(0.5f, 0, 0), z_v3(0, 0, 0.5f), z_v3(0, -1, 0));
    } else if (!strcmp(name, "plane")) {
        add_face(&b, z_v3(0, 0, 0), z_v3(0.5f, 0, 0), z_v3(0, 0, -0.5f), z_v3(0, 1, 0));
    } else if (!strcmp(name, "quad")) {
        add_face(&b, z_v3(0, 0, 0), z_v3(0.5f, 0, 0), z_v3(0, 0.5f, 0), z_v3(0, 0, 1));
    } else if (!strcmp(name, "sphere")) {
        build_sphere(&b, 0.5f, 0, 32, 16, false, false);
    } else if (!strcmp(name, "cylinder")) {
        build_cylinder(&b, 0.5f, 1.0f, 32, true, 0.5f);
    } else if (!strcmp(name, "cone")) {
        build_cylinder(&b, 0.5f, 1.0f, 32, true, 0.0f);
    } else if (!strcmp(name, "capsule")) {   /* radius 0.5, total height 2: cylinder of height 1 plus two hemispheres */
        build_cylinder(&b, 0.5f, 1.0f, 32, false, 0.5f);
        build_sphere(&b, 0.5f, 0.5f, 32, 16, true, false);
        build_sphere(&b, 0.5f, -0.5f, 32, 16, false, true);
    } else {
        return NULL;
    }
    return from_builder(&b, name);
}

/* --------------------------------------------------------------------- OBJ */

typedef struct Idx { int v, t, n; } Idx;

static Idx parse_idx(const char *s, int nv, int nt, int nn) {
    Idx r = {0, 0, 0};
    int a = 0, b2 = 0, c = 0;
    if (strstr(s, "//")) sscanf(s, "%d//%d", &a, &c);
    else if (sscanf(s, "%d/%d/%d", &a, &b2, &c) < 2) sscanf(s, "%d", &a);
    r.v = a < 0 ? nv + a + 1 : a;
    r.t = b2 < 0 ? nt + b2 + 1 : b2;
    r.n = c < 0 ? nn + c + 1 : c;
    return r;
}

bool z_mesh_load_obj(ZMesh *m, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text) return false;
    float *P = NULL, *T = NULL, *N = NULL;
    int np = 0, nt = 0, nn = 0, cp = 0, ct = 0, cn = 0;
    Builder b = {0};
    bool have_normals = true;
    char *save = NULL;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        while (*line == ' ' || *line == '\t') line++;
        if (line[0] == 'v' && line[1] == ' ') {
            if (np == cp) { cp = cp ? cp * 2 : 256; P = z_realloc(P, sizeof(float) * 3 * (size_t)cp); }
            sscanf(line + 2, "%f %f %f", &P[np * 3], &P[np * 3 + 1], &P[np * 3 + 2]); np++;
        } else if (line[0] == 'v' && line[1] == 't') {
            if (nt == ct) { ct = ct ? ct * 2 : 256; T = z_realloc(T, sizeof(float) * 2 * (size_t)ct); }
            sscanf(line + 3, "%f %f", &T[nt * 2], &T[nt * 2 + 1]); nt++;
        } else if (line[0] == 'v' && line[1] == 'n') {
            if (nn == cn) { cn = cn ? cn * 2 : 256; N = z_realloc(N, sizeof(float) * 3 * (size_t)cn); }
            sscanf(line + 3, "%f %f %f", &N[nn * 3], &N[nn * 3 + 1], &N[nn * 3 + 2]); nn++;
        } else if (line[0] == 'f' && line[1] == ' ') {
            Idx face[32];
            int fc = 0;
            char *sv = NULL;
            for (char *tok = strtok_r(line + 2, " \t", &sv); tok && fc < 32; tok = strtok_r(NULL, " \t", &sv)) face[fc++] = parse_idx(tok, np, nt, nn);
            int base = b.nv;
            for (int k = 0; k < fc; k++) {
                Idx x = face[k];
                if (x.v < 1 || x.v > np) { x.v = 1; }
                const float *p = &P[(x.v - 1) * 3];
                const float *n = x.n >= 1 && x.n <= nn ? &N[(x.n - 1) * 3] : NULL;
                const float *t = x.t >= 1 && x.t <= nt ? &T[(x.t - 1) * 2] : NULL;
                if (!n) have_normals = false;
                b_vert(&b, p[0], p[1], p[2], n ? n[0] : 0, n ? n[1] : 0, n ? n[2] : 0, t ? t[0] : 0, t ? 1.0f - t[1] : 0);
            }
            for (int k = 1; k + 1 < fc; k++) b_tri(&b, base, base + k, base + k + 1);
        }
    }
    z_free(text); z_free(P); z_free(T); z_free(N);
    if (!b.nv || !b.ni) { z_free(b.v); z_free(b.i); return false; }
    if (!have_normals) {   /* flat normals per triangle (vertices are not shared between faces here) */
        for (int t = 0; t + 2 < b.ni; t += 3) {
            ZVertex3 *a = &b.v[b.i[t]], *c = &b.v[b.i[t + 1]], *d = &b.v[b.i[t + 2]];
            ZVec3 e1 = z_v3(c->pos[0] - a->pos[0], c->pos[1] - a->pos[1], c->pos[2] - a->pos[2]), e2 = z_v3(d->pos[0] - a->pos[0], d->pos[1] - a->pos[1], d->pos[2] - a->pos[2]);
            ZVec3 n = z_v3_norm(z_v3_cross(e1, e2));
            ZVertex3 *vs[3] = {a, c, d};
            for (int k = 0; k < 3; k++) { vs[k]->normal[0] = n.x; vs[k]->normal[1] = n.y; vs[k]->normal[2] = n.z; }
        }
    }
    memset(m, 0, sizeof *m);
    snprintf(m->path, sizeof m->path, "%s", path);
    m->verts = b.v; m->indices = b.i; m->vertex_count = b.nv; m->index_count = b.ni;
    compute_tangents(m);
    finish_bounds(m);
    return true;
}

/* ---------------------------------------------------------------- GL + cache */

void z_mesh_free(ZMesh *m) {
    if (!m) return;
    if (m->vao) { glDeleteVertexArrays(1, &m->vao); glDeleteBuffers(1, &m->vbo); glDeleteBuffers(1, &m->ibo); if (m->svbo) glDeleteBuffers(1, &m->svbo); }
    if (m->instance_vbo) glDeleteBuffers(1, &m->instance_vbo);
    z_free(m->skin_joints); z_free(m->skin_weights);
    z_free(m->verts); z_free(m->indices); z_free(m);
}

ZMesh *z_mesh_create(const float *pos, const float *nrm, const float *uv, int vc, const uint32_t *idx, int ic) {
    ZMesh *m = z_alloc(sizeof *m);
    m->verts = z_alloc(sizeof(ZVertex3) * (size_t)(vc ? vc : 1));
    m->indices = z_alloc(sizeof(uint32_t) * (size_t)(ic ? ic : 1));
    m->vertex_count = vc; m->index_count = ic;
    memcpy(m->indices, idx, sizeof(uint32_t) * (size_t)ic);
    for (int i = 0; i < vc; i++) {
        memcpy(m->verts[i].pos, pos + i * 3, sizeof(float) * 3);
        if (nrm) memcpy(m->verts[i].normal, nrm + i * 3, sizeof(float) * 3);
        if (uv) memcpy(m->verts[i].uv, uv + i * 2, sizeof(float) * 2);
    }
    if (!nrm) {   /* smooth normals: accumulate face normals */
        for (int t = 0; t + 2 < ic; t += 3) {
            ZVertex3 *a = &m->verts[idx[t]], *b = &m->verts[idx[t + 1]], *c = &m->verts[idx[t + 2]];
            ZVec3 n = z_v3_cross(z_v3(b->pos[0] - a->pos[0], b->pos[1] - a->pos[1], b->pos[2] - a->pos[2]), z_v3(c->pos[0] - a->pos[0], c->pos[1] - a->pos[1], c->pos[2] - a->pos[2]));
            ZVertex3 *vs[3] = {a, b, c};
            for (int k = 0; k < 3; k++) { vs[k]->normal[0] += n.x; vs[k]->normal[1] += n.y; vs[k]->normal[2] += n.z; }
        }
        for (int i = 0; i < vc; i++) { ZVec3 n = z_v3_norm(z_v3(m->verts[i].normal[0], m->verts[i].normal[1], m->verts[i].normal[2])); m->verts[i].normal[0] = n.x; m->verts[i].normal[1] = n.y; m->verts[i].normal[2] = n.z; }
    }
    compute_tangents(m);
    finish_bounds(m);
    return m;
}

static void upload_mesh(const ZMesh *cm) {
    ZMesh *m = (ZMesh *)cm;
    if (!m->vao) {
        glGenVertexArrays(1, &m->vao);
        glGenBuffers(1, &m->vbo);
        glGenBuffers(1, &m->ibo);
        glBindVertexArray(m->vao);
        glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(ZVertex3) * (size_t)m->vertex_count), m->verts, GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(sizeof(uint32_t) * (size_t)m->index_count), m->indices, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ZVertex3), (const void *)offsetof(ZVertex3, pos));
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ZVertex3), (const void *)offsetof(ZVertex3, normal));
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(ZVertex3), (const void *)offsetof(ZVertex3, uv));
        glEnableVertexAttribArray(6); glVertexAttribPointer(6, 2, GL_FLOAT, GL_FALSE, sizeof(ZVertex3), (const void *)offsetof(ZVertex3, light_uv));
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(ZVertex3), (const void *)offsetof(ZVertex3, tangent));
        if (m->skin_joints && m->skin_weights) {
            float *sk = z_alloc(sizeof(float) * 8 * (size_t)m->vertex_count);
            for (int i = 0; i < m->vertex_count; i++) { memcpy(sk + i * 8, m->skin_joints + i * 4, sizeof(float) * 4); memcpy(sk + i * 8 + 4, m->skin_weights + i * 4, sizeof(float) * 4); }
            glGenBuffers(1, &m->svbo);
            glBindBuffer(GL_ARRAY_BUFFER, m->svbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(float) * 8 * (size_t)m->vertex_count), sk, GL_STATIC_DRAW);
            z_free(sk);
            glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(float) * 8, (const void *)0);
            glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(float) * 8, (const void *)(sizeof(float) * 4));
        }
    }
 }
void z_mesh_draw(const ZMesh *cm) {
    upload_mesh(cm); const ZMesh *m=cm;
    glBindVertexArray(m->vao);
#if !defined(NDEBUG) || defined(ZEPHYRA_EDITOR_DIAGNOSTICS)
    z_debug_draw(m->index_count,1);
#endif
    glDrawElements(GL_TRIANGLES, m->index_count, GL_UNSIGNED_INT, 0);
    glBindVertexArray(0);
}

typedef struct Entry { ZMesh *m; bool failed; char key[256]; } Entry;
static Entry *g_cache;
static int g_count, g_cap;

const ZMesh *z_mesh_get(const char *key) {
    if (!key || !key[0]) return NULL;
    for (int i = 0; i < g_count; i++) if (!strcmp(g_cache[i].key, key)) return g_cache[i].failed ? NULL : g_cache[i].m;
    if (g_count == g_cap) { g_cap = g_cap ? g_cap * 2 : 32; g_cache = z_realloc(g_cache, sizeof(Entry) * (size_t)g_cap); }
    Entry *e = &g_cache[g_count++];
    memset(e, 0, sizeof *e);
    snprintf(e->key, sizeof e->key, "%s", key);
    if (!strncmp(key, "primitive:", 10)) e->m = make_primitive(key + 10);
    else {
        ZMesh *m = z_alloc(sizeof *m);
        if (z_mesh_load_obj(m, key)) e->m = m; else z_free(m);
    }
    if (!e->m) { e->failed = true; Z_ERROR("Mesh '%s' cannot be loaded", key); }
    return e->m;
}

void z_mesh_cache_clear(void) {
    for (int i = 0; i < g_count; i++) z_mesh_free(g_cache[i].m);
    z_free(g_cache);
    g_cache = NULL; g_count = g_cap = 0;
}

void z_mesh_invalidate(const char *path) {
    for (int i = 0; i < g_count; i++)
        if (!strcmp(g_cache[i].key, path)) { z_mesh_free(g_cache[i].m); g_cache[i] = g_cache[--g_count]; return; }
}

float z_mesh_raycast(const ZMesh *m, ZVec3 o, ZVec3 d) {
    float best = -1;
    for (int t = 0; t + 2 < m->index_count; t += 3) {
        const float *a = m->verts[m->indices[t]].pos, *b = m->verts[m->indices[t + 1]].pos, *c = m->verts[m->indices[t + 2]].pos;
        ZVec3 e1 = z_v3(b[0] - a[0], b[1] - a[1], b[2] - a[2]), e2 = z_v3(c[0] - a[0], c[1] - a[1], c[2] - a[2]);
        ZVec3 p = z_v3_cross(d, e2);
        float det = z_v3_dot(e1, p);
        ZVec3 face = z_v3_cross(e1, e2);
        if (z_v3_dot(face, face) < 1e-12f || fabsf(det) < 1e-10f) continue;   /* degenerate (pole) triangles */
        float inv = 1.0f / det;
        ZVec3 tv = z_v3(o.x - a[0], o.y - a[1], o.z - a[2]);
        float u = z_v3_dot(tv, p) * inv;
        if (u < 0 || u > 1) continue;
        ZVec3 q = z_v3_cross(tv, e1);
        float v = z_v3_dot(d, q) * inv;
        if (v < 0 || u + v > 1) continue;
        float tt = z_v3_dot(e2, q) * inv;
        if (tt > 1e-5f && (best < 0 || tt < best)) best = tt;
    }
    return best;
}

void z_mesh_draw_instanced(const ZMesh *cm,const ZMeshInstance *instances,int count) {
    if(!cm||!instances||count<1) return;
    upload_mesh(cm); ZMesh *m=(ZMesh *)cm; glBindVertexArray(m->vao);
    if(!m->instance_vbo) glGenBuffers(1,&m->instance_vbo);
    glBindBuffer(GL_ARRAY_BUFFER,m->instance_vbo);
    glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(sizeof *instances*(size_t)count),instances,GL_STREAM_DRAW);
    for(int k=0;k<4;k++) {
        glEnableVertexAttribArray((GLuint)(7+k)); glVertexAttribPointer((GLuint)(7+k),4,GL_FLOAT,GL_FALSE,sizeof *instances,(const void *)(sizeof(float)*(size_t)k*4)); glVertexAttribDivisor((GLuint)(7+k),1);
    }
    glEnableVertexAttribArray(11); glVertexAttribPointer(11,4,GL_FLOAT,GL_FALSE,sizeof *instances,(const void *)offsetof(ZMeshInstance,color)); glVertexAttribDivisor(11,1);
#if !defined(NDEBUG) || defined(ZEPHYRA_EDITOR_DIAGNOSTICS)
    z_debug_draw(m->index_count,count);
#endif
    glDrawElementsInstanced(GL_TRIANGLES,m->index_count,GL_UNSIGNED_INT,NULL,count);
    for(int k=7;k<=11;k++) { glDisableVertexAttribArray((GLuint)k); glVertexAttribDivisor((GLuint)k,0); }
    glBindVertexArray(0);
}
ZMesh *z_mesh_merge(const ZMesh *const *meshes,const ZMat4 *models,int count) {
    if(!meshes||!models||count<1) return NULL;
    int vertices=0,indices=0;
    for(int i=0;i<count;i++) {
        if(!meshes[i]||meshes[i]->skin_joints||meshes[i]->vertex_count>1000000-vertices||meshes[i]->index_count>3000000-indices) return NULL;
        vertices+=meshes[i]->vertex_count; indices+=meshes[i]->index_count;
    }
    ZMesh *out=z_alloc(sizeof *out); out->vertex_count=vertices; out->index_count=indices;
    out->verts=z_alloc(sizeof(ZVertex3)*(size_t)vertices); out->indices=z_alloc(sizeof(uint32_t)*(size_t)indices);
    int base=0,offset=0;
    for(int i=0;i<count;i++) {
        const ZMesh *mesh=meshes[i]; ZMat4 world=models[i],inverse=z_mat4_inverse(world);
        float determinant=world.m[0]*(world.m[5]*world.m[10]-world.m[6]*world.m[9])-world.m[4]*(world.m[1]*world.m[10]-world.m[2]*world.m[9])+world.m[8]*(world.m[1]*world.m[6]-world.m[2]*world.m[5]);
        if(!isfinite(determinant)||fabsf(determinant)<1e-10f) { z_mesh_free(out); return NULL; }
        for(int v=0;v<mesh->vertex_count;v++) {
            ZVertex3 *dst=&out->verts[base+v]; *dst=mesh->verts[v];
            ZVec3 p=z_mat4_point3(world,z_v3(dst->pos[0],dst->pos[1],dst->pos[2])); memcpy(dst->pos,&p,sizeof p);
            ZVec3 n=z_v3_norm(z_v3(inverse.m[0]*dst->normal[0]+inverse.m[1]*dst->normal[1]+inverse.m[2]*dst->normal[2],inverse.m[4]*dst->normal[0]+inverse.m[5]*dst->normal[1]+inverse.m[6]*dst->normal[2],inverse.m[8]*dst->normal[0]+inverse.m[9]*dst->normal[1]+inverse.m[10]*dst->normal[2])); memcpy(dst->normal,&n,sizeof n);
            ZVec3 t=z_v3_norm(z_mat4_dir3(world,z_v3(dst->tangent[0],dst->tangent[1],dst->tangent[2]))); memcpy(dst->tangent,&t,sizeof t); dst->tangent[3]*=determinant<0?-1:1;
        }
        for(int k=0;k<mesh->index_count;k++) out->indices[offset+k]=mesh->indices[k]+(uint32_t)base;
        /* Match the source draw's winding even under a reflected transform. */
        base+=mesh->vertex_count; offset+=mesh->index_count;
    }
    finish_bounds(out); return out;
}
