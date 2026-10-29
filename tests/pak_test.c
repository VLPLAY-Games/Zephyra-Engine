/* Asset archives: write, mount, read through z_read_file, precedence over the disk. */
#include <stdio.h>
#include "zephyra/core.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

int main(void) {
    unsigned char blob[70000];
    for (size_t i = 0; i < sizeof blob; i++) blob[i] = (unsigned char)(i * 31 + 7);
    ZPakWriter *w = z_pak_begin("test.zpak");
    CHECK(w != NULL, "begin");
    CHECK(z_pak_add(w, "Assets/Scenes/Main.zscene", "ZSCENE 1\n", 9), "add text");
    CHECK(z_pak_add(w, "./Assets\\Sprites\\big.bin", blob, sizeof blob), "add binary with odd separators");
    CHECK(z_pak_add(w, "Assets/empty.txt", "", 0), "add empty file");
    CHECK(z_pak_end(w), "end");

    CHECK(!z_file_exists("Assets/Scenes/Main.zscene"), "nothing mounted yet");
    CHECK(z_pak_mount("test.zpak") && z_pak_mounted_count() == 1, "mount");
    CHECK(!z_pak_mount("does_not_exist.zpak"), "missing pak refused");
    CHECK(z_file_exists("Assets/Scenes/Main.zscene") && z_file_exists("./Assets/Scenes/Main.zscene") && !z_file_exists("Assets/nope.png"), "exists");
    size_t n = 0;
    char *t = z_read_file("Assets/Scenes/Main.zscene", &n);
    CHECK(t && n == 9 && !strcmp(t, "ZSCENE 1\n"), "text content");
    z_free(t);
    unsigned char *b = (unsigned char *)z_read_file("Assets/Sprites/big.bin", &n);
    CHECK(b && n == sizeof blob && !memcmp(b, blob, n), "binary content, %zu bytes", n);
    z_free(b);
    t = z_read_file("Assets/empty.txt", &n);
    CHECK(t && n == 0, "empty file");
    z_free(t);
    CHECK(z_read_file("Assets/nope.png", NULL) == NULL, "missing entry");

    z_write_file("on_disk.txt", "disk", 4);
    t = z_read_file("on_disk.txt", &n);
    CHECK(t && n == 4, "files outside the archive still come from the disk");
    z_free(t);
    z_pak_unmount_all();
    CHECK(z_pak_mounted_count() == 0 && !z_file_exists("Assets/Scenes/Main.zscene"), "unmount");

    FILE *f = fopen("bad.zpak", "wb"); fputs("not a pak at all, definitely", f); fclose(f);
    CHECK(!z_pak_mount("bad.zpak"), "garbage refused");
    remove("bad.zpak"); remove("test.zpak"); remove("on_disk.txt");
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("pak tests passed\n");
    return 0;
}
