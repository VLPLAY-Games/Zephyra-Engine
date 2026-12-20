#ifndef ZEPHYRA_AI_TYPES_H
#define ZEPHYRA_AI_TYPES_H
#include "zephyra/core.h"
typedef struct ZAISettings {
    char behavior[256], navigation[256], target[64];
    ZVec3 destination;
    float speed, radius, height, acceleration;
    float sight_range, sight_half_angle, sensor_interval, memory;
    bool enabled;
} ZAISettings;
#endif
