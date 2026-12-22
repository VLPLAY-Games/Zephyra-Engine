#ifndef ZEPHYRA_ACTOR_H
#define ZEPHYRA_ACTOR_H
#include "zephyra/scene.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Actor classes share the stable-ID prefab composition/override model. */
bool z_actor_class_apply(const ZScene *scene,ZEntity root,const char *path);
bool z_actor_class_save(const ZScene *scene, ZEntity root, const char *path, const char *parent);
ZEntity z_actor_instantiate(ZScene *scene, const char *path, ZEntity parent);
bool z_actor_inherited(const ZScene *scene,ZEntity entity,uint32_t component); /* component 0 tests inherited child */
bool z_actor_property_set(ZScene *scene, ZEntity entity, const char *name, float value);
#ifdef __cplusplus
}
#endif
#endif
