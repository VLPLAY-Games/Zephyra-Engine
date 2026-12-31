#ifndef ZEPHYRA_XR_APP_H
#define ZEPHYRA_XR_APP_H
#include "zephyra/xr_render.h"
#include "zephyra/script.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_XR_PROJECT_PATH "Assets/XR.zxr"
typedef struct ZXrSettings {
    bool enabled, required, stage, mirror, world_ui, pause_unfocused;
    float near_z, far_z;
    ZVec3 origin;
    float yaw;
    ZXrComfort comfort;
    ZXrCanvas canvas;
    ZRenderPipelineSettings render;
    char left_actions[256], right_actions[256];
} ZXrSettings;
void z_xr_settings_defaults(ZXrSettings *);
bool z_xr_settings_validate(const ZXrSettings *);
/* ZXR 1, optional asset; readers reject unknown versions without modification. */
bool z_xr_settings_load(ZXrSettings *, const char *path, char *error, size_t capacity);
bool z_xr_settings_save(const ZXrSettings *, const char *path);
typedef struct ZXrApp ZXrApp;
ZXrApp *z_xr_app_create(ZWindow *, const ZXrSettings *, const char *user_settings, char *error, size_t capacity);
void z_xr_app_destroy(ZXrApp *);
/* Before runtime update; controls, single head listener, UI graph events. */
bool z_xr_app_tick(ZXrApp *, ZRuntime *, float dt, bool paused);
bool z_xr_app_render(ZXrApp *, const ZScene *, float time, int mirror_w, int mirror_h);
void z_xr_app_scene_will_change(ZXrApp *);
bool z_xr_app_focused(const ZXrApp *);
bool z_xr_app_should_pause(const ZXrApp *);
const char *z_xr_app_diagnostic(const ZXrApp *);
ZXrTiming z_xr_app_timing(const ZXrApp *);
const ZXrFrame *z_xr_app_frame(const ZXrApp *);
ZInputMap *z_xr_app_actions(ZXrApp *, unsigned hand);
#ifdef __cplusplus
}
#endif
#endif
