#include "zephyra/animation.h"

#include <stdio.h>

void z_anim_clip_default(ZAnimClip *c) {
    memset(c, 0, sizeof *c);
    c->cols = c->rows = 1;
    c->fps = 10;
    c->loop = true;
}

static bool quoted(const char *line, char *out, size_t cap) {
    const char *a = strchr(line, '"'), *b = strrchr(line, '"');
    if (!a || b <= a) return false;
    size_t n = (size_t)(b - a - 1);
    if (n >= cap) return false;
    memcpy(out, a + 1, n);
    out[n] = 0;
    return true;
}

static bool anim_clip_parse(ZAnimClip *c, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text) return false;
    z_anim_clip_default(c);
    snprintf(c->path, sizeof c->path, "%s", path);
    bool header = false;
    char *save = NULL;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) {
            if (strcmp(line, "ZANIM 1") != 0) { z_free(text); return false; }
            header = true;
        } else if (!strncmp(line, "texture ", 8)) {
            if (!quoted(line, c->texture, sizeof c->texture)) goto invalid;
        } else if (!strncmp(line,"atlas ",6)) {
            if (!quoted(line,c->atlas,sizeof c->atlas)) goto invalid;
        } else if (!strncmp(line,"region ",7)) {
            if (c->region_count >= Z_ANIM_MAX_FRAMES ||
                !quoted(line,c->regions[c->region_count],sizeof c->regions[0])) goto invalid;
            c->region_count++;
        } else if (!strncmp(line, "grid ", 5)) {
            char extra;
            if (sscanf(line + 5, "%d %d %c", &c->cols, &c->rows, &extra) != 2 ||
                c->cols < 1 || c->cols > 4096 || c->rows < 1 || c->rows > 4096) goto invalid;
        } else if (!strncmp(line, "fps ", 4)) {
            char extra;
            if (sscanf(line + 4, "%f %c", &c->fps, &extra) != 1 || !isfinite(c->fps) || c->fps < 0) goto invalid;
        } else if (!strncmp(line, "loop ", 5)) {
            int l = 1; char extra;
            if (sscanf(line + 5, "%d %c", &l, &extra) != 1 || (l != 0 && l != 1)) goto invalid;
            c->loop = l != 0;
        } else if (!strncmp(line, "frames", 6) && (!line[6] || line[6] == ' ' || line[6] == '\t')) {
            const char *p = line + 6;
            int v, used;
            while (sscanf(p, "%d%n", &v, &used) == 1) {
                if (c->frame_count >= Z_ANIM_MAX_FRAMES || v < 0) goto invalid;
                c->frames[c->frame_count++] = v; p += used;
            }
            while (*p == ' ' || *p == '\t') ++p;
            if (*p) goto invalid;
        }
    }
    z_free(text);
    if (!c->atlas[0])
        for (int i = 0; i < c->frame_count; ++i)
            if (c->frames[i] >= c->cols * c->rows) return false;
    return header;
invalid:
    z_free(text);
    return false;
}

bool z_anim_clip_load(ZAnimClip *c, const char *path) {
    if (!c || !path) return false;
    ZAnimClip *prepared = z_alloc(sizeof *prepared);
    bool ok = anim_clip_parse(prepared, path);
    if (ok) *c = *prepared;
    z_free(prepared);
    return ok;
}

bool z_anim_clip_save(const ZAnimClip *c, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "ZANIM 1\ntexture \"%s\"\ngrid %d %d\nfps %g\nloop %d\nframes", c->texture, c->cols, c->rows, c->fps, c->loop);
    for (int i = 0; i < c->frame_count; i++) fprintf(f, " %d", c->frames[i]);
    fprintf(f, "\n");
    if(c->atlas[0]) {
        fprintf(f,"atlas \"%s\"\n",c->atlas);
        for(int i=0;i<c->region_count;i++)fprintf(f,"region \"%s\"\n",c->regions[i]);
    }
    fclose(f);
    return true;
}

/* ------------------------------------------------------------------- cache */

typedef struct Entry { ZAnimClip clip; bool ok; } Entry;
static Entry *g_cache[128];
static int g_cache_count;

