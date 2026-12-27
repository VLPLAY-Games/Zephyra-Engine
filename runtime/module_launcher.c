#include "zephyra/modules.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
static int mismatch(const char *module) {
    char msg[256];
    snprintf(msg, sizeof msg, "Incompatible Zephyra module: %s. Repair this installation in Hub.", module);
    fprintf(stderr, "%s\n", msg);
#ifdef _WIN32
    MessageBoxA(NULL, msg, "Zephyra", MB_ICONERROR);
#endif
    return 2;
}
#define CHECK(name) if (zephyra_##name##_abi() != ZEPHYRA_MODULE_ABI) return mismatch(#name)
int main(int argc, char **argv) {
    CHECK(core);
    CHECK(audio);
    CHECK(physics);
    CHECK(ui);
    CHECK(render);
#ifdef Z_EDITOR_LAUNCHER
    CHECK(editor);
#else
    CHECK(player);
#endif
    if (argc == 2 && !strcmp(argv[1], "--verify-modules")) return 0;
#ifdef Z_EDITOR_LAUNCHER
    return zephyra_editor_run(argc, argv);
#else
    return zephyra_player_run();
#endif
}
