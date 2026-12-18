#ifndef ZEPHYRA_LIGHTING3D_TYPES_H
#define ZEPHYRA_LIGHTING3D_TYPES_H
#include "zephyra/core.h"
#define Z_CSM_CASCADES 4
#define Z_SHADOW_LAYERS 32
#define Z_SHADOW_LIGHTS 8
#define Z_LIGHT_PROBES 32
/* SH coefficients store incoming radiance in the real orthonormal SH basis. */
typedef struct ZLightProbe { float radius, intensity; bool baked; ZVec3 sh[9]; } ZLightProbe;
typedef struct ZLighting3D {
    char environment[256];       /* linear HDR equirectangular panorama; empty = procedural sky */
    float environment_intensity, environment_rotation; /* rotation about +Y in degrees */
    bool environment_sky, ssao;
    float ssao_radius, ssao_bias, ssao_strength;
    int shadow_resolution;      /* 256..2048 per layer */
    float shadow_distance, cascade_lambda, shadow_bias, shadow_normal_bias;
} ZLighting3D;
#endif
