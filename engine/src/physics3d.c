#include "zephyra/physics3d.h"
#include "zephyra/diagnostics.h"

#include <stdio.h>

#include "zephyra/terrain.h"

#define BAUMGARTE 0.2f
#define SLOP 0.005f
#define MAX_PUSH 4.0f

typedef ZVec3 V3;
typedef struct M3 { V3 c[3]; } M3;   /* columns */

static inline V3 v3(float x, float y, float z) { return (V3){x, y, z}; }
static inline V3 add(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V3 sub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V3 mul(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 cross(V3 a, V3 b) { return z_v3_cross(a, b); }
static inline float len(V3 a) { return sqrtf(dot(a, a)); }
static inline V3 norm(V3 a) { float l = len(a); return l > 1e-12f ? mul(a, 1.0f / l) : v3(0, 1, 0); }
static inline V3 m3_mul(M3 m, V3 v) { return add(add(mul(m.c[0], v.x), mul(m.c[1], v.y)), mul(m.c[2], v.z)); }
static inline V3 m3_tmul(M3 m, V3 v) { return v3(dot(m.c[0], v), dot(m.c[1], v), dot(m.c[2], v)); }
static inline float comp(V3 v, int i) { return (&v.x)[i]; }

typedef struct Body {
    ZEntity e;
    ZEntityData *d;
    V3 pos, center, scale;
    M3 R;
    V3 v, w;
    float inv_m;
    V3 inv_i;                /* local diagonal */
    int shape;
    V3 half;                 /* box */
    float radius, halfseg;   /* sphere / capsule */
    V3 off;                  /* collider offset in world axes (rotated with the body) */
    bool trigger, simulated, dynamic, main;
    float fric, rest;
    int layer;
    uint32_t mask;
    V3 freeze;               /* 1 = locked rotation axis (local) */
    bool terrain;
    ZMat4 world, inv;
} Body;

typedef struct Manifold { V3 n; V3 p[8]; float depth[8]; int count; } Manifold;

typedef struct Contact { int a, b; V3 n, p, ra, rb; float depth, pn, pt1, pt2, mn, mt1, mt2, bias; V3 t1, t2; float fric; } Contact;

static float bound_radius(const Body *b) {
    if (b->terrain) return 1e9f;
    if (b->shape == Z_SHAPE3_BOX) return len(b->half);
    if (b->shape == Z_SHAPE3_SPHERE) return b->radius;
    return b->radius + b->halfseg;
}

/* ---------------------------------------------------------------- narrow phase */

static void ball_ball(V3 ca, float ra, V3 cb, float rb, Manifold *m) {
    V3 d = sub(cb, ca);
    float dist = len(d), r = ra + rb;
    if (dist >= r) return;
    m->n = dist > 1e-6f ? mul(d, 1.0f / dist) : v3(0, 1, 0);
    m->depth[0] = r - dist;
    m->p[0] = add(ca, mul(m->n, ra - m->depth[0] * 0.5f));
    m->count = 1;
}

static V3 closest_on_segment(V3 a, V3 b, V3 p) {
    V3 ab = sub(b, a);
    float l2 = dot(ab, ab), t = l2 > 1e-12f ? z_clamp(dot(sub(p, a), ab) / l2, 0, 1) : 0;
    return add(a, mul(ab, t));
}

static void closest_segments(V3 p1, V3 q1, V3 p2, V3 q2, V3 *c1, V3 *c2) {
    V3 d1 = sub(q1, p1), d2 = sub(q2, p2), r = sub(p1, p2);
    float a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r), s, t;
    if (a <= 1e-12f && e <= 1e-12f) { *c1 = p1; *c2 = p2; return; }
    if (a <= 1e-12f) { s = 0; t = z_clamp(f / e, 0, 1); }
    else {
        float c = dot(d1, r);
        if (e <= 1e-12f) { t = 0; s = z_clamp(-c / a, 0, 1); }
        else {
            float b = dot(d1, d2), den = a * e - b * b;
            s = den > 1e-9f ? z_clamp((b * f - c * e) / den, 0, 1) : 0;
            t = (b * s + f) / e;
            if (t < 0) { t = 0; s = z_clamp(-c / a, 0, 1); }
            else if (t > 1) { t = 1; s = z_clamp((b - c) / a, 0, 1); }
        }
    }
    *c1 = add(p1, mul(d1, s));
    *c2 = add(p2, mul(d2, t));
}

static void capsule_ends(const Body *b, V3 *p, V3 *q) {
    V3 ax = mul(b->R.c[1], b->halfseg);
    *p = sub(b->center, ax);
    *q = add(b->center, ax);
}

/* sphere (centre c, radius r) against box B; normal points from the sphere to the box */
static bool sphere_box(V3 c, float r, const Body *B, Manifold *m, int slot) {
    V3 l = m3_tmul(B->R, sub(c, B->center));
    V3 cl = v3(z_clamp(l.x, -B->half.x, B->half.x), z_clamp(l.y, -B->half.y, B->half.y), z_clamp(l.z, -B->half.z, B->half.z));
    V3 d = sub(l, cl);
    float d2 = dot(d, d);
    V3 nl;
    float depth;
    if (d2 > 1e-10f) {
        if (d2 >= r * r) return false;
        float dist = sqrtf(d2);
        nl = mul(d, 1.0f / dist);       /* box -> sphere, local */
        depth = r - dist;
    } else {                            /* centre inside the box: leave through the nearest face */
        float best = 1e30f;
        int ax = 0;
        for (int i = 0; i < 3; i++) { float pen = comp(B->half, i) - fabsf(comp(l, i)); if (pen < best) { best = pen; ax = i; } }
        nl = v3(0, 0, 0);
        (&nl.x)[ax] = comp(l, ax) < 0 ? -1.0f : 1.0f;
        depth = r + best;
        cl = l; (&cl.x)[ax] = (&nl.x)[ax] * comp(B->half, ax);
    }
    m->n = mul(m3_mul(B->R, nl), -1.0f);   /* sphere -> box */
    m->depth[slot] = depth;
    m->p[slot] = add(B->center, m3_mul(B->R, cl));
    return true;
}

/* box-box: SAT with face clipping (after Box2D-lite / Bullet style reference + incident faces) */
static int clip_poly(V3 *in, int n, V3 pn, float off, V3 *out) {   /* keep dot(pn, p) <= off */
    int cnt = 0;
    for (int i = 0; i < n; i++) {
        V3 a = in[i], b = in[(i + 1) % n];
        float da = dot(pn, a) - off, db = dot(pn, b) - off;
        if (da <= 0 && cnt < 8) out[cnt++] = a;
        if (da * db < 0 && cnt < 8) out[cnt++] = add(a, mul(sub(b, a), da / (da - db)));
    }
    return cnt;
}

static void box_box(const Body *A, const Body *B, Manifold *m) {
    V3 d = sub(B->center, A->center);
    V3 ax[15];
    int nax = 0;
    for (int i = 0; i < 3; i++) ax[nax++] = A->R.c[i];
    for (int i = 0; i < 3; i++) ax[nax++] = B->R.c[i];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
        V3 c = cross(A->R.c[i], B->R.c[j]);
        float l = len(c);
        ax[nax++] = l > 1e-4f ? mul(c, 1.0f / l) : v3(0, 0, 0);
    }
    float best_face = 1e30f, best_edge = 1e30f;
    int face_i = -1, edge_i = -1;
    for (int k = 0; k < 15; k++) {
        V3 L = ax[k];
        if (k >= 6 && dot(L, L) < 0.5f) continue;
        float ra = 0, rb = 0;
        for (int i = 0; i < 3; i++) { ra += comp(A->half, i) * fabsf(dot(L, A->R.c[i])); rb += comp(B->half, i) * fabsf(dot(L, B->R.c[i])); }
        float pen = ra + rb - fabsf(dot(d, L));
        if (pen < 0) return;
        if (k < 6) { if (pen < best_face) { best_face = pen; face_i = k; } }
        else if (pen < best_edge) { best_edge = pen; edge_i = k; }
    }
    if (face_i < 0) return;
    bool use_edge = edge_i >= 0 && best_edge < best_face * 0.9f - 0.005f;
    if (use_edge) {
        V3 n = ax[edge_i];
        if (dot(n, d) < 0) n = mul(n, -1);
        int i = (edge_i - 6) / 3, j = (edge_i - 6) % 3;
        V3 pa = A->center, pb = B->center;
        for (int k = 0; k < 3; k++) {
            if (k != i) pa = add(pa, mul(A->R.c[k], dot(A->R.c[k], n) > 0 ? comp(A->half, k) : -comp(A->half, k)));
            if (k != j) pb = add(pb, mul(B->R.c[k], dot(B->R.c[k], n) > 0 ? -comp(B->half, k) : comp(B->half, k)));
        }
        V3 da = A->R.c[i], db = B->R.c[j], r = sub(pa, pb);
        float a = dot(da, da), e = dot(db, db), b = dot(da, db), c = dot(da, r), f = dot(db, r), den = a * e - b * b;
        float s = den > 1e-9f ? (b * f - c * e) / den : 0, t = (b * s + f) / e;
        V3 ca = add(pa, mul(da, s)), cb = add(pb, mul(db, t));
        m->n = n; m->depth[0] = best_edge; m->p[0] = mul(add(ca, cb), 0.5f); m->count = 1;
        return;
    }
    /* face contact */
    bool ref_is_a = face_i < 3;
    const Body *R = ref_is_a ? A : B, *I = ref_is_a ? B : A;
    int ri = face_i % 3;
    V3 nref = R->R.c[ri];
    V3 to_inc = ref_is_a ? d : mul(d, -1);   /* from reference towards incident */
    if (dot(nref, to_inc) < 0) nref = mul(nref, -1);
    /* incident face: the axis of I most anti-parallel to nref */
    int ii = 0;
    float worst = 2;
    for (int k = 0; k < 3; k++) { float dd = dot(I->R.c[k], nref); if (fabsf(dd) > fabsf(worst) || worst == 2) { if (worst == 2 || fabsf(dd) > fabsf(worst)) { worst = dd; ii = k; } } }
    V3 ninc = I->R.c[ii];
    if (dot(ninc, nref) > 0) ninc = mul(ninc, -1);
    int u = (ii + 1) % 3, w = (ii + 2) % 3;
    V3 fc = add(I->center, mul(ninc, comp(I->half, ii)));
    V3 poly[8] = {
        add(fc, add(mul(I->R.c[u], comp(I->half, u)), mul(I->R.c[w], comp(I->half, w)))), add(fc, sub(mul(I->R.c[u], comp(I->half, u)), mul(I->R.c[w], comp(I->half, w)))),
        sub(fc, add(mul(I->R.c[u], comp(I->half, u)), mul(I->R.c[w], comp(I->half, w)))), sub(fc, sub(mul(I->R.c[u], comp(I->half, u)), mul(I->R.c[w], comp(I->half, w))))};
    int n = 4;
    V3 tmp[8];
    for (int s = 1; s <= 2; s++) {   /* clip against the 4 side planes of the reference face */
        int k = (ri + s) % 3;
        for (int sign = -1; sign <= 1; sign += 2) {
            V3 pn = mul(R->R.c[k], (float)sign);
            n = clip_poly(poly, n, pn, dot(pn, R->center) + comp(R->half, k), tmp);
            memcpy(poly, tmp, sizeof(V3) * (size_t)n);
            if (n == 0) return;
        }
    }
    float ref_off = dot(nref, R->center) + comp(R->half, ri);
    m->count = 0;
    for (int i = 0; i < n && m->count < 4; i++) {
        float depth = ref_off - dot(nref, poly[i]);
        if (depth < 0) continue;
        m->p[m->count] = add(poly[i], mul(nref, depth * 0.5f));
        m->depth[m->count++] = depth;
    }
    m->n = ref_is_a ? nref : mul(nref, -1.0f);
}

