#ifndef ZEPHYRA_SCENE_INTERNAL_H
#define ZEPHYRA_SCENE_INTERNAL_H
#include "zephyra/scene.h"

char *z_entity_group_text(const ZEntityData *d, uint32_t bit);   /* serialized lines of one component; free with z_free */
const ZScene *z_prefab_scene(const char *path);                  /* cached prefab file as a scene, NULL if unreadable */

/* Worker-only: empty destination, mutable NUL-terminated source; no global caches. */
bool z_scene_prepare_text(ZScene *s, char *text);
void z_scene_prepared_free(ZScene *s);

#endif
