#ifndef ZEPHYRA_RUNTIME_SETTINGS_H
#define ZEPHYRA_RUNTIME_SETTINGS_H
#include "zephyra/scene.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Validated CPU policy; renderer reallocates view-sized/MSAA targets at the next frame boundary. */
bool z_runtime_render_set(ZScene *scene, const char *key, float value);
int z_runtime_render_key_count(void);
const char *z_runtime_render_key(int index);
float z_runtime_render_get(const ZScene *scene, const char *key, float fallback);
bool z_runtime_lut_set(ZScene *scene, const char *path, float strength);
bool z_runtime_render_save(const ZScene *scene, const char *path);
bool z_runtime_render_load(ZScene *scene, const char *path);
/* Project storage is read-only. User writes are bounded to the configured root. */
bool z_script_storage_init(const char *project_root, const char *user_root);
bool z_script_file_read(bool user, const char *relative, char *out, size_t capacity);
bool z_script_quality_save(const ZScene *scene,const char *relative);
bool z_script_quality_load(ZScene *scene,const char *relative);
bool z_script_file_write(const char *relative, const char *text);
#ifdef __cplusplus
}
#endif
#endif
