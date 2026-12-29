#ifdef Z_BAD_CONFIG
#ifdef NDEBUG
#define Z_MODULE_BUILD_FLAGS 1u
#else
#define Z_MODULE_BUILD_FLAGS 0u
#endif
#endif
#ifdef Z_BAD_LAYOUT
#define Z_MODULE_ENTITY_BYTES (sizeof(ZEntityData)+4)
#endif
#include "zephyra/module_contract.h"
uint32_t zephyra_core_abi(void) {
#if defined(Z_BAD_LAYOUT) || defined(Z_BAD_CONFIG)
    return ZEPHYRA_MODULE_ABI;
#else
    return 0;
#endif
}
uint32_t zephyra_render_abi(void) { return ZEPHYRA_MODULE_ABI; }
uint32_t zephyra_physics_abi(void) { return ZEPHYRA_MODULE_ABI; }
uint32_t zephyra_audio_abi(void) { return ZEPHYRA_MODULE_ABI; }
uint32_t zephyra_ui_abi(void) { return ZEPHYRA_MODULE_ABI; }
uint32_t zephyra_editor_abi(void) { return ZEPHYRA_MODULE_ABI; }
uint32_t zephyra_player_abi(void) { return ZEPHYRA_MODULE_ABI; }
int zephyra_editor_run(int argc, char **argv) { (void)argc; (void)argv; return 0; }
int zephyra_player_run(void) { return 0; }

#if defined(Z_BAD_LAYOUT) || defined(Z_BAD_CONFIG)
static const ZModuleContractV1 wrong = Z_MODULE_CONTRACT_V1_INIT;
#define QUERY(name) const ZModuleContractV1 *zephyra_##name##_query_v1(void) { return &wrong; }
QUERY(core) QUERY(render) QUERY(physics) QUERY(audio) QUERY(ui) QUERY(editor) QUERY(player)
#endif
