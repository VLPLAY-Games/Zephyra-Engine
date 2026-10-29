#include "zephyra/pathfinding.h"

#include "zephyra/physics.h"
#include "zephyra/tilemap.h"

void z_path_grid_init(ZPathGrid *g, int w, int h, float cell, ZVec2 origin) {
    g->width = w < 1 ? 1 : w;
    g->height = h < 1 ? 1 : h;
    g->cell_size = cell > 0 ? cell : 1.0f;
    g->origin = origin;
    g->blocked = z_alloc((size_t)g->width * (size_t)g->height);
}

void z_path_grid_free(ZPathGrid *g) {
    z_free(g->blocked);
    memset(g, 0, sizeof *g);
}

bool z_path_grid_is_blocked(const ZPathGrid *g, int x, int y) {
    return x < 0 || y < 0 || x >= g->width || y >= g->height || g->blocked[y * g->width + x];
}

void z_path_grid_set_blocked(ZPathGrid *g, int x, int y, bool b) {
    if (x >= 0 && y >= 0 && x < g->width && y < g->height) g->blocked[y * g->width + x] = b;
}

bool z_path_grid_cell_at(const ZPathGrid *g, ZVec2 w, int *x, int *y) {
    int cx = (int)floorf((w.x - g->origin.x) / g->cell_size), cy = (int)floorf((w.y - g->origin.y) / g->cell_size);
    if (x) *x = cx;
    if (y) *y = cy;
    return cx >= 0 && cy >= 0 && cx < g->width && cy < g->height;
}

static ZVec2 cell_center(const ZPathGrid *g, int x, int y) {
    return z_v2(g->origin.x + ((float)x + 0.5f) * g->cell_size, g->origin.y + ((float)y + 0.5f) * g->cell_size);
}

void z_path_grid_block_colliders(ZPathGrid *g, const ZScene *scene) {
    for (int i = 0; i < scene->count; i++) {
        const ZEntityData *d = &scene->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_COLLIDER) || d->collider.is_trigger) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(scene, e)) continue;
        for (int y = 0; y < g->height; y++)
            for (int x = 0; x < g->width; x++)
                if (z_collider_contains(scene, e, cell_center(g, x, y))) g->blocked[y * g->width + x] = 1;
    }
}

bool z_path_grid_from_tilemap(ZPathGrid *g, const ZScene *scene, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(scene, e);
    if (!d || !(d->mask & Z_COMP_TILEMAP) || !d->tilemap.tiles) return false;
    const ZTilemap *t = &d->tilemap;
    ZMat4 m = z_entity_world_matrix(scene, e);
    z_path_grid_init(g, t->width, t->height, t->cell_size > 0 ? t->cell_size : 1.0f, z_v2(m.m[12], m.m[13]));
    for (int y = 0; y < t->height; y++)
        for (int x = 0; x < t->width; x++) {
            int tile = z_tilemap_get(t, x, y);
            if (tile >= 0 && z_tilemap_is_solid(t, tile)) g->blocked[y * g->width + x] = 1;
        }
    return true;
}

/* ---------------------------------------------------------------- A* */

typedef struct Node { float f; int idx; } Node;

typedef struct Heap { Node *a; int n, cap; } Heap;

static void heap_push(Heap *h, Node n) {
    if (h->n == h->cap) { h->cap = h->cap ? h->cap * 2 : 256; h->a = z_realloc(h->a, sizeof(Node) * (size_t)h->cap); }
    int i = h->n++;
    while (i > 0 && h->a[(i - 1) / 2].f > n.f) { h->a[i] = h->a[(i - 1) / 2]; i = (i - 1) / 2; }
    h->a[i] = n;
}

static Node heap_pop(Heap *h) {
    Node top = h->a[0], last = h->a[--h->n];
    int i = 0;
    for (;;) {
        int c = i * 2 + 1;
        if (c >= h->n) break;
        if (c + 1 < h->n && h->a[c + 1].f < h->a[c].f) c++;
        if (h->a[c].f >= last.f) break;
        h->a[i] = h->a[c];
        i = c;
    }
    if (h->n > 0) h->a[i] = last;
    return top;
}

/* A straight walk between two cell centres is accepted when the line and two parallel lines 0.35 cells to each side
 * (a body about 0.7 cells wide) only cross free cells. */
