#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
/* Thin launcher: no runtime imports, so damaged installations have a repair message. */
#include "zephyra/module_contract.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

static int diagnostic_cli;
static int failure(const char *module, const char *detail) {
    char message[2048];
    snprintf(message, sizeof message, "Cannot start Zephyra: %s. %s\nRepair this installation in Zephyra Hub.", module, detail);
    fprintf(stderr, "%s\n", message);
#ifdef _WIN32
    if (!diagnostic_cli) MessageBoxA(NULL, message, "Zephyra module diagnostic", MB_ICONERROR);
#endif
    return 2;
}
#ifdef _WIN32
static HMODULE application;
static FARPROC symbol(const char *name) {
    FARPROC result = GetProcAddress(application, name);
    const wchar_t *modules[] = {L"zephyra_core.dll", L"zephyra_render.dll", L"zephyra_physics.dll", L"zephyra_audio.dll", L"zephyra_ui.dll"};
    for (unsigned i = 0; !result && i < 5; ++i) {
        HMODULE module = GetModuleHandleW(modules[i]);
        if (module) result = GetProcAddress(module, name);
    }
    return result;
}
#else
static void *application;
static void *symbol(const char *name) { return dlsym(application, name); }
#endif

int main(int argc, char **argv) {
    diagnostic_cli = argc == 2 && !strcmp(argv[1], "--verify-modules");
    const char *names[] = {"core", "render", "physics", "audio", "ui",
#ifdef Z_EDITOR_LAUNCHER
        "editor"
#else
        "player"
#endif
    };
#ifdef _WIN32
    wchar_t directory[32768];
    DWORD length = GetModuleFileNameW(NULL, directory, 32768);
    if (!length || length >= 32768) return failure("launcher", "Executable path is too long");
    wchar_t *tail = wcsrchr(directory, L'\\');
    if (!tail) return failure("launcher", "Invalid executable path");
    *++tail = 0;
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    AddDllDirectory(directory);
    wchar_t path[32768];
    for (unsigned i = 0; i < 6; ++i) {
        if (swprintf(path, 32768, L"%lszephyra_%hs.dll", directory, names[i]) < 0) return failure(names[i], "Path too long");
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return failure(names[i], "Module file is missing");
    }
    application = LoadLibraryExW(path, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!application) { char reason[128]; snprintf(reason, sizeof reason, "Windows loader error %lu", (unsigned long)GetLastError()); return failure(names[5], reason); }
#else
    char path[4096];
    ssize_t length = readlink("/proc/self/exe", path, sizeof path - 1);
    if (length <= 0 || (size_t)length >= sizeof path - 1) return failure("launcher", "Cannot resolve executable path");
    path[length] = 0;
    char *tail = strrchr(path, '/');
    if (!tail) return failure("launcher", "Invalid executable path");
    size_t prefix = (size_t)(tail + 1 - path);
    for (unsigned i = 0; i < 6; ++i) {
        snprintf(path + prefix, sizeof path - prefix, "libzephyra_%s.so", names[i]);
        if (access(path, R_OK)) return failure(names[i], "Module file is missing or unreadable");
    }
    application = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
    if (!application) return failure(names[5], dlerror());
#endif
    for (unsigned i = 0; i < 6; ++i) {
        char name[80]; snprintf(name, sizeof name, "zephyra_%s_abi", names[i]);
        uint32_t (*abi)(void) = (uint32_t (*)(void))symbol(name);
        if (!abi || abi() != ZEPHYRA_MODULE_ABI) return failure(names[i], "Incompatible or absent ABI entry point");
        snprintf(name, sizeof name, "zephyra_%s_query_v1", names[i]);
        const ZModuleContractV1 *(*query)(void) = (const ZModuleContractV1 *(*)(void))symbol(name);
        const ZModuleContractV1 expected = z_module_contract_v1();
        const ZModuleContractV1 *actual = query ? query() : NULL;
        if (actual && actual->size == sizeof expected && (actual->build_flags != expected.build_flags || actual->toolchain != expected.toolchain))
            return failure(names[i], "Incompatible compiler or Debug/Release module configuration");
        if (!actual || actual->size != sizeof expected || memcmp(actual, &expected, sizeof expected))
            return failure(names[i], "Incompatible public structure layout or missing versioned contract");
    }
    if (argc == 2 && !strcmp(argv[1], "--verify-modules")) return 0;
#ifdef Z_EDITOR_LAUNCHER
    int (*run)(int, char **) = (int (*)(int, char **))symbol("zephyra_editor_run");
    if (!run) return failure("editor", "Missing application entry point");
    return run(argc, argv);
#else
    int (*run)(void) = (int (*)(void))symbol("zephyra_player_run");
    if (!run) return failure("player", "Missing application entry point");
    return run();
#endif
}
