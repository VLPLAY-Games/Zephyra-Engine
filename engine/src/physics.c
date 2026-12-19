#include "zephyra/physics.h"
#include "zephyra/tilemap.h"

#include <stdio.h>

#define BAUMGARTE 0.2f
#define SLOP 0.01f
#define MAX_PUSH 3.0f
#define BOUNCE_THRESHOLD 1.0f

typedef struct Body {
    ZEntity e;
    ZEntityData *d;
    ZVec2 pos, v;
    float angle, w, start_angle;
    float inv_m, inv_i;
    ZVec2 local_offset;      /* collider offset in world axes, rotated with the body */
    ZVec2 half;              /* box half extents (world units) */
    float radius;
    bool has_shape, is_box, trigger;
    bool simulated;          /* gets integrated (dynamic or kinematic) */
    bool dynamic;
    float friction, restitution;
    int layer;
    uint32_t mask;
    bool one_way;
    ZVec2 center;            /* shape center in world space */
    bool main_body;          /* the entity's own body (not a tile) */
    bool asleep, touch, wake;      /* sleeping: solved as static; touch: contacted something this tick */
} Body;

static bool body_raycast(const struct Body *b, ZVec2 o, ZVec2 dir, float max_dist, float *t_out, ZVec2 *n_out);

typedef struct JointC {
    int a, b;                /* body indices; b < 0: fixed world point */
    int type;
    ZVec2 la, lb;            /* local anchors; with b < 0 lb is the world point */
    float length, freq, damping;
    bool collide;
    float impulse;           /* accumulated along the constraint axis (distance / rope) */
    ZVec2 ra, rb, pa, pb;    /* per step */
    float gamma, beta;
    bool motor, limit;
    float motor_speed, max_torque, lower, upper;   /* radians */
} JointC;

typedef struct Contact {
    int a, b;
    ZVec2 n, p;
    float sep;
    float pn, pt;
    float mass_n, mass_t, vbias, friction;
    ZVec2 ra, rb;
} Contact;

typedef struct Manifold { ZVec2 n; ZVec2 p[2]; float sep[2]; int count; } Manifold;

static inline ZVec2 v2(float x, float y) { return (ZVec2){x, y}; }
static inline ZVec2 add(ZVec2 a, ZVec2 b) { return v2(a.x + b.x, a.y + b.y); }
static inline ZVec2 sub(ZVec2 a, ZVec2 b) { return v2(a.x - b.x, a.y - b.y); }
static inline ZVec2 mul(ZVec2 a, float s) { return v2(a.x * s, a.y * s); }
static inline float dot(ZVec2 a, ZVec2 b) { return a.x * b.x + a.y * b.y; }
static inline float cross(ZVec2 a, ZVec2 b) { return a.x * b.y - a.y * b.x; }
static inline ZVec2 cross_sv(float s, ZVec2 a) { return v2(-s * a.y, s * a.x); }
static inline ZVec2 rot(float c, float s, ZVec2 a) { return v2(c * a.x - s * a.y, s * a.x + c * a.y); }

/* ------------------------------------------------------------ narrow phase */

static int clip_segment(ZVec2 out[2], const ZVec2 in[2], ZVec2 n, float offset) {
    int cnt = 0;
    float d0 = dot(n, in[0]) - offset, d1 = dot(n, in[1]) - offset;
    if (d0 <= 0) out[cnt++] = in[0];
    if (d1 <= 0) out[cnt++] = in[1];
    if (d0 * d1 < 0) {
        float t = d0 / (d0 - d1);
        out[cnt++] = add(in[0], mul(sub(in[1], in[0]), t));
    }
    return cnt;
}

static void incident_edge(ZVec2 c[2], ZVec2 h, ZVec2 pos, float ang, ZVec2 normal) {
    float cs = cosf(ang), sn = sinf(ang);
    ZVec2 n = mul(rot(cs, -sn, normal), -1.0f);   /* -(Rot^T * normal) */
    ZVec2 na = v2(fabsf(n.x), fabsf(n.y));
    if (na.x > na.y) {
        if (n.x > 0) { c[0] = v2(h.x, -h.y); c[1] = v2(h.x, h.y); }
        else         { c[0] = v2(-h.x, h.y); c[1] = v2(-h.x, -h.y); }
    } else {
        if (n.y > 0) { c[0] = v2(h.x, h.y); c[1] = v2(-h.x, h.y); }
        else         { c[0] = v2(-h.x, -h.y); c[1] = v2(h.x, -h.y); }
    }
    c[0] = add(pos, rot(cs, sn, c[0]));
    c[1] = add(pos, rot(cs, sn, c[1]));
}

