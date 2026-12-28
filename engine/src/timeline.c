#include "zephyra/timeline.h"

#include <stdio.h>

#include "zephyra/audio.h"
#include "zephyra/particles.h"
#include "zephyra/animation3d.h"
static ZTimelineEventHook event_hook;
static void *event_user;
void z_timeline_set_event_hook(ZTimelineEventHook hook,void *user){event_hook=hook;event_user=user;}

const char *z_track_type_name(int t) {
    static const char *names[] = {"Position", "Rotation", "Scale", "Color", "Active", "Play Sound", "Particle Burst", "Play Animation", "Position 3D", "Rotation 3D", "Scale 3D", "Camera FOV", "Light Intensity", "Animator Parameter", "Event", "Camera Blend"};
    return t >= 0 && t < Z_TRACK_TYPE_COUNT ? names[t] : "?";
}

bool z_track_is_event(int t) { return t == Z_TRACK_SOUND || t == Z_TRACK_BURST || t == Z_TRACK_ANIMATION || t == Z_TRACK_EVENT; }

void z_timeline_init(ZTimeline *t) {
    memset(t, 0, sizeof *t);
    t->duration = 3.0f;
}

void z_timeline_sort_keys(ZTrack *tr) {
    for (int i = 1; i < tr->key_count; i++) {   /* insertion sort: tracks are short and nearly sorted */
        ZKeyframe k = tr->keys[i];
        int j = i - 1;
        while (j >= 0 && tr->keys[j].time > k.time) { tr->keys[j + 1] = tr->keys[j]; j--; }
        tr->keys[j + 1] = k;
    }
}

int z_timeline_add_key(ZTrack *tr, const ZKeyframe *k) {
    if (tr->key_count >= Z_TL_MAX_KEYS) return -1;
    tr->keys[tr->key_count++] = *k;
    z_timeline_sort_keys(tr);
    for (int i = 0; i < tr->key_count; i++) if (tr->keys[i].time == k->time) return i;
    return tr->key_count - 1;
}

void z_timeline_remove_key(ZTrack *tr, int i) {
    if (i < 0 || i >= tr->key_count) return;
    for (int k = i; k + 1 < tr->key_count; k++) tr->keys[k] = tr->keys[k + 1];
    tr->key_count--;
}

/* ----------------------------------------------------------------- file i/o
 *   ZTIMELINE 1
 *   duration <s>
 *   loop <0|1>
 *   track <type> "<target>"
 *   key <time> <interp> <v0> <v1> <v2> <v3> "<text>"
 */

bool z_timeline_save(const ZTimeline *t, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "ZTIMELINE 1\nduration %g\nloop %d\n", t->duration, t->loop);
    for (int i = 0; i < t->track_count; i++) {
        const ZTrack *tr = &t->tracks[i];
        fprintf(f, "track %d \"%s\"\n", tr->type, tr->target);
        for (int k = 0; k < tr->key_count; k++) {
            const ZKeyframe *kf = &tr->keys[k];
            char text[128];
            snprintf(text, sizeof text, "%s", kf->text);
            for (char *c = text; *c; c++) if (*c == '"' || *c == '\n') *c = '\'';
            fprintf(f, "key %g %d %g %g %g %g \"%s\"\n", kf->time, kf->interp, kf->v[0], kf->v[1], kf->v[2], kf->v[3], text);
        }
    }
    fclose(f);
    return true;
}

static bool quoted(const char *line, char *out, size_t cap) {
    const char *a = strchr(line, '"'), *b = a ? strchr(a + 1, '"') : NULL;
    if (!b) { out[0] = 0; return false; }
    size_t n = (size_t)(b - a - 1);
    if (n >= cap) return false;
    memcpy(out, a + 1, n);
    out[n] = 0;
    return true;
}

