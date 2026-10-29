/* Zephyra Engine - localization: string tables (.zloc) and a current language. */
#ifndef ZEPHYRA_LOCALIZATION_H
#define ZEPHYRA_LOCALIZATION_H

#include "zephyra/core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Table format:
 *   ZLOC 1
 *   languages en ru de
 *   "menu.start" "Start" "Старт" "Spiel starten"
 * Missing translations fall back to the first language, then to the key itself. */
bool z_loc_load(const char *path);                   /* replaces the current table; keeps the language if still present */
void z_loc_clear(void);
bool z_loc_set_language(const char *name);           /* false if the table does not know it */
const char *z_loc_language(void);
int  z_loc_language_count(void);
const char *z_loc_language_at(int index);
const char *z_loc_get(const char *key);              /* never NULL */
/* Text that starts with '#' is a key ("#menu.start"); anything else is returned unchanged. */
const char *z_loc_text(const char *text_or_key);

#ifdef __cplusplus
}
#endif
#endif