/* Box vs box (after Box2D-Lite). Normal points from A to B. */
static void box_box(const Body *A, const Body *B, Manifold *m) {
    ZVec2 hA = A->half, hB = B->half, pA = A->center, pB = B->center;
    float ca = cosf(A->angle), sa = sinf(A->angle), cb = cosf(B->angle), sb = sinf(B->angle);
    ZVec2 A1 = v2(ca, sa), A2 = v2(-sa, ca), B1 = v2(cb, sb), B2 = v2(-sb, cb);
    ZVec2 dp = sub(pB, pA);
    ZVec2 dA = v2(dot(A1, dp), dot(A2, dp)), dB = v2(dot(B1, dp), dot(B2, dp));
    float cc = fabsf(cosf(B->angle - A->angle)), ss = fabsf(sinf(B->angle - A->angle));
    ZVec2 absC_hB = v2(cc * hB.x + ss * hB.y, ss * hB.x + cc * hB.y);
    ZVec2 absCT_hA = v2(cc * hA.x + ss * hA.y, ss * hA.x + cc * hA.y);
    ZVec2 faceA = v2(fabsf(dA.x) - hA.x - absC_hB.x, fabsf(dA.y) - hA.y - absC_hB.y);
    if (faceA.x > 0 || faceA.y > 0) return;
    ZVec2 faceB = v2(fabsf(dB.x) - absCT_hA.x - hB.x, fabsf(dB.y) - absCT_hA.y - hB.y);
    if (faceB.x > 0 || faceB.y > 0) return;

    enum { FA_X, FA_Y, FB_X, FB_Y } axis = FA_X;
    float separation = faceA.x;
    ZVec2 normal = dA.x > 0 ? A1 : mul(A1, -1);
    const float rel = 0.95f, abs_tol = 0.01f;
    if (faceA.y > rel * separation + abs_tol * hA.y) { axis = FA_Y; separation = faceA.y; normal = dA.y > 0 ? A2 : mul(A2, -1); }
    if (faceB.x > rel * separation + abs_tol * hB.x) { axis = FB_X; separation = faceB.x; normal = dB.x > 0 ? B1 : mul(B1, -1); }
    if (faceB.y > rel * separation + abs_tol * hB.y) { axis = FB_Y; separation = faceB.y; normal = dB.y > 0 ? B2 : mul(B2, -1); }

    ZVec2 front_n, side_n, inc[2];
    float front, neg_side, pos_side;
    switch (axis) {
    case FA_X:
        front_n = normal; front = dot(pA, front_n) + hA.x; side_n = A2;
        neg_side = -dot(pA, side_n) + hA.y; pos_side = dot(pA, side_n) + hA.y;
        incident_edge(inc, hB, pB, B->angle, front_n); break;
    case FA_Y:
        front_n = normal; front = dot(pA, front_n) + hA.y; side_n = A1;
        neg_side = -dot(pA, side_n) + hA.x; pos_side = dot(pA, side_n) + hA.x;
        incident_edge(inc, hB, pB, B->angle, front_n); break;
    case FB_X:
        front_n = mul(normal, -1); front = dot(pB, front_n) + hB.x; side_n = B2;
        neg_side = -dot(pB, side_n) + hB.y; pos_side = dot(pB, side_n) + hB.y;
        incident_edge(inc, hA, pA, A->angle, front_n); break;
    default:
        front_n = mul(normal, -1); front = dot(pB, front_n) + hB.y; side_n = B1;
        neg_side = -dot(pB, side_n) + hB.x; pos_side = dot(pB, side_n) + hB.x;
        incident_edge(inc, hA, pA, A->angle, front_n); break;
    }
    ZVec2 c1[2], c2[2];
    if (clip_segment(c1, inc, mul(side_n, -1), neg_side) < 2) return;
    if (clip_segment(c2, c1, side_n, pos_side) < 2) return;
    m->n = normal;
    for (int i = 0; i < 2; i++) {
        float sep = dot(front_n, c2[i]) - front;
        if (sep <= 0) {
            m->sep[m->count] = sep;
            m->p[m->count] = sub(c2[i], mul(front_n, sep));
            m->count++;
        }
    }
}

static void circle_circle(const Body *A, const Body *B, Manifold *m) {
    ZVec2 d = sub(B->center, A->center);
    float dist = sqrtf(dot(d, d)), r = A->radius + B->radius;
    if (dist >= r) return;
    m->n = dist > 1e-6f ? mul(d, 1.0f / dist) : v2(0, 1);
    m->sep[0] = dist - r;
    m->p[0] = add(A->center, mul(m->n, A->radius + m->sep[0] * 0.5f));
    m->count = 1;
}

/* A is a box, B a circle; normal from A to B. */
static void box_circle(const Body *A, const Body *B, Manifold *m) {
    float c = cosf(A->angle), s = sinf(A->angle);
    ZVec2 local = rot(c, -s, sub(B->center, A->center));
    ZVec2 h = A->half;
    ZVec2 clamped = v2(z_clamp(local.x, -h.x, h.x), z_clamp(local.y, -h.y, h.y));
    ZVec2 d = sub(local, clamped);
    float dist2 = dot(d, d), r = B->radius;
    ZVec2 nl;
    float sep;
    if (dist2 > 1e-10f) {
        if (dist2 >= r * r) return;
        float dist = sqrtf(dist2);
        nl = mul(d, 1.0f / dist);
        sep = dist - r;
    } else {  /* centre inside the box: push out through the nearest face */
        float dx = h.x - fabsf(local.x), dy = h.y - fabsf(local.y);
        if (dx < dy) { nl = v2(local.x < 0 ? -1.0f : 1.0f, 0); sep = -(dx + r); }
        else         { nl = v2(0, local.y < 0 ? -1.0f : 1.0f); sep = -(dy + r); }
    }
    m->n = rot(c, s, nl);
    m->sep[0] = sep;
    m->p[0] = sub(B->center, mul(m->n, r + sep * 0.5f));
    m->count = 1;
}

