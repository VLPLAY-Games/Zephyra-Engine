#include "zephyra/scene_stream.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <future>
#include <memory>
#include <vector>
#include <string>
#include <sstream>
#include <iomanip>
#include <set>
extern "C" {
FILE *z_asset_fopen_section(const char *, uint64_t *);
bool z_scene_prepare_text_budget(ZScene *, char *, size_t);
void z_scene_prepared_free(ZScene *);
}
namespace {
struct Instance {
    ZSceneInstance id;
    ZScene scene{};
    ZSceneLoadState state = Z_SCENE_QUEUED;
    std::string path;
    int priority;
    size_t budget;
    FILE *file = nullptr;
    uint64_t bytes = 0;
    std::atomic<bool> cancelled{false};
    ~Instance() {
        if (file)
            fclose(file);
        z_scene_prepared_free(&scene);
    }
};
} // namespace
struct ZSceneSet {
    std::vector<std::unique_ptr<Instance>> entries;
    std::future<bool> worker;
    Instance *preparing = nullptr;
    uint64_t serial = 0;
    size_t budget, memory = 0;
    ZSceneLifecycle lifecycle;
    void *user;
};
static Instance *find(const ZSceneSet *s, ZSceneInstance id) {
    if (s)
        for (auto &e : s->entries)
            if (e->id == id)
                return e.get();
    return nullptr;
}
extern "C" {
ZSceneSet *z_scene_set_create(size_t budget, ZSceneLifecycle cb, void *user) {
    auto *s = new ZSceneSet;
    s->budget = budget ? budget : 256u * 1024 * 1024;
    s->lifecycle = cb;
    s->user = user;
    return s;
}
void z_scene_set_destroy(ZSceneSet *s) {
    if (!s)
        return;
    for (auto &e : s->entries)
        e->cancelled = true;
    if (s->worker.valid())
        s->worker.get();
    for (auto &e : s->entries)
        if (e->state == Z_SCENE_ACTIVE)
            z_scene_set_unload(s, e->id);
    delete s;
}
ZSceneInstance z_scene_set_request(ZSceneSet *s, const char *path, int priority, size_t limit) {
    if (!s || !path || s->entries.size() >= 4096)
        return 0;
    auto e = std::make_unique<Instance>();
    e->id = ++s->serial;
    e->priority = priority;
    e->path = path;
    e->budget = s->budget;
    e->file = z_asset_fopen_section(path, &e->bytes); // snapshot archive/alias resolution on control thread
    if (!e->file || e->bytes > (limit ? limit : 64u * 1024 * 1024) || e->bytes > s->budget) {
        e->state = Z_SCENE_FAILED;
        if (e->file) {
            fclose(e->file);
            e->file = nullptr;
        }
    }
    auto id = e->id;
    s->entries.push_back(std::move(e));
    return id;
}
void z_scene_set_cancel(ZSceneSet *s, ZSceneInstance id) {
    auto *e = find(s, id);
    if (!e || e->state == Z_SCENE_ACTIVE)
        return;
    e->cancelled = true;
    if (e->state != Z_SCENE_PREPARING) {
        z_scene_prepared_free(&e->scene);
        e->state = Z_SCENE_CANCELLED;
        if (e->file) {
            fclose(e->file);
            e->file = nullptr;
        }
    }
}
bool z_scene_set_unload(ZSceneSet *s, ZSceneInstance id) {
    auto *e = find(s, id);
    if (!e || e->state != Z_SCENE_ACTIVE)
        return false;
    if (s->lifecycle)
        s->lifecycle(id, &e->scene, false, s->user);
    size_t bytes = z_scene_memory_usage(&e->scene);
    s->memory = s->memory > bytes ? s->memory - bytes : 0;
    z_scene_free(&e->scene);
    e->state = Z_SCENE_UNLOADED;
    return true;
}
int z_scene_set_update(ZSceneSet *s, int activation_budget) {
    if (!s)
        return 0;
    if (s->worker.valid() && s->worker.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        bool ok = s->worker.get();
        auto *e = s->preparing;
        s->preparing = nullptr;
        if (e->cancelled) {
            z_scene_prepared_free(&e->scene);
            e->state = Z_SCENE_CANCELLED;
        } else
            e->state = ok ? Z_SCENE_READY : Z_SCENE_FAILED;
    }
    int activated = 0;
    for (auto &e : s->entries)
        if (e->state == Z_SCENE_READY && activated < activation_budget) {
            size_t bytes = z_scene_memory_usage(&e->scene);
            if (bytes > s->budget - s->memory) {
                z_scene_prepared_free(&e->scene);
                e->state = Z_SCENE_FAILED;
                continue;
            }
            s->memory += bytes;
            e->state = Z_SCENE_ACTIVE;
            ++activated;
            if (s->lifecycle)
                s->lifecycle(e->id, &e->scene, true, s->user);
        }
    if (!s->preparing) {
        Instance *next = nullptr;
        for (auto &e : s->entries)
            if (e->state == Z_SCENE_QUEUED && (!next || e->priority > next->priority))
                next = e.get();
        if (next) {
            size_t reserved = s->memory;
            for (auto &entry : s->entries)
                if (entry->state == Z_SCENE_READY)
                    reserved += z_scene_memory_usage(&entry->scene);
            if (reserved >= s->budget || next->bytes >= s->budget - reserved) {
                next->state = Z_SCENE_FAILED;
                fclose(next->file);
                next->file = nullptr;
                return activated;
            }
            next->budget = s->budget - reserved - (size_t)next->bytes;
            next->state = Z_SCENE_PREPARING;
            s->preparing = next;
            s->worker = std::async(std::launch::async, [next]() {
                try {
                    std::vector<char> text((size_t)next->bytes + 1);
                    size_t done = 0;
                    while (done < next->bytes && !next->cancelled) {
                        size_t chunk = (size_t)next->bytes - done;
                        if (chunk > 65536)
                            chunk = 65536;
                        size_t got = fread(text.data() + done, 1, chunk, next->file);
                        if (got != chunk) {
                            fclose(next->file);
                            next->file = nullptr;
                            return false;
                        }
                        done += got;
                    }
                    fclose(next->file);
                    next->file = nullptr;
                    return !next->cancelled && z_scene_prepare_text_budget(&next->scene, text.data(), next->budget);
                } catch (...) {
                    return false;
                }
            });
        }
    }
    return activated;
}
ZSceneLoadState z_scene_set_state(const ZSceneSet *s, ZSceneInstance id) {
    auto *e = find(s, id);
    return e ? e->state : Z_SCENE_UNLOADED;
}
ZScene *z_scene_set_get(ZSceneSet *s, ZSceneInstance id) {
    auto *e = find(s, id);
    return e && e->state == Z_SCENE_ACTIVE ? &e->scene : nullptr;
}
ZEntityData *z_scene_set_resolve(ZSceneSet *s, ZSceneReference ref) {
    ZScene *scene = z_scene_set_get(s, ref.instance);
    return scene ? z_entity_get(scene, z_scene_find_id(scene, ref.entity)) : nullptr;
}
size_t z_scene_set_memory(const ZSceneSet *s) { return s ? s->memory : 0; }
bool z_scene_set_save(const ZSceneSet *s, const char *path) {
    if (!s || !path)
        return false;
    std::ostringstream out;
    out << "ZSCENES 1\n";
    for (auto &e : s->entries)
        if (e->state != Z_SCENE_UNLOADED && e->state != Z_SCENE_CANCELLED && e->state != Z_SCENE_FAILED)
            out << e->id << ' ' << e->priority << ' ' << std::quoted(e->path) << '\n';
    std::string text = out.str(), temporary = std::string(path) + ".tmp";
    return z_write_file(temporary.c_str(), text.data(), text.size()) && z_replace_file(temporary.c_str(), path);
}
bool z_scene_set_load(ZSceneSet *s, const char *path) {
    if (!s || !s->entries.empty() || !path)
        return false;
    size_t bytes = 0;
    char *raw = z_read_file(path, &bytes);
    if (!raw)
        return false;
    if (bytes > 1024 * 1024) {
        z_free(raw);
        return false;
    }
    std::istringstream input(std::string(raw, bytes));
    z_free(raw);
    std::string header;
    std::getline(input, header);
    if (header != "ZSCENES 1")
        return false;
    struct Row {
        uint64_t id;
        int priority;
        std::string path;
    };
    std::vector<Row> rows;
    std::set<uint64_t> ids;
    for (std::string line; std::getline(input, line);) {
        if (line.empty())
            continue;
        Row row{};
        std::istringstream record(line);
        if (!(record >> row.id >> row.priority >> std::quoted(row.path)) || !row.id || row.id == UINT64_MAX ||
            row.path.empty() || row.path.size() > 1023 || !ids.insert(row.id).second || rows.size() >= 4096)
            return false;
        record >> std::ws;
        if (!record.eof())
            return false;
        rows.push_back(std::move(row));
    }
    for (auto &row : rows) {
        auto id = z_scene_set_request(s, row.path.c_str(), row.priority, 0);
        find(s, id)->id = row.id;
        if (s->serial < row.id)
            s->serial = row.id;
    }
    return true;
}
int z_scene_set_count(const ZSceneSet *s) { return s ? (int)s->entries.size() : 0; }
ZSceneInstance z_scene_set_at(const ZSceneSet *s, int index) {
    return s && index >= 0 && index < (int)s->entries.size() ? s->entries[index]->id : 0;
}
}
