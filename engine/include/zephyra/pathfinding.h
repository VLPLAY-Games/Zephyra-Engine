/* Zephyra Engine - grid path finding (A*) over tilemaps or hand-made obstacle grids. */
#ifndef ZEPHYRA_PATHFINDING_H
#define ZEPHYRA_PATHFINDING_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZPathGrid {
    int width, height;
    float cell_size;
    ZVec2 origin;                   /* world position of the bottom-left corner of cell (0,0) */
    unsigned char *blocked;         /* width*height, non-zero = impassable */
} ZPathGrid;

void z_path_grid_init(ZPathGrid *g, int width, int height, float cell_size, ZVec2 origin);
void z_path_grid_free(ZPathGrid *g);
void z_path_grid_set_blocked(ZPathGrid *g, int x, int y, bool blocked);
bool z_path_grid_is_blocked(const ZPathGrid *g, int x, int y);   /* outside the grid counts as blocked */
/* Blocks every cell whose centre lies inside a collider of the scene (static or not), e.g. to bake obstacles. */
void z_path_grid_block_colliders(ZPathGrid *g, const ZScene *scene);
/* Grid matching a tilemap entity: solid tiles are blocked. Returns false when e has no tilemap. */
bool z_path_grid_from_tilemap(ZPathGrid *g, const ZScene *scene, ZEntity tilemap);
bool z_path_grid_cell_at(const ZPathGrid *g, ZVec2 world, int *x, int *y);

/* Shortest path between two world positions: waypoints are cell centres, the first is the start cell. Diagonal steps
 * never cut blocked corners. With `smooth`, waypoints with a clear straight line between them are dropped.
 * Returns the number of waypoints written to out (at most max), 0 when there is no path. */
int z_path_find(const ZPathGrid *g, ZVec2 from, ZVec2 to, bool diagonal, bool smooth, ZVec2 *out, int max);

#ifdef __cplusplus
}
#endif
#endif
