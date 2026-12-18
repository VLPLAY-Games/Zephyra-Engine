/* CPU tile-frustum light culling for the OpenGL 3.3 Forward+ backend.
 * Full camera depth range is retained so transparent geometry uses the same lists. */
#ifndef ZEPHYRA_FORWARD_PLUS_H
#define ZEPHYRA_FORWARD_PLUS_H
#include "zephyra/core.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_FORWARD_MAX_LIGHTS 256
#define Z_FORWARD_TILE_SIZE 32
#define Z_FORWARD_LIST_WIDTH 1024
/* Input: world-space bounding sphere; directional lights intersect every tile. */
typedef struct ZForwardLight { ZVec3 position; float radius; bool directional; } ZForwardLight;
typedef struct ZForwardTiles {
    uint32_t *data; /* two words per tile: offset, count; followed by packed indices */
    size_t capacity;
    int columns, rows, texture_height, index_count, max_lights;
} ZForwardTiles;
bool z_forward_tiles_build(ZForwardTiles *tiles, ZMat4 view_projection, int width, int height, const ZForwardLight *lights, int count);
void z_forward_tiles_free(ZForwardTiles *tiles);
#ifdef __cplusplus
}
#endif
#endif
