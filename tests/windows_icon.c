#include <windows.h>
#include <stdio.h>

/* Read resources as data. Do not run the inspected application. */
int main(int argc, char **argv) {
    if (argc != 2) return 2;
    HMODULE app = LoadLibraryExA(argv[1], NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!app) return 3;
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
