#include "zephyra/localization.h"

#include <stdio.h>

#define LOC_MAX_LANGS 12

typedef struct LocEntry { char *key; char **text; } LocEntry;

static struct {
    char langs[LOC_MAX_LANGS][16];
    int lang_count, current;
    LocEntry *entries;
    int count, cap;
} L;

void z_loc_clear(void) {
    for (int i = 0; i < L.count; i++) {
        z_free(L.entries[i].key);
        for (int k = 0; k < L.lang_count; k++) z_free(L.entries[i].text[k]);
        z_free(L.entries[i].text);
    }
    z_free(L.entries);
    memset(&L, 0, sizeof L);
}

/* Reads one "quoted" field starting at *p; supports \" and \n escapes. Returns NULL at the end of the line. */
static char *field(const char **p) {
    const char *s = *p;
    while (*s == ' ' || *s == '\t') s++;
    if (*s != '"') { *p = s; return NULL; }
    s++;
    char *out = z_alloc(strlen(s) + 1);
    size_t n = 0;
    while (*s && *s != '"') {
        if (*s == '\\' && s[1]) { s++; out[n++] = *s == 'n' ? '\n' : *s; s++; continue; }
        out[n++] = *s++;
    }
    out[n] = 0;
    *p = *s == '"' ? s + 1 : s;
    return out;
}

bool z_loc_load(const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text) return false;
    char keep[16];
    snprintf(keep, sizeof keep, "%s", L.lang_count ? L.langs[L.current] : "");
    z_loc_clear();
    bool header = false;
    char *save = NULL;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) {
            if (strncmp(line, "ZLOC", 4) != 0) { z_free(text); return false; }
            header = true;
        } else if (!strncmp(line, "languages ", 10)) {
            char *sv = NULL;
            for (char *w = strtok_r(line + 10, " \t", &sv); w && L.lang_count < LOC_MAX_LANGS; w = strtok_r(NULL, " \t", &sv))
                snprintf(L.langs[L.lang_count++], sizeof L.langs[0], "%s", w);
        } else if (line[0] == '"' && L.lang_count > 0) {
            const char *p = line;
            char *key = field(&p);
            if (!key) continue;
            if (L.count == L.cap) { L.cap = L.cap ? L.cap * 2 : 64; L.entries = z_realloc(L.entries, sizeof(LocEntry) * (size_t)L.cap); }
            LocEntry *e = &L.entries[L.count++];
            e->key = key;
            e->text = z_alloc(sizeof(char *) * (size_t)L.lang_count);
            for (int k = 0; k < L.lang_count; k++) e->text[k] = field(&p);
        }
    }
    z_free(text);
    L.current = 0;
    if (keep[0]) z_loc_set_language(keep);
    return L.lang_count > 0;
}

bool z_loc_set_language(const char *name) {
    for (int i = 0; i < L.lang_count; i++)
        if (!strcmp(L.langs[i], name)) { L.current = i; return true; }
    return false;
}

const char *z_loc_language(void) { return L.lang_count ? L.langs[L.current] : ""; }
int z_loc_language_count(void) { return L.lang_count; }
const char *z_loc_language_at(int i) { return i >= 0 && i < L.lang_count ? L.langs[i] : ""; }

const char *z_loc_get(const char *key) {
    for (int i = 0; i < L.count; i++) {
        if (strcmp(L.entries[i].key, key) != 0) continue;
        if (L.entries[i].text[L.current] && L.entries[i].text[L.current][0]) return L.entries[i].text[L.current];
        if (L.entries[i].text[0] && L.entries[i].text[0][0]) return L.entries[i].text[0];
        break;
    }
    return key;
}

const char *z_loc_text(const char *t) { return t[0] == '#' ? z_loc_get(t + 1) : t; }
