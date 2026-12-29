#include "zephyra/localization.h"

#include <stdio.h>

#define LOC_MAX_LANGS 12

typedef struct LocEntry {
    char *key;
    char **text;
} LocEntry;

typedef struct LocTable {
    char langs[LOC_MAX_LANGS][16];
    int lang_count, current;
    LocEntry *entries;
    int count, cap;
} LocTable;
static LocTable L;
static uint64_t revision;

void z_loc_clear(void) {
    for (int i = 0; i < L.count; i++) {
        z_free(L.entries[i].key);
        for (int k = 0; k < L.lang_count; k++)
            z_free(L.entries[i].text[k]);
        z_free(L.entries[i].text);
    }
    z_free(L.entries);
    memset(&L, 0, sizeof L);
    revision++;
}

/* Reads one "quoted" field starting at *p; supports \" and \n escapes. Returns NULL at the end of the line. */
static char *field(const char **p) {
    const char *s = *p;
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s != '"') {
        *p = s;
        return NULL;
    }
    s++;
    char *out = z_alloc(strlen(s) + 1);
    size_t n = 0;
    while (*s && *s != '"') {
        if (*s == '\\' && s[1]) {
            s++;
            out[n++] = *s == 'n' ? '\n' : *s;
            s++;
            continue;
        }
        out[n++] = *s++;
    }
    out[n] = 0;
    if (*s != '"') {
        z_free(out);
        *p = s;
        return NULL;
    }
    *p = *s == '"' ? s + 1 : s;
    return out;
}

static bool load_table(const char *path,bool publish) {
    char *text = z_read_file(path, NULL);
    if (!text)
        return false;
    char keep[16];
    snprintf(keep, sizeof keep, "%s", L.lang_count ? L.langs[L.current] : "");
    uint64_t old_revision = revision;
    LocTable previous = L;
    memset(&L, 0, sizeof L);
    bool valid = true;
    bool header = false;
    char *save = NULL;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) {
            if (strcmp(line, "ZLOC 1") != 0) {
                valid = false;
                break;
            }
            header = true;
        } else if (!strncmp(line, "languages ", 10)) {
            if (L.lang_count) {
                valid = false;
                break;
            }
            char *sv = NULL;
            for (char *w = strtok_r(line + 10, " \t", &sv); w && L.lang_count < LOC_MAX_LANGS;
                 w = strtok_r(NULL, " \t", &sv))
                snprintf(L.langs[L.lang_count++], sizeof L.langs[0], "%s", w);
        } else if (line[0] == '"' && L.lang_count > 0) {
            const char *p = line;
            char *key = field(&p);
            if (!key) {
                valid = false;
                break;
            }
            if (L.count == L.cap) {
                L.cap = L.cap ? L.cap * 2 : 64;
                L.entries = z_realloc(L.entries, sizeof(LocEntry) * (size_t)L.cap);
            }
            LocEntry *e = &L.entries[L.count++];
            e->key = key;
            e->text = z_alloc(sizeof(char *) * (size_t)L.lang_count);
            for (int k = 0; k < L.lang_count; k++) {
                const char *before = p;
                while (*before == ' ' || *before == '\t')
                    before++;
                e->text[k] = field(&p);
                if (*before && !e->text[k])
                    valid = false;
            }
            while (*p == ' ' || *p == '\t')
                p++;
            if (*p)
                valid = false;
            if (!valid)
                break;
        }
    }
    z_free(text);
    if (!valid || !header || !L.lang_count) {
        z_loc_clear();
        L = previous;
        revision = old_revision;
        return false;
    }
    if(!publish) { z_loc_clear();L=previous;revision=old_revision;return true; }
    LocTable replacement = L;
    L = previous;
    z_loc_clear();
    L = replacement;
    revision++;
    L.current = 0;
    if (keep[0])
        z_loc_set_language(keep);
    return L.lang_count > 0;
}

bool z_loc_set_language(const char *name) {
    if (!name)
        return false;
    for (int i = 0; i < L.lang_count; i++)
        if (!strcmp(L.langs[i], name)) {
            if (L.current != i)
                revision++;
            L.current = i;
            return true;
        }
    const char *dash = strchr(name, '-');
    if (dash) {
        char parent[16];
        size_t n = (size_t)(dash - name);
        if (n < sizeof parent) {
            memcpy(parent, name, n);
            parent[n] = 0;
            return z_loc_set_language(parent);
        }
    }
    return false;
}