static void collide(const Body *A, const Body *B, Manifold *m) {
    memset(m, 0, sizeof *m);
    int sa = A->shape, sb = B->shape;
    if (sa == Z_SHAPE3_BOX && sb == Z_SHAPE3_BOX) { box_box(A, B, m); return; }
    if (sa == Z_SHAPE3_SPHERE && sb == Z_SHAPE3_SPHERE) { ball_ball(A->center, A->radius, B->center, B->radius, m); return; }
    if (sa == Z_SHAPE3_CAPSULE && sb == Z_SHAPE3_CAPSULE) {
        V3 p1, q1, p2, q2, c1, c2;
        capsule_ends(A, &p1, &q1); capsule_ends(B, &p2, &q2);
        closest_segments(p1, q1, p2, q2, &c1, &c2);
        ball_ball(c1, A->radius, c2, B->radius, m);
        return;
    }
    if (sa != Z_SHAPE3_BOX && sb != Z_SHAPE3_BOX) {   /* sphere vs capsule */
        const Body *S = sa == Z_SHAPE3_SPHERE ? A : B, *C = sa == Z_SHAPE3_SPHERE ? B : A;
        V3 p, q;
        capsule_ends(C, &p, &q);
        V3 cp = closest_on_segment(p, q, S->center);
        if (sa == Z_SHAPE3_SPHERE) ball_ball(S->center, S->radius, cp, C->radius, m);
        else ball_ball(cp, C->radius, S->center, S->radius, m);
        return;
    }
    const Body *X = sa == Z_SHAPE3_BOX ? B : A, *Bx = sa == Z_SHAPE3_BOX ? A : B;   /* X = sphere or capsule, Bx = box */
    V3 pts[3];
    int np = 1;
    if (X->shape == Z_SHAPE3_SPHERE) pts[0] = X->center;
    else { V3 p, q; capsule_ends(X, &p, &q); pts[0] = p; pts[1] = mul(add(p, q), 0.5f); pts[2] = q; np = 3; }
    for (int i = 0; i < np; i++) {
        Manifold tm;
        memset(&tm, 0, sizeof tm);
        if (sphere_box(pts[i], X->radius, Bx, &tm, 0)) {
            m->n = tm.n; m->p[m->count] = tm.p[0]; m->depth[m->count++] = tm.depth[0];
        }
    }
    if (m->count && X == B) m->n = mul(m->n, -1.0f);   /* sphere_box normal points sphere -> box: flip when A is the box */
    /* with several points the normals may differ slightly: keep the one of the deepest point */
    if (np == 3 && m->count > 1) {
        int bi = 0;
        for (int i = 1; i < m->count; i++) if (m->depth[i] > m->depth[bi]) bi = i;
        Manifold tm;
        memset(&tm, 0, sizeof tm);
        if (sphere_box(pts[bi == 0 ? 0 : bi], X->radius, Bx, &tm, 0)) {}
    }
}

