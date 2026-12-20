#include "zephyra/assets.h"
#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>

typedef struct AssetEntry {
    char id[33], type[24], source[256], cooked[256];
    ZSceneOptimization *lods;
} AssetEntry;
static AssetEntry *entries;
static int count;
static AssetEntry **by_id;
static bool loading;
static bool quoted(const char **cursor, char *out, size_t cap) {
    const char *p = *cursor;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p++ != '"')
        return false;
    size_t n = 0;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            c = *p++;
            if (c != '"' && c != '\\')
                return false;
        }
        if ((unsigned char)c < 32 || n + 1 >= cap)
            return false;
        out[n++] = c;
    }
    if (*p++ != '"')
        return false;
    out[n] = 0;
    *cursor = p;
    return true;
}
static bool safe_path(const char *p) {
    return (!strncmp(p, "Assets/", 7) || !strncmp(p, "Library/artifacts/", 18)) && !strstr(p, "/../") &&
           (strlen(p) < 3 || strcmp(p + strlen(p) - 3, "/..")) && !strchr(p, '\\') && !strchr(p, ':');
}
static void free_entries(AssetEntry *list, int size) {
    for (int i = 0; i < size; i++)
        z_free(list[i].lods);
    z_free(list);
}
static int source_order(const void *a, const void *b) {
    return strcmp(((const AssetEntry *)a)->source, ((const AssetEntry *)b)->source);
}
static int id_order(const void *a, const void *b) {
    return strcmp((*(AssetEntry *const *)a)->id, (*(AssetEntry *const *)b)->id);
}
void z_assets_clear(void) {
    free_entries(entries, count);
    z_free(by_id);
    by_id = NULL;
    entries = NULL;
    count = 0;
}
bool z_assets_load(const char *path) {
    if (!path)
        return false;
    loading = true;
    char *text = z_read_file(path, NULL);
    loading = false;
    if (!text)
        return false;
    if (strncmp(text, "ZASSETS 1\n", 10)) {
        z_free(text);
        return false;
    }
    AssetEntry *next = NULL;
    int n = 0, cap = 0;
    bool ok = true;
    char *save = NULL;
    for (char *line = strtok_r(text + 10, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        AssetEntry a = {0};
        ZSceneOptimization lods = {0};
        int used = 0, levels = 0;
        if (sscanf(line, "%23s %32s %n", a.type, a.id, &used) != 2 || strlen(a.id) != 32) {
            ok = false;
            break;
        }
        for (int i = 0; i < 32; i++)
            if (!isxdigit((unsigned char)a.id[i]) || isupper((unsigned char)a.id[i]))
                ok = false;
        const char *p = line + used;
        if (!quoted(&p, a.source, sizeof a.source) || !safe_path(a.source)) {
            ok = false;
            break;
        }
        while (*p == ' ')
            p++;
        if (*p) {
            if (!quoted(&p, a.cooked, sizeof a.cooked) || !safe_path(a.cooked)) {
                ok = false;
                break;
            }
            int bytes = 0;
            if (sscanf(p, " %d%n", &levels, &bytes) != 1 || levels < 0 || levels > Z_SCENE_LODS) {
                ok = false;
                break;
            }
            p += bytes;
            float previous = 0;
            for (int i = 0; i < levels; i++) {
                float d = 0;
                if (sscanf(p, " %f%n", &d, &bytes) != 1 || !isfinite(d) || d <= previous) {
                    ok = false;
                    break;
                }
                p += bytes;
                if (!quoted(&p, lods.lod_mesh[i], 256) || !safe_path(lods.lod_mesh[i])) {
                    ok = false;
                    break;
                }
                lods.lod_distance[i] = d;
                previous = d;
            }
        } else
            snprintf(a.cooked, sizeof a.cooked, "%s", a.source);
        while (*p == ' ')
            p++;
        if (*p || !ok) {
            ok = false;
            break;
        }

        if (!ok || n == 16384) {
            ok = false;
            break;
        }
        if (n == cap) {
            cap = cap ? cap * 2 : 64;
            next = z_realloc(next, sizeof(*next) * (size_t)cap);
        }
        if (levels) {
            a.lods = z_alloc(sizeof(lods));
            *a.lods = lods;
        }
        next[n++] = a;
    }
    z_free(text);
    AssetEntry **ids = NULL;
    if (ok && n) {
        qsort(next, (size_t)n, sizeof(*next), source_order);
        ids = z_alloc(sizeof(*ids) * (size_t)n);
        for (int i = 0; i < n; i++) {
            ids[i] = &next[i];
            if (i && !strcmp(next[i - 1].source, next[i].source))
                ok = false;
        }
        qsort(ids, (size_t)n, sizeof(*ids), id_order);
        for (int i = 1; i < n; i++)
            if (!strcmp(ids[i - 1]->id, ids[i]->id))
                ok = false;
    }
    if (!ok) {
        free_entries(next, n);
        z_free(ids);
        return false;
    }
    z_assets_clear();
    entries = next;
    count = n;
    by_id = ids;
    return true;
}
static const AssetEntry *find(const char *ref) {
    if (!ref)
        return NULL;
    bool id = !strncmp(ref, "asset:", 6);
    const char *key = id ? ref + 6 : ref;
    int lo = 0, hi = count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        const AssetEntry *a = id ? by_id[mid] : &entries[mid];
        int order = strcmp(key, id ? a->id : a->source);
        if (!order)
            return a;
        if (order < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return NULL;
}
const char *z_asset_source(const char *ref) {
    const AssetEntry *a = find(ref);
    return a ? a->source : (ref && strncmp(ref, "asset:", 6) ? ref : NULL);
}
const char *z_asset_resolve(const char *ref, const char *type) {
    if (!ref)
        return NULL;
    if (loading)
        return ref;
    const AssetEntry *a = find(ref);
    if (a)
        return !type || !strcmp(a->type, type) ? a->cooked : NULL;
    return !type && strncmp(ref, "asset:", 6) ? ref : NULL;
}
bool z_asset_reference(const char *ref, const char *type, char *out, size_t capacity) {
    const AssetEntry *a = find(ref);
    if (!out || capacity < 39 || !a || (type && strcmp(type, a->type)))
        return false;
    snprintf(out, capacity, "asset:%s", a->id);
    return true;
}
bool z_asset_lods(const char *ref, ZSceneOptimization *out) {
    const AssetEntry *a = find(ref);
    if (!a || !out || !a->lods || !a->lods->lod_mesh[0][0])
        return false;
    *out = *a->lods;
    return true;
}