const ZAnimClip *z_anim_clip_get(const char *path) {
    if (!path || !path[0]) return NULL;
    for (int i = 0; i < g_cache_count; i++)
        if (!strcmp(g_cache[i]->clip.path, path)) return g_cache[i]->ok ? &g_cache[i]->clip : NULL;
    if (g_cache_count >= (int)Z_ARRAY_LEN(g_cache)) return NULL;
    Entry *e = z_alloc(sizeof *e);
    e->ok = z_anim_clip_load(&e->clip, path);
    if (!e->ok) { Z_ERROR("Animation '%s' cannot be loaded", path); snprintf(e->clip.path, sizeof e->clip.path, "%s", path); }
    g_cache[g_cache_count++] = e;
    return e->ok ? &e->clip : NULL;
}

void z_anim_cache_clear(void) {
    for (int i = 0; i < g_cache_count; i++) z_free(g_cache[i]);
    g_cache_count = 0;
    z_anim_ctrl_cache_clear();
    z_sprite2d_cache_clear();
}

/* ------------------------------------------------------------- controller */

void z_anim_ctrl_default(ZAnimController *c) { memset(c, 0, sizeof *c); }

bool z_anim_ctrl_save(const ZAnimController *c, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "ZCTRL 1\n");
    for (int i = 0; i < c->param_count; i++) fprintf(f, "param %g \"%s\"\n", c->param_defaults[i], c->param_names[i]);
    for (int i = 0; i < c->state_count; i++) fprintf(f, "state %g \"%s\" \"%s\"\n", c->states[i].speed, c->states[i].name, c->states[i].clip);
    fprintf(f, "default %d\n", c->default_state);
    for (int i = 0; i < c->transition_count; i++) {
        const ZAnimTransition *t = &c->transitions[i];
        fprintf(f, "trans %d %d %d %g %d", t->from, t->to, t->has_exit_time, t->exit_time, t->cond_count);
        for (int k = 0; k < t->cond_count; k++) fprintf(f, " %d %d %g", t->conds[k].param, t->conds[k].op, t->conds[k].value);
        fprintf(f, "\n");
    }
    fclose(f);
    return true;
}

static bool anim_ctrl_parse(ZAnimController *c, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text) return false;
    z_anim_ctrl_default(c);
    snprintf(c->path, sizeof c->path, "%s", path);
    bool header = false;
    char *save = NULL;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) {
            if (strcmp(line, "ZCTRL 1") != 0) { z_free(text); return false; }
            header = true;
        } else if (!strncmp(line, "param ", 6)) {
            if (c->param_count >= Z_CTRL_MAX_PARAMS ||
                sscanf(line + 6, "%f", &c->param_defaults[c->param_count]) != 1 ||
                !isfinite(c->param_defaults[c->param_count]) ||
                !quoted(line, c->param_names[c->param_count], sizeof c->param_names[0])) goto invalid;
            c->param_count++;
        } else if (!strncmp(line, "state ", 6)) {
            if (c->state_count >= Z_CTRL_MAX_STATES) goto invalid;
            ZAnimState *st = &c->states[c->state_count++];
            st->speed = 1;
            if (sscanf(line + 6, "%f", &st->speed) != 1 || !isfinite(st->speed)) goto invalid;
            const char *q1 = strchr(line, '"');
            if (!q1) goto invalid;
            if (q1) {
                const char *q2 = strchr(q1 + 1, '"');
                if (!q2) goto invalid;
                if (q2) {
                    size_t n = (size_t)(q2 - q1 - 1);
                    if (n >= sizeof st->name) goto invalid;
                    memcpy(st->name, q1 + 1, n);
                    const char *q3 = strchr(q2 + 1, '"');
                    const char *q4 = q3 ? strrchr(q3 + 1, '"') : NULL;
                    if (!q3 || !q4 || q4 <= q3) goto invalid;
                    if (q3 && q4 && q4 > q3) {
                        n = (size_t)(q4 - q3 - 1);
                        if (n >= sizeof st->clip) goto invalid;
                        memcpy(st->clip, q3 + 1, n);
                    }
                }
            }
        } else if (!strncmp(line, "default ", 8)) {
            char extra;
            if (sscanf(line + 8, "%d %c", &c->default_state, &extra) != 1) goto invalid;
        } else if (!strncmp(line, "trans ", 6)) {
            if (c->transition_count >= Z_CTRL_MAX_TRANSITIONS) goto invalid;
            ZAnimTransition *t = &c->transitions[c->transition_count];
            int he = 0, used = 0, nc = 0;
            if (sscanf(line + 6, "%d %d %d %f %d%n", &t->from, &t->to, &he, &t->exit_time, &nc, &used) != 5 ||
                (he != 0 && he != 1) || !isfinite(t->exit_time) || t->exit_time < 0 ||
                nc < 0 || nc > Z_CTRL_MAX_CONDS) goto invalid;
            t->has_exit_time = he != 0;
            const char *p = line + 6 + used;
            for (int k = 0; k < nc && k < Z_CTRL_MAX_CONDS; k++) {
                int u2 = 0;
                if (sscanf(p, "%d %d %f%n", &t->conds[k].param, &t->conds[k].op, &t->conds[k].value, &u2) != 3 ||
                    t->conds[k].op < Z_COND_GREATER || t->conds[k].op > Z_COND_NOT_EQUAL ||
                    !isfinite(t->conds[k].value)) goto invalid;
                p += u2;
                t->cond_count++;
            }
            while (*p == ' ' || *p == '\t') ++p;
            if (*p) goto invalid;
            c->transition_count++;
        }
    }
    z_free(text);
    if (c->default_state < 0 || (c->state_count ? c->default_state >= c->state_count : c->default_state != 0)) return false;
    for (int i = 0; i < c->transition_count; ++i) {
        const ZAnimTransition *tr = &c->transitions[i];
        if (tr->from < -1 || tr->from >= c->state_count || tr->to < 0 || tr->to >= c->state_count) return false;
        for (int k = 0; k < tr->cond_count; ++k)
            if (tr->conds[k].param < 0 || tr->conds[k].param >= c->param_count) return false;
    }
    return header;