/* ---------------------------------------------------------------------- world */

void z_physics3d_init(ZPhysics3DWorld *w) {
    memset(w, 0, sizeof *w);
    w->gravity = v3(0, -9.81f, 0);
    w->iterations = 16;
    w->fixed_dt = 1.0f / 60.0f;
}

void z_physics3d_free(ZPhysics3DWorld *w) { z_free(w->events); z_free(w->pairs); z_free(w->prev_pairs); memset(w, 0, sizeof *w); }
void z_physics3d_reset(ZPhysics3DWorld *w) { w->accumulator = 0; w->event_count = w->pair_count = w->prev_count = 0; }

static void push_event(ZPhysics3DWorld *w, ZContactType t, ZEntity a, ZEntity b, bool trig) {
    if (w->event_count == w->event_cap) { w->event_cap = w->event_cap ? w->event_cap * 2 : 32; w->events = z_realloc(w->events, sizeof(ZContactEvent) * (size_t)w->event_cap); }
    w->events[w->event_count++] = (ZContactEvent){t, a, b, trig};
}

static void push_pair(ZPhysics3DWorld *w, ZEntity a, ZEntity b, bool trig) {
    if (a > b) { ZEntity t = a; a = b; b = t; }
    if (w->pair_count == w->pair_cap) { w->pair_cap = w->pair_cap ? w->pair_cap * 2 : 64; w->pairs = z_realloc(w->pairs, sizeof(ZPhysicsPair) * (size_t)w->pair_cap); }
    w->pairs[w->pair_count++] = (ZPhysicsPair){((uint64_t)a << 32) | b, trig};
}