static bool timeline_parse(ZTimeline *t, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text) return false;
    z_timeline_init(t);
    snprintf(t->path, sizeof t->path, "%s", path);
    bool header = false;
    ZTrack *cur = NULL;
    char *save = NULL;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) {
            if (strcmp(line, "ZTIMELINE 1") != 0) { z_free(text); return false; }
            header = true;
        } else if (!strncmp(line, "duration ", 9)) {
            char extra;
            if (sscanf(line + 9, "%f %c", &t->duration, &extra) != 1 || !isfinite(t->duration) || t->duration <= 0)
                goto invalid;
        } else if (!strncmp(line, "loop ", 5)) {
            int l = 0; char extra;
            if (sscanf(line + 5, "%d %c", &l, &extra) != 1 || (l != 0 && l != 1)) goto invalid;
            t->loop = l != 0;
        } else if (!strncmp(line, "track ", 6)) {
            if (t->track_count >= Z_TL_MAX_TRACKS) goto invalid;
            cur = &t->tracks[t->track_count++];
            memset(cur, 0, sizeof *cur);
            if (sscanf(line + 6, "%d", &cur->type) != 1 || cur->type < 0 || cur->type >= Z_TRACK_TYPE_COUNT ||
                !quoted(line, cur->target, sizeof cur->target)) goto invalid;
        } else if (!strncmp(line, "key ", 4)) {
            if (!cur || cur->key_count >= Z_TL_MAX_KEYS) goto invalid;
            ZKeyframe *k = &cur->keys[cur->key_count++];
            memset(k, 0, sizeof *k);
            if (sscanf(line + 4, "%f %d %f %f %f %f", &k->time, &k->interp, &k->v[0], &k->v[1], &k->v[2], &k->v[3]) != 6 ||
                !isfinite(k->time) || k->time < 0 || k->interp < Z_INTERP_LINEAR || k->interp > Z_INTERP_SMOOTH ||
                !quoted(line, k->text, sizeof k->text)) goto invalid;
            for (int v = 0; v < 4; ++v) if (!isfinite(k->v[v])) goto invalid;
        }
    }
    z_free(text);
    for (int i = 0; i < t->track_count; i++) z_timeline_sort_keys(&t->tracks[i]);
    return header;
invalid:
    z_free(text);
    return false;
}

bool z_timeline_load(ZTimeline *t, const char *path) {
    if (!t || !path) return false;
    ZTimeline *prepared = z_alloc(sizeof *prepared);
    bool ok = timeline_parse(prepared, path);
    if (ok) *t = *prepared;
    z_free(prepared);
    return ok;
}

typedef struct Entry { ZTimeline tl; bool ok; } Entry;
static Entry *g_cache[64];
static int g_cache_count;

const ZTimeline *z_timeline_get(const char *path) {
    if (!path || !path[0]) return NULL;
    for (int i = 0; i < g_cache_count; i++) if (!strcmp(g_cache[i]->tl.path, path)) return g_cache[i]->ok ? &g_cache[i]->tl : NULL;
    if (g_cache_count >= (int)Z_ARRAY_LEN(g_cache)) return NULL;
    Entry *e = z_alloc(sizeof *e);
    e->ok = z_timeline_load(&e->tl, path);
    if (!e->ok) { Z_ERROR("Timeline '%s' cannot be loaded", path); snprintf(e->tl.path, sizeof e->tl.path, "%s", path); }
    g_cache[g_cache_count++] = e;
    return e->ok ? &e->tl : NULL;
}

void z_timeline_cache_clear(void) {
    for (int i = 0; i < g_cache_count; i++) z_free(g_cache[i]);
    g_cache_count = 0;
}

/* ----------------------------------------------------------------- playback */

static ZEntity find_target(const ZScene *s, const char *name, ZEntity self) {
    if (!name[0]) return self;
    for (int i = 0; i < s->count; i++)
        if (s->slots[i].alive && !strcmp(s->slots[i].name, name)) return z_entity_handle(&s->slots[i], i);
    return Z_NULL_ENTITY;
}

static void sample(const ZTrack *tr, float time, float out[4]) {
    memset(out, 0, 4 * sizeof(float));
    if (!tr->key_count) return;
    const ZKeyframe *a = &tr->keys[0];
    if (time <= a->time) { memcpy(out, a->v, sizeof a->v); return; }
    const ZKeyframe *last = &tr->keys[tr->key_count - 1];
    if (time >= last->time) { memcpy(out, last->v, sizeof last->v); return; }
    for (int i = 0; i + 1 < tr->key_count; i++) {
        a = &tr->keys[i];
        const ZKeyframe *b = &tr->keys[i + 1];
        if (time < a->time || time >= b->time) continue;
        float span = b->time - a->time, t = span > 0 ? (time - a->time) / span : 1.0f;
        if (a->interp == Z_INTERP_STEP) t = 0;
        else if (a->interp == Z_INTERP_SMOOTH) t = t * t * (3 - 2 * t);
        for (int k = 0; k < 4; k++) out[k] = z_lerp(a->v[k], b->v[k], t);
        return;
    }
}