invalid:
    z_free(text);
    return false;
}

bool z_anim_ctrl_load(ZAnimController *c, const char *path) {
    if (!c || !path) return false;
    ZAnimController *prepared = z_alloc(sizeof *prepared);
    bool ok = anim_ctrl_parse(prepared, path);
    if (ok) *c = *prepared;
    z_free(prepared);
    return ok;
}

typedef struct CtrlEntry { ZAnimController ctrl; bool ok; } CtrlEntry;
static CtrlEntry *g_ctrls[64];
static int g_ctrl_count;

const ZAnimController *z_anim_ctrl_get(const char *path) {
    if (!path || !path[0]) return NULL;
    for (int i = 0; i < g_ctrl_count; i++)
        if (!strcmp(g_ctrls[i]->ctrl.path, path)) return g_ctrls[i]->ok ? &g_ctrls[i]->ctrl : NULL;
    if (g_ctrl_count >= (int)Z_ARRAY_LEN(g_ctrls)) return NULL;
    CtrlEntry *e = z_alloc(sizeof *e);
    e->ok = z_anim_ctrl_load(&e->ctrl, path);
    if (!e->ok) { Z_ERROR("Animator controller '%s' cannot be loaded", path); snprintf(e->ctrl.path, sizeof e->ctrl.path, "%s", path); }
    g_ctrls[g_ctrl_count++] = e;
    return e->ok ? &e->ctrl : NULL;
}

void z_anim_ctrl_cache_clear(void) {
    for (int i = 0; i < g_ctrl_count; i++) z_free(g_ctrls[i]);
    g_ctrl_count = 0;
}

int z_anim_ctrl_param_index(const ZAnimController *c, const char *name) {
    for (int i = 0; i < c->param_count; i++) if (!strcmp(c->param_names[i], name)) return i;
    return -1;
}

static void enter_state(ZAnimator *a, const ZAnimController *c, int state) {
    a->state = state;
    a->time = 0;
    a->playing = true;
    if (state >= 0 && state < c->state_count) {
        snprintf(a->clip, sizeof a->clip, "%s", c->states[state].clip);
        a->speed = c->states[state].speed;
    }
}

static const ZAnimController *init_ctrl(ZAnimator *a) {
    const ZAnimController *c = z_anim_ctrl_get(a->controller);
    if (!c) return NULL;
    if (!a->ctrl_init) {
        a->ctrl_init = true;
        for (int i = 0; i < Z_CTRL_MAX_PARAMS; i++) a->params[i] = i < c->param_count ? c->param_defaults[i] : 0;
        if (c->state_count > 0) enter_state(a, c, c->default_state);
    }
    return c;
}

bool z_animator_set_param(ZAnimator *a, const char *name, float value) {
    const ZAnimController *c = init_ctrl(a);
    int i = c ? z_anim_ctrl_param_index(c, name) : -1;
    if (i < 0) return false;
    a->params[i] = value;
    return true;
}

float z_animator_get_param(const ZAnimator *a, const char *name) {
    const ZAnimController *c = z_anim_ctrl_get(a->controller);
    int i = c ? z_anim_ctrl_param_index(c, name) : -1;
    return i >= 0 && a->ctrl_init ? a->params[i] : (i >= 0 ? c->param_defaults[i] : 0);
}

