#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void image(const char *path, unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    FILE *f = fopen(path, "wb");
    assert(f);
    unsigned char h[18] = {0};
    h[2] = 2;
    h[12] = 2;
    h[14] = 2;
    h[16] = 32;
    h[17] = 40;
    assert(fwrite(h, 1, 18, f) == 18);
    unsigned char p[4] = {b, g, r, a};
    for (int i = 0; i < 4; i++)
        assert(fwrite(p, 1, 4, f) == 4);
    fclose(f);
}
static void sample(const ZTerrain3D *t, unsigned char *p) {
    const ZTexture *texture = z_terrain_color_texture(t);
    assert(texture && texture->id);
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture->id, 0);
    assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glReadPixels(256, 256, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    assert(glGetError() == 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
}
int main(void) {
    ZWindow *w = z_window_create("Level authoring GL", 128, 128);
    if (!w)
        return 77;
    assert(z_renderer_init());
    image("level_red.tga", 255, 0, 0, 255);
    image("level_green.tga", 0, 255, 0, 255);
    image("level_red_weights.tga", 255, 0, 0, 0);
    image("level_green_weights.tga", 0, 255, 0, 0);
    ZEntityData data = {0};
    z_entity_add_terrain(&data);
    ZTerrain3D *t = &data.terrain;
    t->res = 17;
    strcpy(t->layer_textures[0], "level_red.tga");
    strcpy(t->layer_textures[1], "level_green.tga");
    strcpy(t->layer_weights, "level_red_weights.tga");
    t->layer_tiling[0] = 4;
    unsigned char p[4];
    sample(t, p);
    assert(p[0] > 220 && p[1] < 25 && p[2] < 25);
    strcpy(t->layer_weights, "level_green_weights.tga");
    sample(t, p);
    assert(p[1] > 220 && p[0] < 25 && p[2] < 25);
    strcpy(t->layer_weights, "level_red_weights.tga");
    sample(t, p);
    assert(p[0] > 220 && p[1] < 25); // undo restores the baked appearance
    const ZMesh *mesh = z_terrain_mesh(t);
    assert(mesh && mesh->vertex_count == 17 * 17);
    ZScene scene;
    z_scene_init(&scene, "Instanced scatter");
    for (int i = 0; i < 16; i++) {
        ZEntity e = z_entity_create(&scene, "Foliage", 0);
        ZEntityData *d = z_entity_get(&scene, e);
        z_entity_add_mesh(d, "primitive:cone");
        d->mesh.cast_shadow = false;
        d->transform.position = (ZVec2){(i % 4 - 1.5f) * .8f, 0};
        d->transform.z = (i / 4 - 1.5f) * .8f;
    }
    ZRenderTarget target = {0};
    z_rt_set_depth(&target, true);
    assert(z_rt_create(&target, 128, 128));
    z_rt_bind(&target, 128, 128);
    ZRenderView3D view = {0};
    view.eye = z_v3(0, 4, 7);
    view.view = z_mat4_look_at(view.eye, z_v3(0, 0, 0), z_v3(0, 1, 0));
    view.proj = z_mat4_perspective(60 * Z_DEG2RAD, 1, .1f, 100);
    view.clear = (ZColor){0, 0, 0, 1};
    z_render3d_scene(&scene, &view, 128, 128);
    z_render3d_scene(&scene, &view, 128, 128);
    assert(z_render3d_stats().instance_draw_calls > 0);
    assert(z_render3d_stats().instances >= 16);
    z_rt_bind(NULL, 128, 128);
    z_rt_destroy(&target);
    z_scene_free(&scene);
    z_render3d_shutdown();
    z_mesh_cache_clear();
    z_terrain_cache_clear();
    z_renderer_shutdown();
    z_window_destroy(w);
    puts("Level terrain layers: real OpenGL pixel checks passed");
    return 0;
}