bool z_timeline_sample(const ZTrack *tr,float time,float out[4]) {
    if(!tr||!out||tr->key_count<1||tr->key_count>Z_TL_MAX_KEYS||!isfinite(time))return false;
    sample(tr,time,out);return true;
}
void z_timeline_apply(ZScene *scene, const ZTimeline *tl, ZEntity self, float prev, float time, bool fire) {
    for (int i = 0; i < tl->track_count; i++) {
        const ZTrack *tr = &tl->tracks[i];
        ZEntity e = find_target(scene, tr->target, self);
        ZEntityData *d = z_entity_get(scene, e);
        if (!d) continue;
        if (z_track_is_event(tr->type)) {
            if (!fire) continue;
            for (int k = 0; k < tr->key_count; k++) {
                const ZKeyframe *kf = &tr->keys[k];
                if (!(kf->time > prev && kf->time <= time)) continue;
                if (tr->type == Z_TRACK_EVENT) { if(event_hook)event_hook(scene,e,kf->text,kf->v[0],event_user); }
                else if (tr->type == Z_TRACK_SOUND) z_audio_play(z_audio_clip_get(kf->text), kf->v[0] > 0 ? kf->v[0] : 1.0f, 1.0f, false);
                else if (tr->type == Z_TRACK_BURST) z_particles_burst(scene, e, (int)kf->v[0]);
                else if (tr->type == Z_TRACK_ANIMATION) {
                    if (!(d->mask & Z_COMP_ANIMATOR)) z_entity_add_animator(d);
                    snprintf(d->animator.clip, sizeof d->animator.clip, "%s", kf->text);
                    d->animator.time = 0; d->animator.playing = true;
                }
            }
            continue;
        }
        if (!tr->key_count) continue;
        if(tr->type==Z_TRACK_CAMERA){int key=0;for(int k=1;k<tr->key_count;k++)if(tr->keys[k].time<=time)key=k;const ZKeyframe*b=&tr->keys[key],*a=&tr->keys[key?key-1:key];float t=b->v[0]>0?z_clamp((time-b->time)/b->v[0],0,1):1;z_camera_blend(scene,e,find_target(scene,a->text,self),find_target(scene,b->text,self),t);continue;}
        float v[4];
        sample(tr, time, v);
        switch (tr->type) {
        case Z_TRACK_CAMERA_FOV: if(d->mask&Z_COMP_CAMERA)d->camera.fov=z_clamp(v[0],5,170); break;
        case Z_TRACK_LIGHT_INTENSITY: if(d->mask&Z_COMP_LIGHT)d->light.intensity=fmaxf(0,v[0]); break;
        case Z_TRACK_ANIM_PARAMETER: z_anim3d_set_parameter(scene,e,tr->keys[0].text,v[0]); break;
        case Z_TRACK_POSITION3:
            d->transform.position = z_v2(v[0], v[1]); d->transform.z = v[2]; break;
        case Z_TRACK_ROTATION3:
            d->transform.rot_x = v[0]; d->transform.rot_y = v[1]; d->transform.rotation = v[2]; break;
        case Z_TRACK_SCALE3:
            d->transform.scale = z_v2(v[0], v[1]); d->transform.scale_z = v[2]; break;
        case Z_TRACK_POSITION: d->transform.position = z_v2(v[0], v[1]); break;
        case Z_TRACK_ROTATION: d->transform.rotation = v[0]; break;
        case Z_TRACK_SCALE: d->transform.scale = z_v2(v[0], v[1]); break;
        case Z_TRACK_COLOR: {
            ZColor c = {v[0], v[1], v[2], v[3]};
            if (d->mask & Z_COMP_UI) d->ui.color = c;
            else if (d->mask & Z_COMP_SPRITE) d->sprite.color = c;
            break;
        }
        case Z_TRACK_ACTIVE: d->active = v[0] != 0.0f; break;
        default: break;
        }
    }
}

void z_timelines_update(ZScene *scene, float dt) {
    for (int i = 0; i < scene->count; i++) {
        ZEntityData *d = &scene->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_TIMELINE)) continue;
        ZTimelinePlayer *p = &d->timeline;
        if (!p->started) { p->started = true; p->playing = p->play_on_start; p->time = 0; }
        if (!p->playing) continue;
        const ZTimeline *tl = z_timeline_get(p->asset);
        if (!tl) { p->playing = false; continue; }
        ZEntity e = z_entity_handle(d, i);
        float prev = p->time;
        p->time += dt * p->speed;
        if (p->time >= tl->duration) {
            z_timeline_apply(scene, tl, e, prev, tl->duration, true);
            if (tl->loop) { p->time = fmodf(p->time, tl->duration); z_timeline_apply(scene, tl, e, -1.0f, p->time, true); }
            else { p->time = tl->duration; p->playing = false; }
        } else {
            z_timeline_apply(scene, tl, e, prev, p->time, true);
        }
        d = &scene->slots[i];   /* events may have changed the slot array */
    }
}

void z_timelines_update_events(ZScene *scene,float dt,ZTimelineEventHook hook,void *user){
    ZTimelineEventHook previous=event_hook;void *data=event_user;event_hook=hook;event_user=user;
    z_timelines_update(scene,dt);event_hook=previous;event_user=data;
}
