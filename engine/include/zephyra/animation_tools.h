#ifndef ZEPHYRA_ANIMATION_TOOLS_H
#define ZEPHYRA_ANIMATION_TOOLS_H
#include "zephyra/animation3d.h"
#include "zephyra/sprite2d.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Offline authoring only. Never mutate cached runtime models. */
bool z_weights_normalize(float weights[4]);
bool z_weights_paint(float weights[4], float joints[4], int joint, float amount);
ZModel *z_model_authoring_new(void); /* owned two-joint skinned cube */
bool z_model_rebind(ZModel *model);
bool z_model_animation_key(ZModel *model,int clip,int node,float time,const ZPose3 *pose);
bool z_model_export_gltf(const ZModel *model, const char *path);
bool z_skeleton2d_save(const ZSkeleton2D *skeleton, const char *path);
bool z_retarget3d_save(const ZRetarget3D *map, const char *path, const ZModel *source, const ZModel *target);
#ifdef __cplusplus
}
#endif
#endif