static Manifold collide(const Body *A, const Body *B) {
    Manifold m = {0};
    if (A->is_box && B->is_box) box_box(A, B, &m);
    else if (!A->is_box && !B->is_box) circle_circle(A, B, &m);
    else if (A->is_box) box_circle(A, B, &m);
    else { box_circle(B, A, &m); m.n = mul(m.n, -1); }
    return m;
}

static float aabb_radius(const Body *b) { return b->is_box ? sqrtf(dot(b->half, b->half)) : b->radius; }

/* ------------------------------------------------------------------ world */

void z_physics_init(ZPhysicsWorld *w) {
    memset(w, 0, sizeof *w);
    w->gravity = v2(0, -9.81f);
    w->iterations = 12;
    w->fixed_dt = 1.0f / 60.0f;
}

void z_physics_free(ZPhysicsWorld *w) {
    z_free(w->events); z_free(w->pairs); z_free(w->prev_pairs);
    memset(w, 0, sizeof *w);
}

void z_physics_reset(ZPhysicsWorld *w) {
    w->accumulator = 0;
    w->event_count = w->pair_count = w->prev_count = 0;
}

static void push_event(ZPhysicsWorld *w, ZContactType t, ZEntity a, ZEntity b, bool trig) {
    if (w->event_count == w->event_cap) {
        w->event_cap = w->event_cap ? w->event_cap * 2 : 32;
        w->events = z_realloc(w->events, sizeof(ZContactEvent) * (size_t)w->event_cap);
    }
    w->events[w->event_count++] = (ZContactEvent){t, a, b, trig};
}

static void push_pair(ZPhysicsWorld *w, ZEntity a, ZEntity b, bool trig) {
    if (a > b) { ZEntity t = a; a = b; b = t; }
    if (w->pair_count == w->pair_cap) {
        w->pair_cap = w->pair_cap ? w->pair_cap * 2 : 64;
        w->pairs = z_realloc(w->pairs, sizeof(ZPhysicsPair) * (size_t)w->pair_cap);
    }
    w->pairs[w->pair_count++] = (ZPhysicsPair){((uint64_t)a << 32) | b, trig};
}

static int cmp_pair(const void *x, const void *y) {
    uint64_t a = ((const ZPhysicsPair *)x)->key, b = ((const ZPhysicsPair *)y)->key;
    return a < b ? -1 : a > b;
}

static void gather(ZScene *scene, Body **out, int *count) {
    int extra = 0;   /* static bodies generated from solid tiles */
    for (int i = 0; i < scene->count; i++) {
        const ZEntityData *d = &scene->slots[i];
        if (d->alive && (d->mask & Z_COMP_TILEMAP) && d->tilemap.collide) extra += z_tilemap_collision_rects(&d->tilemap, NULL, 0);
    }
    Body *bodies = z_alloc(sizeof(Body) * (size_t)(scene->count + extra + 1));
    int n = 0;
    for (int i = 0; i < scene->count; i++) {
        ZEntityData *d = &scene->slots[i];
        if (!d->alive || !(d->mask & (Z_COMP_RIGIDBODY | Z_COMP_COLLIDER | Z_COMP_TILEMAP | Z_COMP_JOINT))) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(scene, e)) continue;
        if ((d->mask & Z_COMP_TILEMAP) && d->tilemap.collide && d->tilemap.tiles) {
            int cnt = z_tilemap_collision_rects(&d->tilemap, NULL, 0);
            ZRect *rects = z_alloc(sizeof(ZRect) * (size_t)(cnt + 1));
            z_tilemap_collision_rects(&d->tilemap, rects, cnt);
            ZMat4 m = z_entity_world_matrix(scene, e);
            ZVec2 sc = v2(hypotf(m.m[0], m.m[1]), hypotf(m.m[4], m.m[5]));
            float cs = d->tilemap.cell_size, ang = atan2f(m.m[1], m.m[0]);
            for (int k = 0; k < cnt; k++) {
                Body *tb = &bodies[n++];
                memset(tb, 0, sizeof *tb);
                tb->e = e; tb->d = d;
                tb->pos = tb->center = z_mat4_point(m, v2((rects[k].x + rects[k].w * 0.5f) * cs, (rects[k].y + rects[k].h * 0.5f) * cs));
                tb->angle = tb->start_angle = ang;
                tb->half = v2(rects[k].w * cs * 0.5f * sc.x, rects[k].h * cs * 0.5f * sc.y);
                tb->has_shape = tb->is_box = true;
                tb->friction = 0.6f;
                tb->mask = 0xFFFFFFFFu;
            }
            z_free(rects);
        }
        if (!(d->mask & (Z_COMP_RIGIDBODY | Z_COMP_COLLIDER | Z_COMP_JOINT))) continue;
        Body *b = &bodies[n++];
        memset(b, 0, sizeof *b);
        b->e = e; b->d = d; b->mask = 0xFFFFFFFFu; b->main_body = true;
        ZMat4 m = z_entity_world_matrix(scene, e);
        ZVec2 sc = v2(hypotf(m.m[0], m.m[1]), hypotf(m.m[4], m.m[5]));
        b->pos = v2(m.m[12], m.m[13]);
        b->angle = b->start_angle = atan2f(m.m[1], m.m[0]);
        bool has_rb = (d->mask & Z_COMP_RIGIDBODY) != 0;
        if (has_rb) { b->v = d->body.velocity; b->w = d->body.angular_velocity; }
        b->dynamic = has_rb && d->body.type == Z_BODY_DYNAMIC;
        b->simulated = has_rb && d->body.type != Z_BODY_STATIC;
        if (has_rb && d->body.asleep) {   /* a script or a push may have set a velocity: wake up */
            if (fabsf(d->body.velocity.x) + fabsf(d->body.velocity.y) > 0.2f || fabsf(d->body.angular_velocity) > 0.2f) { d->body.asleep = false; d->body.sleep_time = 0; }
            else { b->asleep = true; b->simulated = false; }
        }
        if (d->mask & Z_COMP_COLLIDER) {
            const ZCollider *c = &d->collider;
            b->has_shape = true;
            b->is_box = c->shape == Z_SHAPE_BOX;
            b->trigger = c->is_trigger;
            b->friction = c->friction;
            b->restitution = c->restitution;
            b->layer = c->layer & 31; b->mask = c->mask; b->one_way = c->one_way && c->shape == Z_SHAPE_BOX;
            b->local_offset = v2(c->offset.x * sc.x, c->offset.y * sc.y);
            b->half = v2(fabsf(c->size.x * sc.x) * 0.5f, fabsf(c->size.y * sc.y) * 0.5f);
            b->radius = c->radius * fmaxf(sc.x, sc.y);
        }
        if (b->dynamic && !b->asleep) {
            float mass = d->body.mass > 0.0001f ? d->body.mass : 0.0001f;
            float inertia = !b->has_shape ? mass : b->is_box ? mass * (4 * (b->half.x * b->half.x + b->half.y * b->half.y)) / 12.0f
                                                             : 0.5f * mass * b->radius * b->radius;
            b->inv_m = 1.0f / mass;
            b->inv_i = d->body.fixed_rotation || inertia <= 0 ? 0 : 1.0f / inertia;
        } else {
            b->v = b->simulated ? b->v : v2(0, 0);
            b->w = b->simulated ? b->w : 0;
        }
    }
    *out = bodies;
    *count = n;
}

