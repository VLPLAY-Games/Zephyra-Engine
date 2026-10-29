#include "zephyra/nav.h"

#include <stdio.h>

static bool in_range(const ZNavMesh *n, int x, int z) { return x >= 0 && z >= 0 && x < n->w && z < n->h; }
static ZVec3 cell_pos(const ZNavMesh *n, int x, int z) {
    return z_v3(n->p.origin.x + ((float)x + 0.5f) * n->p.cell, n->height[z * n->w + x], n->p.origin.z + ((float)z + 0.5f) * n->p.cell);
}

ZNavMesh *z_navmesh_bake(ZScene *scene, const ZNavParams *p) {
    ZNavMesh *n = z_alloc(sizeof *n);
    n->p = *p;
    if (n->p.cell < 0.05f) n->p.cell = 0.05f;
    n->w = (int)ceilf(p->size.x / n->p.cell); n->h = (int)ceilf(p->size.z / n->p.cell);
    if (n->w < 1) n->w = 1;
    if (n->h < 1) n->h = 1;
    if ((long)n->w * n->h > 1000000L) { n->w = n->w > 1000 ? 1000 : n->w; n->h = n->h > 1000 ? 1000 : n->h; }
    n->height = z_alloc(sizeof(float) * (size_t)n->w * (size_t)n->h);
    n->walk = z_alloc((size_t)n->w * (size_t)n->h);
    ZPhysics3DSnapshot *snap = z_physics3d_snapshot(scene);
    float min_ny = cosf(n->p.max_slope * Z_DEG2RAD);
    for (int z = 0; z < n->h; z++)
        for (int x = 0; x < n->w; x++) {
            float wx = n->p.origin.x + ((float)x + 0.5f) * n->p.cell, wz = n->p.origin.z + ((float)z + 0.5f) * n->p.cell;
            ZRayHit3D hit;
            if (!z_physics3d_snapshot_raycast(snap, z_v3(wx, n->p.origin.y + n->p.size.y, wz), z_v3(0, -1, 0), n->p.size.y, ~0u, 0, &hit)) continue;
            if (hit.normal.y < min_ny) continue;
            float gy = hit.point.y;
            /* the agent's body (a sphere at knee height plus one at head height) must be free of solid colliders */
            ZEntity buf[8];
            float r = n->p.agent_radius;
            ZVec3 low = z_v3(wx, gy + r + 0.05f + n->p.step_height * 0.5f, wz), high = z_v3(wx, gy + fmaxf(n->p.agent_height - r, r + 0.1f), wz);
            bool blocked = false;
            int cnt = z_physics3d_snapshot_overlap_sphere(snap, low, r, ~0u, buf, 8);
            for (int i = 0; i < cnt && i < 8; i++) if (buf[i] != hit.entity) blocked = true;
            if (!blocked && z_physics3d_snapshot_overlap_sphere(snap, high, r, ~0u, buf, 8) > 0) blocked = true;
            if (blocked) continue;
            n->height[z * n->w + x] = gy;
            n->walk[z * n->w + x] = 1;
            n->walkable++;
        }
    z_physics3d_snapshot_free(snap);
    return n;
}

void z_navmesh_free(ZNavMesh *n) { if (n) { z_free(n->height); z_free(n->walk); z_free(n); } }

bool z_navmesh_cell_at(const ZNavMesh *n, ZVec3 p, int *x, int *z) {
    int cx = (int)floorf((p.x - n->p.origin.x) / n->p.cell), cz = (int)floorf((p.z - n->p.origin.z) / n->p.cell);
    if (x) *x = cx;
    if (z) *z = cz;
    return in_range(n, cx, cz);
}

bool z_navmesh_walkable_at(const ZNavMesh *n, ZVec3 p) {
    int x, z;
    return z_navmesh_cell_at(n, p, &x, &z) && n->walk[z * n->w + x];
}

