#include "zephyra/actor.h"
#include "zephyra/graph.h"
#include <filesystem>
#include <set>
#include <string>
#include <cstring>
static bool actor_path(const char *p) { return p && std::filesystem::path(p).extension() == ".zactor"; }
ZEntity z_actor_instantiate(ZScene *s, const char *p, ZEntity parent) {
    return s && actor_path(p) ? z_prefab_instantiate(s, p, parent) : Z_NULL_ENTITY;
}
bool z_actor_class_save(const ZScene *s, ZEntity root, const char *path, const char *parent) {
    if (!s || !z_entity_valid(s, root) || !actor_path(path))
        return false;
    if (!parent || !*parent)
        return z_prefab_save(s, root, path);
    if (!actor_path(parent))
        return false;
    std::error_code ec;
    auto target = std::filesystem::weakly_canonical(path, ec);
    if (ec)
        return false;
    std::set<std::string> visited;
    std::string base = parent;
    for (int depth = 0; !base.empty(); depth++) {
        if (depth >= 8)
            return false;
        auto canonical = std::filesystem::weakly_canonical(base, ec);
        if (ec || canonical == target || !visited.insert(canonical.generic_string()).second)
            return false;
        ZScene temp{};
        z_scene_init(&temp, "");
        if (!z_scene_load(&temp, base.c_str()) || !temp.root_first) {
            z_scene_free(&temp);
            return false;
        }
        base = z_entity_get(&temp, temp.root_first)->prefab;
        z_scene_free(&temp);
    }
    ZScene copy{};
    z_scene_init(&copy, "");
    ZEntity r = z_entity_copy_tree(&copy, s, root, Z_NULL_ENTITY);
    snprintf(z_entity_get(&copy, r)->prefab, 256, "%s", parent);
    bool ok = z_prefab_variant_save(&copy, r, path);
    z_scene_free(&copy);
    return ok;
}
bool z_actor_property_set(ZScene *s, ZEntity e, const char *name, float value) {
    auto *d = z_entity_get(s, e);
    if (!d || !(d->mask & Z_COMP_SCRIPT) || !name || strlen(name) >= 32 || !isfinite(value))
        return false;
    ZGraph local{}, resolved{};
    z_graph_init(&local, "");
    z_graph_init(&resolved, "");
    bool exists = false;
    if (z_graph_load(&local, d->script.graph) && z_graph_resolve(&local, &resolved))
        for (int i = 0; i < resolved.var_count; i++)
            if (!strcmp(resolved.vars[i].name, name))
                exists = true;
    z_graph_free(&local);
    z_graph_free(&resolved);
    if (!exists)
        return false;
    int i = 0;
    for (; i < d->script.exposed_count; i++)
        if (!strcmp(d->script.exposed[i].name, name))
            break;
    if (i >= Z_SCRIPT_MAX_VARS)
        return false;
    if (i == d->script.exposed_count)
        d->script.exposed_count++;
    snprintf(d->script.exposed[i].name, 32, "%s", name);
    d->script.exposed[i].value = value;
    return true;
}

extern "C" const ZScene *z_prefab_scene(const char *);
bool z_actor_inherited(const ZScene *s, ZEntity e, uint32_t component) {
    const auto *d = z_entity_get_const(s, e);
    if (!d)
        return false;
    ZEntity root = z_prefab_root_of(s, e);
    const auto *r = z_entity_get_const(s, root);
    if (!r || !actor_path(r->prefab))
        return false;
    if (!component && root == e)
        return false;
    const auto *p = z_prefab_scene(r->prefab);
    if (!p)
        return false;
    ZEntity source = d->prefab_source_id ? z_scene_find_id(p, d->prefab_source_id) : Z_NULL_ENTITY;
    const auto *base = z_entity_get_const(p, source);
    return base && (!component || (base->mask & component) != 0);
}

bool z_actor_class_apply(const ZScene *s, ZEntity root, const char *path) {
    ZScene original{};
    z_scene_init(&original, "");
    if (!actor_path(path) || !z_scene_load(&original, path) || !original.root_first) {
        z_scene_free(&original);
        return false;
    }
    char parent[256];
    snprintf(parent, 256, "%s", z_entity_get(&original, original.root_first)->prefab);
    z_scene_free(&original);
    return z_actor_class_save(s, root, path, parent);
}
