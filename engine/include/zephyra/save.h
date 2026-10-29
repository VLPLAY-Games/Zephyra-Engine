/* Zephyra Engine - persistent game data: key/value store with numbered save slots. */
#ifndef ZEPHYRA_SAVE_H
#define ZEPHYRA_SAVE_H

#include "zephyra/core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Directory for this game's per-user data (created on demand), e.g. ~/.local/share/<game> or %APPDATA%\<game>. */
bool z_user_data_dir(const char *game_name, char *out, size_t cap);

/* Points the store at a directory and loads the given slot (1-based). Missing slot files start empty. */
void z_save_init(const char *directory, int slot);
void z_save_shutdown(void);
bool z_save_select_slot(int slot);        /* flushes nothing; loads that slot's file (empty if none) */
int  z_save_current_slot(void);
bool z_save_flush(void);                  /* writes the current slot to disk */
bool z_save_slot_exists(int slot);
bool z_save_delete_slot(int slot);        /* removes the file and clears the in-memory data if it is the current slot */
void z_save_clear(void);                  /* forgets every value of the current slot (not written until flush) */
bool z_save_dirty(void);

void  z_save_set_float(const char *key, float value);
float z_save_get_float(const char *key, float fallback);
void  z_save_set_string(const char *key, const char *value);
const char *z_save_get_string(const char *key, const char *fallback);
bool  z_save_has(const char *key);
void  z_save_remove(const char *key);

/* Iteration (editor / debugging). */
int  z_save_count(void);
const char *z_save_key_at(int index);
bool z_save_is_string_at(int index);
float z_save_float_at(int index);
const char *z_save_string_at(int index);

#ifdef __cplusplus
}
#endif
#endif