static bool line_clear(const ZPathGrid *g, int x0, int y0, int x1, int y1) {
    float dx = (float)(x1 - x0), dy = (float)(y1 - y0), len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-5f) return true;
    float nx = -dy / len * 0.35f, ny = dx / len * 0.35f;
    int steps = (int)ceilf(len * 8.0f);
    for (int side = -1; side <= 1; side++)
        for (int i = 0; i <= steps; i++) {
            float t = (float)i / (float)steps;
            float fx = (float)x0 + dx * t + nx * (float)side, fy = (float)y0 + dy * t + ny * (float)side;
            if (z_path_grid_is_blocked(g, (int)floorf(fx + 0.5f), (int)floorf(fy + 0.5f))) return false;
        }
    return true;
}

int z_path_find(const ZPathGrid *g, ZVec2 from, ZVec2 to, bool diagonal, bool smooth, ZVec2 *out, int max) {
    int sx, sy, tx, ty;
    z_path_grid_cell_at(g, from, &sx, &sy);
    z_path_grid_cell_at(g, to, &tx, &ty);
    if (z_path_grid_is_blocked(g, sx, sy)) {   /* the walker brushes a wall: start from the nearest free neighbour */
        float best = 1e30f;
        int bx = sx, by = sy;
        for (int ox = -1; ox <= 1; ox++)
            for (int oy = -1; oy <= 1; oy++) {
                if (z_path_grid_is_blocked(g, sx + ox, sy + oy)) continue;
                ZVec2 c = cell_center(g, sx + ox, sy + oy);
                float d = z_v2_len(z_v2_sub(c, from));
                if (d < best) { best = d; bx = sx + ox; by = sy + oy; }
            }
        sx = bx; sy = by;
    }
    if (z_path_grid_is_blocked(g, sx, sy) || z_path_grid_is_blocked(g, tx, ty)) return 0;
    int n = g->width * g->height;
    float *cost = z_alloc(sizeof(float) * (size_t)n);
    int *parent = z_alloc(sizeof(int) * (size_t)n);
    unsigned char *closed = z_alloc((size_t)n);
    for (int i = 0; i < n; i++) { cost[i] = 1e30f; parent[i] = -1; }
    Heap heap = {0};
    int start = sy * g->width + sx, goal = ty * g->width + tx;
    cost[start] = 0;
    heap_push(&heap, (Node){0, start});
    static const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    bool found = false;
    while (heap.n > 0) {
        Node cur = heap_pop(&heap);
        if (closed[cur.idx]) continue;
        closed[cur.idx] = 1;
        if (cur.idx == goal) { found = true; break; }
        int cx = cur.idx % g->width, cy = cur.idx / g->width;
        for (int k = 0; k < (diagonal ? 8 : 4); k++) {
            int nx = cx + DX[k], ny = cy + DY[k];
            if (z_path_grid_is_blocked(g, nx, ny)) continue;
            if (k >= 4 && (z_path_grid_is_blocked(g, cx + DX[k], cy) || z_path_grid_is_blocked(g, cx, cy + DY[k]))) continue;   /* no corner cutting */
            int ni = ny * g->width + nx;
            float step = k >= 4 ? 1.41421356f : 1.0f, nc = cost[cur.idx] + step;
            if (nc >= cost[ni]) continue;
            cost[ni] = nc;
            parent[ni] = cur.idx;
            float hx = (float)(nx - tx), hy = (float)(ny - ty);
            float h = diagonal ? (fabsf(hx) + fabsf(hy)) + (1.41421356f - 2.0f) * fminf(fabsf(hx), fabsf(hy)) : fabsf(hx) + fabsf(hy);
            heap_push(&heap, (Node){nc + h, ni});
        }
    }
    int count = 0;
    if (found) {
        int len = 0;
        for (int i = goal; i >= 0; i = parent[i]) len++;
        int *cells = z_alloc(sizeof(int) * (size_t)len);
        int k = len;
        for (int i = goal; i >= 0; i = parent[i]) cells[--k] = i;
        if (smooth && len > 2) {
            int w = 1, anchor = 0;
            for (int i = 2; i < len; i++) {
                if (!line_clear(g, cells[anchor] % g->width, cells[anchor] / g->width, cells[i] % g->width, cells[i] / g->width)) {
                    cells[w++] = cells[i - 1];
                    anchor = i - 1;
                }
            }
            cells[w++] = cells[len - 1];
            len = w;
        }
        for (int i = 0; i < len && count < max; i++) out[count++] = cell_center(g, cells[i] % g->width, cells[i] / g->width);
        z_free(cells);
    }
    z_free(heap.a); z_free(cost); z_free(parent); z_free(closed);
    return count;
}
