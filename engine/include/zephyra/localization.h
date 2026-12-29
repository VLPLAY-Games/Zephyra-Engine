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
bool z_loc_load(const char *path); /* replaces the current table; preserves the language if present */
bool z_loc_validate(const char *path); /* parse without changing active table/language/revision */
void z_loc_clear(void);
bool z_loc_set_language(const char *name);           /* false if the table does not know it */
const char *z_loc_language(void);
int  z_loc_language_count(void);
const char *z_loc_language_at(int index);
const char *z_loc_get(const char *key);              /* never NULL */
/* Text that starts with '#' is a key ("#menu.start"); anything else is returned unchanged. */
const char *z_loc_text(const char *text_or_key);
/* Changes on successful load/clear/language changes, for UI invalidation. */
uint64_t z_loc_revision(void);
/* Plural keys: key.zero/one/two/few/many/other. n is an integer count.
 * CLDR integer rules: en/de/es/it, fr/pt, ru/uk/be, pl, cs/sk, ar, zh/ja/ko.
 * Unknown languages use one/other. Missing plural falls back to key.other, then key. */
const char *z_loc_plural(const char *key, int64_t n);
typedef struct ZLocArg { const char *name, *value; } ZLocArg;
/* Named {argument} substitution, {{ and }} escape braces. Always NUL terminates
 * when capacity > 0. False for missing arguments or insufficient capacity. */
bool z_loc_format(char *out, size_t capacity, const char *key, int64_t n,
                  const ZLocArg *args, int count);

#ifdef __cplusplus
}
#endif
#endif
