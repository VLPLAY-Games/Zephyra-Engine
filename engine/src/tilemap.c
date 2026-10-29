#include "zephyra/tilemap.h"

#include <stdio.h>

void z_tilemap_init(ZTilemap *t, int w, int h) {
    z_free(t->tiles);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    t->width = w; t->height = h;
    t->tiles = z_alloc(sizeof(int16_t) * (size_t)w * (size_t)h);
    for (int i = 0; i < w * h; i++) t->tiles[i] = Z_TILE_EMPTY;
}

void z_tilemap_free(ZTilemap *t) {
    z_free(t->tiles);
    t->tiles = NULL;
}

void z_tilemap_resize(ZTilemap *t, int w, int h) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > 1024) w = 1024;
    if (h > 1024) h = 1024;
    int16_t *old = t->tiles;
    int ow = t->width, oh = t->height;
    t->tiles = NULL;
    z_tilemap_init(t, w, h);
    for (int y = 0; y < h && y < oh; y++)
        for (int x = 0; x < w && x < ow; x++) t->tiles[y * w + x] = old ? old[y * ow + x] : Z_TILE_EMPTY;
    z_free(old);
}

int z_tilemap_get(const ZTilemap *t, int x, int y) {
    if (!t->tiles || x < 0 || y < 0 || x >= t->width || y >= t->height) return Z_TILE_EMPTY;
    return t->tiles[y * t->width + x];
}

bool z_tilemap_set(ZTilemap *t, int x, int y, int tile) {
    if (!t->tiles || x < 0 || y < 0 || x >= t->width || y >= t->height) return false;
    t->tiles[y * t->width + x] = (int16_t)(tile < 0 ? Z_TILE_EMPTY : tile);
    return true;
}

int z_tilemap_flood_fill(ZTilemap *t, int x, int y, int tile) {
    if (!t->tiles || x < 0 || y < 0 || x >= t->width || y >= t->height) return 0;
    int16_t target = t->tiles[y * t->width + x], value = (int16_t)(tile < 0 ? Z_TILE_EMPTY : tile);
    if (target == value) return 0;
    int cap = t->width * t->height, *stack = z_alloc(sizeof(int) * (size_t)cap), sp = 0, changed = 0;
    stack[sp++] = y * t->width + x;
    t->tiles[y * t->width + x] = value;
    while (sp) {
        int i = stack[--sp], cx = i % t->width, cy = i / t->width;
        changed++;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++) {
            int nx = cx + dx[k], ny = cy + dy[k];
            if (nx < 0 || ny < 0 || nx >= t->width || ny >= t->height || t->tiles[ny * t->width + nx] != target) continue;
            t->tiles[ny * t->width + nx] = value;
            stack[sp++] = ny * t->width + nx;
        }
    }
    z_free(stack);
    return changed;
}

bool z_tilemap_is_solid(const ZTilemap *t, int tile) {
    if (tile < 0 || tile >= Z_TILE_SOLID_BYTES * 8) return false;
    return (t->solid[tile >> 3] >> (tile & 7)) & 1;
}

void z_tilemap_set_solid(ZTilemap *t, int tile, bool solid) {
    if (tile < 0 || tile >= Z_TILE_SOLID_BYTES * 8) return;
    if (solid) t->solid[tile >> 3] |= (unsigned char)(1u << (tile & 7));
    else t->solid[tile >> 3] &= (unsigned char)~(1u << (tile & 7));
}

int z_tilemap_tileset_cols(const ZTilemap *t) {
    const ZTexture *tex = z_texture_cache_get(t->tileset);
    return tex && t->tile_w > 0 ? tex->width / t->tile_w : 1;
}

int z_tilemap_tileset_rows(const ZTilemap *t) {
    const ZTexture *tex = z_texture_cache_get(t->tileset);
    return tex && t->tile_h > 0 ? tex->height / t->tile_h : 1;
}

ZVec2 z_tilemap_cell_center(const ZTilemap *t, int x, int y) {
    float cs = t->cell_size > 0 ? t->cell_size : 1.0f;
    switch (t->projection) {
    case Z_TILEMAP_ISO: return z_v2(((float)x - (float)y) * 0.5f * cs, ((float)x + (float)y + 1.0f) * 0.25f * cs);
    case Z_TILEMAP_HEX: return z_v2(((float)x + 0.5f * (float)(y & 1) + 0.5f) * cs, ((float)y * 0.75f + 0.5f) * cs);
    default: return z_v2(((float)x + 0.5f) * cs, ((float)y + 0.5f) * cs);
    }
}

