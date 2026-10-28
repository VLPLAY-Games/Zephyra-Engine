/* Zephyra Engine - sprite sheet animation clips (.zanim) and the animator system. */
#ifndef ZEPHYRA_ANIMATION_H
#define ZEPHYRA_ANIMATION_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Z_ANIM_MAX_FRAMES 256

/* A clip plays frames of a sprite sheet laid out as a cols x rows grid
 * (row 0 is the top row). `frames` lists sheet cells in play order; an empty
 * list means every cell, left to right and top to bottom. */
typedef struct ZAnimClip {
    char path[256];
    char texture[256];
    int cols, rows;
    float fps;
    bool loop;
    int frame_count;
    int frames[Z_ANIM_MAX_FRAMES];
} ZAnimClip;

void z_anim_clip_default(ZAnimClip *c);
bool z_anim_clip_load(ZAnimClip *c, const char *path);
bool z_anim_clip_save(const ZAnimClip *c, const char *path);

const ZAnimClip *z_anim_clip_get(const char *path);   /* cached; NULL if missing */
void z_anim_cache_clear(void);

int   z_anim_clip_length(const ZAnimClip *c);          /* frames in the sequence */
float z_anim_clip_duration(const ZAnimClip *c);
int   z_anim_sheet_cell_at(const ZAnimClip *c, float time);  /* sheet cell shown at `time` */
ZRect z_anim_cell_uv(const ZAnimClip *c, int cell);

/* Advances every playing animator by dt * speed. Non-looping clips stop on the last frame. */
void z_animators_update(ZScene *scene, float dt);

#ifdef __cplusplus
}
#endif
#endif
