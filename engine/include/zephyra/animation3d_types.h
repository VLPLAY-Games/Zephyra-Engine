#ifndef ZEPHYRA_ANIMATION3D_TYPES_H
#define ZEPHYRA_ANIMATION3D_TYPES_H
#include "zephyra/core.h"
#define Z_ANIM3D_PARAMS 16
#define Z_ANIM3D_IK 4
typedef struct ZAnimator3D {
    char controller[256];
    float parameters[Z_ANIM3D_PARAMS];
    unsigned parameter_overrides;
    bool paused;
    int root_mode; /* 0 in place, 1 extract for controller, 2 apply to transform or drive dynamic Body3D velocity */
    ZVec3 ik_targets[Z_ANIM3D_IK], ik_poles[Z_ANIM3D_IK]; /* model space */
    float ik_weights[Z_ANIM3D_IK];
} ZAnimator3D;
#endif