bool z_tilemap_local_to_cell(const ZTilemap *t, ZVec2 l, int *x, int *y) {
    float cs = t->cell_size > 0 ? t->cell_size : 1.0f;
    int cx, cy;
    if (t->projection == Z_TILEMAP_ISO) {
        float a = l.x / (0.5f * cs), bb = l.y / (0.25f * cs) - 1.0f;   /* a = x - y, bb = x + y */
        cx = (int)floorf((a + bb) * 0.5f + 0.5f);
        cy = (int)floorf((bb - a) * 0.5f + 0.5f);
    } else if (t->projection == Z_TILEMAP_HEX) {
        int row = (int)floorf(l.y / (0.75f * cs));
        float bestd = 1e30f;
        cx = cy = -1000;
        for (int ry = row - 1; ry <= row + 1; ry++)
            for (int rx = (int)floorf(l.x / cs) - 1; rx <= (int)floorf(l.x / cs) + 1; rx++) {
                ZVec2 c = z_tilemap_cell_center(t, rx, ry);
                float d = (c.x - l.x) * (c.x - l.x) + (c.y - l.y) * (c.y - l.y);
                if (d < bestd) { bestd = d; cx = rx; cy = ry; }
            }
    } else {
        cx = (int)floorf(l.x / cs);
        cy = (int)floorf(l.y / cs);
    }
    if (cx < 0 || cy < 0 || cx >= t->width || cy >= t->height) return false;
    if (x) *x = cx;
    if (y) *y = cy;
    return true;
}

bool z_tilemap_cell_at(const ZScene *s, ZEntity e, ZVec2 world, int *x, int *y) {
    const ZEntityData *d = z_entity_get_const(s, e);
    if (!d || !(d->mask & Z_COMP_TILEMAP) || !d->tilemap.tiles || d->tilemap.cell_size <= 0) return false;
    ZVec2 l = z_mat4_point(z_mat4_inverse_affine(z_entity_world_matrix(s, e)), world);
    return z_tilemap_local_to_cell(&d->tilemap, l, x, y);
}

/* -------------------------------------------------------------- auto-tiling */

int z_tilemap_terrain_of(const ZTilemap *t, int tile) {
    if (tile < 0) return -1;
    for (int k = 0; k < Z_TERRAIN_COUNT; k++) {
        if (!t->terrains[k].enabled) continue;
        for (int i = 0; i < 16; i++) if (t->terrains[k].tiles[i] == tile) return k;
    }
    return -1;
}

static void refresh_cell(ZTilemap *t, int x, int y) {
    int terrain = z_tilemap_terrain_of(t, z_tilemap_get(t, x, y));
    if (terrain < 0) return;
    int mask = 0;
    if (z_tilemap_terrain_of(t, z_tilemap_get(t, x, y + 1)) == terrain) mask |= 1;
    if (z_tilemap_terrain_of(t, z_tilemap_get(t, x + 1, y)) == terrain) mask |= 2;
    if (z_tilemap_terrain_of(t, z_tilemap_get(t, x, y - 1)) == terrain) mask |= 4;
    if (z_tilemap_terrain_of(t, z_tilemap_get(t, x - 1, y)) == terrain) mask |= 8;
    z_tilemap_set(t, x, y, t->terrains[terrain].tiles[mask]);
}

static void refresh_around(ZTilemap *t, int x, int y) {
    refresh_cell(t, x, y);
    refresh_cell(t, x, y + 1); refresh_cell(t, x + 1, y); refresh_cell(t, x, y - 1); refresh_cell(t, x - 1, y);
}

void z_tilemap_paint_terrain(ZTilemap *t, int x, int y, int terrain) {
    if (terrain < 0 || terrain >= Z_TERRAIN_COUNT || !t->terrains[terrain].enabled) return;
    if (!z_tilemap_set(t, x, y, t->terrains[terrain].tiles[0])) return;
    refresh_around(t, x, y);
}

void z_tilemap_erase_terrain(ZTilemap *t, int x, int y) {
    if (!z_tilemap_set(t, x, y, Z_TILE_EMPTY)) return;
    refresh_around(t, x, y);
}

void z_tilemap_refresh_terrains(ZTilemap *t) {
    for (int y = 0; y < t->height; y++)
        for (int x = 0; x < t->width; x++) refresh_cell(t, x, y);
}

/* Horizontal runs of solid cells, then runs with identical extent in consecutive rows are stacked. */
int z_tilemap_collision_rects(const ZTilemap *t, ZRect *out, int max) {
    if (!t->tiles) return 0;
    if (t->projection != Z_TILEMAP_ORTHO) {   /* one bounding box per solid cell */
        float cs = t->cell_size > 0 ? t->cell_size : 1.0f, hh = t->projection == Z_TILEMAP_ISO ? 0.5f : 0.75f;
        int n = 0;
        for (int y = 0; y < t->height; y++)
            for (int x = 0; x < t->width; x++) {
                if (!z_tilemap_is_solid(t, z_tilemap_get(t, x, y))) continue;
                ZVec2 c = z_tilemap_cell_center(t, x, y);
                if (out && n < max) out[n] = (ZRect){c.x / cs - 0.5f, c.y / cs - hh * 0.5f, 1.0f, hh};
                n++;
            }
        return n;
    }
    int w = t->width, h = t->height, n = 0;
    ZRect *runs = z_alloc(sizeof(ZRect) * (size_t)(w * h / 2 + 2));
    int nr = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w;) {
            if (!z_tilemap_is_solid(t, z_tilemap_get(t, x, y))) { x++; continue; }
            int x0 = x;
            while (x < w && z_tilemap_is_solid(t, z_tilemap_get(t, x, y))) x++;
            runs[nr++] = (ZRect){(float)x0, (float)y, (float)(x - x0), 1};
        }
    bool *used = z_alloc(sizeof(bool) * (size_t)(nr + 1));
    for (int i = 0; i < nr; i++) {
        if (used[i]) continue;
        ZRect r = runs[i];
        for (int j = i + 1; j < nr; j++)
            if (!used[j] && runs[j].x == r.x && runs[j].w == r.w && runs[j].y == r.y + r.h) { r.h += 1; used[j] = true; }
        if (out && n < max) out[n] = r;
        n++;
    }
    z_free(used);
    z_free(runs);
    return n;
}