static int cmp_pair(const void *x, const void *y) { uint64_t a = ((const ZPhysicsPair *)x)->key, b = ((const ZPhysicsPair *)y)->key; return a < b ? -1 : a > b; }

static M3 m3_from_matrix(ZMat4 m, V3 *scale) {
    M3 r;
    V3 s = v3(len(v3(m.m[0], m.m[1], m.m[2])), len(v3(m.m[4], m.m[5], m.m[6])), len(v3(m.m[8], m.m[9], m.m[10])));
    r.c[0] = mul(v3(m.m[0], m.m[1], m.m[2]), s.x > 1e-9f ? 1.0f / s.x : 1);
    r.c[1] = mul(v3(m.m[4], m.m[5], m.m[6]), s.y > 1e-9f ? 1.0f / s.y : 1);
    r.c[2] = mul(v3(m.m[8], m.m[9], m.m[10]), s.z > 1e-9f ? 1.0f / s.z : 1);
    *scale = s;
    return r;
}

static void update_center(Body *b) { b->center = add(b->pos, m3_mul(b->R, b->off)); }

static void gather(ZScene *scene, Body **out, int *count) {
    Body *bodies = z_alloc(sizeof(Body) * (size_t)(scene->count + 1));
    int n = 0;
    for (int i = 0; i < scene->count; i++) {
        ZEntityData *d = &scene->slots[i];
        if (!d->alive || !(d->mask & (Z_COMP_COLLIDER3D | Z_COMP_TERRAIN))) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(scene, e)) continue;
        Body *b = &bodies[n++];
        memset(b, 0, sizeof *b);
        b->e = e; b->d = d; b->main = true; b->mask = 0xFFFFFFFFu; b->fric = 0.5f;
        ZMat4 wm = z_entity_world_matrix(scene, e);
        b->R = m3_from_matrix(wm, &b->scale);
        b->pos = v3(wm.m[12], wm.m[13], wm.m[14]);
        if (d->mask & Z_COMP_TERRAIN) { b->terrain = true; b->shape = Z_SHAPE3_BOX; b->world = wm; b->inv = z_mat4_inverse(wm); update_center(b); continue; }
        const ZCollider3D *c = &d->collider3d;
        b->shape = c->shape;
        b->trigger = c->is_trigger;
        b->fric = c->friction; b->rest = c->restitution; b->layer = c->layer & 31; b->mask = c->mask;
        b->off = v3(c->offset.x * b->scale.x, c->offset.y * b->scale.y, c->offset.z * b->scale.z);
        b->half = v3(fabsf(c->size.x * b->scale.x) * 0.5f, fabsf(c->size.y * b->scale.y) * 0.5f, fabsf(c->size.z * b->scale.z) * 0.5f);
        b->radius = c->radius * (c->shape == Z_SHAPE3_CAPSULE ? fmaxf(b->scale.x, b->scale.z) : fmaxf(b->scale.x, fmaxf(b->scale.y, b->scale.z)));
        b->halfseg = fmaxf(0.0f, c->height * 0.5f * b->scale.y - b->radius);
        bool has_body = (d->mask & Z_COMP_BODY3D) != 0;
        if (has_body) { b->v = d->body3d.velocity; b->w = d->body3d.angular_velocity; }
        b->dynamic = has_body && d->body3d.type == Z_BODY_DYNAMIC;
        b->simulated = has_body && d->body3d.type != Z_BODY_STATIC;
        if (b->dynamic) {
            float mass = fmaxf(d->body3d.mass, 1e-4f);
            b->inv_m = 1.0f / mass;
            V3 I;
            if (b->shape == Z_SHAPE3_BOX) I = v3(mass / 3 * (b->half.y * b->half.y + b->half.z * b->half.z), mass / 3 * (b->half.x * b->half.x + b->half.z * b->half.z), mass / 3 * (b->half.x * b->half.x + b->half.y * b->half.y));
            else if (b->shape == Z_SHAPE3_SPHERE) { float i = 0.4f * mass * b->radius * b->radius; I = v3(i, i, i); }
            else { float r = b->radius, h = b->halfseg * 2, i1 = mass * (0.25f * r * r + h * h / 12.0f + 0.4f * r * r), i2 = 0.5f * mass * r * r; I = v3(i1, i2, i1); }
            b->inv_i = v3(I.x > 1e-9f ? 1 / I.x : 0, I.y > 1e-9f ? 1 / I.y : 0, I.z > 1e-9f ? 1 / I.z : 0);
            for (int k = 0; k < 3; k++) if (d->body3d.freeze_rot[k]) (&b->inv_i.x)[k] = 0;
        } else if (!b->simulated) { b->v = v3(0, 0, 0); b->w = v3(0, 0, 0); }
        update_center(b);
    }
    *out = bodies;
    *count = n;
}

