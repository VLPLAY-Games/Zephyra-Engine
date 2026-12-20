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
static unsigned char pixels[640 * 240 * 4], saved[640 * 240 * 4];
static void draw(ZFont *font) {
    z_renderer_clear((ZColor){0, 0, 0, 0});
    z_renderer_begin(z_mat4_ortho(0, 640, 240, 0, -1, 1));
    z_font_draw(font, 10, 10, "Hello Привет", Z_COLOR_WHITE);
    z_font_draw(font, 10, 65, "世界你好", Z_COLOR_WHITE);
    z_font_draw(font, 10, 120, "مرحبا بالعالم 123", Z_COLOR_WHITE);
    z_renderer_end();
    glReadPixels(0, 0, 640, 240, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    CHECK(glGetError() == 0);
}
int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    ZWindow *window = z_window_create("Unicode UI regression", 640, 240);
    if (!window)
        return 77;
    CHECK(z_renderer_init());
    ZRenderTarget rt = {0};
    CHECK(z_rt_create(&rt, 640, 240));
    z_rt_bind(&rt, 640, 240);
    char path[1024], arabic[1024], cjk[1024];
    snprintf(path, sizeof path, "%s/examples/runtime_ui/Assets/Fonts/Roboto-Medium.ttf", argv[1]);
    snprintf(arabic, sizeof arabic, "%s/examples/runtime_ui/Assets/Fonts/NotoSansArabic-Regular.ttf", argv[1]);
    snprintf(cjk, sizeof cjk, "%s/examples/runtime_ui/Assets/Fonts/DroidSansFallbackFull.ttf", argv[1]);
    ZFont *font = z_font_get(path, 36);
    const char *fallbacks[] = {arabic, cjk};
    CHECK(z_font_fallbacks(font, fallbacks, 2));
    draw(font);
    for (int row = 0; row < 3; row++) {
        int ink = 0;
        int lo = row == 0 ? 180 : row == 1 ? 120 : 60;
        for (int y = lo; y < lo + 50; y++)
            for (int x = 0; x < 600; x++)
                ink += pixels[(y * 640 + x) * 4 + 3] > 16;
        CHECK(ink > 200);
    }
    memcpy(saved, pixels, sizeof pixels);
    /* Add glyphs to all three atlases between frames. Cached UVs must not move. */
    z_renderer_begin(z_mat4_ortho(0, 640, 240, 0, -1, 1));
    z_font_draw(font, 0, 0, "Extra Ж漢字 العربية", Z_COLOR_WHITE);
    z_renderer_end();
    draw(font);
    CHECK(!memcmp(pixels, saved, sizeof pixels));
    /* A glyph introduced after a previous batched label cannot corrupt that draw. */
    draw(font);
    ZRenderStats stats = z_renderer_stats();
    CHECK(stats.draw_calls >= 3);
    CHECK(z_font_cache_bytes() > 12000000);
    z_font_cache_clear();
    z_rt_destroy(&rt);
    z_renderer_shutdown();
    z_window_destroy(window);
    printf("Unicode GL: %d failures\n", failures);
    return failures ? 1 : 0;
}