const char *z_loc_language(void) { return L.lang_count ? L.langs[L.current] : ""; }
int z_loc_language_count(void) { return L.lang_count; }
const char *z_loc_language_at(int i) { return i >= 0 && i < L.lang_count ? L.langs[i] : ""; }

static const char *lookup_translation(const char *key) {
    if (!key)
        return "";
    for (int i = 0; i < L.count; i++) {
        if (strcmp(L.entries[i].key, key) != 0)
            continue;
        if (L.entries[i].text[L.current] && L.entries[i].text[L.current][0])
            return L.entries[i].text[L.current];
        if (L.entries[i].text[0] && L.entries[i].text[0][0])
            return L.entries[i].text[0];
        break;
    }
    return NULL;
}

const char *z_loc_get(const char *key) {
    const char *translation = lookup_translation(key);
    return translation ? translation : key;
}

const char *z_loc_text(const char *t) { return t && t[0] == '#' ? z_loc_get(t + 1) : t ? t : ""; }

uint64_t z_loc_revision(void) { return revision; }
static bool lang(const char *code) {
    const char *s = z_loc_language();
    size_t n = strlen(code);
    return !strncmp(s, code, n) && (!s[n] || s[n] == '-');
}
const char *z_loc_plural(const char *key, int64_t number) {
    if (!key)
        return "";
    uint64_t n = number < 0 ? (uint64_t)(-(number + 1)) + 1 : (uint64_t)number, m10 = n % 10, m100 = n % 100;
    const char *category = "other";
    if (lang("zh") || lang("ja") || lang("ko")) {
    } else if (lang("ar"))
        category = n == 0                     ? "zero"
                   : n == 1                   ? "one"
                   : n == 2                   ? "two"
                   : m100 >= 3 && m100 <= 10  ? "few"
                   : m100 >= 11 && m100 <= 99 ? "many"
                                              : "other";
    else if (lang("ru") || lang("uk") || lang("be"))
        category = m10 == 1 && m100 != 11                                ? "one"
                   : m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14) ? "few"
                                                                         : "many";
    else if (lang("pl"))
        category = n == 1 ? "one" : m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14) ? "few" : "many";
    else if (lang("cs") || lang("sk"))
        category = n == 1 ? "one" : n >= 2 && n <= 4 ? "few" : "other";
    else if (lang("fr") || lang("pt"))
        category = n <= 1 ? "one" : n % 1000000 == 0 ? "many" : "other";
    else
        category = n == 1 ? "one" : "other";
    char path[512];
    if (strlen(key) > 480)
        return z_loc_get(key);
    snprintf(path, sizeof path, "%s.%s", key, category);
    const char *result = lookup_translation(path);
    if (result) { /* Return table storage, never the temporary key. */
        return result;
    }
    snprintf(path, sizeof path, "%s.other", key);
    result = lookup_translation(path);
    return result ? result : z_loc_get(key);
}
bool z_loc_format(char *out, size_t cap, const char *key, int64_t n, const ZLocArg *args, int count) {
    if (!out || !cap || count < 0 || (count && !args))
        return false;
    const char *s = z_loc_plural(key, n);
    size_t used = 0;
    bool ok = true;
    while (*s) {
        const char *value = s;
        size_t len = 1;
        if ((s[0] == '{' && s[1] == '{') || (s[0] == '}' && s[1] == '}'))
            s += 2;
        else if (*s == '{') {
            const char *end = strchr(s + 1, '}');
            if (!end) {
                ok = false;
                break;
            }
            value = NULL;
            for (int i = 0; i < count; i++)
                if (args[i].name && strlen(args[i].name) == (size_t)(end - s - 1) &&
                    !strncmp(args[i].name, s + 1, (size_t)(end - s - 1))) {
                    value = args[i].value ? args[i].value : "";
                    break;
                }
            if (!value) {
                ok = false;
                break;
            }
            len = strlen(value);
            s = end + 1;
        } else
            s++;
        if (used + len >= cap) {
            ok = false;
            break;
        }
        memcpy(out + used, value, len);
        used += len;
    }
    out[used] = 0;
    return ok;
}

bool z_loc_load(const char *path) { return load_table(path,true); }
bool z_loc_validate(const char *path) { return load_table(path,false); }
