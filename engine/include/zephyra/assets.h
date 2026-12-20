/* Stable typed asset references and immutable runtime manifest.
 * Load/reload on the host thread with all IO workers stopped. Lookups are read-only.
 * Legacy paths remain valid. Missing asset: IDs never fall back to filesystem names. */
#ifndef ZEPHYRA_ASSETS_H
#define ZEPHYRA_ASSETS_H
#include "zephyra/core.h"
#include "zephyra/scene_opt.h"
#ifdef __cplusplus
extern "C" {
#endif
bool z_assets_load(const char *manifest); /* transactional, missing manifest returns false */
void z_assets_clear(void);
/* Returns NULL for missing ID/type mismatch, otherwise a stable string until reload.
 * expected_type NULL accepts any type; legacy unregistered paths pass through only without type check. */
const char *z_asset_source(const char *reference);
const char *z_asset_resolve(const char *reference, const char *expected_type);
/* Source path -> asset:ID, including strict type check; output size >=39. */
bool z_asset_reference(const char *path, const char *expected_type, char *out, size_t capacity);
/* Imported static-mesh LOD defaults; explicit component LODs take precedence in renderer. */
bool z_asset_lods(const char *reference, ZSceneOptimization *out);
#ifdef __cplusplus
}
#endif
#endif
