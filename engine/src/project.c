#include "zephyra/project.h"

#include <stdio.h>

void z_project_settings_default(ZProjectSettings *s) {
    memset(s, 0, sizeof *s);
    snprintf(s->template_id, sizeof s->template_id, "sandbox");
    snprintf(s->engine, sizeof s->engine, "%s", ZEPHYRA_VERSION_STRING);
    snprintf(s->version, sizeof s->version, "1.0.0");
    snprintf(s->start_scene, sizeof s->start_scene, "Assets/Scenes/Main.zscene");
    s->width = 1280; s->height = 720;
    s->resizable = s->vsync = true;
    s->gravity = (ZVec2){0, -9.81f};
    s->physics_iterations = 12;
    s->physics_step = 1.0f / 60.0f;
    s->default_slot = 1;
    s->autosave_on_quit = true;
}

static bool quoted(const char *line, char *out, size_t cap) {
    const char *a = strchr(line, '"'), *b = strrchr(line, '"');
    if (!a || b <= a) { if (cap) out[0] = 0; return false; }
    size_t n = (size_t)(b - a - 1);
    if (n >= cap) n = cap - 1;
    memcpy(out, a + 1, n);
    out[n] = 0;
    return true;
}

bool z_project_settings_load(ZProjectSettings *s, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text) return false;
    ZProjectSettings candidate;
    ZProjectSettings *destination = s;
    s = &candidate;
    z_project_settings_default(s);
    bool header = false;
    char *save = NULL;
    for (char *line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) { if (strcmp(line, "ZPROJECT 1") != 0) { z_free(text); return false; } header = true; continue; }
        int a, b, c;
        float f, g;
        if (!strncmp(line, "name ", 5)) quoted(line, s->name, sizeof s->name);
        else if (!strncmp(line, "template ", 9)) quoted(line, s->template_id, sizeof s->template_id);
        else if (!strncmp(line, "engine ", 7)) quoted(line, s->engine, sizeof s->engine);
        else if (!strncmp(line, "product ", 8)) quoted(line, s->product, sizeof s->product);
        else if (!strncmp(line, "company ", 8)) quoted(line, s->company, sizeof s->company);
        else if (!strncmp(line, "version ", 8)) quoted(line, s->version, sizeof s->version);
        else if (!strncmp(line, "icon ", 5)) quoted(line, s->icon, sizeof s->icon);
        else if (!strncmp(line, "package_seed ", 13)) {
            unsigned value;
            if (sscanf(line + 13, "%u", &value) == 1) s->package_seed = value;
        }
        else if (!strncmp(line, "encrypt_package ", 16) && sscanf(line+16,"%d",&c)==1) s->encrypt_package=c!=0;
        else if (!strncmp(line, "ship_package_key ", 17) && sscanf(line+17,"%d",&c)==1) s->ship_package_key=c!=0;
        else if (!strncmp(line, "pack ", 5) && sscanf(line + 5, "%d", &c) == 1) s->pack_assets = c != 0;
        else if (!strncmp(line, "localization ", 13)) quoted(line, s->localization, sizeof s->localization);
        else if (!strncmp(line, "language ", 9)) quoted(line, s->language, sizeof s->language);
        else if (!strncmp(line, "startscene ", 11)) quoted(line, s->start_scene, sizeof s->start_scene);
        else if (!strncmp(line, "window ", 7) && sscanf(line + 7, "%d %d", &a, &b) == 2) { s->width = a < 160 ? 160 : a; s->height = b < 120 ? 120 : b; }
        else if (!strncmp(line, "fullscreen ", 11) && sscanf(line + 11, "%d", &a) == 1) s->fullscreen = a != 0;
        else if (!strncmp(line, "resizable ", 10) && sscanf(line + 10, "%d", &a) == 1) s->resizable = a != 0;
        else if (!strncmp(line, "vsync ", 6) && sscanf(line + 6, "%d", &a) == 1) s->vsync = a != 0;
        else if (!strncmp(line, "fpscap ", 7) && sscanf(line + 7, "%d", &a) == 1) s->fps_cap = a < 0 ? 0 : a;
        else if (!strncmp(line, "gravity ", 8) && sscanf(line + 8, "%f %f", &f, &g) == 2) s->gravity = (ZVec2){f, g};
        else if (!strncmp(line, "physics ", 8) && sscanf(line + 8, "%d %f", &a, &f) == 2) { s->physics_iterations = a < 1 ? 1 : a; s->physics_step = f > 0.001f ? f : 1.0f / 60.0f; }
        else if (!strncmp(line, "saveslot ", 9) && sscanf(line + 9, "%d", &a) == 1) s->default_slot = a < 1 ? 1 : a;
        else if (!strncmp(line, "autosave ", 9) && sscanf(line + 9, "%d", &c) == 1) s->autosave_on_quit = c != 0;
    }
    z_free(text);
    if (!header) return false;
    *destination = candidate;
    s = destination;
    if (!s->product[0]) snprintf(s->product, sizeof s->product, "%s", s->name[0] ? s->name : "Zephyra Game");
    return true;
}

bool z_project_settings_save(const ZProjectSettings *s, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "ZPROJECT 1\nname \"%s\"\ntemplate \"%s\"\nengine \"%s\"\n", s->name, s->template_id, s->engine);
    fprintf(f, "product \"%s\"\ncompany \"%s\"\nversion \"%s\"\nicon \"%s\"\nstartscene \"%s\"\n", s->product, s->company, s->version, s->icon, s->start_scene);
    fprintf(f, "window %d %d\nfullscreen %d\nresizable %d\nvsync %d\nfpscap %d\n", s->width, s->height, s->fullscreen, s->resizable, s->vsync, s->fps_cap);
    if (s->package_seed) fprintf(f, "package_seed %u\n", (unsigned)s->package_seed);
    fprintf(f, "pack %d\n", s->pack_assets);
    if(s->encrypt_package)fprintf(f,"encrypt_package 1\nship_package_key %d\n",s->ship_package_key);
    if (s->localization[0]) fprintf(f, "localization \"%s\"\nlanguage \"%s\"\n", s->localization, s->language);
    fprintf(f, "gravity %g %g\nphysics %d %g\nsaveslot %d\nautosave %d\n", s->gravity.x, s->gravity.y, s->physics_iterations, s->physics_step, s->default_slot, s->autosave_on_quit);
    fclose(f);
    return true;
}
