#include "zephyra/scene_stream.h"
#include "../editor/src/command_history.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <thread>
#include <chrono>
static void wait_for(ZSceneSet *set, ZSceneInstance id) {
    for (int i = 0; i < 5000; ++i) {
        z_scene_set_update(set, 1);
        auto state = z_scene_set_state(set, id);
        if (state == Z_SCENE_ACTIVE || state == Z_SCENE_FAILED || state == Z_SCENE_CANCELLED)
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(false);
}
int main() {
    ZScene s{};
    z_scene_init(&s, "Identity");
    auto root = z_entity_create(&s, "Root", 0), child = z_entity_create(&s, "Child", root);
    z_entity_get(&s, root)->mask |= Z_COMP_FOLDER;
    auto nested = z_entity_create(&s, "Nested Folder", root);
    z_entity_get(&s, nested)->mask |= Z_COMP_FOLDER;
    z_entity_get(&s, child)->transform.position.x = 7;
    auto world = z_entity_world_matrix(&s, child);
    assert(z_entity_set_parent(&s, child, nested, 0, true));
    assert(z_entity_world_matrix(&s, child).m[12] == world.m[12]);
    assert(!z_entity_set_parent(&s, root, nested, 0, true));
    assert(z_entity_set_parent(&s, child, root, nested, true));
    z_entity_destroy(&s, nested);
    auto id = z_entity_get(&s, child)->persistent_id;
    assert(z_scene_save(&s, "editing.zscene"));
    ZScene loaded{};
    assert(z_scene_load(&loaded, "editing.zscene"));
    assert(z_scene_find_id(&loaded, id));
    assert(z_entity_get(&loaded, loaded.root_first)->mask & Z_COMP_FOLDER);
    auto dup = z_entity_duplicate(&s, child);
    assert(z_entity_get(&s, dup)->persistent_id != id);
    z_entity_destroy(&s, dup);
    auto reused = z_entity_create(&s, "Reused", root);
    assert(z_entity_get(&s, reused)->persistent_id != id);
    z_entity_destroy(&s, reused);
    assert(z_prefab_save(&s, root, "editing.zprefab"));
    auto instance = z_prefab_instantiate(&loaded, "editing.zprefab", 0);
    assert(instance);
    auto inst_child = z_entity_get(&loaded, instance)->first_child;
    auto stable = z_entity_get(&loaded, inst_child)->persistent_id;
    z_entity_get(&loaded, inst_child)->transform.z = 7;
    z_scene_update_overrides(&loaded);
    // Adding a sibling before the overridden child must not redirect its override.
    auto added = z_entity_create(&s, "Added", root);
    z_entity_set_parent(&s, added, root, child, false);
    assert(z_prefab_save(&s, root, "editing.zprefab"));
    instance = z_prefab_refresh(&loaded, instance, true);
    auto kept = z_scene_find_id(&loaded, stable);
    assert(kept && !strcmp(z_entity_get(&loaded, kept)->name, "Child"));
    assert(z_entity_get(&loaded, kept)->transform.z == 7);
    assert(z_prefab_variant_save(&loaded, instance, "variant.zprefab"));
    auto variant = z_prefab_instantiate(&loaded, "variant.zprefab", 0);
    assert(variant);
    ZSceneSet *set = z_scene_set_create(128u * 1024 * 1024, nullptr, nullptr);
    auto a = z_scene_set_request(set, "editing.zscene", 0, 0), b = z_scene_set_request(set, "editing.zscene", 10, 0);
    wait_for(set, b);
    wait_for(set, a);
    assert(z_scene_set_state(set, a) == Z_SCENE_ACTIVE && z_scene_set_state(set, b) == Z_SCENE_ACTIVE);
    assert(z_scene_set_resolve(set, {a, id}) && z_scene_set_resolve(set, {b, id}));
    assert(z_scene_set_resolve(set, {a, id}) != z_scene_set_resolve(set, {b, id}));
    assert(z_scene_set_unload(set, a));
    assert(!z_scene_set_resolve(set, {a, id}));
    assert(z_scene_set_resolve(set, {b, id}));
    auto cancelled = z_scene_set_request(set, "editing.zscene", 0, 0);
    z_scene_set_cancel(set, cancelled);
    assert(z_scene_set_state(set, cancelled) == Z_SCENE_CANCELLED);
    auto bad = z_scene_set_request(set, "missing-scene.zscene", 0, 0);
    assert(z_scene_set_state(set, bad) == Z_SCENE_FAILED);
    assert(z_scene_set_save(set, "editing.zscenes"));
    auto *restored = z_scene_set_create(128u * 1024 * 1024, nullptr, nullptr);
    assert(z_scene_set_load(restored, "editing.zscenes"));
    wait_for(restored, b);
    assert(z_scene_set_resolve(restored, {b, id}));
    assert(!z_scene_set_get(restored, a));
    z_scene_set_destroy(restored);
    auto *small = z_scene_set_create(1024, nullptr, nullptr);
    auto limited = z_scene_set_request(small, "editing.zscene", 0, 0);
    wait_for(small, limited);
    assert(z_scene_set_state(small, limited) == Z_SCENE_FAILED);
    z_scene_set_destroy(small);
    auto preparing = z_scene_set_request(set, "editing.zscene", 0, 0);
    z_scene_set_update(set, 0);
    z_scene_set_cancel(set, preparing);
    wait_for(set, preparing);
    assert(z_scene_set_state(set, preparing) == Z_SCENE_CANCELLED);
    z_scene_set_destroy(set);
    ZScene cycle{};
    z_scene_init(&cycle, "Cycle");
    auto cycle_root = z_entity_create(&cycle, "Cycle", 0);
    strcpy(z_entity_get(&cycle, cycle_root)->prefab, "cycle-b.zprefab");
    assert(z_scene_save(&cycle, "cycle-a.zprefab"));
    strcpy(z_entity_get(&cycle, cycle_root)->prefab, "cycle-a.zprefab");
    assert(z_scene_save(&cycle, "cycle-b.zprefab"));
    z_prefab_cache_clear();
    assert(!z_prefab_instantiate(&loaded, "cycle-a.zprefab", 0));
    z_scene_free(&cycle);
    std::remove("cycle-a.zprefab");
    std::remove("cycle-b.zprefab");
    CommandHistory history(32);
    int value = 1;
    history.push({"one", 16, [&](bool redo) {
                      value = redo ? 1 : 0;
                      return true;
                  }});
    value = 2;
    history.push({"two", 16, [&](bool redo) {
                      value = redo ? 2 : 1;
                      return true;
                  }});
    assert(history.undo() && value == 1);
    assert(history.redo() && value == 2);
    assert(history.undo());
    value = 3;
    history.push({"branch", 16, [&](bool redo) {
                      value = redo ? 3 : 1;
                      return true;
                  }});
    assert(!history.can_redo());
    assert(history.bytes() == 32);
    history.push({"failure", 16, [](bool) { return false; }});
    assert(!history.undo());
    assert(history.can_undo());
    z_scene_free(&s);
    z_scene_free(&loaded);
    z_prefab_cache_clear();
    std::remove("editing.zscenes");
    std::remove("editing.zscene");
    std::remove("editing.zprefab");
    std::remove("variant.zprefab");
    return 0;
}