bool z_navmesh_nearest(const ZNavMesh *n, ZVec3 p, int radius, ZVec3 *out) {
    int cx, cz;
    z_navmesh_cell_at(n, p, &cx, &cz);
    float best = 1e30f;
    bool found = false;
    for (int dz = -radius; dz <= radius; dz++)
        for (int dx = -radius; dx <= radius; dx++) {
            int x = cx + dx, z = cz + dz;
            if (!in_range(n, x, z) || !n->walk[z * n->w + x]) continue;
            ZVec3 c = cell_pos(n, x, z);
            float d = (c.x - p.x) * (c.x - p.x) + (c.z - p.z) * (c.z - p.z) + (c.y - p.y) * (c.y - p.y) * 4.0f;   /* prefer the ground level over a wall top */
            if (d < best) { best = d; *out = c; found = true; }
        }
    return found;
}

/* ---------------------------------------------------------------------- A* */

typedef struct HNode { float f; int idx; } HNode;
typedef struct Heap { HNode *a; int n, cap; } Heap;
static void hpush(Heap *h, HNode x) {
    if (h->n == h->cap) { h->cap = h->cap ? h->cap * 2 : 256; h->a = z_realloc(h->a, sizeof(HNode) * (size_t)h->cap); }
    int i = h->n++;
    while (i > 0 && h->a[(i - 1) / 2].f > x.f) { h->a[i] = h->a[(i - 1) / 2]; i = (i - 1) / 2; }
    h->a[i] = x;
}
static HNode hpop(Heap *h) {
    HNode top = h->a[0], last = h->a[--h->n];
    int i = 0;
    for (;;) {
        int c = i * 2 + 1;
        if (c >= h->n) break;
        if (c + 1 < h->n && h->a[c + 1].f < h->a[c].f) c++;
        if (h->a[c].f >= last.f) break;
        h->a[i] = h->a[c]; i = c;
    }
    if (h->n > 0) h->a[i] = last;
    return top;
}

static bool step_ok(const ZNavMesh *n, int x0, int z0, int x1, int z1) {
    return in_range(n, x1, z1) && n->walk[z1 * n->w + x1] && fabsf(n->height[z1 * n->w + x1] - n->height[z0 * n->w + x0]) <= n->p.step_height;
}

static bool line_walkable(const ZNavMesh *n, int x0, int z0, int x1, int z1) {
    float dx = (float)(x1 - x0), dz = (float)(z1 - z0), len = sqrtf(dx * dx + dz * dz);
    int steps = (int)ceilf(len * 4.0f);
    int px = x0, pz = z0;
    for (int i = 1; i <= steps; i++) {
        float t = (float)i / (float)steps;
        int cx = (int)floorf((float)x0 + dx * t + 0.5f), cz = (int)floorf((float)z0 + dz * t + 0.5f);
        if (cx == px && cz == pz) continue;
        if (!step_ok(n, px, pz, cx, cz)) return false;
        px = cx; pz = cz;
    }
    return true;
}

