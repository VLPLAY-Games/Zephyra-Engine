#include "zephyra/save.h"

#include <stdio.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <unistd.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

#define KEY_LEN 64
#define STR_LEN 192

typedef struct Entry { char key[KEY_LEN]; bool is_string; float f; char s[STR_LEN]; } Entry;

typedef struct SaveStore {
    char dir[512];
    int slot;
    Entry *e;
    int count, cap;
    bool dirty, ready;
} SaveStore;
static SaveStore S;

static void mkdirs(const char *path) {
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/' || *p == '\\') { char c = *p; *p = 0; MKDIR(tmp); *p = c; }
    }
    MKDIR(tmp);
}

bool z_user_data_dir(const char *game, char *out, size_t cap) {
    char clean[64];
    size_t n = 0;
    for (const char *c = game && game[0] ? game : "ZephyraGame"; *c && n < sizeof clean - 1; c++)
        clean[n++] = (*c == '/' || *c == '\\' || *c == ':') ? '_' : *c;
    clean[n] = 0;
#ifdef __SWITCH__
    snprintf(out, cap, "sdmc:/switch/%s", clean);
#elif defined(_WIN32)
    const char *base = getenv("APPDATA");
    snprintf(out, cap, "%s\\%s", base ? base : ".", clean);
#else
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (xdg && *xdg) snprintf(out, cap, "%s/%s", xdg, clean);
    else snprintf(out, cap, "%s/.local/share/%s", home ? home : ".", clean);
#endif
    mkdirs(out);
    return true;
}

static void slot_path(int slot, char *out, size_t cap) { snprintf(out, cap, "%s/save_%d.zsave", S.dir, slot); }

static Entry *find(const char *key) {
    for (int i = 0; i < S.count; i++) if (!strcmp(S.e[i].key, key)) return &S.e[i];
    return NULL;
}

static Entry *get_or_add(const char *key) {
    Entry *e = find(key);
    if (e) return e;
    if (S.count == S.cap) { S.cap = S.cap ? S.cap * 2 : 32; S.e = z_realloc(S.e, sizeof(Entry) * (size_t)S.cap); }
    e = &S.e[S.count++];
    memset(e, 0, sizeof *e);
    snprintf(e->key, sizeof e->key, "%s", key);
    return e;
}

static bool quoted_n(const char *line, int n, char *out, size_t cap) {
    const char *p = line;
    for (int i = 0;; i++) {
        const char *a = strchr(p, '"'), *b = a ? strchr(a + 1, '"') : NULL;
        if (!b) { out[0] = 0; return false; }
        if (i == n) { size_t len = (size_t)(b - a - 1); if (len >= cap) return false; memcpy(out, a + 1, len); out[len] = 0; return true; }
        p = b + 1;
    }
}

static bool load_slot(int slot) {
    SaveStore previous = S;
    S.e = NULL;
    S.cap = 0;
    S.count = 0;
    S.dirty = false;
    char path[600];
    slot_path(slot, path, sizeof path);
    char *text = z_read_file(path, NULL);
    if (!text) {
        if (z_file_exists(path)) { S = previous; return false; }
        z_free(previous.e);
        return true;
    }
    char *save = NULL;
    bool header = false;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) { if (strcmp(line, "ZSAVE 1") != 0) goto invalid; header = true; continue; }
        char key[KEY_LEN], val[STR_LEN];
        if (!strncmp(line, "f ", 2) && quoted_n(line, 0, key, sizeof key)) {
            float value; char extra;
            if (sscanf(strrchr(line, '"') + 1, "%f %c", &value, &extra) != 1 || !isfinite(value)) goto invalid;
            Entry *e = get_or_add(key);
            e->is_string = false;
            e->f = value;
        } else if (!strncmp(line, "s ", 2) && quoted_n(line, 0, key, sizeof key) && quoted_n(line, 1, val, sizeof val)) {
            Entry *e = get_or_add(key);
            e->is_string = true;
            snprintf(e->s, sizeof e->s, "%s", val);
        } else if (line[0] != '#') goto invalid;
    }
    z_free(text);
    if (!header) goto restore;
    z_free(previous.e);
    return true;