static void update_center(Body *b) {
    b->center = add(b->pos, rot(cosf(b->angle), sinf(b->angle), b->local_offset));
}

typedef struct SweepItem { float min_x, max_x; int index; } SweepItem;

static int cmp_sweep(const void *x, const void *y) {
    const SweepItem *a = x, *b = y;
    if (a->min_x != b->min_x) return a->min_x < b->min_x ? -1 : 1;
    return a->index - b->index;
}

static int body_of_entity(const Body *bodies, int n, ZEntity e) {
    for (int i = 0; i < n; i++) if (bodies[i].main_body && bodies[i].e == e) return i;
    return -1;
}

static int build_joints(const ZScene *scene, const Body *bodies, int n, JointC **out) {
    int cnt = 0;
    JointC *js = NULL;
    for (int i = 0; i < n; i++) {
        const Body *A = &bodies[i];
        if (!A->main_body || !(A->d->mask & Z_COMP_JOINT)) continue;
        const ZJoint *j = &A->d->joint;
        if (!A->simulated) continue;   /* joints are driven from the moving body's side */
        js = z_realloc(js, sizeof(JointC) * (size_t)(cnt + 1));
        JointC *c = &js[cnt++];
        memset(c, 0, sizeof *c);
        c->a = i; c->type = j->type; c->la = j->anchor; c->length = j->length; c->freq = j->frequency; c->damping = j->damping; c->collide = j->collide_connected;
        c->motor = j->motor; c->motor_speed = j->motor_speed * Z_DEG2RAD; c->max_torque = j->max_torque; c->limit = j->limit;
        c->lower = j->lower * Z_DEG2RAD; c->upper = j->upper * Z_DEG2RAD;
        ZEntity te = j->target[0] ? z_scene_find_name(scene, j->target) : Z_NULL_ENTITY;
        c->b = te ? body_of_entity(bodies, n, te) : -1;
        if (c->b >= 0) c->lb = j->target_anchor;
        else if (te) {   /* target without a body: a fixed point at its anchor */
            ZMat4 m = z_entity_world_matrix(scene, te);
            c->lb = z_mat4_point(m, j->target_anchor);
        } else c->lb = j->target_anchor;
    }
    *out = js;
    return cnt;
}

static void joint_prepare(JointC *c, Body *bodies, float dt) {
    Body *A = &bodies[c->a];
    c->ra = rot(cosf(A->angle), sinf(A->angle), c->la);
    c->pa = add(A->pos, c->ra);
    if (c->b >= 0) {
        Body *B = &bodies[c->b];
        c->rb = rot(cosf(B->angle), sinf(B->angle), c->lb);
        c->pb = add(B->pos, c->rb);
    } else {
        c->rb = v2(0, 0);
        c->pb = c->lb;
    }
    c->gamma = c->beta = 0;
    if (c->type == Z_JOINT_DISTANCE && c->freq > 0) {   /* soft constraint (Box2D style) */
        float inv_m = A->inv_m + (c->b >= 0 ? bodies[c->b].inv_m : 0);
        float m = inv_m > 0 ? 1.0f / inv_m : 0, omega = 2.0f * Z_PI * c->freq;
        float d = 2.0f * m * c->damping * omega, k = m * omega * omega;
        float denom = dt * (d + dt * k);
        c->gamma = denom > 0 ? 1.0f / denom : 0;
        c->beta = dt * k * c->gamma;
    }
}

