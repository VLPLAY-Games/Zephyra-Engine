#ifndef ZEPHYRA_ACTOR_H
#define ZEPHYRA_ACTOR_H
#include "zephyra/scene.h"
#include "zephyra/graph.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Actor classes share the stable-ID prefab composition/override model. */
bool z_actor_is_a(const char *class_path,const char *base_path);
bool z_actor_class_apply(const ZScene *scene,ZEntity root,const char *path);
bool z_actor_class_save_graph(const ZScene *, ZEntity, const char *, const char *, const ZGraph *);
bool z_actor_class_save(const ZScene *scene, ZEntity root, const char *path, const char *parent);
ZEntity z_actor_instantiate(ZScene *scene, const char *path, ZEntity parent);
bool z_actor_inherited(const ZScene *scene,ZEntity entity,uint32_t component); /* component 0 tests inherited child */
bool z_actor_value_override(ZScene*,ZEntity,const char*,const ZValue*);
bool z_actor_property_set(ZScene *scene, ZEntity entity, const char *name, float value);
#ifdef __cplusplus
}
#endif
#endif