static V3 inv_i_mul(const Body *b, V3 v) {   /* R * diag(invI) * R^T * v */
    V3 l = m3_tmul(b->R, v);
    return m3_mul(b->R, v3(l.x * b->inv_i.x, l.y * b->inv_i.y, l.z * b->inv_i.z));
}

static void apply_impulse(Body *b, V3 P, V3 r, float sign) {
    b->v = add(b->v, mul(P, sign * b->inv_m));
    b->w = add(b->w, inv_i_mul(b, mul(cross(r, P), sign)));
}

static V3 vel_at(const Body *b, V3 r) { return add(b->v, cross(b->w, r)); }

static void orthonormalize(M3 *R) {
    V3 x = norm(R->c[0]), z = norm(cross(x, R->c[1])), y = cross(z, x);
    R->c[0] = x; R->c[1] = y; R->c[2] = z;
}

typedef struct SweepItem { float min_x, max_x; int index; } SweepItem;
static int cmp_sweep(const void *x, const void *y) { const SweepItem *a = x, *b = y; return a->min_x < b->min_x ? -1 : a->min_x > b->min_x ? 1 : a->index - b->index; }

/* terrain contacts: sample the heightfield under the points of the other shape */
static void collide_terrain(const Body *T, const Body *O, Manifold *m) {
    memset(m, 0, sizeof *m);
    V3 pts[9];
    float rad = 0;
    int np = 0;
    if (O->shape == Z_SHAPE3_SPHERE) { pts[np++] = O->center; rad = O->radius; }
    else if (O->shape == Z_SHAPE3_CAPSULE) { V3 p, q; capsule_ends(O, &p, &q); pts[np++] = p; pts[np++] = mul(add(p, q), 0.5f); pts[np++] = q; rad = O->radius; }
    else for (int i = 0; i < 8; i++) pts[np++] = add(O->center, add(add(mul(O->R.c[0], (i & 1) ? O->half.x : -O->half.x), mul(O->R.c[1], (i & 2) ? O->half.y : -O->half.y)), mul(O->R.c[2], (i & 4) ? O->half.z : -O->half.z)));
    V3 n_sum = v3(0, 0, 0);
    for (int i = 0; i < np && m->count < 8; i++) {
        float h;
        V3 nrm;
        if (!z_terrain_sample(&T->d->terrain, T->world, T->inv, pts[i], &h, &nrm)) continue;
        float depth = h + rad - pts[i].y;
        if (depth <= 0) continue;
        m->p[m->count] = v3(pts[i].x, h, pts[i].z);
        m->depth[m->count++] = depth;
        n_sum = add(n_sum, nrm);
    }
    if (m->count) m->n = norm(n_sum);   /* from the terrain towards the object */
}