static void joint_apply(JointC *c, Body *bodies, ZVec2 P) {
    Body *A = &bodies[c->a];
    A->v = sub(A->v, mul(P, A->inv_m)); A->w -= A->inv_i * cross(c->ra, P);
    if (c->b >= 0) {
        Body *B = &bodies[c->b];
        B->v = add(B->v, mul(P, B->inv_m)); B->w += B->inv_i * cross(c->rb, P);
    }
}

static float joint_rel_vel(const JointC *c, const Body *bodies, ZVec2 n) {
    const Body *A = &bodies[c->a];
    ZVec2 va = add(A->v, cross_sv(A->w, c->ra)), vb = v2(0, 0);
    if (c->b >= 0) vb = add(bodies[c->b].v, cross_sv(bodies[c->b].w, c->rb));
    return dot(sub(vb, va), n);
}

static float joint_eff_mass(const JointC *c, const Body *bodies, ZVec2 n) {
    const Body *A = &bodies[c->a];
    float rna = cross(c->ra, n), k = A->inv_m + A->inv_i * rna * rna;
    if (c->b >= 0) { const Body *B = &bodies[c->b]; float rnb = cross(c->rb, n); k += B->inv_m + B->inv_i * rnb * rnb; }
    return k;
}

static void joint_angular(JointC *c, Body *bodies, float dt) {
    Body *A = &bodies[c->a], *B = c->b >= 0 ? &bodies[c->b] : NULL;
    float ia = A->inv_i, ib = B ? B->inv_i : 0, k = ia + ib;
    if (k <= 0) return;
    float rel = A->w - (B ? B->w : 0);
    if (c->motor) {
        float lambda = -(rel - c->motor_speed) / k;
        if (c->max_torque > 0) { float m = c->max_torque * dt; lambda = z_clamp(lambda, -m, m); }
        A->w += ia * lambda;
        if (B) B->w -= ib * lambda;
        rel = A->w - (B ? B->w : 0);
    }
    if (c->limit) {
        float angle = A->angle - (B ? B->angle : 0), lambda = 0;
        if (angle < c->lower) lambda = fmaxf(0.0f, -(rel + 0.2f * (angle - c->lower) / dt) / k);
        else if (angle > c->upper) lambda = fminf(0.0f, -(rel + 0.2f * (angle - c->upper) / dt) / k);
        if (lambda != 0) { A->w += ia * lambda; if (B) B->w -= ib * lambda; }
    }
}

static void joint_solve(JointC *c, Body *bodies, float dt) {
    if (c->type == Z_JOINT_PIN) {
        if (c->motor || c->limit) joint_angular(c, bodies, dt);
        for (int axis = 0; axis < 2; axis++) {
            ZVec2 n = axis ? v2(0, 1) : v2(1, 0);
            float k = joint_eff_mass(c, bodies, n);
            if (k <= 0) continue;
            float C = dot(sub(c->pb, c->pa), n);
            float lambda = -(joint_rel_vel(c, bodies, n) + 0.2f * C / dt) / k;
            joint_apply(c, bodies, mul(n, lambda));
        }
        return;
    }
    ZVec2 d = sub(c->pb, c->pa);
    float len = sqrtf(dot(d, d));
    if (len < 1e-5f) return;
    ZVec2 n = mul(d, 1.0f / len);
    float C = len - c->length;
    if (c->type == Z_JOINT_ROPE && C <= 0) return;   /* slack rope: no force */
    float k = joint_eff_mass(c, bodies, n) + c->gamma;
    if (k <= 0) return;
    float bias = c->gamma > 0 ? C * c->beta / dt : 0.2f * C / dt;
    float lambda = -(joint_rel_vel(c, bodies, n) + bias + c->gamma * c->impulse) / k;
    if (c->type == Z_JOINT_ROPE) {   /* a rope can only pull */
        float old = c->impulse;
        c->impulse = fminf(old + lambda, 0.0f);
        lambda = c->impulse - old;
    } else {
        c->impulse += lambda;
    }
    joint_apply(c, bodies, mul(n, lambda));
}

static bool joint_blocks_contact(const JointC *js, int jn, int a, int b) {
    for (int i = 0; i < jn; i++)
        if (!js[i].collide && ((js[i].a == a && js[i].b == b) || (js[i].a == b && js[i].b == a))) return true;
    return false;
}

