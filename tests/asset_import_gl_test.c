#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <stdio.h>
static int failures;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)
int main(void) {
    CHECK(z_assets_load("Assets/.zassets"));
    ZWindow *window = z_window_create("Cooked assets regression", 128, 128);
    if (!window)
        return 77;
    CHECK(z_renderer_init());
    char ref[39];
    CHECK(z_asset_reference("Assets/normal.png", "texture", ref, sizeof ref));
    const ZTexture *texture = z_texture_cache_get(ref);
    CHECK(texture && texture->width == 32 && texture->height == 16);
    if (texture) {
        ZRenderTarget mip_target = {0};
        CHECK(z_rt_create(&mip_target, 16, 8));
        z_rt_bind(&mip_target, 16, 8);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture->id, 1);
        CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
        unsigned char mip[16 * 8 * 4];
        glReadPixels(0, 0, 16, 8, GL_RGBA, GL_UNSIGNED_BYTE, mip);
        for (int i = 0; i < 16 * 8; i++) {
            float x = mip[i * 4] / 127.5f - 1, y = mip[i * 4 + 1] / 127.5f - 1, z = mip[i * 4 + 2] / 127.5f - 1;
            CHECK(x * x + y * y + z * z > .96f);
            CHECK(x > .65f && z > .65f);
        }
        z_rt_bind(NULL, 128, 128);
        z_rt_destroy(&mip_target);
    }
    ZRenderTarget target = {0};
    CHECK(z_rt_create(&target, 128, 128));
    z_rt_set_depth(&target, true);
    z_rt_bind(&target, 128, 128);
    ZScene scene;
    z_scene_init(&scene, "Imported static LOD");
    scene.lighting3d.ssao = false;
    ZEntity e = z_entity_create(&scene, "Static glTF", 0);
    ZEntityData *d = z_entity_get(&scene, e);
    z_entity_add_mesh(d, "Assets/static.gltf");
    ZRenderPipeline pipeline;
    z_render_pipeline_init(&pipeline);
    pipeline.settings.shadows = false;
    ZRenderView3D view = {0};
    view.eye = z_v3(8, 10, 40);
    view.view = z_mat4_look_at(view.eye, z_v3(8, 0, 8), z_v3(0, 1, 0));
    view.proj = z_mat4_perspective(60 * Z_DEG2RAD, 1, .1f, 100);
    view.default_light = true;
    view.clear = (ZColor){0, 0, 0, 1};
    view.pipeline = &pipeline;
    z_render3d_scene(&scene, &view, 128, 128);
    CHECK(z_render3d_stats().lod_items == 1);
    CHECK(z_render3d_stats().mesh_draw_calls > 0);
    CHECK(glGetError() == 0);
    // Explicit component distances override generated import defaults.
    snprintf(d->mesh.optimization.lod_mesh[0], 256, "Assets/static.gltf.lod1.glb");
    d->mesh.optimization.lod_distance[0] = 100;
    z_render3d_scene(&scene, &view, 128, 128);
    CHECK(z_render3d_stats().lod_items == 0);
    z_scene_free(&scene);
    z_render3d_shutdown();
    z_model_cache_clear();
    z_mesh_cache_clear();
    z_texture_cache_clear();
    z_rt_destroy(&target);
    z_renderer_shutdown();
    z_window_destroy(window);
    z_assets_clear();
    return failures ? 1 : 0;
}