static void step(ZPhysics3DWorld *w, const ZScene *scene, Body *bodies, int n, float dt) {
    for (int i = 0; i < n; i++) {
        Body *b = &bodies[i];
        if (b->dynamic) {
            b->v = add(b->v, mul(w->gravity, b->d->body3d.gravity_scale * dt));
            b->v = mul(b->v, 1.0f / (1.0f + dt * b->d->body3d.linear_drag));
            b->w = mul(b->w, 1.0f / (1.0f + dt * b->d->body3d.angular_drag));
        }
        update_center(b);
    }
    Contact *cs = NULL;
    int cn = 0, cap = 0;
    SweepItem *sw = z_alloc(sizeof(SweepItem) * (size_t)(n + 1));
    int sn = 0;
    for (int i = 0; i < n; i++) { float r = bound_radius(&bodies[i]); sw[sn++] = (SweepItem){bodies[i].center.x - r, bodies[i].center.x + r, i}; }
    qsort(sw, (size_t)sn, sizeof(SweepItem), cmp_sweep);
    for (int si = 0; si < sn; si++)
        for (int sj = si + 1; sj < sn && sw[sj].min_x <= sw[si].max_x; sj++) {
            int i = sw[si].index < sw[sj].index ? sw[si].index : sw[sj].index, j = sw[si].index < sw[sj].index ? sw[sj].index : sw[si].index;
            Body *A = &bodies[i], *B = &bodies[j];
            if (!A->simulated && !B->simulated) continue;
            if (!((A->mask >> B->layer) & 1u) || !((B->mask >> A->layer) & 1u)) continue;
            if (!A->terrain && !B->terrain) {
                V3 dd = sub(B->center, A->center);
                float r = bound_radius(A) + bound_radius(B);
                if (dot(dd, dd) > r * r) continue;
            }
            if (z_entity_is_descendant(scene, A->e, B->e) || z_entity_is_descendant(scene, B->e, A->e)) continue;
            Manifold m;
            if (A->terrain) { collide_terrain(A, B, &m); }
            else if (B->terrain) { collide_terrain(B, A, &m); m.n = mul(m.n, -1.0f); }
            else collide(A, B, &m);
            if (!m.count) continue;
            bool trig = A->trigger || B->trigger;
            push_pair(w, A->e, B->e, trig);
            if (trig) continue;
            for (int k = 0; k < m.count; k++) {
                if (cn == cap) { cap = cap ? cap * 2 : 64; cs = z_realloc(cs, sizeof(Contact) * (size_t)cap); }
                Contact *c = &cs[cn++];
                memset(c, 0, sizeof *c);
                c->a = i; c->b = j; c->n = m.n; c->p = m.p[k]; c->depth = m.depth[k];
                c->fric = sqrtf(A->fric * B->fric);
                c->ra = sub(c->p, A->center); c->rb = sub(c->p, B->center);
                V3 t1 = fabsf(c->n.y) < 0.9f ? norm(cross(c->n, v3(0, 1, 0))) : norm(cross(c->n, v3(1, 0, 0)));
                c->t1 = t1; c->t2 = cross(c->n, t1);
                V3 dirs[3] = {c->n, c->t1, c->t2};
                float *ms[3] = {&c->mn, &c->mt1, &c->mt2};
                for (int q = 0; q < 3; q++) {
                    float kk = A->inv_m + B->inv_m + dot(cross(inv_i_mul(A, cross(c->ra, dirs[q])), c->ra), dirs[q]) + dot(cross(inv_i_mul(B, cross(c->rb, dirs[q])), c->rb), dirs[q]);
                    *ms[q] = kk > 0 ? 1.0f / kk : 0;
                }
                float push = c->depth - SLOP;
                c->bias = push > 0 ? fminf(BAUMGARTE * push / dt, MAX_PUSH) : 0;
                float vn = dot(sub(vel_at(B, c->rb), vel_at(A, c->ra)), c->n);
                float rest = fmaxf(A->rest, B->rest);
                if (vn < -1.5f) c->bias += -rest * vn;
            }
        }
    for (int it = 0; it < w->iterations; it++)
        for (int k = 0; k < cn; k++) {
            Contact *c = &cs[k];
            Body *A = &bodies[c->a], *B = &bodies[c->b];
            V3 dv = sub(vel_at(B, c->rb), vel_at(A, c->ra));
            float dpn = c->mn * (-dot(dv, c->n) + c->bias), old = c->pn;
            c->pn = fmaxf(old + dpn, 0.0f);
            V3 P = mul(c->n, c->pn - old);
            apply_impulse(A, P, c->ra, -1); apply_impulse(B, P, c->rb, 1);
            float mf = c->fric * c->pn;
            for (int q = 0; q < 2; q++) {
                V3 t = q ? c->t2 : c->t1;
                float *acc = q ? &c->pt2 : &c->pt1, m = q ? c->mt2 : c->mt1;
                dv = sub(vel_at(B, c->rb), vel_at(A, c->ra));
                float d = m * -dot(dv, t), o2 = *acc;
                *acc = z_clamp(o2 + d, -mf, mf);
                V3 Pt = mul(t, *acc - o2);
                apply_impulse(A, Pt, c->ra, -1); apply_impulse(B, Pt, c->rb, 1);
            }
        }
    z_free(cs);
    z_free(sw);
    for (int i = 0; i < n; i++) {
        Body *b = &bodies[i];
        if (!b->simulated) continue;
        b->center = add(b->center, mul(b->v, dt));
        V3 wv = b->w;
        float ang = len(wv) * dt;
        if (ang > 1e-9f) {   /* R' = R + skew(w) R dt, then re-orthonormalise */
            for (int k = 0; k < 3; k++) b->R.c[k] = add(b->R.c[k], mul(cross(wv, b->R.c[k]), dt));
            orthonormalize(&b->R);
        }
        b->pos = sub(b->center, m3_mul(b->R, b->off));
    }
}

static void write_back(ZScene *scene, Body *b) {
    ZEntityData *d = b->d;
    d->body3d.velocity = b->v;
    d->body3d.angular_velocity = b->w;
    ZMat4 wm = z_mat4_identity();
    wm.m[0] = b->R.c[0].x * b->scale.x; wm.m[1] = b->R.c[0].y * b->scale.x; wm.m[2] = b->R.c[0].z * b->scale.x;
    wm.m[4] = b->R.c[1].x * b->scale.y; wm.m[5] = b->R.c[1].y * b->scale.y; wm.m[6] = b->R.c[1].z * b->scale.y;
    wm.m[8] = b->R.c[2].x * b->scale.z; wm.m[9] = b->R.c[2].y * b->scale.z; wm.m[10] = b->R.c[2].z * b->scale.z;
    wm.m[12] = b->pos.x; wm.m[13] = b->pos.y; wm.m[14] = b->pos.z;
    ZMat4 pw = d->parent ? z_entity_world_matrix(scene, d->parent) : z_mat4_identity();
    ZMat4 local = z_mat4_mul(z_mat4_inverse_affine(pw), wm);
    ZVec3 p, e, s;
    z_mat4_decompose(local, &p, &e, &s);
    d->transform.position = z_v2(p.x, p.y); d->transform.z = p.z;
    d->transform.rot_x = e.x; d->transform.rot_y = e.y; d->transform.rotation = e.z;
}

