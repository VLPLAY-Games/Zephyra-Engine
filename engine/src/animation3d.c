#include "zephyra/animation3d.h"
#include "text_asset.h"
#include <stdio.h>
#include <float.h>

static void q_identity(float *q) {
    q[0] = q[1] = q[2] = 0;
    q[3] = 1;
}
static void q_normalize(float *q) {
    double l = 0;
    for (int i = 0; i < 4; i++)
        l += (double)q[i] * q[i];
    if (!isfinite(l) || l < 1e-20) {
        q_identity(q);
        return;
    }
    l = 1 / sqrt(l);
    for (int i = 0; i < 4; i++)
        q[i] *= (float)l;
}
static void q_mul(const float *a, const float *b, float *out) {
    float v[4] = {
        a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
        a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    memcpy(out, v, sizeof v);
    q_normalize(out);
}
static void q_inv(const float *a, float *out) {
    out[0] = -a[0];
    out[1] = -a[1];
    out[2] = -a[2];
    out[3] = a[3];
    q_normalize(out);
}
static void q_slerp(const float *a, const float *b, float f, float *out) {
    float qa[4], qb[4];
    memcpy(qa, a, sizeof qa);
    memcpy(qb, b, sizeof qb);
    q_normalize(qa);
    q_normalize(qb);
    float dot = 0;
    for (int i = 0; i < 4; i++)
        dot += qa[i] * qb[i];
    if (dot < 0) {
        dot = -dot;
        for (int i = 0; i < 4; i++)
            qb[i] = -qb[i];
    }
    float x = 1 - f, y = f;
    if (dot < .9995f) {
        float theta = acosf(z_clamp(dot, -1, 1)), s = sinf(theta);
        x = sinf((1 - f) * theta) / s;
        y = sinf(f * theta) / s;
    }
    for (int i = 0; i < 4; i++)
        out[i] = qa[i] * x + qb[i] * y;
    q_normalize(out);
}
static void q_between(ZVec3 a, ZVec3 b, float *q) {
    a = z_v3_norm(a);
    b = z_v3_norm(b);
    float d = z_v3_dot(a, b);
    if (d < -.99999f) {
        ZVec3 axis = z_v3_cross(a, fabsf(a.x) < .8f ? z_v3(1, 0, 0) : z_v3(0, 1, 0));
        axis = z_v3_norm(axis);
        q[0] = axis.x;
        q[1] = axis.y;
        q[2] = axis.z;
        q[3] = 0;
    } else {
        ZVec3 c = z_v3_cross(a, b);
        q[0] = c.x;
        q[1] = c.y;
        q[2] = c.z;
        q[3] = 1 + d;
    }
    q_normalize(q);
}
static ZMat4 pose_matrix(const ZPose3 *p) {
    float q[4];
    memcpy(q, p->r, sizeof q);
    q_normalize(q);
    float x = q[0], y = q[1], z = q[2], w = q[3];
    ZMat4 m = z_mat4_identity();
    m.m[0] = (1 - 2 * (y * y + z * z)) * p->s.x;
    m.m[1] = 2 * (x * y + z * w) * p->s.x;
    m.m[2] = 2 * (x * z - y * w) * p->s.x;
    m.m[4] = 2 * (x * y - z * w) * p->s.y;
    m.m[5] = (1 - 2 * (x * x + z * z)) * p->s.y;
    m.m[6] = 2 * (y * z + x * w) * p->s.y;
    m.m[8] = 2 * (x * z + y * w) * p->s.z;
    m.m[9] = 2 * (y * z - x * w) * p->s.z;
    m.m[10] = (1 - 2 * (x * x + y * y)) * p->s.z;
    m.m[12] = p->t.x;
    m.m[13] = p->t.y;
    m.m[14] = p->t.z;
    return m;
}
void z_pose3_bind(const ZModel *m, ZPose3 *p) {
    for (int i = 0; i < m->node_count; i++) {
        p[i].t = m->nodes[i].t;
        p[i].s = m->nodes[i].s;
        memcpy(p[i].r, m->nodes[i].r, sizeof p[i].r);
        q_normalize(p[i].r);
    }
}
bool z_pose3_sample(const ZModel *m, int clip, double time, bool loop, ZPose3 *pose) {
    if (!m || !pose || !isfinite(time))
        return false;
    z_pose3_bind(m, pose);
    if (clip < 0)
        return true;
    if (clip >= m->anim_count)
        return false;
    const ZModelAnim *a = &m->anims[clip];
    double t = time;
    if (a->duration > 0) {
        t = loop ? fmod(time, a->duration) : fmin(fmax(time, 0), a->duration);
        if (t < 0)
            t += a->duration;
    } else
        t = 0;
    for (int k = 0; k < a->channel_count; k++) {
        const ZModelChannel *c = &a->channels[k];
        if (c->node < 0 || c->node >= m->node_count || c->count <= 0 || !c->times || !c->values || c->path < 0 ||
            c->path > 2)
            continue;
        int lo = 0, hi = c->count - 1;
        while (lo + 1 < hi) {
            int mid = lo + (hi - lo) / 2;
            if (c->times[mid] <= t)
                lo = mid;
            else
                hi = mid;
        }
        if (t <= c->times[0])
            lo = hi = 0;
        else if (t >= c->times[c->count - 1])
            lo = hi = c->count - 1;
        int stride = c->path == 1 ? 4 : 3;
        float v[4], f = hi != lo && c->linear ? (float)((t - c->times[lo]) / (c->times[hi] - c->times[lo])) : 0;
        const float *x = c->values + lo * stride * (c->linear == 2 ? 3 : 1),
                    *y = c->values + hi * stride * (c->linear == 2 ? 3 : 1);
        if (c->linear == 2) {
            float span = c->times[hi] - c->times[lo], f2 = f * f, f3 = f2 * f;
            for (int i = 0; i < stride; i++)
                v[i] = (2 * f3 - 3 * f2 + 1) * x[stride + i] + (f3 - 2 * f2 + f) * span * x[2 * stride + i] +
                       (-2 * f3 + 3 * f2) * y[stride + i] + (f3 - f2) * span * y[i];
            if (c->path == 1)
                q_normalize(v);
        } else if (c->path == 1)
            q_slerp(x, y, f, v);
        else
            for (int i = 0; i < 3; i++)
                v[i] = z_lerp(x[i], y[i], f);
        if (c->path == 0)
            pose[c->node].t = z_v3(v[0], v[1], v[2]);
        else if (c->path == 2)
            pose[c->node].s = z_v3(v[0], v[1], v[2]);
        else
            memcpy(pose[c->node].r, v, sizeof v);
    }
    return true;
}
bool z_pose3_world(const ZModel *m, const ZPose3 *pose, ZMat4 *world, unsigned char *done) {
    if (!m || !pose || !world || !done)
        return false;
    memset(done, 0, (size_t)m->node_count);
    int left = m->node_count;
    for (int pass = 0; pass < m->node_count && left; pass++) {
        bool progress = false;
        for (int i = 0; i < m->node_count; i++) {
            if (done[i])
                continue;
            int p = m->nodes[i].parent;
            if (p >= m->node_count || p == i || p < -1)
                return false;
            if (p >= 0 && !done[p])
                continue;
            ZMat4 local = pose_matrix(&pose[i]);
            world[i] = p >= 0 ? z_mat4_mul(world[p], local) : local;
            done[i] = 1;
            left--;
            progress = true;
        }
        if (!progress)
            return false;
    }
    return left == 0;
}
void z_pose3_blend(const ZPose3 *a, const ZPose3 *b, float weight, const float *mask, int n, ZPose3 *out) {
    for (int i = 0; i < n; i++) {
        float w = z_clamp(weight * (mask ? mask[i] : 1), 0, 1);
        ZPose3 p;
        p.t = z_v3_add(a[i].t, z_v3_mul(z_v3_sub(b[i].t, a[i].t), w));
        p.s = z_v3_add(a[i].s, z_v3_mul(z_v3_sub(b[i].s, a[i].s), w));
        q_slerp(a[i].r, b[i].r, w, p.r);
        out[i] = p;
    }
}
void z_pose3_additive(const ZPose3 *base, const ZPose3 *add, const ZPose3 *ref, float weight, const float *mask, int n,
                      ZPose3 *out) {
    for (int i = 0; i < n; i++) {
        float w = z_clamp(weight * (mask ? mask[i] : 1), 0, 1);
        ZPose3 p = base[i];
        float inv[4], delta[4], id[4], r[4];
        p.t = z_v3_add(p.t, z_v3_mul(z_v3_sub(add[i].t, ref[i].t), w));
        q_inv(ref[i].r, inv);
        q_mul(inv, add[i].r, delta);
        q_identity(id);
        q_slerp(id, delta, w, r);
        q_mul(base[i].r, r, p.r);
        float *s = &p.s.x;
        const float *a = &add[i].s.x, *b = &ref[i].s.x;
        for (int j = 0; j < 3; j++)
            if (fabsf(b[j]) > 1e-8f)
                s[j] *= z_lerp(1, a[j] / b[j], w);
        out[i] = p;
    }
}
bool z_pose3_skin_cpu(const ZMesh *m, const ZMat4 *joints, int count, ZVec3 *out) {
    if (!m || !out || !joints || count < 1 || !m->skin_joints || !m->skin_weights)
        return false;
    for (int i = 0; i < m->vertex_count; i++) {
        ZVec3 v = z_v3(m->verts[i].pos[0], m->verts[i].pos[1], m->verts[i].pos[2]), p = {0};
        for (int k = 0; k < 4; k++) {
            float index = m->skin_joints[i * 4 + k], w = m->skin_weights[i * 4 + k];
            if (!isfinite(index) || index < 0 || index >= count || floorf(index) != index || !isfinite(w) || w < 0)
                return false;
            p = z_v3_add(p, z_v3_mul(z_mat4_point3(joints[(int)index], v), w));
        }
        out[i] = p;
    }
    return true;
}
static bool finite3(ZVec3 v) { return isfinite(v.x) && isfinite(v.y) && isfinite(v.z); }
static bool chain_valid(const ZModel *m, const int *chain, int count) {
    if (!m || m->node_count > Z_ANIM3D_BONES || count < 2 || count > 32)
        return false;
    for (int i = 0; i < count; i++)
        if (chain[i] < 0 || chain[i] >= m->node_count || (i && m->nodes[chain[i]].parent != chain[i - 1]))
            return false;
    return true;
}
static void world_rotation(const ZModel *m, const ZPose3 *p, int node, float *q) {
    q_identity(q);
    int chain[Z_ANIM3D_BONES], n = 0;
    while (node >= 0 && n < Z_ANIM3D_BONES) {
        chain[n++] = node;
        node = m->nodes[node].parent;
    }
    while (n)
        q_mul(q, p[chain[--n]].r, q);
}
static bool apply_chain(const ZModel *m, ZPose3 *p, const int *chain, int n, const ZVec3 *target, float weight) {
    ZMat4 world[Z_ANIM3D_BONES];
    unsigned char done[Z_ANIM3D_BONES];
    for (int i = 0; i < n - 1; i++) {
        if (!z_pose3_world(m, p, world, done))
            return false;
        int node = chain[i], child = chain[i + 1], parent = m->nodes[node].parent;
        ZVec3 here = z_mat4_point3(world[node], z_v3(0, 0, 0)), next = z_mat4_point3(world[child], z_v3(0, 0, 0));
        float delta[4], worldq[4], parentq[4], inv[4], desired[4], local[4];
        q_between(z_v3_sub(next, here), z_v3_sub(target[i + 1], here), delta);
        world_rotation(m, p, node, worldq);
        q_mul(delta, worldq, desired);
        if (parent >= 0)
            world_rotation(m, p, parent, parentq);
        else
            q_identity(parentq);
        q_inv(parentq, inv);
        q_mul(inv, desired, local);
        q_slerp(p[node].r, local, weight, p[node].r);
    }
    return true;
}
bool z_ik3_two_bone(const ZModel *m, ZPose3 *p, int root, int mid, int tip, ZVec3 target, ZVec3 pole, float weight) {
    int chain[3] = {root, mid, tip};
    if (!chain_valid(m, chain, 3) || !isfinite(weight) || !finite3(target) || !finite3(pole))
        return false;
    ZMat4 world[Z_ANIM3D_BONES];
    unsigned char done[Z_ANIM3D_BONES];
    if (!z_pose3_world(m, p, world, done))
        return false;
    ZVec3 a = z_mat4_point3(world[root], z_v3(0, 0, 0)), b = z_mat4_point3(world[mid], z_v3(0, 0, 0)),
          c = z_mat4_point3(world[tip], z_v3(0, 0, 0));
    float l1 = z_v3_len(z_v3_sub(b, a)), l2 = z_v3_len(z_v3_sub(c, b)), distance = z_v3_len(z_v3_sub(target, a));
    if (l1 < 1e-7f || l2 < 1e-7f)
        return false;
    ZVec3 dir = distance > 1e-7f ? z_v3_mul(z_v3_sub(target, a), 1 / distance) : z_v3_norm(z_v3_sub(c, a));
    if (z_v3_len(dir) < .5f)
        dir = z_v3(1, 0, 0);
    float d = z_clamp(distance, fabsf(l1 - l2) + 1e-5f, l1 + l2 - 1e-5f);
    ZVec3 up = z_v3_sub(pole, a);
    up = z_v3_sub(up, z_v3_mul(dir, z_v3_dot(up, dir)));
    if (z_v3_len(up) < 1e-6f)
        up = z_v3_cross(dir, fabsf(dir.y) < .9f ? z_v3(0, 1, 0) : z_v3(1, 0, 0));
    up = z_v3_norm(up);
    float x = (l1 * l1 - l2 * l2 + d * d) / (2 * d), h = sqrtf(fmaxf(0, l1 * l1 - x * x));
    ZVec3 points[3] = {a, z_v3_add(a, z_v3_add(z_v3_mul(dir, x), z_v3_mul(up, h))), z_v3_add(a, z_v3_mul(dir, d))};
    return apply_chain(m, p, chain, 3, points, z_clamp(weight, 0, 1));
}
bool z_ik3_fabrik(const ZModel *m, ZPose3 *p, const int *chain, int n, ZVec3 target, int iterations, float tolerance,
                  float weight) {
    if (!finite3(target) || !chain_valid(m, chain, n) || iterations < 1 || iterations > 128 || !isfinite(tolerance) ||
        tolerance < 0 || !isfinite(weight))
        return false;
    ZMat4 world[Z_ANIM3D_BONES];
    unsigned char done[Z_ANIM3D_BONES];
    if (!z_pose3_world(m, p, world, done))
        return false;
    ZVec3 v[32], base;
    float lengths[31], total = 0;
    for (int i = 0; i < n; i++) {
        v[i] = z_mat4_point3(world[chain[i]], z_v3(0, 0, 0));
        if (i) {
            lengths[i - 1] = z_v3_len(z_v3_sub(v[i], v[i - 1]));
            if (lengths[i - 1] < 1e-7f)
                return false;
            total += lengths[i - 1];
        }
    }
    base = v[0];
    if (z_v3_len(z_v3_sub(target, base)) >= total) {
        ZVec3 dir = z_v3_norm(z_v3_sub(target, base));
        for (int i = 1; i < n; i++)
            v[i] = z_v3_add(v[i - 1], z_v3_mul(dir, lengths[i - 1]));
    } else
        for (int step = 0; step < iterations; step++) {
            v[n - 1] = target;
            for (int i = n - 2; i >= 0; i--)
                v[i] = z_v3_add(v[i + 1], z_v3_mul(z_v3_norm(z_v3_sub(v[i], v[i + 1])), lengths[i]));
            v[0] = base;
            for (int i = 1; i < n; i++)
                v[i] = z_v3_add(v[i - 1], z_v3_mul(z_v3_norm(z_v3_sub(v[i], v[i - 1])), lengths[i - 1]));
            if (z_v3_len(z_v3_sub(v[n - 1], target)) <= tolerance)
                break;
        }
    return apply_chain(m, p, chain, n, v, z_clamp(weight, 0, 1));
}
bool z_ik3_limit(const ZModel *m, ZPose3 *pose, int bone, ZVec3 axis, float max_swing, float max_twist) {
    if (!m || !pose || bone < 0 || bone >= m->node_count || !finite3(axis) || z_v3_len(axis) < 1e-6f ||
        !isfinite(max_swing) || !isfinite(max_twist) || max_swing < 0 || max_swing > 180 || max_twist < 0 ||
        max_twist > 180)
        return false;
    axis = z_v3_norm(axis);
    float inverse[4], delta[4], twist[4], swing[4], id[4];
    q_inv(m->nodes[bone].r, inverse);
    q_mul(inverse, pose[bone].r, delta);
    float projection = delta[0] * axis.x + delta[1] * axis.y + delta[2] * axis.z;
    twist[0] = axis.x * projection;
    twist[1] = axis.y * projection;
    twist[2] = axis.z * projection;
    twist[3] = delta[3];
    q_normalize(twist);
    q_inv(twist, inverse);
    q_mul(delta, inverse, swing);
    q_identity(id);
    float angle = 2 * acosf(z_clamp(fabsf(swing[3]), 0, 1));
    if (max_swing > 0 && angle > max_swing * Z_DEG2RAD)
        q_slerp(id, swing, max_swing * Z_DEG2RAD / angle, swing);
    angle = 2 * acosf(z_clamp(fabsf(twist[3]), 0, 1));
    if (max_twist > 0 && angle > max_twist * Z_DEG2RAD)
        q_slerp(id, twist, max_twist * Z_DEG2RAD / angle, twist);
    q_mul(swing, twist, delta);
    q_mul(m->nodes[bone].r, delta, pose[bone].r);
    return true;
}
static int bone_name(const ZModel *m, const char *name) {
    int found = -1;
    for (int i = 0; i < m->node_count; i++)
        if (!strcmp(m->nodes[i].name, name)) {
            if (found >= 0)
                return -1;
            found = i;
        }
    return found;
}
bool z_retarget3d_by_name(const ZModel *s, const ZModel *t, ZRetarget3D *map) {
    if (!s || !t || !map || s->node_count > Z_ANIM3D_BONES || t->node_count > Z_ANIM3D_BONES)
        return false;
    memset(map, 0, sizeof *map);
    map->root_scale = 1;
    for (int i = 0; i < t->node_count; i++) {
        int j = bone_name(s, t->nodes[i].name);
        if (j < 0 || !t->nodes[i].name[0])
            continue;
        map->source[map->count] = j;
        map->target[map->count++] = i;
    }
    return map->count > 0;
}
bool z_retarget3d_load(ZRetarget3D *map, const char *path, const ZModel *s, const ZModel *t) {
    char *text = z_read_file(path, NULL);
    if (!text)
        return false;
    ZRetarget3D tmp = {0};
    tmp.root_scale = 1;
    char *save = NULL, *line = strtok_r(text, "\r\n", &save);
    bool ok = line && !strcmp(line, "ZRETARGET3D 1");
    while (ok && (line = strtok_r(NULL, "\r\n", &save))) {
        if (!z_asset_quotes_valid(line, 47, 47)) {
            ok = false;
            break;
        }
        char a[48], b[48], extra;
        float scale;
        if (sscanf(line, "scale %f %c", &scale, &extra) == 1) {
            if (!isfinite(scale) || scale <= 0)
                ok = false;
            else
                tmp.root_scale = scale;
        } else if (sscanf(line, "bone \"%47[^\"]\" \"%47[^\"]\" %c", a, b, &extra) == 2 && tmp.count < Z_ANIM3D_BONES) {
            int x = bone_name(s, a), y = bone_name(t, b);
            if (x < 0 || y < 0) {
                ok = false;
                break;
            }
            for (int i = 0; i < tmp.count; i++)
                if (tmp.source[i] == x || tmp.target[i] == y)
                    ok = false;
            tmp.source[tmp.count] = x;
            tmp.target[tmp.count++] = y;
        } else if (line[0] != '#')
            ok = false;
    }
    if (ok && tmp.count)
        *map = tmp;
    else
        ok = false;
    z_free(text);
    return ok;
}
bool z_retarget3d_pose(const ZModel *s, const ZPose3 *sp, const ZModel *t, const ZRetarget3D *map, ZPose3 *out) {
    if (!s || !t || !map || map->count < 1 || map->count > Z_ANIM3D_BONES || !isfinite(map->root_scale) ||
        map->root_scale <= 0)
        return false;
    if (s->node_count > Z_ANIM3D_BONES || t->node_count > Z_ANIM3D_BONES)
        return false;
    z_pose3_bind(t, out);
    ZPose3 source_bind[Z_ANIM3D_BONES], target_bind[Z_ANIM3D_BONES];
    z_pose3_bind(s, source_bind);
    z_pose3_bind(t, target_bind);
    int source_for[Z_ANIM3D_BONES];
    unsigned char done[Z_ANIM3D_BONES] = {0};
    for (int i = 0; i < t->node_count; i++)
        source_for[i] = -1;
    for (int i = 0; i < map->count; i++) {
        int a = map->source[i], b = map->target[i];
        if (a < 0 || a >= s->node_count || b < 0 || b >= t->node_count || source_for[b] >= 0)
            return false;
        source_for[b] = a;
    }
    int left = t->node_count;
    for (int pass = 0; pass < t->node_count && left; pass++)
        for (int b = 0; b < t->node_count; b++) {
            if (done[b])
                continue;
            int parent = t->nodes[b].parent;
            if (parent >= t->node_count || parent < -1)
                return false;
            if (parent >= 0 && !done[parent])
                continue;
            int a = source_for[b];
            if (a >= 0) {
                float source_rotation[4], source_reference[4], target_reference[4], inverse[4], delta[4], desired[4],
                    parent_rotation[4];
                world_rotation(s, sp, a, source_rotation);
                world_rotation(s, source_bind, a, source_reference);
                world_rotation(t, target_bind, b, target_reference);
                q_inv(source_reference, inverse);
                q_mul(source_rotation, inverse, delta);
                q_mul(delta, target_reference, desired);
                if (parent >= 0)
                    world_rotation(t, out, parent, parent_rotation);
                else
                    q_identity(parent_rotation);
                q_inv(parent_rotation, inverse);
                q_mul(inverse, desired, out[b].r);
                if (parent < 0)
                    out[b].t = z_v3_add(t->nodes[b].t, z_v3_mul(z_v3_sub(sp[a].t, s->nodes[a].t), map->root_scale));
                const float *ss = &s->nodes[a].s.x, *ts = &t->nodes[b].s.x, *ps = &sp[a].s.x;
                float *os = &out[b].s.x;
                for (int k = 0; k < 3; k++)
                    if (fabsf(ss[k]) > 1e-8f)
                        os[k] = ts[k] * ps[k] / ss[k];
            }
            done[b] = 1;
            left--;
        }
    if (left)
        return false;
    return true;
}

/* ------------------- scene-owned graph evaluation ------------------- */
extern unsigned z_anim3d_generation(void);
typedef struct A3Instance {
    struct A3Instance *next;
    ZEntity entity;
    unsigned generation;
    const ZModel *model;
    const ZAnim3DAsset *asset;
    char model_path[256], asset_path[256];
    const ZModel *sources[Z_ANIM3D_NODES];
    ZRetarget3D maps[Z_ANIM3D_NODES];
    int clips[Z_ANIM3D_NODES];
    ZPose3 *poses, *output, *snapshot, *temporary, *reference, *source_pose, *base;
    ZMat4 *world;
    unsigned char *scratch;
    float weights[Z_ANIM3D_NODES][8], duration[Z_ANIM3D_NODES], active[Z_ANIM3D_NODES];
    int emitted[Z_ANIM3D_EVENTS];
    ZPose3 root_delta;
    int state, fade_source;
    double phase, previous, fade_time, fade_duration, source_phase;
    bool fading, ready;
} A3Instance;
typedef struct A3Scene {
    A3Instance *instances;
    ZAnim3DEmitted queue[256];
    int count;
    unsigned dropped;
} A3Scene;
static void instance_free(A3Instance *r) {
    z_free(r->poses);
    z_free(r->world);
    z_free(r->scratch);
    z_free(r);
}
void z_anim3d_scene_free(ZScene *s) {
    if (!s || !s->animation3d_runtime)
        return;
    A3Scene *c = s->animation3d_runtime;
    A3Instance *r = c->instances;
    while (r) {
        A3Instance *next = r->next;
        instance_free(r);
        r = next;
    }
    z_free(c);
    s->animation3d_runtime = NULL;
}
static A3Instance *instance_find(const ZScene *s, ZEntity e) {
    A3Scene *c = s->animation3d_runtime;
    if (!c)
        return NULL;
    for (A3Instance *r = c->instances; r; r = r->next)
        if (r->entity == e)
            return r;
    return NULL;
}
static void q_from_matrix(ZMat4 m, float *q) {
    float trace = m.m[0] + m.m[5] + m.m[10];
    if (trace > 0) {
        float s = sqrtf(trace + 1) * 2;
        q[3] = s * .25f;
        q[0] = (m.m[6] - m.m[9]) / s;
        q[1] = (m.m[8] - m.m[2]) / s;
        q[2] = (m.m[1] - m.m[4]) / s;
    } else {
        int i = m.m[5] > m.m[0] ? 1 : 0;
        if (m.m[10] > m.m[i * 5])
            i = 2;
        int j = (i + 1) % 3, k = (i + 2) % 3;
        float s = sqrtf(fmaxf(0, 1 + m.m[i * 5] - m.m[j * 5] - m.m[k * 5])) * 2;
        if (s < 1e-7f) {
            q_identity(q);
            return;
        }
        q[i] = s * .25f;
        q[j] = (m.m[j * 4 + i] + m.m[i * 4 + j]) / s;
        q[k] = (m.m[k * 4 + i] + m.m[i * 4 + k]) / s;
        q[3] = (m.m[j * 4 + k] - m.m[k * 4 + j]) / s;
    }
    q_normalize(q);
}
static A3Instance *instance_create(ZScene *s, ZEntity e, ZEntityData *d) {
    const ZAnim3DAsset *a = z_anim3d_asset_get(d->mesh.animator3d.controller);
    const ZModel *m = z_model_get(d->mesh.mesh);
    if (!a || !m || m->node_count < 1 || m->node_count > Z_ANIM3D_BONES || a->root_node >= m->node_count)
        return NULL;
    if (a->root_node >= 0 && m->nodes[a->root_node].parent >= 0) {
        Z_ERROR("Animation root must be a model root");
        return NULL;
    }
    A3Instance *r = z_alloc(sizeof *r);
    r->entity = e;
    r->generation = z_anim3d_generation();
    r->asset = a;
    r->model = m;
    r->state = a->initial_state;
    snprintf(r->model_path, 256, "%s", d->mesh.mesh);
    snprintf(r->asset_path, 256, "%s", d->mesh.animator3d.controller);
    size_t bones = (size_t)m->node_count;
    r->poses = z_alloc(sizeof(ZPose3) * (bones * (size_t)(a->node_count + 5) + Z_ANIM3D_BONES));
    r->output = r->poses + bones * a->node_count;
    r->snapshot = r->output + bones;
    r->temporary = r->snapshot + bones;
    r->reference = r->temporary + bones;
    r->base = r->reference + bones;
    r->source_pose = r->base + bones;
    r->world = z_alloc(sizeof(ZMat4) * bones);
    r->scratch = z_alloc(bones);
    z_pose3_bind(m, r->reference);
    z_pose3_bind(m, r->output);
    for (int i = 0; i < a->node_count; i++)
        if (a->nodes[i].type == Z_ANIM3D_CLIP) {
            const ZAnim3DNode *n = &a->nodes[i];
            const ZModel *source = n->source[0] ? z_model_get(n->source) : m;
            if (!source || source->node_count > Z_ANIM3D_BONES) {
                instance_free(r);
                return NULL;
            }
            r->sources[i] = source;
            r->clips[i] = z_model_anim_index(source, n->clip);
            if (r->clips[i] < 0) {
                Z_ERROR("Missing clip '%s'", n->clip);
                instance_free(r);
                return NULL;
            }
            if (source != m) {
                bool ok = n->retarget[0] ? z_retarget3d_load(&r->maps[i], n->retarget, source, m)
                                         : z_retarget3d_by_name(source, m, &r->maps[i]);
                if (!ok) {
                    Z_ERROR("Invalid retarget map for '%s'", n->clip);
                    instance_free(r);
                    return NULL;
                }
            }
        }
    for (int i = 0; i < a->ik_count; i++)
        if (!chain_valid(m, a->ik[i].chain, a->ik[i].count)) {
            instance_free(r);
            return NULL;
        }
    for (int i = 0; i < a->parameter_count; i++)
        if (!(d->mesh.animator3d.parameter_overrides & (1u << i)))
            d->mesh.animator3d.parameters[i] = a->defaults[i];
    A3Scene *c = s->animation3d_runtime;
    if (!c) {
        c = z_alloc(sizeof *c);
        s->animation3d_runtime = c;
    }
    r->next = c->instances;
    c->instances = r;
    return r;
}
static void graph_weights(A3Instance *r, const float *parameters) {
    const ZAnim3DAsset *a = r->asset;
    for (int i = 0; i < a->node_count; i++) {
        const ZAnim3DNode *n = &a->nodes[i];
        float *weights = r->weights[i];
        memset(weights, 0, 8 * sizeof(float));
        if (n->type == Z_ANIM3D_CLIP) {
            r->duration[i] = fabsf(n->speed) > 1e-8f ? r->sources[i]->anims[r->clips[i]].duration / fabsf(n->speed)
                                                     : r->sources[i]->anims[r->clips[i]].duration;
            continue;
        }
        float x = parameters[n->param_x], y = n->type == Z_ANIM3D_BLEND2D ? parameters[n->param_y] : 0;
        if (n->type == Z_ANIM3D_BLEND1D) {
            int low = -1, high = -1;
            for (int j = 0; j < n->count; j++) {
                if (n->points[j].x <= x && (low < 0 || n->points[j].x > n->points[low].x))
                    low = j;
                if (n->points[j].x >= x && (high < 0 || n->points[j].x < n->points[high].x))
                    high = j;
            }
            if (low < 0)
                weights[high] = 1;
            else if (high < 0 || low == high)
                weights[low] = 1;
            else {
                float f = (float)(((double)x - n->points[low].x) / ((double)n->points[high].x - n->points[low].x));
                weights[low] = 1 - f;
                weights[high] = f;
            }
        } else {
            double total = 0, distances[8] = {0};
            int exact = -1;
            for (int j = 0; j < n->count; j++) {
                double dx = (double)x - n->points[j].x, dy = (double)y - n->points[j].y, d = dx * dx + dy * dy;
                if (d < 1e-10) {
                    exact = j;
                    break;
                }
                distances[j] = 1 / d;
                total += distances[j];
            }
            if (exact >= 0)
                weights[exact] = 1;
            else
                for (int j = 0; j < n->count; j++)
                    weights[j] = (float)(distances[j] / total);
        }
        double duration = 0;
        for (int j = 0; j < n->count; j++)
            if (weights[j] > 0)
                duration += (double)weights[j] * r->duration[n->children[j]];
        r->duration[i] = (float)fmin(duration, FLT_MAX);
    }
}
static bool sample_node(A3Instance *r, int i, double time, bool loop, ZPose3 *out) {
    const ZModel *source = r->sources[i];
    if (source == r->model)
        return z_pose3_sample(source, r->clips[i], time, loop, out);
    if (!z_pose3_sample(source, r->clips[i], time, loop, r->source_pose))
        return false;
    return z_retarget3d_pose(source, r->source_pose, r->model, &r->maps[i], out);
}
static ZMat4 matrix_power(ZMat4 a, double power) {
    if (power < 0) {
        a = z_mat4_inverse(a);
        power = -power;
    }
    ZMat4 out = z_mat4_identity();
    /* Time is finite and bounded by the public update path. */
    uint64_t p = (uint64_t)fmin(power, 1e12);
    while (p) {
        if (p & 1)
            out = z_mat4_mul(out, a);
        p >>= 1;
        if (p)
            a = z_mat4_mul(a, a);
    }
    return out;
}
static ZMat4 extended_root(A3Instance *r, int node, double phase) {
    int root = r->asset->root_node;
    const ZAnim3DNode *n = &r->asset->nodes[node];
    float length = r->sources[node]->anims[r->clips[node]].duration;
    if (length <= 0 || n->speed == 0) {
        ZPose3 pose = r->reference[root];
        pose.s = z_v3(1, 1, 1);
        return pose_matrix(&pose);
    }
    double time = phase * length * (n->speed < 0 ? -1 : 1), cycles = n->loop ? floor(time / length) : 0;
    sample_node(r, node, n->loop ? time - cycles * length : time, false, r->temporary);
    ZPose3 current = r->temporary[root];
    current.s = z_v3(1, 1, 1);
    if (!n->loop)
        return pose_matrix(&current);
    sample_node(r, node, 0, false, r->temporary);
    ZPose3 begin = r->temporary[root];
    begin.s = z_v3(1, 1, 1);
    sample_node(r, node, length, false, r->temporary);
    ZPose3 end = r->temporary[root];
    end.s = z_v3(1, 1, 1);
    ZMat4 start = pose_matrix(&begin), inv = z_mat4_inverse(start), cycle = z_mat4_mul(inv, pose_matrix(&end));
    return z_mat4_mul(z_mat4_mul(z_mat4_mul(start, matrix_power(cycle, cycles)), inv), pose_matrix(&current));
}
static ZPose3 graph_evaluate(A3Instance *r, int root, double previous, double phase, ZPose3 *out) {
    const ZAnim3DAsset *a = r->asset;
    int bones = r->model->node_count;
    ZPose3 deltas[Z_ANIM3D_NODES];
    unsigned char needed[Z_ANIM3D_NODES] = {0};
    needed[root] = 1;
    for (int i = a->node_count - 1; i >= 0; i--)
        if (needed[i])
            for (int j = 0; j < a->nodes[i].count; j++)
                if (r->weights[i][j] > 0)
                    needed[a->nodes[i].children[j]] = 1;
    for (int i = 0; i < a->node_count; i++) {
        if (!needed[i])
            continue;
        const ZAnim3DNode *n = &a->nodes[i];
        ZPose3 *pose = r->poses + i * bones;
        ZPose3 *delta = &deltas[i];
        memset(delta, 0, sizeof *delta);
        q_identity(delta->r);
        delta->s = z_v3(1, 1, 1);
        if (n->type == Z_ANIM3D_CLIP) {
            float length = r->sources[i]->anims[r->clips[i]].duration;
            double time = n->speed == 0 ? 0 : phase * length * (n->speed < 0 ? -1 : 1);
            sample_node(r, i, time, n->loop, pose);
            if (a->root_node >= 0) {
                ZMat4 before = extended_root(r, i, previous), after = extended_root(r, i, phase),
                      d = z_mat4_mul(z_mat4_inverse(before), after);
                delta->t = z_v3(d.m[12], d.m[13], d.m[14]);
                q_from_matrix(d, delta->r);
            }
        } else {
            float total = 0;
            for (int j = 0; j < n->count; j++) {
                float w = r->weights[i][j];
                if (w <= 0)
                    continue;
                int child = n->children[j];
                if (total == 0) {
                    memcpy(pose, r->poses + child * bones, sizeof(ZPose3) * (size_t)bones);
                    *delta = deltas[child];
                } else {
                    z_pose3_blend(pose, r->poses + child * bones, w / (total + w), NULL, bones, pose);
                    z_pose3_blend(delta, &deltas[child], w / (total + w), NULL, 1, delta);
                }
                total += w;
            }
        }
    }
    memcpy(out, r->poses + root * bones, sizeof(ZPose3) * (size_t)bones);
    return deltas[root];
}
static void emit_graph(A3Scene *scene, A3Instance *r, int root, double before, double after, float contribution) {
    const ZAnim3DAsset *a = r->asset;
    memset(r->active, 0, sizeof r->active);
    r->active[root] = contribution;
    for (int i = a->node_count - 1; i >= 0; i--) {
        const ZAnim3DNode *n = &a->nodes[i];
        float weight = r->active[i];
        if (weight <= 1e-5f)
            continue;
        if (n->type != Z_ANIM3D_CLIP) {
            for (int j = 0; j < n->count; j++)
                r->active[n->children[j]] += weight * r->weights[i][j];
            continue;
        }
        double duration = r->sources[i]->anims[r->clips[i]].duration;
        if (duration <= 0 || n->speed == 0)
            continue;
        double t0 = before * duration * (n->speed < 0 ? -1 : 1), t1 = after * duration * (n->speed < 0 ? -1 : 1);
        if (!n->loop) {
            t0 = fmin(fmax(t0, 0), duration);
            t1 = fmin(fmax(t1, 0), duration);
        }
        for (int j = 0; j < a->event_count; j++) {
            const ZAnim3DEvent *e = &a->events[j];
            if (strcmp(e->clip, n->clip) || e->time > duration)
                continue;
            double occurrences;
            if (n->loop)
                occurrences = t1 >= t0 ? floor((t1 - e->time) / duration) - floor((t0 - e->time) / duration)
                                       : ceil((t0 - e->time) / duration) - ceil((t1 - e->time) / duration);
            else
                occurrences = t1 >= t0 ? (e->time > t0 && e->time <= t1) : (e->time < t0 && e->time >= t1);
            if (occurrences <= 0)
                continue;
            if (r->emitted[j] >= 0) {
                ZAnim3DEmitted *e = &scene->queue[r->emitted[j]];
                uint64_t count = (uint64_t)fmin(occurrences, 1e12);
                if (e->occurrences < count)
                    e->occurrences = count;
                continue;
            }
            if (scene->count >= 256) {
                scene->dropped++;
                continue;
            }
            r->emitted[j] = scene->count;
            ZAnim3DEmitted *out = &scene->queue[scene->count++];
            out->entity = r->entity;
            snprintf(out->name, 48, "%s", e->name);
            out->value = e->value;
            out->occurrences = (uint64_t)fmin(occurrences, 1e12);
        }
    }
}
static bool condition(float a, int op, float b) {
    switch (op) {
    case 0:
        return a > b;
    case 1:
        return a < b;
    case 2:
        return a >= b;
    case 3:
        return a <= b;
    case 4:
        return a == b;
    default:
        return a != b;
    }
}
void z_anim3d_update(ZScene *s, float dt) {
    if (!s || !isfinite(dt) || dt < 0 || dt > 86400)
        return;
    A3Scene *scene = s->animation3d_runtime;
    if (scene) {
        A3Instance **link = &scene->instances;
        while (*link) {
            A3Instance *r = *link;
            ZEntityData *d = z_entity_get(s, r->entity);
            if (!d || !(d->mask & Z_COMP_MESH) || r->generation != z_anim3d_generation() ||
                strcmp(r->asset_path, d->mesh.animator3d.controller) || strcmp(r->model_path, d->mesh.mesh)) {
                *link = r->next;
                instance_free(r);
            } else
                link = &r->next;
        }
    }
    for (int slot = 0; slot < s->count; slot++) {
        ZEntityData *d = &s->slots[slot];
        if (!d->alive || !(d->mask & Z_COMP_MESH) || !d->mesh.animator3d.controller[0])
            continue;
        ZEntity e = z_entity_handle(d, slot);
        if (!z_entity_active_in_hierarchy(s, e))
            continue;
        A3Instance *r = instance_find(s, e);
        if (!r)
            r = instance_create(s, e, d);
        if (!r)
            continue;
        scene = s->animation3d_runtime;
        const ZAnim3DAsset *a = r->asset;
        ZAnimator3D *settings = &d->mesh.animator3d;
        for (int j = 0; j < Z_ANIM3D_EVENTS; j++)
            r->emitted[j] = -1;
        graph_weights(r, settings->parameters);
        float step = settings->paused ? 0 : dt;
        int bones = r->model->node_count;
        for (int ti = 0; ti < a->transition_count && step > 0; ti++) {
            const ZAnim3DTransition *t = &a->transitions[ti];
            if ((t->from >= 0 && t->from != r->state) || t->to == r->state || (r->fading && !t->interrupt))
                continue;
            if (t->exit_time >= 0 && r->phase < t->exit_time)
                continue;
            bool pass = true;
            for (int k = 0; k < t->count; k++)
                if (!condition(settings->parameters[t->conditions[k].param], t->conditions[k].op,
                               t->conditions[k].value))
                    pass = false;
            if (!pass)
                continue;
            if (!r->ready)
                graph_evaluate(r, a->states[r->state].node, r->phase, r->phase, r->output);
            r->fade_source = r->fading ? -1 : r->state;
            r->source_phase = r->phase;
            memcpy(r->snapshot, r->ready ? r->base : r->output, sizeof(ZPose3) * (size_t)bones);
            r->fading = t->duration > 0;
            r->fade_time = 0;
            r->fade_duration = t->duration;
            r->phase = a->states[t->to].sync ? r->phase - floor(r->phase) : 0;
            r->state = t->to;
            for (int k = 0; k < t->count; k++)
                if (a->triggers & (1u << t->conditions[k].param))
                    settings->parameters[t->conditions[k].param] = 0;
            break;
        }
        r->previous = r->phase;
        float duration = r->duration[a->states[r->state].node];
        if (duration > 1e-8f)
            r->phase += step / duration;
        ZPose3 source_delta = {0};
        source_delta.s = z_v3(1, 1, 1);
        q_identity(source_delta.r);
        if (r->fading && r->fade_source >= 0) {
            double before = r->source_phase;
            int node = a->states[r->fade_source].node;
            if (r->duration[node] > 1e-8f)
                r->source_phase += step / r->duration[node];
            source_delta = graph_evaluate(r, node, before, r->source_phase, r->snapshot);
            float contribution = 1 - z_clamp((float)(r->fade_time / r->fade_duration), 0, 1);
            double active_step = fmin(step, fmax(0, r->fade_duration - r->fade_time));
            double event_end = before + (r->duration[node] > 1e-8f ? active_step / r->duration[node] : 0);
            emit_graph(scene, r, node, before, event_end, contribution);
        }
        r->root_delta = graph_evaluate(r, a->states[r->state].node, r->previous, r->phase, r->output);
        float fade = 1;
        if (r->fading) {
            double remaining = fmax(0, r->fade_duration - r->fade_time), active_step = fmin(step, remaining);
            float start = z_clamp((float)(r->fade_time / r->fade_duration), 0, 1);
            float end = z_clamp((float)((r->fade_time + active_step) / r->fade_duration), 0, 1);
            float motion_weight = step > 0 ? 1 - (float)(active_step / step) * (1 - (start + end) * .5f) : start;
            r->fade_time += step;
            fade = z_clamp((float)(r->fade_time / r->fade_duration), 0, 1);
            z_pose3_blend(r->snapshot, r->output, fade, NULL, bones, r->output);
            z_pose3_blend(&source_delta, &r->root_delta, motion_weight, NULL, 1, &r->root_delta);
            if (fade >= 1)
                r->fading = false;
        }
        memcpy(r->base, r->output, sizeof(ZPose3) * (size_t)bones);
        emit_graph(scene, r, a->states[r->state].node, r->previous, r->phase, fade);
        for (int i = 0; i < a->layer_count; i++) {
            const ZAnim3DLayer *l = &a->layers[i];
            float weight = l->weight * (l->weight_param >= 0 ? settings->parameters[l->weight_param] : 1);
            if (weight <= 0)
                continue;
            graph_evaluate(r, l->node, r->previous, r->phase, r->temporary);
            if (l->additive)
                z_pose3_additive(r->output, r->temporary, r->reference, weight, l->mask, bones, r->output);
            else
                z_pose3_blend(r->output, r->temporary, weight, l->mask, bones, r->output);
            emit_graph(scene, r, l->node, r->previous, r->phase, weight);
        }
        if (a->root_node >= 0) {
            int root = a->root_node;
            r->output[root].t = r->reference[root].t;
            memcpy(r->output[root].r, r->reference[root].r, sizeof r->output[root].r);
        }
        for (int i = 0; i < a->ik_count; i++) {
            float weight = settings->ik_weights[i];
            if (weight <= 0)
                continue;
            const ZAnim3DIK *ik = &a->ik[i];
            if (ik->type == 0)
                z_ik3_two_bone(r->model, r->output, ik->chain[0], ik->chain[1], ik->chain[2], settings->ik_targets[i],
                               settings->ik_poles[i], weight);
            else
                z_ik3_fabrik(r->model, r->output, ik->chain, ik->count, settings->ik_targets[i], ik->iterations,
                             ik->tolerance, weight);
        }
        for (int i = 0; i < a->ik_count; i++)
            if (settings->ik_weights[i] > 0) {
                const ZAnim3DIK *ik = &a->ik[i];
                for (int j = 0; j + 1 < ik->count; j++)
                    if (ik->max_swing[j] > 0 || ik->max_twist[j] > 0)
                        z_ik3_limit(r->model, r->output, ik->chain[j], r->model->nodes[ik->chain[j + 1]].t,
                                    ik->max_swing[j], ik->max_twist[j]);
            }
        if (settings->root_mode == 2 && !(d->mask & Z_COMP_BODY3D) && step > 0) {
            ZMat4 local =
                z_mat4_trs3(z_v3(0, 0, 0), z_v3(d->transform.rot_x, d->transform.rot_y, d->transform.rotation),
                            z_v3(d->transform.scale.x, d->transform.scale.y, d->transform.scale_z));
            ZVec3 delta = z_mat4_dir3(local, r->root_delta.t);
            d->transform.position.x += delta.x;
            d->transform.position.y += delta.y;
            d->transform.z += delta.z;
            ZVec3 p, rot, scale;
            ZPose3 delta_pose = r->root_delta;
            delta_pose.t = z_v3(0, 0, 0);
            delta_pose.s = z_v3(1, 1, 1);
            ZMat4 result = z_mat4_mul(z_mat4_trs3(z_v3(0, 0, 0),
                                                  z_v3(d->transform.rot_x, d->transform.rot_y, d->transform.rotation),
                                                  z_v3(1, 1, 1)),
                                      pose_matrix(&delta_pose));
            z_mat4_decompose(result, &p, &rot, &scale);
            d->transform.rot_x = rot.x;
            d->transform.rot_y = rot.y;
            d->transform.rotation = rot.z;
        }
        if (settings->root_mode == 2 && (d->mask & Z_COMP_BODY3D) && d->body3d.type == Z_BODY_DYNAMIC) {
            ZMat4 entity_world = z_entity_world_matrix(s, e);
            ZVec3 delta = z_mat4_dir3(entity_world, r->root_delta.t);
            d->body3d.velocity.x = step > 0 ? delta.x / step : 0;
            d->body3d.velocity.z = step > 0 ? delta.z / step : 0;
            if (step > 0 && fabsf(delta.y) > 1e-7f)
                d->body3d.velocity.y = delta.y / step;
            /* Physics resolves contacts; do not teleport a body or overwrite its gravity integration. */
            float q[4];
            memcpy(q, r->root_delta.r, sizeof q);
            if (q[3] < 0)
                for (int k = 0; k < 4; k++)
                    q[k] = -q[k];
            float angle = 2 * acosf(z_clamp(q[3], -1, 1)), sin_half = sqrtf(fmaxf(0, 1 - q[3] * q[3]));
            ZVec3 axis = sin_half > 1e-6f ? z_v3(q[0] / sin_half, q[1] / sin_half, q[2] / sin_half) : z_v3(0, 0, 0);
            axis = z_v3_norm(z_mat4_dir3(entity_world, axis));
            d->body3d.angular_velocity = z_v3_mul(axis, step > 0 ? angle / step : 0);
        }
        r->ready = z_pose3_world(r->model, r->output, r->world, r->scratch);
    }
}
bool z_anim3d_entity_world(const ZScene *s, ZEntity e, const ZModel *m, ZMat4 *world) {
    A3Instance *r = instance_find(s, e);
    if (!r || !r->ready || r->generation != z_anim3d_generation() || r->model != m)
        return false;
    memcpy(world, r->world, sizeof(ZMat4) * (size_t)m->node_count);
    return true;
}
bool z_anim3d_set_parameter(ZScene *s, ZEntity e, const char *name, float value) {
    ZEntityData *d = z_entity_get(s, e);
    if (!d || !name || !isfinite(value) || !(d->mask & Z_COMP_MESH))
        return false;
    const ZAnim3DAsset *a = z_anim3d_asset_get(d->mesh.animator3d.controller);
    if (!a)
        return false;
    for (int i = 0; i < a->parameter_count; i++)
        if (!strcmp(a->parameters[i], name)) {
            d->mesh.animator3d.parameters[i] = value;
            d->mesh.animator3d.parameter_overrides |= 1u << i;
            return true;
        }
    return false;
}
bool z_anim3d_trigger(ZScene *s, ZEntity e, const char *name) { return z_anim3d_set_parameter(s, e, name, 1); }
const char *z_anim3d_state(const ZScene *s, ZEntity e) {
    A3Instance *r = instance_find(s, e);
    return r && r->generation == z_anim3d_generation() ? r->asset->states[r->state].name : "";
}
bool z_anim3d_root_delta(const ZScene *s, ZEntity e, ZVec3 *t, float q[4]) {
    A3Instance *r = instance_find(s, e);
    if (!r || !r->ready || r->generation != z_anim3d_generation())
        return false;
    if (t)
        *t = r->root_delta.t;
    if (q)
        memcpy(q, r->root_delta.r, 4 * sizeof(float));
    return true;
}
int z_anim3d_events(ZScene *s, ZAnim3DEmitted *out, int capacity, unsigned *dropped) {
    A3Scene *c = s->animation3d_runtime;
    if (!c || capacity < 0 || (!out && capacity))
        return 0;
    int n = c->count < capacity ? c->count : capacity;
    if (n) {
        memcpy(out, c->queue, sizeof *out * (size_t)n);
        memmove(c->queue, c->queue + n, sizeof *out * (size_t)(c->count - n));
        c->count -= n;
    }
    if (dropped) {
        *dropped = c->dropped;
        c->dropped = 0;
    }
    return n;
}
