/* Zephyra Engine - tilemaps: grid storage, painting helpers, rendering, collision rects. */
#ifndef ZEPHYRA_TILEMAP_H
#define ZEPHYRA_TILEMAP_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

void z_tilemap_init(ZTilemap *t, int width, int height);   /* t must be zeroed or initialized; replaces its buffer, all cells empty */
void z_tilemap_free(ZTilemap *t);
void z_tilemap_resize(ZTilemap *t, int width, int height); /* keeps tiles, bottom-left aligned */
int  z_tilemap_get(const ZTilemap *t, int x, int y);       /* Z_TILE_EMPTY outside the map */
bool z_tilemap_set(ZTilemap *t, int x, int y, int tile);   /* false when outside */
int  z_tilemap_flood_fill(ZTilemap *t, int x, int y, int tile);   /* returns cells changed */
bool z_tilemap_is_solid(const ZTilemap *t, int tile);
void z_tilemap_set_solid(ZTilemap *t, int tile, bool solid);

/* Auto-tiling. Painting a terrain picks each cell's tile from its neighbours and updates the neighbours too. */
int  z_tilemap_terrain_of(const ZTilemap *t, int tile);          /* terrain index owning the tile, or -1 */
void z_tilemap_paint_terrain(ZTilemap *t, int x, int y, int terrain);
void z_tilemap_erase_terrain(ZTilemap *t, int x, int y);          /* clears the cell and fixes neighbours */
void z_tilemap_refresh_terrains(ZTilemap *t);                     /* recompute every terrain cell */

/* Tileset geometry from the image (needs the GL context). */
int  z_tilemap_tileset_cols(const ZTilemap *t);
int  z_tilemap_tileset_rows(const ZTilemap *t);

/* World point -> cell of entity e's tilemap. False if outside the map or e has no tilemap. */
bool z_tilemap_cell_at(const ZScene *s, ZEntity e, ZVec2 world, int *x, int *y);

/* Merges solid cells into as few rectangles as possible (cell units). With out == NULL
 * only the count is returned. */
int  z_tilemap_collision_rects(const ZTilemap *t, ZRect *out, int max);

enum { Z_TILEMAP_ORTHO, Z_TILEMAP_ISO, Z_TILEMAP_HEX };

/* Centre of a cell in the tilemap's local space, and the inverse (false when the point is outside the map).
 * Orthogonal: cell (0,0) is the bottom-left square. Isometric: cell (x,y) sits at ((x-y)/2, (x+y+1)/4) * cell_size,
 * x runs to the right/up, y to the left/up. Hex: rows are 0.75 cells apart, odd rows are shifted by half a cell. */
ZVec2 z_tilemap_cell_center(const ZTilemap *t, int x, int y);
bool  z_tilemap_local_to_cell(const ZTilemap *t, ZVec2 local, int *x, int *y);

void z_tilemap_render(const ZScene *s, ZEntity e);

#ifdef __cplusplus
}
#endif
#endif