void z_physics3d_update(ZPhysics3DWorld *w, ZScene *scene, float dt) {
    w->event_count = 0;
    w->accumulator += dt > 0.25f ? 0.25f : dt;
    if (w->accumulator < w->fixed_dt) return;
    Body *bodies;
    int n;
    gather(scene, &bodies, &n);
    w->pair_count = 0;
    while (w->accumulator >= w->fixed_dt) { step(w, scene, bodies, n, w->fixed_dt); w->accumulator -= w->fixed_dt; }
    for (int i = 0; i < n; i++) if (bodies[i].simulated) write_back(scene, &bodies[i]);
    z_free(bodies);

    if (w->pair_count > 1) qsort(w->pairs, (size_t)w->pair_count, sizeof(ZPhysicsPair), cmp_pair);
    int u = 0;
    for (int i = 0; i < w->pair_count; i++) {
        if (u > 0 && w->pairs[u - 1].key == w->pairs[i].key) w->pairs[u - 1].trigger |= w->pairs[i].trigger;
        else w->pairs[u++] = w->pairs[i];
    }
    w->pair_count = u;
    int i = 0, j = 0;
    while (i < w->pair_count || j < w->prev_count) {
        uint64_t cur = i < w->pair_count ? w->pairs[i].key : UINT64_MAX, old = j < w->prev_count ? w->prev_pairs[j].key : UINT64_MAX;
        if (i < w->pair_count && (j >= w->prev_count || cur < old)) { push_event(w, Z_CONTACT_ENTER, (ZEntity)(cur >> 32), (ZEntity)(cur & 0xFFFFFFFFu), w->pairs[i].trigger); i++; }
        else if (j < w->prev_count && (i >= w->pair_count || old < cur)) { push_event(w, Z_CONTACT_EXIT, (ZEntity)(old >> 32), (ZEntity)(old & 0xFFFFFFFFu), w->prev_pairs[j].trigger); j++; }
        else { i++; j++; }
    }
    if (w->prev_cap < w->pair_count) { w->prev_cap = w->pair_cap; w->prev_pairs = z_realloc(w->prev_pairs, sizeof(ZPhysicsPair) * (size_t)w->prev_cap); }
    if (w->pair_count > 0) memcpy(w->prev_pairs, w->pairs, sizeof(ZPhysicsPair) * (size_t)w->pair_count);
    w->prev_count = w->pair_count;
}

/* -------------------------------------------------------------------- queries */

static bool ray_sphere(V3 o, V3 d, V3 c, float r, float *t) {
    V3 oc = sub(o, c);
    float b = dot(oc, d), cc = dot(oc, oc) - r * r;
    if (cc > 0 && b > 0) return false;
    float disc = b * b - cc;
    if (disc < 0) return false;
    *t = fmaxf(0.0f, -b - sqrtf(disc));
    return true;
}

static bool ray_body(const Body *b, V3 o, V3 d, float max_dist, float *t_out, V3 *n_out) {
    if (b->terrain) {
        float t;
        V3 n;
        if (!z_terrain_raycast(&b->d->terrain, b->world, b->inv, o, d, max_dist, &t, &n)) return false;
        *t_out = t; *n_out = n;
        return true;
    }
    float t = 0;
    if (b->shape == Z_SHAPE3_SPHERE) {
        if (!ray_sphere(o, d, b->center, b->radius, &t) || t > max_dist) return false;
        *t_out = t; *n_out = norm(sub(add(o, mul(d, t)), b->center));
        return true;
    }
    if (b->shape == Z_SHAPE3_CAPSULE) {
        V3 p, q;
        capsule_ends(b, &p, &q);
        float best = 1e30f;
        V3 bn = v3(0, 1, 0);
        float ts;
        if (ray_sphere(o, d, p, b->radius, &ts) && ts < best) { best = ts; bn = norm(sub(add(o, mul(d, ts)), p)); }
        if (ray_sphere(o, d, q, b->radius, &ts) && ts < best) { best = ts; bn = norm(sub(add(o, mul(d, ts)), q)); }
        V3 ax = norm(sub(q, p));
        float hl = len(sub(q, p));
        V3 oc = sub(o, p), dperp = sub(d, mul(ax, dot(d, ax))), operp = sub(oc, mul(ax, dot(oc, ax)));
        float a = dot(dperp, dperp), bb = dot(operp, dperp), cc = dot(operp, operp) - b->radius * b->radius;
        if (a > 1e-9f) {
            float disc = bb * bb - a * cc;
            if (disc >= 0) {
                float tc = (-bb - sqrtf(disc)) / a;
                V3 hit = add(o, mul(d, tc));
                float along = dot(sub(hit, p), ax);
                if (tc >= 0 && along >= 0 && along <= hl && tc < best) { best = tc; bn = norm(sub(hit, add(p, mul(ax, along)))); }
            }
        }
        if (best > max_dist) return false;
        *t_out = best; *n_out = bn;
        return true;
    }
    V3 lo = m3_tmul(b->R, sub(o, b->center)), ld = m3_tmul(b->R, d);
    float t0 = 0, t1 = max_dist;
    V3 nl = v3(0, 0, 0);
    for (int ax = 0; ax < 3; ax++) {
        float po = comp(lo, ax), pd = comp(ld, ax), h = comp(b->half, ax);
        if (fabsf(pd) < 1e-8f) { if (po < -h || po > h) return false; continue; }
        float ta = (-h - po) / pd, tb = (h - po) / pd, sign = -1;
        if (ta > tb) { float tt = ta; ta = tb; tb = tt; sign = 1; }
        if (ta > t0) { t0 = ta; nl = v3(0, 0, 0); (&nl.x)[ax] = sign; }
        if (tb < t1) t1 = tb;
        if (t0 > t1) return false;
    }
    *t_out = t0;
    *n_out = (nl.x == 0 && nl.y == 0 && nl.z == 0) ? mul(d, -1.0f) : m3_mul(b->R, nl);
    return true;
}

