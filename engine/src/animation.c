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
    if (n >= cap) n = cap - 1;
    memcpy(out, a + 1, n);
    out[n] = 0;
    return true;
}

bool z_anim_clip_load(ZAnimClip *c, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text) return false;
    z_anim_clip_default(c);
    snprintf(c->path, sizeof c->path, "%s", path);
    bool header = false;
    char *save = NULL;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) {
            if (strncmp(line, "ZANIM", 5) != 0) { z_free(text); return false; }
            header = true;
        } else if (!strncmp(line, "texture ", 8)) {
            quoted(line, c->texture, sizeof c->texture);
        } else if (!strncmp(line, "grid ", 5)) {
            sscanf(line + 5, "%d %d", &c->cols, &c->rows);
        } else if (!strncmp(line, "fps ", 4)) {
            sscanf(line + 4, "%f", &c->fps);
        } else if (!strncmp(line, "loop ", 5)) {
            int l = 1; sscanf(line + 5, "%d", &l); c->loop = l != 0;
        } else if (!strncmp(line, "frames", 6)) {
            const char *p = line + 6;
            int v, used;
            while (c->frame_count < Z_ANIM_MAX_FRAMES && sscanf(p, "%d%n", &v, &used) == 1) { c->frames[c->frame_count++] = v; p += used; }
        }
    }
    z_free(text);
    if (c->cols < 1) c->cols = 1;
    if (c->rows < 1) c->rows = 1;
    return true;
}

bool z_anim_clip_save(const ZAnimClip *c, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "ZANIM 1\ntexture \"%s\"\ngrid %d %d\nfps %g\nloop %d\nframes", c->texture, c->cols, c->rows, c->fps, c->loop);
    for (int i = 0; i < c->frame_count; i++) fprintf(f, " %d", c->frames[i]);
    fprintf(f, "\n");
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
}

/* ---------------------------------------------------------------- playback */

int z_anim_clip_length(const ZAnimClip *c) { return c->frame_count > 0 ? c->frame_count : c->cols * c->rows; }

float z_anim_clip_duration(const ZAnimClip *c) { return c->fps > 0 ? (float)z_anim_clip_length(c) / c->fps : 0; }

int z_anim_sheet_cell_at(const ZAnimClip *c, float time) {
    int n = z_anim_clip_length(c);
    int idx = c->fps > 0 && time > 0 ? (int)(time * c->fps) : 0;
    idx = c->loop ? idx % n : (idx >= n ? n - 1 : idx);
    return c->frame_count > 0 ? c->frames[idx] : idx;
}

ZRect z_anim_cell_uv(const ZAnimClip *c, int cell) {
    if (cell < 0) cell = 0;
    cell %= c->cols * c->rows;
    float w = 1.0f / (float)c->cols, h = 1.0f / (float)c->rows;
    return (ZRect){(float)(cell % c->cols) * w, (float)(cell / c->cols) * h, w, h};
}

void z_animators_update(ZScene *scene, float dt) {
    for (int i = 0; i < scene->count; i++) {
        ZEntityData *d = &scene->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_ANIMATOR) || !d->animator.playing) continue;
        const ZAnimClip *c = z_anim_clip_get(d->animator.clip);
        if (!c) continue;
        d->animator.time += dt * d->animator.speed;
        if (!c->loop && d->animator.time >= z_anim_clip_duration(c)) {
            d->animator.time = z_anim_clip_duration(c);
            d->animator.playing = false;
        }
    }
}
