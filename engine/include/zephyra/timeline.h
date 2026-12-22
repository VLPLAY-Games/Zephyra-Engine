/* Zephyra Engine - timelines: keyframed tracks (.ztimeline) that animate entities and fire events. */
#ifndef ZEPHYRA_TIMELINE_H
#define ZEPHYRA_TIMELINE_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Z_TL_MAX_TRACKS 16
#define Z_TL_MAX_KEYS 64

typedef enum ZTrackType {
    Z_TRACK_POSITION,   /* v0,v1 = local position */
    Z_TRACK_ROTATION,   /* v0 = degrees */
    Z_TRACK_SCALE,      /* v0,v1 */
    Z_TRACK_COLOR,      /* v0..v3 = rgba of the sprite (or UI element) */
    Z_TRACK_ACTIVE,     /* v0 != 0 = active (step) */
    Z_TRACK_SOUND,      /* event: plays clip `text` */
    Z_TRACK_BURST,      /* event: emits v0 particles from the target emitter */
    Z_TRACK_ANIMATION,  /* event: plays animation clip `text` on the target */
    Z_TRACK_POSITION3, /* xyz local position */
    Z_TRACK_ROTATION3, /* xyz Euler degrees */
    Z_TRACK_SCALE3,    /* xyz local scale */
    Z_TRACK_CAMERA_FOV, Z_TRACK_LIGHT_INTENSITY, Z_TRACK_ANIM_PARAMETER,
    Z_TRACK_EVENT, Z_TRACK_CAMERA,
    Z_TRACK_TYPE_COUNT
} ZTrackType;

typedef enum ZInterp { Z_INTERP_LINEAR, Z_INTERP_STEP, Z_INTERP_SMOOTH } ZInterp;

typedef struct ZKeyframe {
    float time;
    int interp;         /* how to move from this key to the next */
    float v[4];
    char text[128];
} ZKeyframe;

typedef struct ZTrack {
    int type;
    char target[64];    /* entity name; empty = the entity that owns the player */
    int key_count;
    ZKeyframe keys[Z_TL_MAX_KEYS];
} ZTrack;

typedef struct ZTimeline {
    char path[256];
    float duration;
    bool loop;
    int track_count;
    ZTrack tracks[Z_TL_MAX_TRACKS];
} ZTimeline;

const char *z_track_type_name(int type);
bool z_track_is_event(int type);

void z_timeline_init(ZTimeline *t);
bool z_timeline_load(ZTimeline *t, const char *path);
bool z_timeline_save(const ZTimeline *t, const char *path);
int  z_timeline_add_key(ZTrack *tr, const ZKeyframe *k);    /* inserted in time order; returns index or -1 */
void z_timeline_remove_key(ZTrack *tr, int index);
void z_timeline_sort_keys(ZTrack *tr);                      /* after editing key times */

const ZTimeline *z_timeline_get(const char *path);          /* cached */
void z_timeline_cache_clear(void);

/* Samples value tracks at `time` and fires event keys in (prev_time, time]. `self` is the target of
 * tracks without a name. Pass fire_events = false when scrubbing in an editor. */
typedef void (*ZTimelineEventHook)(ZScene *, ZEntity, const char *, float, void *);
void z_timeline_set_event_hook(ZTimelineEventHook hook, void *user);
/* Public sampler shared by the curve editor and runtime. */
bool z_timeline_sample(const ZTrack *track, float time, float out[4]);
void z_timeline_apply(ZScene *scene, const ZTimeline *t, ZEntity self, float prev_time, float time, bool fire_events);

/* Advances every playing timeline component. */
void z_timelines_update(ZScene *scene, float dt);
void z_timelines_update_events(ZScene *scene,float dt,ZTimelineEventHook hook,void *user);

#ifdef __cplusplus
}
#endif
#endif
