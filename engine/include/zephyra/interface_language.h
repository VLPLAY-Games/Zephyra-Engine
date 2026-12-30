#ifndef ZEPHYRA_INTERFACE_LANGUAGE_H
#define ZEPHYRA_INTERFACE_LANGUAGE_H
#include "zephyra/core.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Editor/Hub interface only, independent of game localization and asset names.
 * Stable key takes precedence; legacy English lookup is available for callers
 * being migrated. Invalid language/missing key fall back to supplied English. */
const char *z_interface_text(int language,const char *stable_key,const char *english);
int z_interface_entry_count(void);
const char *z_interface_entry(int index,int column); /* 0 key; 1 en; 2 ru; 3 ja */
#ifdef __cplusplus
}
#endif
#endif