static void step(ZPhysicsWorld *w, const ZScene *scene, Body *bodies, int n, float dt) {
    /* 1. integrate forces */
    for (int i = 0; i < n; i++) {
        Body *b = &bodies[i];
        if (b->dynamic) {
            b->v = add(b->v, mul(w->gravity, b->d->body.gravity_scale * dt));
            b->v = mul(b->v, 1.0f / (1.0f + dt * b->d->body.linear_drag));
            b->w *= 1.0f / (1.0f + dt * b->d->body.angular_drag);
        }
        update_center(b);
    }

    JointC *joints = NULL;
    int jn = build_joints(scene, bodies, n, &joints);

    /* 2. contacts: sweep and prune along x on bounding circles */
    Contact *contacts = NULL;
    int ccount = 0, ccap = 0;
    SweepItem *sweep = z_alloc(sizeof(SweepItem) * (size_t)(n + 1));
    int sn = 0;
    for (int i = 0; i < n; i++) {
        if (!bodies[i].has_shape) continue;
        float r = aabb_radius(&bodies[i]);
        sweep[sn++] = (SweepItem){bodies[i].center.x - r, bodies[i].center.x + r, i};
    }
    qsort(sweep, (size_t)sn, sizeof(SweepItem), cmp_sweep);
    for (int si = 0; si < sn; si++) {
        for (int sj = si + 1; sj < sn && sweep[sj].min_x <= sweep[si].max_x; sj++) {
            int i = sweep[si].index < sweep[sj].index ? sweep[si].index : sweep[sj].index;
            int j = sweep[si].index < sweep[sj].index ? sweep[sj].index : sweep[si].index;
            Body *A = &bodies[i], *B = &bodies[j];
            if (!A->simulated && !B->simulated && !A->asleep && !B->asleep) continue;
            if (jn && joint_blocks_contact(joints, jn, i, j)) continue;
            if (!((A->mask >> B->layer) & 1u) || !((B->mask >> A->layer) & 1u)) continue;
            ZVec2 d = sub(B->center, A->center);
            float r = aabb_radius(A) + aabb_radius(B);
            if (dot(d, d) > r * r) continue;
            if (z_entity_is_descendant(scene, A->e, B->e) || z_entity_is_descendant(scene, B->e, A->e)) continue;
            Manifold m = collide(A, B);
            if (!m.count) continue;
            if ((A->one_way || B->one_way) && !A->trigger && !B->trigger) {
                const Body *plat = A->one_way ? A : B, *top = A->one_way ? B : A;
                ZVec2 up = rot(cosf(plat->angle), sinf(plat->angle), v2(0, 1));
                float side = (A->one_way ? 1.0f : -1.0f) * dot(m.n, up);   /* > 0: the other body lies above the platform */
                if (side < 0.5f || dot(top->v, up) > 0.0f) continue;
            }
            bool trig = A->trigger || B->trigger;
            if (!trig) {   /* sleeping bodies: note that they are still supported, wake them when a moving body hits them */
                bool g0 = fabsf(w->gravity.x) + fabsf(w->gravity.y) < 1e-4f;
                float side = dot(sub(B->center, A->center), w->gravity);   /* > 0: B lies in the direction gravity pulls */
                if (A->asleep && (g0 || side > 0)) A->touch = true;
                if (B->asleep && (g0 || side < 0)) B->touch = true;
                if (A->asleep && B->simulated && (fabsf(B->v.x) + fabsf(B->v.y) > 0.5f)) A->wake = true;
                if (B->asleep && A->simulated && (fabsf(A->v.x) + fabsf(A->v.y) > 0.5f)) B->wake = true;
            }
            push_pair(w, A->e, B->e, trig);
            if (trig) continue;
            if (ccount + m.count > ccap) {
                ccap = ccap ? ccap * 2 : 64;
                contacts = z_realloc(contacts, sizeof(Contact) * (size_t)ccap);
            }
            for (int k = 0; k < m.count; k++) {
                Contact *c = &contacts[ccount++];
                memset(c, 0, sizeof *c);
                c->a = i; c->b = j; c->n = m.n; c->p = m.p[k]; c->sep = m.sep[k];
                c->friction = sqrtf(A->friction * B->friction);
                float rest = fmaxf(A->restitution, B->restitution);
                c->ra = sub(c->p, A->pos);
                c->rb = sub(c->p, B->pos);
                ZVec2 t = v2(c->n.y, -c->n.x);
                float rna = cross(c->ra, c->n), rnb = cross(c->rb, c->n);
                float kn = A->inv_m + B->inv_m + A->inv_i * rna * rna + B->inv_i * rnb * rnb;
                float rta = cross(c->ra, t), rtb = cross(c->rb, t);
                float kt = A->inv_m + B->inv_m + A->inv_i * rta * rta + B->inv_i * rtb * rtb;
                c->mass_n = kn > 0 ? 1.0f / kn : 0;
                c->mass_t = kt > 0 ? 1.0f / kt : 0;
                float push = -(c->sep + SLOP);
                c->vbias = push > 0 ? fminf(BAUMGARTE * push / dt, MAX_PUSH) : 0;
                ZVec2 dv = sub(add(B->v, cross_sv(B->w, c->rb)), add(A->v, cross_sv(A->w, c->ra)));
                float vn = dot(dv, c->n);
                if (vn < -BOUNCE_THRESHOLD) c->vbias += -rest * vn;
            }
        }
    }

    for (int k = 0; k < jn; k++) joint_prepare(&joints[k], bodies, dt);
    /* 3. sequential impulses */
    for (int it = 0; it < w->iterations; it++) {
        for (int k = 0; k < jn; k++) joint_solve(&joints[k], bodies, dt);
        for (int k = 0; k < ccount; k++) {
            Contact *c = &contacts[k];
            Body *A = &bodies[c->a], *B = &bodies[c->b];
            ZVec2 dv = sub(add(B->v, cross_sv(B->w, c->rb)), add(A->v, cross_sv(A->w, c->ra)));
            float vn = dot(dv, c->n);
            float dpn = c->mass_n * (-vn + c->vbias);
            float old = c->pn;
            c->pn = fmaxf(old + dpn, 0.0f);
            dpn = c->pn - old;
            ZVec2 P = mul(c->n, dpn);
            A->v = sub(A->v, mul(P, A->inv_m)); A->w -= A->inv_i * cross(c->ra, P);
            B->v = add(B->v, mul(P, B->inv_m)); B->w += B->inv_i * cross(c->rb, P);

            dv = sub(add(B->v, cross_sv(B->w, c->rb)), add(A->v, cross_sv(A->w, c->ra)));
            ZVec2 t = v2(c->n.y, -c->n.x);
            float dpt = c->mass_t * -dot(dv, t);
            float max_pt = c->friction * c->pn;
            old = c->pt;
            c->pt = z_clamp(old + dpt, -max_pt, max_pt);
            dpt = c->pt - old;
            P = mul(t, dpt);
            A->v = sub(A->v, mul(P, A->inv_m)); A->w -= A->inv_i * cross(c->ra, P);
            B->v = add(B->v, mul(P, B->inv_m)); B->w += B->inv_i * cross(c->rb, P);
        }
    }
    z_free(contacts);
    z_free(sweep);

    /* 4. integrate positions (continuous bodies stop at the first solid thing on their path) */
    for (int i = 0; i < n; i++) {
        Body *b = &bodies[i];
        if (!b->simulated) continue;
        if (b->dynamic && b->d->body.continuous && b->has_shape && !b->trigger) {
            ZVec2 disp = mul(b->v, dt);
            float len = sqrtf(dot(disp, disp)), r = aabb_radius(b);
            if (len > r * 0.5f && len > 1e-6f) {
                ZVec2 dir = mul(disp, 1.0f / len);
                float best = len + r;
                bool hit = false;
                for (int k = 0; k < n; k++) {
                    const Body *o = &bodies[k];
                    if (k == i || !o->has_shape || o->trigger || o->e == b->e || !((b->mask >> o->layer) & 1u) || !((o->mask >> b->layer) & 1u)) continue;
                    if (jn && joint_blocks_contact(joints, jn, i, k)) continue;
                    float t;
                    ZVec2 nrm;
                    if (body_raycast(o, b->center, dir, best, &t, &nrm) && t < best) { best = t; hit = true; }
                }
                if (hit && best - r < len) {
                    float travel = fmaxf(best - r, 0.0f);
                    b->pos = add(b->pos, mul(dir, travel));
                    b->v = sub(b->v, mul(dir, dot(b->v, dir)));   /* the rest of the motion is absorbed by the next contact pass */
                    b->angle += b->w * dt;
                    continue;
                }
            }
        }
        b->pos = add(b->pos, mul(b->v, dt));
        b->angle += b->w * dt;
    }
    z_free(joints);
}

