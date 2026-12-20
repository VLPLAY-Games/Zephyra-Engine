#include "zephyra/ui_runtime.h"
#include "zephyra/text.h"
#include "zephyra/localization.h"
#include "zephyra/script.h"
#include "../engine/src/platform_internal.h"
#include <stdio.h>
#include <limits.h>
#ifdef Z_UI_WRAP_ALLOC
static bool watch_alloc;
static unsigned allocations;
void *__real_z_alloc(size_t bytes);
void *__real_z_realloc(void *ptr, size_t bytes);
void *__wrap_z_alloc(size_t bytes) {
    if (watch_alloc)
        allocations++;
    return __real_z_alloc(bytes);
}
void *__wrap_z_realloc(void *ptr, size_t bytes) {
    if (watch_alloc)
        allocations++;
    return __real_z_realloc(ptr, bytes);
}
#endif
static int failures;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)
static bool near(float a, float b) { return fabsf(a - b) < .05f; }
static ZEntity node(ZScene *s, const char *name, ZEntity parent, ZUIType type) {
    ZEntity e = z_entity_create(s, name, parent);
    z_entity_add_ui(z_entity_get(s, e), type);
    ZUI *u = &z_entity_get(s, e)->ui;
    u->pivot = z_v2(0, 0);
    u->anchor = Z_ANCHOR_TOP_LEFT;
    return e;
}
int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    char roboto[1024], arabic[1024], cjk[1024];
    snprintf(roboto, sizeof roboto, "%s/examples/runtime_ui/Assets/Fonts/Roboto-Medium.ttf", argv[1]);
    snprintf(arabic, sizeof arabic, "%s/examples/runtime_ui/Assets/Fonts/NotoSansArabic-Regular.ttf", argv[1]);
    snprintf(cjk, sizeof cjk, "%s/examples/runtime_ui/Assets/Fonts/DroidSansFallbackFull.ttf", argv[1]);
    ZFont *font = z_font_get(roboto, 24);
    CHECK(font);
    const char *fallbacks[] = {arabic, cjk};
    CHECK(z_font_fallbacks(font, fallbacks, 2));
    CHECK(z_font_text_width(font, "") == 0 && z_text_grapheme("", 0, 1) == 0);
    ZTextLayout *l = z_text_layout(font, "Hello Привет 世界 مرحبا 123", 0);
    CHECK(l && z_text_size(l).x > 200);
    bool saw_ar = false, saw_cjk = false, saw_rtl = false;
    for (int i = 0; i < z_text_glyph_count(l); i++) {
        const ZTextGlyph *g = &z_text_glyphs(l)[i];
        CHECK(g->glyph != 0);
        saw_ar |= g->font == 1;
        saw_cjk |= g->font == 2;
        saw_rtl |= g->rtl;
    }
    CHECK(saw_ar && saw_cjk && saw_rtl);
    z_text_free(l);
    l = z_text_layout(font, "مرحبا", 0);
    CHECK(z_text_glyph_count(l) > 2);
    CHECK(z_text_glyphs(l)[0].cluster > z_text_glyphs(l)[z_text_glyph_count(l) - 1].cluster);
    z_text_free(l);
    l = z_text_layout(font,
                      "a\xcc\x81"
                      "b",
                      0);
    CHECK(z_text_cluster(l, 0, 1) == 3);
    CHECK(z_text_cluster(l, 3, -1) == 0);
    CHECK(z_text_grapheme("a\xcc\x81"
                          "b",
                          3, -1) == 0);
    CHECK(z_text_cluster(l, 4, -1) == 3);
    z_text_free(l);
    l = z_text_layout(font, "世界世界世界", 35);
    CHECK(z_text_size(l).y > z_font_line_height(font) * 2);
    z_text_free(l);
    l = z_text_layout(font, "Hello world", 0);
    int hit = z_text_hit(l, z_text_caret(l, 6));
    CHECK(hit == 6);
    z_text_free(l);
    l = z_text_layout(font, "\xf0\x80\x80\x80", 0);
    CHECK(l);
    z_text_free(l); /* malformed UTF-8 cannot overread */
    l = z_text_layout(font, "Hello\nمرحبا\n世界\n", 0);
    CHECK(near(z_text_size(l).y, z_font_line_height(font) * 4));
    CHECK(near(z_text_caret(l, (int)strlen("Hello\nمرحبا\n世界\n")).y, z_font_line_height(font) * 3));
    z_text_free(l);
    for (unsigned lead = 128; lead < 256; lead++) {
        char invalid[] = {(char)lead, 0};
        l = z_text_layout(font, invalid, 0);
        CHECK(l);
        z_text_free(l);
        CHECK(z_text_grapheme(invalid, 1, -1) == 0);
    }
    unsigned random = 42;
    for (int sample = 0; sample < 256; sample++) {
        char data[33];
        for (int i = 0; i < 32; i++) {
            random = random * 1664525u + 1013904223u;
            data[i] = (char)(1 + random % 255);
        }
        data[32] = 0;
        l = z_text_layout(font, data, 24);
        CHECK(l);
        z_text_free(l);
    }
    CHECK(!z_text_layout(font, "test", NAN));
    ZScene s;
    z_scene_init(&s, "UI");
    ZEntity root = node(&s, "root", 0, Z_UI_PANEL), a = node(&s, "a", root, Z_UI_BUTTON),
            b = node(&s, "b", root, Z_UI_BUTTON);
    ZUI *p = &z_entity_get(&s, root)->ui, *x = &z_entity_get(&s, a)->ui, *y = &z_entity_get(&s, b)->ui;
    p->size = z_v2(500, 180);
    p->layout = Z_LAYOUT_FLEX_ROW;
    p->padding = z_v2(10, 10);
    p->spacing = 10;
    p->cross_align = 3;
    x->size = y->size = z_v2(100, 30);
    x->flex_grow = 1;
    y->flex_grow = 2;
    x->max_size.x = 150;
    z_ui_layout_prepare(&s, 800, 600);
    ZRect ra = z_ui_rect(&s, a, 800, 600), rb = z_ui_rect(&s, b, 800, 600);
    CHECK(near(ra.w, 150) && near(rb.w, 320) && near(rb.x, 170) && near(ra.h, 160));
    size_t eval = z_ui_layout_evaluations();
    z_ui_layout_prepare(&s, 800, 600);
    z_ui_rect(&s, a, 800, 600);
    CHECK(eval == z_ui_layout_evaluations());
    x->hovered = true;
    z_ui_layout_prepare(&s, 800, 600);
    z_ui_rect(&s, a, 800, 600);
    CHECK(eval == z_ui_layout_evaluations());
    p->size.x = 250;
    x->flex_grow = y->flex_grow = 0;
    x->size.x = y->size.x = 200;
    x->flex_shrink = y->flex_shrink = 1;
    x->min_size.x = 150;
    z_ui_layout_prepare(&s, 800, 600);
    ra = z_ui_rect(&s, a, 800, 600);
    rb = z_ui_rect(&s, b, 800, 600);
    CHECK(near(ra.w, 150) && near(rb.w, 70));
    p->flex_wrap = true;
    x->size.x = y->size.x = 120;
    x->min_size.x = 0;
    z_ui_layout_prepare(&s, 800, 600);
    ra = z_ui_rect(&s, a, 800, 600);
    rb = z_ui_rect(&s, b, 800, 600);
    CHECK(rb.y > ra.y);
    z_ui_set_scale(2);
    z_ui_layout_prepare(&s, 800, 600);
    ra = z_ui_rect(&s, a, 800, 600);
    CHECK(near(ra.x, 20) && near(ra.w, 240));
    CHECK(z_ui_pick(&s, 800, 600, z_v2(25, 25)) == a);
    z_ui_set_scale(1);
    ZUIRuntime *u = z_ui_runtime_create(&s);
    ZUIProperty text = z_ui_property_create(u, (ZUIValue){.type = Z_UI_STRING, .string = "Hello"});
    CHECK(text && z_ui_bind(u, a, Z_UI_BIND_TEXT, text, true));
    CHECK(!z_ui_bind(u, a, Z_UI_BIND_VALUE, text, false));
    z_ui_runtime_update(u, .016f, 800, 600);
    CHECK(!strcmp(x->text, "Hello"));
    strcpy(x->text, "Edited");
    z_ui_runtime_feedback(u);
    ZUIValue out;
    CHECK(z_ui_property_get(u, text, &out) && !strcmp(out.string, "Edited"));
    ZTextLayout *warm = z_text_layout(font, "Retained UI", 0);
    z_text_free(warm);
    z_ui_runtime_update(u, .016f, 800, 600);
    z_ui_rect(&s, a, 800, 600);
    double before = z_time_now();
