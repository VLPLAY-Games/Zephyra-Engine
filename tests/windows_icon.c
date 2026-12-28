#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Read resources as data. Do not run the inspected application. */
int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) return 2;
    HMODULE app = LoadLibraryExA(argv[1], NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!app) return 3;
    if (argc == 3 && !strcmp(argv[2], "--manifest")) {
        HRSRC resource = FindResourceA(app, MAKEINTRESOURCEA(1), RT_MANIFEST);
        if (!resource) return 7;
        DWORD size = SizeofResource(app, resource);
        const char *data = LockResource(LoadResource(app, resource));
        if (!data || !size) return 8;
        char *manifest = malloc((size_t)size + 1);
        if (!manifest) return 9;
        memcpy(manifest, data, size);
        manifest[size] = 0;
        int result = strstr(manifest, "<activeCodePage") && strstr(manifest, ">UTF-8</activeCodePage>") ? 0 : 10;
        free(manifest);
        FreeLibrary(app);
        return result;
    }
    HRSRC group = FindResourceA(app, MAKEINTRESOURCEA(101), RT_GROUP_ICON);
    if (!group || SizeofResource(app, group) < 6) return 4;
    const WORD *header = (const WORD *)LockResource(LoadResource(app, group));
    if (!header || header[1] != 1 || header[2] < 2) return 5;
    for (int size = 16; size <= 256; size *= 2) {
        HICON icon = (HICON)LoadImageA(app, MAKEINTRESOURCEA(101), IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
        if (!icon) return 6;
        DestroyIcon(icon);
    }
    printf("Verified %u icon entries in %s\n", (unsigned)header[2], argv[1]);
    FreeLibrary(app);
    return 0;
}
