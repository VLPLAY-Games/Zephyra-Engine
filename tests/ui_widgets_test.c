/* Slider drag, toggle click, progress value, scene round trip and the UI value graph nodes. */
#include <stdio.h>
#include "zephyra/script.h"
#include "zephyra/ui.h"
#include "zephyra/save.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

int main(void) {
    ZScene s; z_scene_init(&s, "t");
    ZEntity sl = z_entity_create(&s, "Volume", 0), tg = z_entity_create(&s, "Mute", 0), pb = z_entity_create(&s, "Health", 0);
    z_entity_add_ui(z_entity_get(&s, sl), Z_UI_SLIDER);
    z_entity_add_ui(z_entity_get(&s, tg), Z_UI_TOGGLE);
    z_entity_add_ui(z_entity_get(&s, pb), Z_UI_PROGRESS);
    ZUI *su = &z_entity_get(&s, sl)->ui, *tu = &z_entity_get(&s, tg)->ui;
    su->anchor = Z_ANCHOR_TOP_LEFT; su->offset = (ZVec2){100, 100}; su->pivot = (ZVec2){0, 0}; su->size = (ZVec2){214, 28};
    su->min_value = 0; su->max_value = 10; su->value = 0;
    tu->anchor = Z_ANCHOR_TOP_LEFT; tu->offset = (ZVec2){100, 200}; tu->pivot = (ZVec2){0, 0}; tu->checked = false;
    ZEntity clicked[4];

    /* press on the handle area at the left end, drag to the middle then past the right end */
    int n = z_ui_update(&s, 800, 600, (ZVec2){107, 110}, true, clicked, 4);
    CHECK(n == 0 && su->pressed, "press arms the slider");
    z_ui_update(&s, 800, 600, (ZVec2){207, 110}, true, clicked, 4);   /* middle: 100 + 7 + (200)/2 */
    CHECK(fabsf(su->value - 5.0f) < 0.05f, "dragged to the middle, value=%f", su->value);
    z_ui_update(&s, 800, 600, (ZVec2){900, 400}, true, clicked, 4);
    CHECK(su->value == 10.0f, "value clamps at max even with the mouse outside, value=%f", su->value);
    n = z_ui_update(&s, 800, 600, (ZVec2){900, 400}, false, clicked, 4);
    CHECK(n == 1 && clicked[0] == sl && !su->pressed, "release reports the slider");

    z_ui_update(&s, 800, 600, (ZVec2){150, 215}, true, clicked, 4);
    n = z_ui_update(&s, 800, 600, (ZVec2){150, 215}, false, clicked, 4);
    CHECK(n == 1 && tu->checked, "click toggles on");
    z_ui_update(&s, 800, 600, (ZVec2){150, 215}, true, clicked, 4);
    z_ui_update(&s, 800, 600, (ZVec2){150, 215}, false, clicked, 4);
    CHECK(!tu->checked, "second click toggles off");
    tu->interactable = false;
    z_ui_update(&s, 800, 600, (ZVec2){150, 215}, true, clicked, 4);
    n = z_ui_update(&s, 800, 600, (ZVec2){150, 215}, false, clicked, 4);
    CHECK(n == 0 && !tu->checked, "disabled toggle ignores clicks");
    tu->interactable = true;

    ZUI *pu = &z_entity_get(&s, pb)->ui;
    pu->wrap = true; pu->border = 6; snprintf(pu->image, sizeof pu->image, "x.png"); pu->value = 0.25f;
    CHECK(z_scene_save(&s, "ui_widgets.zscene"), "save");
    ZScene l; z_scene_init(&l, "x");
    CHECK(z_scene_load(&l, "ui_widgets.zscene"), "load");
    const ZUI *lu = &z_entity_get_const(&l, z_scene_find_name(&l, "Health"))->ui;
    CHECK(lu->type == Z_UI_PROGRESS && lu->wrap && lu->border == 6 && fabsf(lu->value - 0.25f) < 1e-5f && lu->max_value == 1.0f, "progress round trip");
    const ZUI *ls = &z_entity_get_const(&l, z_scene_find_name(&l, "Volume"))->ui;
    CHECK(ls->type == Z_UI_SLIDER && ls->max_value == 10.0f && ls->value == 10.0f && ls->fill_color.b > 0.9f, "slider round trip");
    remove("ui_widgets.zscene");

    { /* graph nodes */
        ZGraph g; z_graph_init(&g, "uv");
        int st = z_graph_add_node(&g, ZN_ON_START, 0, 0);
        int set = z_graph_add_node(&g, ZN_SET_UI_VALUE, 0, 0);
        snprintf(z_graph_find_node(&g, set)->text, 128, "Health");
        z_graph_find_node(&g, set)->defaults[1] = 0.75f;
        int get = z_graph_add_node(&g, ZN_GET_UI_VALUE, 0, 0);
        snprintf(z_graph_find_node(&g, get)->text, 128, "Volume");
        int set2 = z_graph_add_node(&g, ZN_SET_UI_VALUE, 0, 0);
        snprintf(z_graph_find_node(&g, set2)->text, 128, "Mute");
        z_graph_find_node(&g, set2)->defaults[1] = 1;
        z_graph_connect(&g, st, 0, set, 0);
        z_graph_connect(&g, set, 0, set2, 0);
        (void)get;
        z_graph_save(&g, "uv.zgraph"); z_graph_free(&g);
        ZEntity host = z_entity_create(&s, "host", 0);
        ZEntityData *hd = z_entity_get(&s, host);
        hd->mask |= Z_COMP_SCRIPT;
        snprintf(hd->script.graph, sizeof hd->script.graph, "uv.zgraph");
        ZRuntime rt;
        z_runtime_init(&rt, &s, NULL);
        z_runtime_update(&rt, 1.0f / 60.0f);
        CHECK(fabsf(z_entity_get(&s, pb)->ui.value - 0.75f) < 1e-5f, "Set UI Value moved the progress bar");
        CHECK(z_entity_get(&s, tg)->ui.checked, "Set UI Value checked the toggle");
        z_runtime_free(&rt);
        remove("uv.zgraph");
    }
    { /* text input */
        ZEntity ie = z_entity_create(&s, "Name", 0);
        ZEntityData *id = z_entity_get(&s, ie);
        z_entity_add_ui(id, Z_UI_INPUT);
        ZUI *iu = &id->ui;
        iu->anchor = Z_ANCHOR_TOP_LEFT; iu->offset = (ZVec2){300, 300}; iu->pivot = (ZVec2){0, 0}; iu->max_chars = 5;
        static ZInput in;
        memset(&in, 0, sizeof in);
        CHECK(z_ui_text_input(&s, 800, 600, (ZVec2){310, 310}, true, &in) == Z_NULL_ENTITY && iu->focused, "click focuses the input");
        in.chars[0] = 'A'; in.chars[1] = 'b'; in.chars[2] = 0x43F; in.char_count = 3;   /* 0x43F = Cyrillic "п" */
        z_ui_text_input(&s, 800, 600, (ZVec2){310, 310}, false, &in);
        CHECK(!strcmp(iu->text, "Ab\xD0\xBF"), "typed text (UTF-8): %s", iu->text);
        in.chars[0] = 'x'; in.chars[1] = 'y'; in.chars[2] = 'z'; in.char_count = 3;
        z_ui_text_input(&s, 800, 600, (ZVec2){310, 310}, false, &in);
        CHECK(!strcmp(iu->text, "Ab\xD0\xBFxy"), "max_chars limits the length: %s", iu->text);
        in.char_count = 0; in.key_typed[Z_KEY_BACKSPACE] = true;
        for (int k = 0; k < 3; k++) z_ui_text_input(&s, 800, 600, (ZVec2){310, 310}, false, &in);
        CHECK(!strcmp(iu->text, "Ab"), "backspace removes whole characters: %s", iu->text);
        in.key_typed[Z_KEY_BACKSPACE] = false; in.key_pressed[Z_KEY_ENTER] = true;
        CHECK(z_ui_text_input(&s, 800, 600, (ZVec2){310, 310}, false, &in) == ie && !iu->focused, "Enter submits and unfocuses");
        in.key_pressed[Z_KEY_ENTER] = false;
        z_ui_text_input(&s, 800, 600, (ZVec2){310, 310}, true, &in);
        CHECK(iu->focused, "focus again");
        z_ui_text_input(&s, 800, 600, (ZVec2){5, 5}, true, &in);
        CHECK(!iu->focused, "clicking elsewhere unfocuses");
        z_scene_save(&s, "uiinput.zscene");
        ZScene il; z_scene_init(&il, "x");
        z_scene_load(&il, "uiinput.zscene");
        const ZUI *lu2 = &z_entity_get_const(&il, z_scene_find_name(&il, "Name"))->ui;
        CHECK(lu2->type == Z_UI_INPUT && lu2->max_chars == 5 && !strcmp(lu2->hint, "Type here...") && !strcmp(lu2->text, "Ab"), "input round trip");
        remove("uiinput.zscene");
        z_scene_free(&il);
    }
    { /* text variables */
        ZGraph g; z_graph_init(&g, "tv");
        z_graph_add_var(&g, "ok", 0);
        int st = z_graph_add_node(&g, ZN_ON_START, 0, 0);
        int set = z_graph_add_node(&g, ZN_TEXT_SET, 0, 0), toui = z_graph_add_node(&g, ZN_TEXT_TO_UI, 0, 0), tosave = z_graph_add_node(&g, ZN_TEXT_TO_SAVE, 0, 0);
        int fromui = z_graph_add_node(&g, ZN_TEXT_FROM_UI, 0, 0), eq = z_graph_add_node(&g, ZN_TEXT_EQUALS, 0, 0), br = z_graph_add_node(&g, ZN_BRANCH, 0, 0);
        int setok = z_graph_add_node(&g, ZN_SET_VAR, 0, 0), len = z_graph_add_node(&g, ZN_TEXT_LENGTH, 0, 0), setlen = z_graph_add_node(&g, ZN_SET_VAR, 0, 0);
        snprintf(z_graph_find_node(&g, set)->text, 128, "who"); snprintf(z_graph_find_node(&g, set)->text2, 128, "Zed");
        snprintf(z_graph_find_node(&g, toui)->text, 128, "who"); snprintf(z_graph_find_node(&g, toui)->text2, 128, "Name");
        snprintf(z_graph_find_node(&g, tosave)->text, 128, "who"); snprintf(z_graph_find_node(&g, tosave)->text2, 128, "player.name");
        snprintf(z_graph_find_node(&g, fromui)->text, 128, "copy"); snprintf(z_graph_find_node(&g, fromui)->text2, 128, "Name");
        snprintf(z_graph_find_node(&g, eq)->text, 128, "copy"); snprintf(z_graph_find_node(&g, eq)->text2, 128, "Zed");
        snprintf(z_graph_find_node(&g, len)->text, 128, "copy");
        z_graph_find_node(&g, setok)->ivalue = 0; z_graph_find_node(&g, setok)->defaults[1] = 1;
        z_graph_add_var(&g, "len", 0);
        z_graph_find_node(&g, setlen)->ivalue = 1;
        z_graph_connect(&g, st, 0, set, 0); z_graph_connect(&g, set, 0, toui, 0); z_graph_connect(&g, toui, 0, tosave, 0);
        z_graph_connect(&g, tosave, 0, fromui, 0); z_graph_connect(&g, fromui, 0, br, 0); z_graph_connect(&g, eq, 0, br, 1);
        z_graph_connect(&g, br, 0, setok, 0); z_graph_connect(&g, setok, 0, setlen, 0); z_graph_connect(&g, len, 0, setlen, 1);
        z_graph_save(&g, "tv.zgraph"); z_graph_free(&g);
        ZEntity host = z_entity_create(&s, "texthost", 0);
        ZEntityData *hd = z_entity_get(&s, host);
        hd->mask |= Z_COMP_SCRIPT;
        snprintf(hd->script.graph, sizeof hd->script.graph, "tv.zgraph");
        ZRuntime rt; z_runtime_init(&rt, &s, NULL);
        z_runtime_update(&rt, 0.016f);
        CHECK(!strcmp(z_entity_get(&s, z_scene_find_name(&s, "Name"))->ui.text, "Zed"), "Text Variable To UI");
        CHECK(!strcmp(z_save_get_string("player.name", ""), "Zed"), "Text Variable To Save");
        CHECK(z_entity_get(&s, host)->script.vars[0] == 1.0f && z_entity_get(&s, host)->script.vars[1] == 3.0f, "From UI, Text Equals and Text Length: ok=%f len=%f", z_entity_get(&s, host)->script.vars[0], z_entity_get(&s, host)->script.vars[1]);
        z_runtime_free(&rt);
        remove("tv.zgraph");
    }
    z_scene_free(&s); z_scene_free(&l);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("ui widget tests passed\n");
    return 0;
}
