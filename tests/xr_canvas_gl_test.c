#include "zephyra/xr_rig.h"
#include "zephyra/renderer.h"
#include "zephyra/gl.h"
#include <stdio.h>
#define REQUIRE(c)                                                                                                     \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c);                                                            \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)
int main(void) {
    ZWindow *window = z_window_create("XR world Canvas test", 128, 128);
    REQUIRE(window);
    REQUIRE(z_renderer_init());
    char error[512];
    ZXrCanvasRenderer *renderer = z_xr_canvas_create(error, sizeof error);
    if (!renderer)
        fprintf(stderr, "%s\n", error);
    REQUIRE(renderer);
    ZScene scene;
    z_scene_init(&scene, "XR world UI");
    ZEntity panel = z_entity_create(&scene, "red", Z_NULL_ENTITY);
    ZEntityData *d = z_entity_get(&scene, panel);
    z_entity_add_ui(d, Z_UI_PANEL);
    d->ui.anchor = Z_ANCHOR_TOP_LEFT;
    d->ui.pivot = z_v2(0, 0);
    d->ui.size = z_v2(128, 128);
    d->ui.color = (ZColor){1, 0, 0, 1};
    ZXrCanvas canvas = {z_v3(-.64f, .64f, -2), z_v3(1, 0, 0), z_v3(0, -1, 0), .01f, 128, 128};
    ZRenderTarget output = {0};
    REQUIRE(z_rt_create(&output, 128, 128));
    z_rt_set_depth(&output, true);
    z_rt_bind(&output, 0, 0);
    glViewport(3, 4, 120, 119);
    glEnable(GL_CULL_FACE);
    glEnable(GL_SCISSOR_TEST);
    glScissor(1, 2, 100, 99);
    REQUIRE(z_xr_canvas_update(renderer, &canvas, &scene));
    GLint viewport[4], framebuffer;
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
    REQUIRE(viewport[0] == 3 && viewport[1] == 4 && viewport[2] == 120 && viewport[3] == 119 &&
            framebuffer == (GLint)output.fbo);
    REQUIRE(glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_CULL_FACE));
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, 128, 128);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    ZMat4 projection = z_mat4_perspective(60 * Z_DEG2RAD, 1, .1f, 10);
    REQUIRE(z_xr_canvas_draw(renderer, &canvas, projection));
    unsigned char pixel[4];
    glReadPixels(64, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    REQUIRE(pixel[0] > 240 && pixel[1] < 5 && pixel[2] < 5);
    /* A depth occluder must hide UI; drawing UI must not write depth itself. */
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    float depth[] = {0, 0, 0, 0};
    glClearBufferfv(0x1801, 0, depth);
    REQUIRE(z_xr_canvas_draw(renderer, &canvas, projection));
    glReadPixels(64, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    REQUIRE(pixel[0] < 5 && pixel[2] > 240);
    canvas.width = 5000;
    REQUIRE(!z_xr_canvas_update(renderer, &canvas, &scene));
    REQUIRE(glGetError() == 0);
    z_xr_canvas_destroy(renderer);
    z_rt_destroy(&output);
    z_scene_free(&scene);
    z_renderer_shutdown();
    z_window_destroy(window);
    puts("XR world Canvas rendering/depth/state checks passed");
    return 0;
}