void z_physics_update(ZPhysicsWorld *w, ZScene *scene, float dt) {
    w->event_count = 0;
    w->accumulator += dt > 0.25f ? 0.25f : dt;
    if (w->accumulator < w->fixed_dt) return;

    Body *bodies;
    int n;
    gather(scene, &bodies, &n);
    w->pair_count = 0;
    float step_time = 0;
    while (w->accumulator >= w->fixed_dt) {
        step_time += w->fixed_dt;
        step(w, scene, bodies, n, w->fixed_dt);
        w->accumulator -= w->fixed_dt;
    }

    /* write back */
    for (int i = 0; i < n; i++) {
        Body *b = &bodies[i];
        if (b->asleep && b->main_body) {
            if (!b->touch || b->wake) { b->d->body.asleep = false; b->d->body.sleep_time = 0; }   /* nothing supports it any more, or it was hit */
            continue;
        }
        if (!b->simulated) continue;
        ZEntityData *d = b->d;
        d->body.velocity = b->v;
        d->body.angular_velocity = b->w;
        if (b->dynamic && d->body.can_sleep && !(d->mask & Z_COMP_JOINT)) {
            bool still = fabsf(b->v.x) + fabsf(b->v.y) < 0.06f && fabsf(b->w) < 0.06f;
            d->body.sleep_time = still ? d->body.sleep_time + step_time : 0;
            if (d->body.sleep_time > 0.5f) { d->body.asleep = true; d->body.velocity = v2(0, 0); d->body.angular_velocity = 0; }
        }
        float da = (b->angle - b->start_angle) * Z_RAD2DEG;
        if (da != 0) d->transform.rotation += da;
        z_entity_set_world_position(scene, b->e, b->pos);
    }
    z_free(bodies);

    /* enter / exit events from pair set differences */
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
        if (i < w->pair_count && (j >= w->prev_count || cur < old)) {
            push_event(w, Z_CONTACT_ENTER, (ZEntity)(cur >> 32), (ZEntity)(cur & 0xFFFFFFFFu), w->pairs[i].trigger); i++;
        } else if (j < w->prev_count && (i >= w->pair_count || old < cur)) {
            push_event(w, Z_CONTACT_EXIT, (ZEntity)(old >> 32), (ZEntity)(old & 0xFFFFFFFFu), w->prev_pairs[j].trigger); j++;
        } else { i++; j++; }
    }
    /* current becomes previous */
    if (w->prev_cap < w->pair_count) {
        w->prev_cap = w->pair_cap;
        w->prev_pairs = z_realloc(w->prev_pairs, sizeof(ZPhysicsPair) * (size_t)w->prev_cap);
    }
    if (w->pair_count > 0) memcpy(w->prev_pairs, w->pairs, sizeof(ZPhysicsPair) * (size_t)w->pair_count);
    w->prev_count = w->pair_count;
}