int z_navmesh_find_path(const ZNavMesh *n, ZVec3 from, ZVec3 to, ZVec3 *out, int max) {
    ZVec3 a, b;
    if (!z_navmesh_nearest(n, from, 2, &a) || !z_navmesh_nearest(n, to, 2, &b)) return 0;
    int sx, sz, tx, tz;
    z_navmesh_cell_at(n, a, &sx, &sz);
    z_navmesh_cell_at(n, b, &tx, &tz);
    int total = n->w * n->h;
    float *cost = z_alloc(sizeof(float) * (size_t)total);
    int *parent = z_alloc(sizeof(int) * (size_t)total);
    unsigned char *closed = z_alloc((size_t)total);
    for (int i = 0; i < total; i++) { cost[i] = 1e30f; parent[i] = -1; }
    Heap heap = {0};
    int start = sz * n->w + sx, goal = tz * n->w + tx;
    cost[start] = 0;
    hpush(&heap, (HNode){0, start});
    static const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DZ[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    bool found = false;
    while (heap.n > 0) {
        HNode cur = hpop(&heap);
        if (closed[cur.idx]) continue;
        closed[cur.idx] = 1;
        if (cur.idx == goal) { found = true; break; }
        int cx = cur.idx % n->w, cz = cur.idx / n->w;
        for (int k = 0; k < 8; k++) {
            int nx = cx + DX[k], nz = cz + DZ[k];
            if (!step_ok(n, cx, cz, nx, nz)) continue;
            if (k >= 4 && (!step_ok(n, cx, cz, cx + DX[k], cz) || !step_ok(n, cx, cz, cx, cz + DZ[k]))) continue;
            int ni = nz * n->w + nx;
            float nc = cost[cur.idx] + (k >= 4 ? 1.41421356f : 1.0f);
            if (nc >= cost[ni]) continue;
            cost[ni] = nc; parent[ni] = cur.idx;
            float hx = (float)(nx - tx), hz = (float)(nz - tz);
            hpush(&heap, (HNode){nc + sqrtf(hx * hx + hz * hz), ni});
        }
    }
    int count = 0;
    if (found) {
        int len = 0;
        for (int i = goal; i >= 0; i = parent[i]) len++;
        int *cells = z_alloc(sizeof(int) * (size_t)len);
        int k = len;
        for (int i = goal; i >= 0; i = parent[i]) cells[--k] = i;
        int w = 1, anchor = 0;   /* string pulling: drop waypoints that can be skipped on a walkable straight line */
        for (int i = 2; i < len && len > 2; i++)
            if (!line_walkable(n, cells[anchor] % n->w, cells[anchor] / n->w, cells[i] % n->w, cells[i] / n->w)) { cells[w++] = cells[i - 1]; anchor = i - 1; }
        if (len > 2) { cells[w++] = cells[len - 1]; len = w; }
        for (int i = 0; i < len && count < max; i++) out[count++] = cell_pos(n, cells[i] % n->w, cells[i] / n->w);
        z_free(cells);
    }
    z_free(heap.a); z_free(cost); z_free(parent); z_free(closed);
    return count;
}

/* ---------------------------------------------------------- scene integration */

ZEntity z_navmesh_first_entity(const ZScene *s) {
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (d->alive && (d->mask & Z_COMP_NAVMESH) && z_entity_active_in_hierarchy(s, z_entity_handle(d, i))) return z_entity_handle(d, i);
    }
    return Z_NULL_ENTITY;
}

ZNavParams z_navmesh_params_of(const ZScene *s, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(s, e);
    ZNavParams p;
    memset(&p, 0, sizeof p);
    if (!d) return p;
    ZMat4 w = z_entity_world_matrix(s, e);
    const ZNavMeshSettings *nm = &d->navmesh;
    ZVec3 sz = z_v3(nm->size.x, nm->size.y, nm->size.z);
    p.size = sz;
    p.origin = z_v3(w.m[12] - sz.x * 0.5f, w.m[13] - sz.y * 0.5f, w.m[14] - sz.z * 0.5f);
    p.cell = nm->cell; p.agent_radius = nm->agent_radius; p.agent_height = nm->agent_height; p.max_slope = nm->max_slope; p.step_height = nm->step_height;
    return p;
}

typedef struct Cached { ZEntity e; const ZScene *scene; ZNavMesh *mesh; ZNavParams p; } Cached;
static Cached g_cache[8];

void z_navmesh_invalidate(void) {
    for (int i = 0; i < 8; i++) { z_navmesh_free(g_cache[i].mesh); memset(&g_cache[i], 0, sizeof g_cache[i]); }
}

const ZNavMesh *z_navmesh_for(ZScene *scene, ZEntity e) {
    if (!z_entity_valid(scene, e)) return NULL;
    ZNavParams p = z_navmesh_params_of(scene, e);
    int free_slot = -1;
    for (int i = 0; i < 8; i++) {
        if (g_cache[i].mesh && g_cache[i].e == e && g_cache[i].scene == scene) {
            if (!memcmp(&g_cache[i].p, &p, sizeof p)) return g_cache[i].mesh;
            z_navmesh_free(g_cache[i].mesh);
            g_cache[i].mesh = NULL;
        }
        if (!g_cache[i].mesh && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) { z_navmesh_free(g_cache[0].mesh); free_slot = 0; }
    g_cache[free_slot] = (Cached){e, scene, z_navmesh_bake(scene, &p), p};
    return g_cache[free_slot].mesh;
}