#ifdef Z_UI_WRAP_ALLOC
    watch_alloc = true;
#endif
    for (int repeat = 0; repeat < 2000; repeat++) {
        z_ui_runtime_update(u, .016f, 800, 600);
        z_ui_rect(&s, a, 800, 600);
        warm = z_text_layout(font, "Retained UI", 0);
        z_text_free(warm);
    }
#ifdef Z_UI_WRAP_ALLOC
    watch_alloc = false;
    CHECK(allocations == 0);
#endif
    printf("Warm retained layout/bindings/text: %.6f ms/update (2000 iterations)\n",
           (z_time_now() - before) * 1000 / 2000);
    z_ui_property_destroy(u, text);
    CHECK(!z_ui_property_get(u, text, &out));
    ZUIProperty newer = z_ui_property_create(u, (ZUIValue){.type = Z_UI_BOOLEAN, .boolean = true});
    CHECK(newer != text);
    CHECK(!z_ui_property_set(u, text, (ZUIValue){.type = Z_UI_BOOLEAN}));
    ZUIStyle base = {.name = "base",
                     .mask = Z_UI_STYLE_COLOR,
                     .normal = {.2f, .3f, .4f, 1},
                     .hover = {.4f, .5f, .6f, 1},
                     .pressed = {1, 0, 0, 1},
                     .disabled = {.1f, .1f, .1f, 1},
                     .transition = .1f};
    CHECK(z_ui_style_set(u, &base));
    ZUIStyle derived = {.name = "child", .parent = "base", .mask = Z_UI_STYLE_FILL, .fill = {1, 0, 1, 1}};
    CHECK(z_ui_style_set(u, &derived));
    strcpy(base.parent, "child");
    CHECK(!z_ui_style_set(u, &base));
    strcpy(x->style_name, "child");
    x->hovered = false;
    z_ui_runtime_update(u, 1, 800, 600);
    CHECK(near(x->color.r, .2f) && near(x->fill_color.r, 1));
    x->style_overrides = Z_UI_STYLE_COLOR;
    x->color.r = .7f;
    z_ui_runtime_update(u, 1, 800, 600);
    CHECK(near(x->color.r, .7f));
    CHECK(z_ui_focus_set(u, a));
    CHECK(z_ui_navigate(u, (ZUINavigation){.next = true}, 800, 600) == 0 && z_ui_focus(u) == b);
    CHECK(z_ui_navigate(u, (ZUINavigation){.submit = true}, 800, 600) == b);
    CHECK(z_ui_animate(u, a, Z_UI_BIND_VALUE, 1, 1, 1));
    z_ui_runtime_update(u, .5f, 800, 600);
    CHECK(near(x->value, .5f));
    CHECK(z_ui_animate(u, a, Z_UI_BIND_VALUE, 0, 1, 0));
    z_ui_runtime_update(u, 1, 800, 600);
    CHECK(near(x->value, 0));
    CHECK(z_scene_save(&s, "ui_runtime.zscene"));
    ZScene loaded;
    z_scene_init(&loaded, "loaded");
    CHECK(z_scene_load(&loaded, "ui_runtime.zscene"));
    const ZUI *saved = &z_entity_get_const(&loaded, z_scene_find_name(&loaded, "a"))->ui;
    CHECK(saved->flex_shrink == 1 && !strcmp(saved->style_name, "child") && saved->style_overrides == Z_UI_STYLE_COLOR);
    z_scene_free(&loaded);
    remove("ui_runtime.zscene");
    ZEntity input = node(&s, "input", 0, Z_UI_INPUT);
    ZUI *t = &z_entity_get(&s, input)->ui;
    CHECK(strlen(roboto) < sizeof t->font);
    if (strlen(roboto) < sizeof t->font)
        memcpy(t->font, roboto, strlen(roboto) + 1);
    t->focused = true;
    strcpy(t->text, "a\xcc\x81"
                    "b");
    t->caret = 3;
    ZInput in = {0};
    in.key_typed[Z_KEY_BACKSPACE] = true;
    z_ui_text_input(&s, 800, 600, z_v2(0, 0), false, &in);
    CHECK(!strcmp(t->text, "b") && t->caret == 0);
    memset(&in, 0, sizeof in);
    in.chars[0] = 0x4e16;
    in.char_count = 1;
    z_ui_text_input(&s, 800, 600, z_v2(0, 0), false, &in);
    CHECK(!strcmp(t->text, "世b"));
    memset(&in, 0, sizeof in);
    in.composing = true;
    strcpy(in.composition, "界");
    in.key_typed[Z_KEY_BACKSPACE] = true;
    z_ui_text_input(&s, 800, 600, z_v2(0, 0), false, &in);
    CHECK(!strcmp(t->text, "世b") && !strcmp(t->preedit, "界"));
    z_input_new_frame(&in);
    z_input_apply(&in, &(ZEvent){.type = Z_EVENT_COMPOSITION, .down = false});
    z_input_apply(&in, &(ZEvent){.type = Z_EVENT_CHAR, .codepoint = 0x754c});
    z_input_apply(&in, &(ZEvent){.type = Z_EVENT_KEY, .key = Z_KEY_ENTER, .down = true});
    CHECK(z_ui_focus_set(u, input));
    z_ui_navigate(u, (ZUINavigation){.right = true}, 800, 600);
    CHECK(z_ui_focus(u) == input);
    CHECK(in.composition_changed && !in.composing);
    CHECK(z_ui_text_input(&s, 800, 600, z_v2(0, 0), false, &in) == 0 && t->focused && !strcmp(t->text, "世界b"));
    z_input_new_frame(&in);
    CHECK(!in.composition_changed && !in.composing);
    t->size.x = 80;
    strcpy(t->text, "Long editable text with a caret");
    t->caret = (int)strlen(t->text);
    z_ui_text_input(&s, 800, 600, z_v2(0, 0), false, &in);
    CHECK(t->text_scroll > 0);
    in.key_typed[Z_KEY_HOME] = true;
    z_ui_text_input(&s, 800, 600, z_v2(0, 0), false, &in);
    CHECK(t->caret == 0 && t->text_scroll == 0);
    z_ui_layout_prepare(&s, 800, 600);
    z_ui_rect(&s, root, 800, 600);
    size_t geometry_before = z_ui_layout_evaluations();
    CHECK(z_ui_animate(u, root, Z_UI_ANIM_ALPHA, .5f, .5f, 1));
    z_ui_runtime_update(u, .5f, 800, 600);
    z_ui_rect(&s, root, 800, 600);
    CHECK(z_ui_layout_evaluations() == geometry_before);
    CHECK(z_ui_animate(u, root, Z_UI_ANIM_WIDTH, 400, .5f, 1));
    z_ui_runtime_update(u, .5f, 800, 600);
    CHECK(near(z_ui_rect(&s, root, 800, 600).w, 400) && z_ui_layout_evaluations() > geometry_before);
    z_entity_destroy(&s, a);
    z_ui_runtime_update(u, .01f, 800, 600);
    z_ui_runtime_feedback(u);
    CHECK(!z_ui_focus_set(u, a));
    z_ui_runtime_free(u);
    z_scene_free(&s);
    z_ui_layout_cache_clear();
    FILE *f = fopen("ui_locale.zloc", "wb");
    fputs("ZLOC 1\nlanguages en ru ar zh\n\"items.one\" \"{n} item\" \"{n} штука\" \"one\" \"个\"\n\"items.few\" "
          "\"few\" \"{n} штуки\" \"few\" \"个\"\n\"items.many\" \"many\" \"{n} штук\" \"many\" \"个\"\n\"items.other\" "
          "\"{n} items\" \"other\" \"other\" \"个\"\n",
          f);
    fclose(f);
    CHECK(z_loc_load("ui_locale.zloc"));
    uint64_t revision = z_loc_revision();
    CHECK(z_loc_set_language("ru-RU") && z_loc_revision() > revision);
    CHECK(strstr(z_loc_plural("items", 21), "штука"));
    CHECK(strstr(z_loc_plural("items", 22), "штуки"));
    CHECK(strstr(z_loc_plural("items", 11), "штук"));
    CHECK(z_loc_plural("items", INT64_MIN));
    char formatted[128];
    ZLocArg arg = {"n", "22"};
    CHECK(z_loc_format(formatted, sizeof formatted, "items", 22, &arg, 1) && !strcmp(formatted, "22 штуки"));
    CHECK(!z_loc_format(formatted, 2, "items", 22, &arg, 1));
    CHECK(!z_loc_format(formatted, sizeof formatted, "items", 22, NULL, 0));
    f = fopen("bad_locale.zloc", "wb");
    fputs("ZLOC 99\n", f);
    fclose(f);
    CHECK(!z_loc_load("bad_locale.zloc") && !strcmp(z_loc_language(), "ru"));
    CHECK(!strcmp(z_loc_text(NULL), ""));
    z_loc_clear();
    remove("bad_locale.zloc");
    remove("ui_locale.zloc");
    printf("Font source/cache bytes (CPU, no raster): %zu\n", z_font_cache_bytes());
    z_font_cache_clear();
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
