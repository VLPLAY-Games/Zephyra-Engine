#include "zephyra/forward_plus.h"
static void plane(float p[4], ZMat4 m, int row, float scale, float wscale) {
    float length = 0;
    for (int k = 0; k < 4; k++) { p[k] = m.m[k * 4 + row] * scale + m.m[k * 4 + 3] * wscale; if (k < 3) length += p[k] * p[k]; }
    length = sqrtf(length);
    if (length > 1e-12f) for (int k = 0; k < 4; k++) p[k] /= length;
}
bool z_forward_tiles_build(ZForwardTiles *t, ZMat4 vp, int w, int h, const ZForwardLight *lights, int count) {
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384 || count < 0 || count > Z_FORWARD_MAX_LIGHTS || (count && !lights)) return false;
    t->columns = (w + Z_FORWARD_TILE_SIZE - 1) / Z_FORWARD_TILE_SIZE;
    t->rows = (h + Z_FORWARD_TILE_SIZE - 1) / Z_FORWARD_TILE_SIZE;
    size_t tiles = (size_t)t->columns * (size_t)t->rows;
    size_t words = tiles * (size_t)(count + 2);
    words = (words + Z_FORWARD_LIST_WIDTH - 1) / Z_FORWARD_LIST_WIDTH * Z_FORWARD_LIST_WIDTH;
    if (words > t->capacity) { t->data = z_realloc(t->data, words * sizeof *t->data); t->capacity = words; }
    uint32_t cursor = (uint32_t)(tiles * 2);
    t->max_lights = 0;
    for (int y = 0; y < t->rows; y++) for (int x = 0; x < t->columns; x++) {
        float left = 2.0f * (float)(x * Z_FORWARD_TILE_SIZE) / (float)w - 1.0f;
        float right = 2.0f * (float)((x + 1) * Z_FORWARD_TILE_SIZE < w ? (x + 1) * Z_FORWARD_TILE_SIZE : w) / (float)w - 1.0f;
        float bottom = 2.0f * (float)(y * Z_FORWARD_TILE_SIZE) / (float)h - 1.0f;
        float top = 2.0f * (float)((y + 1) * Z_FORWARD_TILE_SIZE < h ? (y + 1) * Z_FORWARD_TILE_SIZE : h) / (float)h - 1.0f;
        float planes[6][4];
        plane(planes[0], vp, 0, 1, -left); plane(planes[1], vp, 0, -1, right);
        plane(planes[2], vp, 1, 1, -bottom); plane(planes[3], vp, 1, -1, top);
        plane(planes[4], vp, 2, 1, 1); plane(planes[5], vp, 2, -1, 1);
        uint32_t start = cursor;
        for (int i = 0; i < count; i++) {
            bool hit = true;
            if (!lights[i].directional) {
                if (lights[i].radius <= 0) continue;
                for (int p = 0; p < 6; p++) {
                    const float *f = planes[p]; ZVec3 c = lights[i].position;
                    if (f[0] * c.x + f[1] * c.y + f[2] * c.z + f[3] < -lights[i].radius) { hit = false; break; }
                }
            }
            if (hit) t->data[cursor++] = (uint32_t)i;
        }
        int tile = y * t->columns + x;
        t->data[tile * 2] = start; t->data[tile * 2 + 1] = cursor - start;
        if ((int)(cursor - start) > t->max_lights) t->max_lights = (int)(cursor - start);
    }
    t->index_count = (int)(cursor - tiles * 2);
    t->texture_height = (int)((cursor + Z_FORWARD_LIST_WIDTH - 1) / Z_FORWARD_LIST_WIDTH);
    memset(t->data + cursor, 0, ((size_t)t->texture_height * Z_FORWARD_LIST_WIDTH - cursor) * sizeof *t->data);
    return true;
}
void z_forward_tiles_free(ZForwardTiles *t) { z_free(t->data); memset(t, 0, sizeof *t); }