const char *z_animator_state_name(const ZAnimator *a) {
    const ZAnimController *c = z_anim_ctrl_get(a->controller);
    return c && a->ctrl_init && a->state >= 0 && a->state < c->state_count ? c->states[a->state].name : "";
}

static bool cond_holds(const ZAnimCond *k, const ZAnimator *a) {
    float v = k->param >= 0 && k->param < Z_CTRL_MAX_PARAMS ? a->params[k->param] : 0;
    switch (k->op) {
    case Z_COND_GREATER: return v > k->value;
    case Z_COND_LESS: return v < k->value;
    case Z_COND_EQUAL: return fabsf(v - k->value) < 1e-4f;
    default: return fabsf(v - k->value) >= 1e-4f;
    }
}

static void run_controller(ZAnimator *a) {
    const ZAnimController *c = init_ctrl(a);
    if (!c || c->state_count == 0) return;
    const ZAnimClip *clip = z_anim_clip_get(a->clip);
    float dur = clip ? z_anim_clip_duration(clip) : 0;
    for (int i = 0; i < c->transition_count; i++) {
        const ZAnimTransition *t = &c->transitions[i];
        if (t->from != -1 && t->from != a->state) continue;
        if (t->to == a->state || t->to < 0 || t->to >= c->state_count) continue;
        if (t->has_exit_time && (dur <= 0 || a->time < dur * t->exit_time)) continue;
        bool ok = true;
        for (int k = 0; k < t->cond_count && ok; k++) ok = cond_holds(&t->conds[k], a);
        if (!ok) continue;
        enter_state(a, c, t->to);
        return;
    }
}

/* ---------------------------------------------------------------- playback */

int z_anim_clip_length(const ZAnimClip *c) { return c->frame_count > 0 ? c->frame_count : c->atlas[0] ? (c->region_count>0?c->region_count:1) : c->cols * c->rows; }

float z_anim_clip_duration(const ZAnimClip *c) { return c->fps > 0 ? (float)z_anim_clip_length(c) / c->fps : 0; }

int z_anim_sheet_cell_at(const ZAnimClip *c, float time) {
    int n = z_anim_clip_length(c);
    if(n<=0)return 0;
    double frame=isfinite(c->fps)&&isfinite(time)&&c->fps>0&&time>0?(double)time*c->fps:0;
    int idx=c->loop?(int)fmod(frame,n):(frame>=n?n-1:(int)frame);
    idx = c->loop ? idx % n : (idx >= n ? n - 1 : idx);
    return c->frame_count > 0 ? c->frames[idx] : idx;
}

const char *z_anim_clip_texture(const ZAnimClip *c) {
    if(c->atlas[0]){const ZSpriteAtlas *a=z_sprite_atlas_get(c->atlas);return a?a->texture:"";}
    return c->texture;
}
ZRect z_anim_cell_uv(const ZAnimClip *c, int cell) {
    if (cell < 0) cell = 0;
    if(c->atlas[0]) {
        const ZSpriteAtlas *a=z_sprite_atlas_get(c->atlas);
        const ZAtlasRegion *r=c->region_count>0?z_sprite_atlas_region(a,c->regions[cell%c->region_count]):NULL;
        return z_sprite_atlas_uv(a,r);
    }
    cell %= c->cols * c->rows;
    float w = 1.0f / (float)c->cols, h = 1.0f / (float)c->rows;
    return (ZRect){(float)(cell % c->cols) * w, (float)(cell / c->cols) * h, w, h};
}

void z_animators_update(ZScene *scene, float dt) {
    for (int i = 0; i < scene->count; i++) {
        ZEntityData *d = &scene->slots[i];
        if (d->alive && (d->mask & Z_COMP_SPRITE) && z_entity_active_in_hierarchy(scene,z_entity_handle(d,i))) z_sprite2d_update(&d->sprite.advanced,dt);
        if (!d->alive || !(d->mask & Z_COMP_ANIMATOR)) continue;
        if (d->animator.controller[0]) run_controller(&d->animator);
        if (!d->animator.playing) continue;
        const ZAnimClip *c = z_anim_clip_get(d->animator.clip);
        if (!c) continue;
        d->animator.time += dt * d->animator.speed;
        if (!c->loop && d->animator.time >= z_anim_clip_duration(c)) {
            d->animator.time = z_anim_clip_duration(c);
            d->animator.playing = false;
        }
    }
}
