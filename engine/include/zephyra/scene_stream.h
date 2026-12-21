/* Additive scene instances. Control APIs and activation run on the calling main thread.
 * A single worker reads/parses CPU data; it never imports assets or accesses GL/runtime caches. */
#ifndef ZEPHYRA_SCENE_STREAM_H
#define ZEPHYRA_SCENE_STREAM_H
#include "zephyra/scene.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZSceneSet ZSceneSet;
typedef uint64_t ZSceneInstance;
typedef struct ZSceneReference {
    ZSceneInstance instance;
    uint64_t entity;
} ZSceneReference;
typedef enum ZSceneLoadState {
    Z_SCENE_QUEUED,
    Z_SCENE_PREPARING,
    Z_SCENE_READY,
    Z_SCENE_ACTIVE,
    Z_SCENE_FAILED,
    Z_SCENE_CANCELLED,
    Z_SCENE_UNLOADED
} ZSceneLoadState;
typedef void (*ZSceneLifecycle)(ZSceneInstance id, ZScene *scene, bool activating, void *user);
ZSceneSet *z_scene_set_create(size_t memory_budget, ZSceneLifecycle lifecycle, void *user);
void z_scene_set_destroy(ZSceneSet *set);
/* Higher priority prepares first. max_source_bytes bounds file memory (0: 64 MiB). */
ZSceneInstance z_scene_set_request(ZSceneSet *set, const char *path, int priority, size_t max_source_bytes);
void z_scene_set_cancel(ZSceneSet *set, ZSceneInstance id);
bool z_scene_set_unload(ZSceneSet *set, ZSceneInstance id);
/* Starts queued work and publishes at most activation_budget prepared scenes; never waits for IO. */
int z_scene_set_update(ZSceneSet *set, int activation_budget);
ZSceneLoadState z_scene_set_state(const ZSceneSet *set, ZSceneInstance id);
ZScene *z_scene_set_get(ZSceneSet *set, ZSceneInstance id);
ZEntityData *z_scene_set_resolve(ZSceneSet *set, ZSceneReference ref);
size_t z_scene_set_memory(const ZSceneSet *set);
bool z_scene_set_save(const ZSceneSet *set, const char *path);
/* Load into an empty set; instance IDs in the manifest are preserved. */
bool z_scene_set_load(ZSceneSet *set, const char *path);
int z_scene_set_count(const ZSceneSet *set);
ZSceneInstance z_scene_set_at(const ZSceneSet *set, int index);
#ifdef __cplusplus
}
#endif
#endif
