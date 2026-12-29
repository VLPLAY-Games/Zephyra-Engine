/* Versioned, allocation-free desktop module handshake. */
#ifndef ZEPHYRA_MODULE_CONTRACT_H
#define ZEPHYRA_MODULE_CONTRACT_H
#include "zephyra/modules.h"
#include "zephyra/scene.h"
#include "zephyra/graph.h"
#include "zephyra/platform.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZModuleContractV1 {
    uint32_t size, version, abi, pointer_bytes, build_flags, toolchain, primitives, enums;
    uint32_t scene_bytes, entity_bytes, graph_bytes, value_bytes, input_bytes;
    uint32_t entity_mask_offset, entity_transform_offset, scene_count_offset, graph_nodes_offset;
} ZModuleContractV1;
/* Return values remain valid until the module is unloaded; never free them. */
const ZModuleContractV1 *zephyra_core_query_v1(void);
const ZModuleContractV1 *zephyra_render_query_v1(void);
const ZModuleContractV1 *zephyra_physics_query_v1(void);
const ZModuleContractV1 *zephyra_audio_query_v1(void);
const ZModuleContractV1 *zephyra_ui_query_v1(void);
const ZModuleContractV1 *zephyra_editor_query_v1(void);
const ZModuleContractV1 *zephyra_player_query_v1(void);
#ifndef Z_MODULE_BUILD_FLAGS
#ifdef NDEBUG
#define Z_MODULE_BUILD_FLAGS 0u
#else
#define Z_MODULE_BUILD_FLAGS 1u
#endif
#endif
#if defined(__clang__)
#define Z_MODULE_TOOLCHAIN (0x43000000u | (__clang_major__ << 8) | __clang_minor__)
#elif defined(__GNUC__)
#define Z_MODULE_TOOLCHAIN (0x47000000u | (__GNUC__ << 8) | __GNUC_MINOR__)
#elif defined(_MSC_VER)
#define Z_MODULE_TOOLCHAIN (0x4d000000u | _MSC_VER)
#else
#define Z_MODULE_TOOLCHAIN 0u
#endif
#ifndef Z_MODULE_ENTITY_BYTES
#define Z_MODULE_ENTITY_BYTES sizeof(ZEntityData)
#endif
#define Z_MODULE_CONTRACT_V1_INIT { \
    sizeof(ZModuleContractV1), 1, ZEPHYRA_MODULE_ABI, sizeof(void *), Z_MODULE_BUILD_FLAGS, Z_MODULE_TOOLCHAIN, \
    sizeof(bool) | (sizeof(float)<<8) | (sizeof(double)<<16) | (sizeof(int)<<24), \
    sizeof(ZEventType) | (sizeof(ZNodeType)<<8) | (sizeof(ZValueType)<<16) | (sizeof(ZLightType)<<24), \
    sizeof(ZScene), Z_MODULE_ENTITY_BYTES, sizeof(ZGraph), sizeof(ZValue), sizeof(ZInput), \
    offsetof(ZEntityData, mask), offsetof(ZEntityData, transform), offsetof(ZScene, count), offsetof(ZGraph, nodes) \
}
static inline ZModuleContractV1 z_module_contract_v1(void) {
    ZModuleContractV1 result = Z_MODULE_CONTRACT_V1_INIT;
    return result;
}
#ifdef __cplusplus
}
#endif
#endif