struct ZPhysics3DSnapshot { Body *bodies; int n; };

ZPhysics3DSnapshot *z_physics3d_snapshot(ZScene *scene) {
    ZPhysics3DSnapshot *sn = z_alloc(sizeof *sn);
    gather(scene, &sn->bodies, &sn->n);
    return sn;
}

void z_physics3d_snapshot_free(ZPhysics3DSnapshot *s) { if (s) { z_free(s->bodies); z_free(s); } }

bool z_physics3d_snapshot_raycast(const ZPhysics3DSnapshot *sn, ZVec3 origin, ZVec3 dir, float max_dist, uint32_t layer_mask, ZEntity ignore, ZRayHit3D *hit) {
    float l = len(dir);
    if (l < 1e-8f) return false;
    dir = mul(dir, 1.0f / l);
    float best = max_dist;
    int found = -1;
    V3 bn = v3(0, 1, 0);
    for (int i = 0; i < sn->n; i++) {
        const Body *b = &sn->bodies[i];
        if (b->trigger || b->e == ignore || !((layer_mask >> b->layer) & 1u)) continue;
        float t;
        V3 nrm;
        if (ray_body(b, origin, dir, best, &t, &nrm) && t <= best) { best = t; found = i; bn = nrm; }
    }
    if (found >= 0 && hit) *hit = (ZRayHit3D){sn->bodies[found].e, add(origin, mul(dir, best)), bn, best};
    return found >= 0;
}

static int overlap_snap(const ZPhysics3DSnapshot *sn, Body *probe, uint32_t mask, ZEntity *out, int max) {
    probe->center = probe->pos;
    int cnt = 0;
    for (int i = 0; i < sn->n; i++) {
        const Body *b = &sn->bodies[i];
        if (!((mask >> b->layer) & 1u)) continue;
        Manifold m;
        if (b->terrain) collide_terrain(b, probe, &m);
        else collide(probe, b, &m);
        if (!m.count) continue;
        if (cnt < max) out[cnt] = b->e;
        cnt++;
    }
    return cnt;
}

static Body make_probe(int shape) {
    Body probe;
    memset(&probe, 0, sizeof probe);
    probe.shape = shape;
    probe.R.c[0] = v3(1, 0, 0); probe.R.c[1] = v3(0, 1, 0); probe.R.c[2] = v3(0, 0, 1);
    return probe;
}

int z_physics3d_snapshot_overlap_sphere(const ZPhysics3DSnapshot *sn, ZVec3 c, float r, uint32_t mask, ZEntity *out, int max) {
    Body probe = make_probe(Z_SHAPE3_SPHERE);
    probe.radius = r; probe.pos = c;
    return overlap_snap(sn, &probe, mask, out, max);
}

bool z_physics3d_raycast(ZScene *scene, ZVec3 origin, ZVec3 dir, float max_dist, uint32_t layer_mask, ZEntity ignore, ZRayHit3D *hit) {
    ZPhysics3DSnapshot *sn = z_physics3d_snapshot(scene);
    bool r = z_physics3d_snapshot_raycast(sn, origin, dir, max_dist, layer_mask, ignore, hit);
#if !defined(NDEBUG) || defined(ZEPHYRA_EDITOR_DIAGNOSTICS)
    z_debug_query(0,origin,z_v3_add(origin,z_v3_mul(z_v3_norm(dir),r&&hit?hit->distance:max_dist)),r);
#endif
    z_physics3d_snapshot_free(sn);
    return r;
}

int z_physics3d_overlap_sphere(ZScene *scene, ZVec3 c, float r, uint32_t mask, ZEntity *out, int max) {
    ZPhysics3DSnapshot *sn = z_physics3d_snapshot(scene);
    int n = z_physics3d_snapshot_overlap_sphere(sn, c, r, mask, out, max);
#if !defined(NDEBUG) || defined(ZEPHYRA_EDITOR_DIAGNOSTICS)
    z_debug_query(1,c,z_v3(r,r,r),n);
#endif
    z_physics3d_snapshot_free(sn);
    return n;
}

int z_physics3d_overlap_box(ZScene *scene, ZVec3 c, ZVec3 half, uint32_t mask, ZEntity *out, int max) {
    ZPhysics3DSnapshot *sn = z_physics3d_snapshot(scene);
    Body probe = make_probe(Z_SHAPE3_BOX);
    probe.half = half; probe.pos = c;
    int n = overlap_snap(sn, &probe, mask, out, max);
#if !defined(NDEBUG) || defined(ZEPHYRA_EDITOR_DIAGNOSTICS)
    z_debug_query(2,c,half,n);
#endif
    z_physics3d_snapshot_free(sn);
    return n;
}
