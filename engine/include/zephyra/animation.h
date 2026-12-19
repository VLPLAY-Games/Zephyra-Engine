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
    char atlas[256]; /* optional named-region sequence instead of a grid */
    int region_count;
    char regions[Z_ANIM_MAX_FRAMES][64];
} ZAnimClip;

void z_anim_clip_default(ZAnimClip *c);
bool z_anim_clip_load(ZAnimClip *c, const char *path);
bool z_anim_clip_save(const ZAnimClip *c, const char *path);

const ZAnimClip *z_anim_clip_get(const char *path);   /* cached; NULL if missing */
void z_anim_cache_clear(void);

int   z_anim_clip_length(const ZAnimClip *c);          /* frames in the sequence */
float z_anim_clip_duration(const ZAnimClip *c);
int   z_anim_sheet_cell_at(const ZAnimClip *c, float time);  /* sheet cell shown at `time` */
const char *z_anim_clip_texture(const ZAnimClip *c); /* resolves atlas page when present */
ZRect z_anim_cell_uv(const ZAnimClip *c, int cell);

/* ---- animator controller (.zctrl): states playing clips, parameters and conditional transitions ---- */
#define Z_CTRL_MAX_STATES 16
#define Z_CTRL_MAX_TRANSITIONS 48
#define Z_CTRL_MAX_CONDS 4

typedef enum ZCondOp { Z_COND_GREATER, Z_COND_LESS, Z_COND_EQUAL, Z_COND_NOT_EQUAL } ZCondOp;

typedef struct ZAnimCond { int param, op; float value; } ZAnimCond;   /* bool params: Greater 0.5 = true */

typedef struct ZAnimTransition {
    int from;               /* state index, -1 = any state */
    int to;
    bool has_exit_time;     /* wait until the source clip has played exit_time of its length (1 = one full cycle) */
    float exit_time;
    int cond_count;
    ZAnimCond conds[Z_CTRL_MAX_CONDS];
} ZAnimTransition;

typedef struct ZAnimState { char name[32]; char clip[256]; float speed; } ZAnimState;

typedef struct ZAnimController {
    char path[256];
    char param_names[Z_CTRL_MAX_PARAMS][32];
    float param_defaults[Z_CTRL_MAX_PARAMS];
    int param_count;
    ZAnimState states[Z_CTRL_MAX_STATES];
    int state_count;
    int default_state;
    ZAnimTransition transitions[Z_CTRL_MAX_TRANSITIONS];
    int transition_count;
} ZAnimController;

void z_anim_ctrl_default(ZAnimController *c);
bool z_anim_ctrl_load(ZAnimController *c, const char *path);
bool z_anim_ctrl_save(const ZAnimController *c, const char *path);
const ZAnimController *z_anim_ctrl_get(const char *path);   /* cached */
void z_anim_ctrl_cache_clear(void);
int  z_anim_ctrl_param_index(const ZAnimController *c, const char *name);   /* -1 if missing */

/* Sets a controller parameter of an animator (initialising the controller state on first use). */
bool z_animator_set_param(ZAnimator *a, const char *name, float value);
float z_animator_get_param(const ZAnimator *a, const char *name);
const char *z_animator_state_name(const ZAnimator *a);   /* "" without a controller */

/* Advances every playing animator by dt * speed. Non-looping clips stop on the last frame. */
void z_animators_update(ZScene *scene, float dt);

#ifdef __cplusplus
}
#endif
#endif
