/* Zephyra Engine - project settings (.zproject), shared by the editor and built games. */
#ifndef ZEPHYRA_PROJECT_H
#define ZEPHYRA_PROJECT_H

#include "zephyra/core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZProjectSettings {
    /* identity (written by the project hub) */
    char name[64];
    char template_id[16];
    char engine[16];
    /* general */
    char product[64];           /* window title and save folder name */
    char company[64];
    char version[16];
    char icon[256];             /* png, window / taskbar icon */
    char start_scene[256];
    /* display */
    int width, height;
    bool fullscreen, resizable, vsync;
    int fps_cap;                /* 0 = unlimited (vsync still applies) */
    /* physics */
    ZVec2 gravity;
    int physics_iterations;
    float physics_step;
    uint32_t package_seed; /* zero disables obfuscation */
    bool pack_assets;           /* builds: put Assets into data.zpak instead of a folder */
    /* localization */
    char localization[256];     /* .zloc string table, empty = none */
    char language[16];          /* initial language, empty = first in the table */
    /* saves */
    int default_slot;
    bool autosave_on_quit;
    bool encrypt_package;       /* ZPKE 1; key lives outside the shared project file */
    bool ship_package_key;      /* local/offline games; a client key is extractable */
} ZProjectSettings;

void z_project_settings_default(ZProjectSettings *s);
bool z_project_settings_load(ZProjectSettings *s, const char *path);
bool z_project_settings_save(const ZProjectSettings *s, const char *path);

#ifdef __cplusplus
}
#endif
#endif