invalid:
    z_free(text);
restore:
    z_free(S.e);
    S = previous;
    return false;
}

void z_save_init(const char *directory, int slot) {
    snprintf(S.dir, sizeof S.dir, "%s", directory ? directory : ".");
    mkdirs(S.dir);
    S.slot = slot < 1 ? 1 : slot;
    S.ready = true;
    if (!load_slot(S.slot)) {
        S.ready = false;
        Z_ERROR("Cannot load save slot %d: unsupported or invalid save file", S.slot);
    }
}

void z_save_shutdown(void) {
    z_free(S.e);
    memset(&S, 0, sizeof S);
}

bool z_save_select_slot(int slot) {
    if (!S.ready || slot < 1) return false;
    int previous_slot = S.slot;
    S.slot = slot;
    if (!load_slot(slot)) { S.slot = previous_slot; return false; }
    return true;
}

int z_save_current_slot(void) { return S.slot; }
bool z_save_dirty(void) { return S.dirty; }

bool z_save_flush(void) {
    if (!S.ready) return false;
    char path[600];
    slot_path(S.slot, path, sizeof path);
    FILE *f = fopen(path, "wb");
    if (!f) { Z_ERROR("Cannot write save file '%s'", path); return false; }
    fprintf(f, "ZSAVE 1\n");
    for (int i = 0; i < S.count; i++) {
        const Entry *e = &S.e[i];
        if (e->is_string) {
            char val[STR_LEN];
            snprintf(val, sizeof val, "%s", e->s);
            for (char *c = val; *c; c++) if (*c == '"' || *c == '\n') *c = '\'';
            fprintf(f, "s \"%s\" \"%s\"\n", e->key, val);
        } else {
            fprintf(f, "f \"%s\" %.9g\n", e->key, e->f);
        }
    }
    fclose(f);
    S.dirty = false;
    return true;
}

bool z_save_slot_exists(int slot) {
    if (!S.ready) return false;
    char path[600];
    slot_path(slot, path, sizeof path);
    return z_file_exists(path);
}

bool z_save_delete_slot(int slot) {
    if (!S.ready) return false;
    char path[600];
    slot_path(slot, path, sizeof path);
    if (slot == S.slot) { S.count = 0; S.dirty = false; }
    return remove(path) == 0;
}

void z_save_clear(void) { S.count = 0; S.dirty = true; }

void z_save_set_float(const char *key, float v) {
    if (!key || !key[0] || !isfinite(v)) return;
    Entry *e = get_or_add(key);
    if (e->is_string || e->f != v) S.dirty = true;
    e->is_string = false;
    e->f = v;
}

float z_save_get_float(const char *key, float fallback) {
    const Entry *e = find(key);
    return e && !e->is_string ? e->f : fallback;
}

void z_save_set_string(const char *key, const char *value) {
    if (!key || !key[0]) return;
    Entry *e = get_or_add(key);
    e->is_string = true;
    snprintf(e->s, sizeof e->s, "%s", value ? value : "");
    S.dirty = true;
}

const char *z_save_get_string(const char *key, const char *fallback) {
    const Entry *e = find(key);
    return e && e->is_string ? e->s : fallback;
}

bool z_save_has(const char *key) { return find(key) != NULL; }

void z_save_remove(const char *key) {
    for (int i = 0; i < S.count; i++)
        if (!strcmp(S.e[i].key, key)) { S.e[i] = S.e[--S.count]; S.dirty = true; return; }
}

int z_save_count(void) { return S.count; }
const char *z_save_key_at(int i) { return i >= 0 && i < S.count ? S.e[i].key : ""; }
bool z_save_is_string_at(int i) { return i >= 0 && i < S.count && S.e[i].is_string; }
float z_save_float_at(int i) { return i >= 0 && i < S.count ? S.e[i].f : 0; }
const char *z_save_string_at(int i) { return i >= 0 && i < S.count ? S.e[i].s : ""; }