void z_tilemap_render(const ZScene *s, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(s, e);
    const ZTilemap *t = &d->tilemap;
    const ZTexture *tex = z_texture_cache_get(t->tileset);
    if (!t->tiles || !tex || t->tile_w <= 0 || t->tile_h <= 0) return;
    int cols = tex->width / t->tile_w, rows = tex->height / t->tile_h;
    if (cols < 1 || rows < 1) return;
    float cs = t->cell_size > 0 ? t->cell_size : 1.0f;
    float iw = 0.25f / (float)tex->width, ih = 0.25f / (float)tex->height;   /* tiny inset avoids bleeding */
    float uw = (float)t->tile_w / (float)tex->width, uh = (float)t->tile_h / (float)tex->height;
    ZMat4 world = z_entity_world_matrix(s, e);

    if (t->projection != Z_TILEMAP_ORTHO) {   /* isometric / hex: far cells first, cells outside the view skipped */
        ZRect view;
        bool cull = z_renderer_view_bounds(&view);
        float sh = cs * (float)t->tile_h / (float)t->tile_w;
        ZMat4 inv = z_mat4_inverse_affine(world);
        (void)inv;
        int order = t->projection == Z_TILEMAP_ISO ? t->width + t->height - 1 : t->height;
        for (int k = order - 1; k >= 0; k--)
            for (int i = 0; i < (t->projection == Z_TILEMAP_ISO ? t->width : t->width); i++) {
                int x, y;
                if (t->projection == Z_TILEMAP_ISO) { x = i; y = k - i; if (y < 0 || y >= t->height) continue; }
                else { x = i; y = t->height - 1 - k; }
                int tile = t->tiles[y * t->width + x];
                if (tile < 0) continue;
                ZVec2 c = z_tilemap_cell_center(t, x, y);
                ZMat4 m = z_mat4_mul(world, z_mat4_trs(c, 0, z_v2(1, 1)));
                if (cull && (m.m[12] + cs < view.x || m.m[12] - cs > view.x + view.w || m.m[13] + cs < view.y || m.m[13] - cs > view.y + view.h)) continue;
                int cc = tile % cols, r = (tile / cols) % rows;
                z_draw_sprite(tex, m, z_v2(cs, sh), Z_COLOR_WHITE, (ZRect){(float)cc * uw + iw, (float)r * uh + ih, uw - 2 * iw, uh - 2 * ih}, false, false);
            }
        return;
    }

    /* Only the cells inside the camera view are submitted. */
    int x0 = 0, y0 = 0, x1 = t->width - 1, y1 = t->height - 1;
    ZRect view;
    if (z_renderer_view_bounds(&view)) {
        ZMat4 inv = z_mat4_inverse_affine(world);
        float minx = 1e30f, miny = 1e30f, maxx = -1e30f, maxy = -1e30f;
        for (int i = 0; i < 4; i++) {
            ZVec2 p = z_mat4_point(inv, z_v2(view.x + ((i & 1) ? view.w : 0), view.y + ((i & 2) ? view.h : 0)));
            if (p.x < minx) minx = p.x;
            if (p.y < miny) miny = p.y;
            if (p.x > maxx) maxx = p.x;
            if (p.y > maxy) maxy = p.y;
        }
        x0 = (int)fmaxf(0.0f, floorf(minx / cs)); y0 = (int)fmaxf(0.0f, floorf(miny / cs));
        x1 = (int)fminf((float)(t->width - 1), floorf(maxx / cs)); y1 = (int)fminf((float)(t->height - 1), floorf(maxy / cs));
    }
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int tile = t->tiles[y * t->width + x];
            if (tile < 0) continue;
            int c = tile % cols, r = (tile / cols) % rows;
            ZMat4 m = z_mat4_mul(world, z_mat4_trs(z_v2(((float)x + 0.5f) * cs, ((float)y + 0.5f) * cs), 0, z_v2(1, 1)));
            z_draw_sprite(tex, m, z_v2(cs, cs), Z_COLOR_WHITE,
                          (ZRect){(float)c * uw + iw, (float)r * uh + ih, uw - 2 * iw, uh - 2 * ih}, false, false);
        }
}
