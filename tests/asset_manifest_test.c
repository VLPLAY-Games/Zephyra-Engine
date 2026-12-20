#include "zephyra/zephyra.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static int compiled_calls;
static void compiled_update(ZGraphCtx *ctx) {
    (void)ctx;
    compiled_calls++;
}
static const ZScriptVTable compiled = {.path = "Assets/script.zgraph", .on_update = compiled_update};
int main(void) {
    const char *manifest =
        "ZASSETS 1\nmodel 0123456789abcdef0123456789abcdef \"Assets/source.obj\" \"Assets/cooked.obj\" 1 12 "
        "\"Assets/lod.obj\"\ntexture abcdef0123456789abcdef0123456789 \"Assets/color.png\"\nscript "
        "11111111111111111111111111111111 \"Assets/script.zgraph\"\n";
    assert(z_write_file("manifest-test.txt", manifest, strlen(manifest)));
    assert(z_assets_load("manifest-test.txt"));
    char ref[39];
    assert(z_asset_reference("Assets/source.obj", "model", ref, sizeof ref));
    assert(!strcmp(ref, "asset:0123456789abcdef0123456789abcdef"));
    assert(!strcmp(z_asset_resolve(ref, "model"), "Assets/cooked.obj"));
    assert(!z_asset_resolve(ref, "texture"));
    assert(!z_asset_resolve("asset:missing", NULL));
    assert(!strcmp(z_asset_resolve("Assets/legacy.txt", NULL), "Assets/legacy.txt"));
    ZSceneOptimization o;
    assert(z_asset_lods(ref, &o));
    assert(z_scene_lod(&o, 15) == 0);
    assert(!strcmp(o.lod_mesh[0], "Assets/lod.obj"));
    const char *bad = "ZASSETS 1\nmodel 0123456789abcdef0123456789abcdef \"../escape.obj\"\n";
    assert(z_write_file("manifest-bad.txt", bad, strlen(bad)));
    assert(!z_assets_load("manifest-bad.txt"));
    assert(z_asset_resolve(ref, "model"));
    ZScene scene;
    z_scene_init(&scene, "Typed script");
    ZEntity e = z_entity_create(&scene, "Compiled", 0);
    ZEntityData *d = z_entity_get(&scene, e);
    d->mask |= Z_COMP_SCRIPT;
    snprintf(d->script.graph, sizeof d->script.graph, "asset:11111111111111111111111111111111");
    z_script_register(&compiled);
    ZInput input = {0};
    ZRuntime rt;
    z_runtime_init(&rt, &scene, &input);
    z_runtime_update(&rt, .016f);
    assert(compiled_calls == 1);
    z_runtime_free(&rt);
    z_scene_free(&scene);
    // Typed references work through archives without any on-disk cooked source.
    ZPakWriter *pak = z_pak_begin("manifest-test.zpak");
    assert(pak);
    assert(z_pak_add(pak, "Assets/cooked.obj", "hello", 5));
    assert(z_pak_end(pak));
    assert(z_pak_mount("manifest-test.zpak"));
    size_t n;
    char *text = z_read_file(ref, &n);
    assert(text && n == 5 && !strcmp(text, "hello"));
    z_free(text);
    assert(z_file_exists(ref));
    z_assets_clear();
    z_pak_unmount_all();
    remove("manifest-test.txt");
    remove("manifest-bad.txt");
    remove("manifest-test.zpak");
    puts("asset manifest OK");
    return 0;
}
