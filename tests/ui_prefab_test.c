/* Headless UI layout/interaction, font, prefab and spawn checks. */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.01f)

static ZEntity ui_entity(ZScene *s, const char *name, ZUIType t, ZEntity parent) {
    ZEntity e = z_entity_create(s, name, parent);
    z_entity_add_ui(z_entity_get(s, e), t);
    return e;
}

int main(int argc, char **argv) {
    const char *font = argc > 1 ? argv[1] : "editor/assets/fonts/Roboto-Medium.ttf";

    /* ---- layout ---- */
    ZScene s; z_scene_init(&s, "ui");
    ZEntity panel = ui_entity(&s, "Panel", Z_UI_PANEL, 0);
    z_entity_get(&s, panel)->ui.size = (ZVec2){200, 100};
    ZEntity tl = ui_entity(&s, "TL", Z_UI_PANEL, panel);
    { ZUI *u = &z_entity_get(&s, tl)->ui; u->anchor = Z_ANCHOR_TOP_LEFT; u->pivot = (ZVec2){0, 0}; u->offset = (ZVec2){10, 10}; u->size = (ZVec2){50, 20}; }
    ZEntity br = ui_entity(&s, "BR", Z_UI_PANEL, 0);
    { ZUI *u = &z_entity_get(&s, br)->ui; u->anchor = Z_ANCHOR_BOTTOM_RIGHT; u->pivot = (ZVec2){1, 1}; u->offset = (ZVec2){-10, -10}; u->size = (ZVec2){100, 40}; }
    ZEntity st = ui_entity(&s, "Stretch", Z_UI_PANEL, panel);
    { ZUI *u = &z_entity_get(&s, st)->ui; u->anchor = Z_ANCHOR_STRETCH; u->offset = (ZVec2){5, 5}; }
    ZRect r = z_ui_rect(&s, panel, 800, 600);
    CHECK(NEAR(r.x, 300) && NEAR(r.y, 250) && NEAR(r.w, 200) && NEAR(r.h, 100), "centered panel rect %g %g %g %g", r.x, r.y, r.w, r.h);
    r = z_ui_rect(&s, tl, 800, 600);
    CHECK(NEAR(r.x, 310) && NEAR(r.y, 260), "child anchored to parent top-left: %g %g", r.x, r.y);
    r = z_ui_rect(&s, br, 800, 600);
    CHECK(NEAR(r.x, 690) && NEAR(r.y, 550), "bottom-right anchor %g %g", r.x, r.y);
    r = z_ui_rect(&s, st, 800, 600);
    CHECK(NEAR(r.x, 305) && NEAR(r.w, 190) && NEAR(r.h, 90), "stretch %g %g %g %g", r.x, r.y, r.w, r.h);
    r = z_ui_rect(&s, panel, 1000, 400);
    CHECK(NEAR(r.x, 400) && NEAR(r.y, 150), "layout follows the view size");
    CHECK(z_ui_pick(&s, 800, 600, (ZVec2){315, 265}) == st, "pick topmost (later sibling drawn over earlier)");
    CHECK(z_ui_pick(&s, 800, 600, (ZVec2){302, 252}) == panel, "pick parent in the margin");
    CHECK(z_ui_pick(&s, 800, 600, (ZVec2){5, 5}) == Z_NULL_ENTITY, "pick nothing");
    z_scene_free(&s);

    /* ---- layout groups and scroll views ---- */
    {
        ZScene ls; z_scene_init(&ls, "l");
        ZEntity list = ui_entity(&ls, "List", Z_UI_PANEL, 0);
        { ZUI *u = &z_entity_get(&ls, list)->ui; u->anchor = Z_ANCHOR_TOP_LEFT; u->pivot = (ZVec2){0, 0}; u->offset = (ZVec2){100, 50}; u->size = (ZVec2){200, 300};
          u->layout = Z_LAYOUT_VERTICAL; u->spacing = 10; u->padding = (ZVec2){5, 5}; u->fit_children = true; }
        ZEntity item[4];
        for (int i = 0; i < 4; i++) { item[i] = ui_entity(&ls, "Item", Z_UI_BUTTON, list); z_entity_get(&ls, item[i])->ui.size = (ZVec2){999, 40}; }
        ZRect r0 = z_ui_rect(&ls, item[0], 800, 600), r2 = z_ui_rect(&ls, item[2], 800, 600);
        CHECK(NEAR(r0.x, 105) && NEAR(r0.y, 55) && NEAR(r0.w, 190) && NEAR(r0.h, 40), "vertical layout first item %g %g %g %g", r0.x, r0.y, r0.w, r0.h);
        CHECK(NEAR(r2.y, 55 + 2 * 50), "vertical layout third item y=%g", r2.y);
        z_entity_get(&ls, item[1])->active = false;   /* inactive children leave a gap-free layout */
        CHECK(NEAR(z_ui_rect(&ls, item[2], 800, 600).y, 55 + 50), "inactive child is skipped by the layout");
        z_entity_get(&ls, item[1])->active = true;
        ZUI *lu = &z_entity_get(&ls, list)->ui;
        lu->layout = Z_LAYOUT_HORIZONTAL; lu->fit_children = false;
        for (int i = 0; i < 4; i++) z_entity_get(&ls, item[i])->ui.size = (ZVec2){30, 20};
        CHECK(NEAR(z_ui_rect(&ls, item[3], 800, 600).x, 105 + 3 * 40) && NEAR(z_ui_rect(&ls, item[3], 800, 600).h, 20), "horizontal layout");
        lu->layout = Z_LAYOUT_GRID; lu->cell = (ZVec2){40, 40}; lu->columns = 0; lu->spacing = 10; lu->size = (ZVec2){110, 300};
        /* inner width 100 -> (100+10)/(40+10) = 2 columns */
        ZRect g3 = z_ui_rect(&ls, item[3], 800, 600);
        CHECK(NEAR(g3.x, 105 + 50) && NEAR(g3.y, 55 + 50) && NEAR(g3.w, 40), "grid layout 2 columns: item 3 at %g %g", g3.x, g3.y);
        z_scene_free(&ls);

        ZScene ss; z_scene_init(&ss, "s");
        ZEntity sv = ui_entity(&ss, "Scroll", Z_UI_SCROLL, 0);
        { ZUI *u = &z_entity_get(&ss, sv)->ui; u->anchor = Z_ANCHOR_TOP_LEFT; u->pivot = (ZVec2){0, 0}; u->offset = (ZVec2){0, 0}; u->size = (ZVec2){200, 100};
          u->spacing = 0; u->padding = (ZVec2){0, 0}; }
        ZEntity rows[10];
        for (int i = 0; i < 10; i++) { rows[i] = ui_entity(&ss, "Row", Z_UI_BUTTON, sv); z_entity_get(&ss, rows[i])->ui.size = (ZVec2){100, 40}; }
        ZVec2 cs = z_ui_content_size(&ss, sv, 800, 600);
        CHECK(NEAR(cs.y, 400), "content height %g", cs.y);
        CHECK(z_ui_pick(&ss, 800, 600, (ZVec2){50, 20}) == rows[0], "visible row is pickable");
        CHECK(z_ui_pick(&ss, 800, 600, (ZVec2){50, 150}) == Z_NULL_ENTITY, "rows below the clip rectangle are not pickable");
        CHECK(z_ui_scroll(&ss, 800, 600, (ZVec2){50, 50}, -1), "wheel over the scroll view is handled");
        CHECK(NEAR(z_entity_get(&ss, sv)->ui.scroll_y, 48), "scrolled one step down: %g", z_entity_get(&ss, sv)->ui.scroll_y);
        CHECK(NEAR(z_ui_rect(&ss, rows[1], 800, 600).y, 40 - 48), "children move with the scroll offset");
        for (int i = 0; i < 20; i++) z_ui_scroll(&ss, 800, 600, (ZVec2){50, 50}, -1);
        CHECK(NEAR(z_entity_get(&ss, sv)->ui.scroll_y, 300), "scroll clamps to content - viewport = 300, got %g", z_entity_get(&ss, sv)->ui.scroll_y);
        for (int i = 0; i < 20; i++) z_ui_scroll(&ss, 800, 600, (ZVec2){50, 50}, 1);
        CHECK(NEAR(z_entity_get(&ss, sv)->ui.scroll_y, 0), "scroll clamps at the top");
        CHECK(!z_ui_scroll(&ss, 800, 600, (ZVec2){500, 500}, -1), "wheel outside any scroll view is ignored");
        z_scene_save(&ss, "t_scroll.zscene");
        ZScene sl; z_scene_init(&sl, "x");
        z_scene_load(&sl, "t_scroll.zscene");
        const ZEntityData *sd = z_entity_get_const(&sl, z_entity_handle(&sl.slots[0], 0));
        CHECK(sd && sd->ui.type == Z_UI_SCROLL && sd->ui.layout == Z_LAYOUT_VERTICAL && sd->ui.fit_children, "layout settings survive save/load");
        z_scene_free(&sl); z_scene_free(&ss);
    }

    /* ---- fonts ---- */
    ZFont *f = z_font_get(font, 24);
    CHECK(f != NULL, "font loads (%s)", font);
    if (f) {
        float wl = z_font_text_width(f, "Hello"), wc = z_font_text_width(f, "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82"), wq = z_font_text_width(f, "??????");
        printf("font: 'Hello' %.1f px, Cyrillic %.1f px, line %.1f\n", wl, wc, z_font_line_height(f));
        CHECK(wl > 30 && wc > 30 && fabsf(wc - wq) > 0.5f, "Latin and Cyrillic glyphs have their own metrics");
    }
    CHECK(z_font_get("no/such/font.ttf", 20) == NULL, "missing font -> NULL");

    /* ---- prefab save / instantiate ---- */
    ZScene a; z_scene_init(&a, "a");
    ZEntity root = z_entity_create(&a, "Enemy", 0);
    ZEntityData *rd = z_entity_get(&a, root);
    rd->transform.position = (ZVec2){5, 6};
    z_entity_add_collider(rd); z_entity_add_rigidbody(rd);
    ZEntity child = z_entity_create(&a, "Gun", root);
    z_entity_get(&a, child)->mask |= Z_COMP_SPRITE;
    snprintf(z_entity_get(&a, child)->sprite.texture, 256, "x.png");
    CHECK(z_prefab_save(&a, root, "t_enemy.zprefab"), "prefab save");
    ZScene b; z_scene_init(&b, "b");
    z_entity_create(&b, "existing", 0);
    ZEntity i1 = z_prefab_instantiate(&b, "t_enemy.zprefab", 0), i2 = z_prefab_instantiate(&b, "t_enemy.zprefab", 0);
    CHECK(i1 && i2 && i1 != i2, "two instances");
    const ZEntityData *d1 = z_entity_get_const(&b, i1);
    CHECK(d1 && !strcmp(d1->prefab, "t_enemy.zprefab") && (d1->mask & Z_COMP_RIGIDBODY) && d1->first_child, "instance keeps components, child and link");
    CHECK(d1 && z_entity_get_const(&b, d1->first_child) && !strcmp(z_entity_get_const(&b, d1->first_child)->sprite.texture, "x.png"), "child data copied");
    CHECK(b.count - b.free_count == 5, "5 entities after 2 instances, got %d", b.count - b.free_count);
    CHECK(!z_entity_get_const(&a, root)->prefab[0], "source entity is not linked by saving");
    z_scene_free(&a); z_scene_free(&b);

    /* ---- UI click -> script -> spawn + set text (runtime, interpreted graph) ---- */
    ZGraph g; z_graph_init(&g, "click");
    int ev = z_graph_add_node(&g, ZN_ON_UI_CLICK, 0, 0);
    int sp = z_graph_add_node(&g, ZN_SPAWN_PREFAB, 0, 0);
    z_graph_find_node(&g, sp)->defaults[1] = 3; z_graph_find_node(&g, sp)->defaults[2] = 4;
    snprintf(z_graph_find_node(&g, sp)->text, 128, "t_enemy.zprefab");
    int st2 = z_graph_add_node(&g, ZN_SET_UI_TEXT, 0, 0);
    z_graph_find_node(&g, st2)->defaults[1] = 7;
    snprintf(z_graph_find_node(&g, st2)->text, 128, "Label");
    snprintf(z_graph_find_node(&g, st2)->text2, 128, "N=");
    z_graph_connect(&g, ev, 0, sp, 0);
    z_graph_connect(&g, sp, 0, st2, 0);
    z_graph_save(&g, "t_click.zgraph");
    z_graph_free(&g);

    ZScene gs; z_scene_init(&gs, "game");
    ZEntity btn = ui_entity(&gs, "Button", Z_UI_BUTTON, 0);
    z_entity_get(&gs, btn)->mask |= Z_COMP_SCRIPT;
    snprintf(z_entity_get(&gs, btn)->script.graph, 256, "t_click.zgraph");
    ZEntity label = ui_entity(&gs, "Label", Z_UI_TEXT, 0);
    z_entity_get(&gs, label)->ui.anchor = Z_ANCHOR_TOP_LEFT;
    ZInput in; memset(&in, 0, sizeof in);
    ZRuntime rt;
    z_runtime_init(&rt, &gs, &in);
    rt.view_w = 800; rt.view_h = 600;
    rt.mouse = (ZVec2){400, 300};     /* button is centred */
    z_runtime_update(&rt, 1.0f / 60.0f);
    CHECK(z_entity_get(&gs, btn)->ui.hovered, "button hovered");
    rt.mouse_down = true;
    z_runtime_update(&rt, 1.0f / 60.0f);
    CHECK(z_entity_get(&gs, btn)->ui.pressed, "button pressed");
    CHECK(gs.count - gs.free_count == 2, "no click yet");
    rt.mouse_down = false;
    z_runtime_update(&rt, 1.0f / 60.0f);
    CHECK(!strcmp(z_entity_get(&gs, label)->ui.text, "N=7"), "label text is '%s'", z_entity_get(&gs, label)->ui.text);
    CHECK(gs.count - gs.free_count == 4, "prefab spawned by click (2 UI + 2 instance entities), got %d", gs.count - gs.free_count);
    bool at_pos = false;
    for (int i = 0; i < gs.count; i++) if (gs.slots[i].alive && gs.slots[i].prefab[0] && NEAR(gs.slots[i].transform.position.x, 3) && NEAR(gs.slots[i].transform.position.y, 4)) at_pos = true;
    CHECK(at_pos, "spawned root placed at (3,4)");
    z_runtime_free(&rt);
    z_scene_free(&gs);

    printf(failures ? "%d FAILURES\n" : "ui+prefab: all checks passed\n", failures);
    return failures != 0;
}
