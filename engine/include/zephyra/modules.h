#ifndef ZEPHYRA_MODULES_H
#define ZEPHYRA_MODULES_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifdef __MINGW32__
#define ZEPHYRA_MODULE_ABI 11u
#else
#define ZEPHYRA_MODULE_ABI 10u
#endif
uint32_t zephyra_core_abi(void);
uint32_t zephyra_audio_abi(void);
uint32_t zephyra_physics_abi(void);
uint32_t zephyra_ui_abi(void);
uint32_t zephyra_render_abi(void);
uint32_t zephyra_editor_abi(void);
uint32_t zephyra_player_abi(void);
int zephyra_editor_run(int argc, char **argv);
int zephyra_player_run(void);
#ifdef __cplusplus
}
#endif
#endif