bool z_collider_contains(const ZScene *scene, ZEntity e, ZVec2 p) {
    const ZEntityData *d = z_entity_get_const(scene, e);
    if (!d || !(d->mask & Z_COMP_COLLIDER)) return false;
    ZMat4 m = z_entity_world_matrix(scene, e);
    ZVec2 local = z_mat4_point(z_mat4_inverse_affine(m), p);
    local = z_v2_sub(local, d->collider.offset);
    if (d->collider.shape == Z_SHAPE_BOX)
        return fabsf(local.x) <= d->collider.size.x * 0.5f && fabsf(local.y) <= d->collider.size.y * 0.5f;
    return z_v2_len(local) <= d->collider.radius;
}

/* ---------------------------------------------------------------- queries */

static bool body_raycast(const struct Body *b, ZVec2 o, ZVec2 dir, float max_dist, float *t_out, ZVec2 *n_out) {
    if (!b->is_box) {
        ZVec2 oc = sub(o, b->center);
        float bb = dot(oc, dir), cc = dot(oc, oc) - b->radius * b->radius;
        if (cc > 0 && bb > 0) return false;
        float disc = bb * bb - cc;
        if (disc < 0) return false;
        float t = -bb - sqrtf(disc);
        if (t < 0) t = 0;
        if (t > max_dist) return false;
        ZVec2 p = add(o, mul(dir, t));
        ZVec2 d = sub(p, b->center);
        float l = sqrtf(dot(d, d));
        *t_out = t; *n_out = l > 1e-6f ? mul(d, 1.0f / l) : mul(dir, -1.0f);
        return true;
    }
    float c = cosf(b->angle), s = sinf(b->angle);
    ZVec2 lo = rot(c, -s, sub(o, b->center)), ld = rot(c, -s, dir);
    float t0 = 0, t1 = max_dist;
    ZVec2 nl = v2(0, 0);
    for (int axis = 0; axis < 2; axis++) {
        float po = axis ? lo.y : lo.x, pd = axis ? ld.y : ld.x, h = axis ? b->half.y : b->half.x;
        if (fabsf(pd) < 1e-8f) { if (po < -h || po > h) return false; continue; }
        float ta = (-h - po) / pd, tb = (h - po) / pd, sign = -1.0f;
        if (ta > tb) { float t = ta; ta = tb; tb = t; sign = 1.0f; }
        if (ta > t0) { t0 = ta; nl = axis ? v2(0, sign) : v2(sign, 0); }
        if (tb < t1) t1 = tb;
        if (t0 > t1) return false;
    }
    *t_out = t0;
    *n_out = (nl.x == 0 && nl.y == 0) ? mul(dir, -1.0f) : rot(c, s, nl);
    return true;
}

bool z_physics_raycast(ZScene *scene, ZVec2 origin, ZVec2 dir, float max_dist, uint32_t layer_mask, ZEntity ignore, ZRayHit *hit) {
    float l = sqrtf(dot(dir, dir));
    if (l < 1e-8f) return false;
    dir = mul(dir, 1.0f / l);
    Body *bodies;
    int n;
    gather(scene, &bodies, &n);
    float best = max_dist;
    int found = -1;
    ZVec2 bn = v2(0, 0);
    for (int i = 0; i < n; i++) {
        Body *b = &bodies[i];
        if (!b->has_shape || b->trigger || b->e == ignore || !((layer_mask >> b->layer) & 1u)) continue;
        update_center(b);
        float t;
        ZVec2 nrm;
        if (body_raycast(b, origin, dir, best, &t, &nrm) && t <= best) { best = t; found = i; bn = nrm; }
    }
    if (found >= 0 && hit) *hit = (ZRayHit){bodies[found].e, add(origin, mul(dir, best)), bn, best};
    z_free(bodies);
    return found >= 0;
}

static int overlap(ZScene *scene, Body *probe, uint32_t layer_mask, ZEntity *out, int max) {
    Body *bodies;
    int n;
    gather(scene, &bodies, &n);
    int cnt = 0;
    update_center(probe);
    for (int i = 0; i < n; i++) {
        Body *b = &bodies[i];
        if (!b->has_shape || !((layer_mask >> b->layer) & 1u)) continue;
        update_center(b);
        ZVec2 d = sub(b->center, probe->center);
        float r = aabb_radius(b) + aabb_radius(probe);
        if (dot(d, d) > r * r) continue;
        if (!collide(probe, b).count) continue;
        bool dup = false;
        for (int k = 0; k < cnt && k < max; k++) dup |= out[k] == b->e;
        if (dup) continue;
        if (cnt < max) out[cnt] = b->e;
        cnt++;
    }
    z_free(bodies);
    return cnt;
}

int z_physics_overlap_circle(ZScene *scene, ZVec2 center, float radius, uint32_t layer_mask, ZEntity *out, int max) {
    Body probe = {0};
    probe.has_shape = true; probe.pos = center; probe.radius = radius;
    return overlap(scene, &probe, layer_mask, out, max);
}

int z_physics_overlap_box(ZScene *scene, ZVec2 center, ZVec2 half_extents, float angle_deg, uint32_t layer_mask, ZEntity *out, int max) {
    Body probe = {0};
    probe.has_shape = probe.is_box = true; probe.pos = center; probe.half = half_extents; probe.angle = angle_deg * Z_DEG2RAD;
    return overlap(scene, &probe, layer_mask, out, max);
}
