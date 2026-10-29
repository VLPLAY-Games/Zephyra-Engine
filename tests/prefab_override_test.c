/* Headless prefab tests: overrides, refresh, nesting, serialization, cycles. */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.001f)

static ZEntity child_named(ZScene *s, ZEntity parent, const char *name) {
    for (ZEntity c = z_entity_get(s, parent)->first_child; c; c = z_entity_get(s, c)->next_sibling)
        if (!strcmp(z_entity_get(s, c)->name, name)) return c;
    return Z_NULL_ENTITY;
}

static ZEntity make_enemy_source(ZScene *s, bool v2) {
    ZEntity root = z_entity_create(s, "Enemy", 0);
    ZEntityData *d = z_entity_get(s, root);
    d->mask |= Z_COMP_SPRITE;
    d->sprite.color = (ZColor){1, 0, 0, 1};
    snprintf(d->sprite.texture, 256, "enemy.png");
    ZEntity gun = z_entity_create(s, "Gun", root);
    ZEntityData *g = z_entity_get(s, gun);
    g->mask |= Z_COMP_SPRITE;
    g->sprite.color = (ZColor){0.5f, 0.5f, 0.5f, 1};
    g->transform.position = (ZVec2){1, 0};
    if (v2) {   /* version 2 of the prefab: a rigidbody on the root and the gun moved */
        z_entity_add_rigidbody(z_entity_get(s, root));
        z_entity_get(s, gun)->transform.position = (ZVec2){2, 0.5f};
    }
    return root;
}

int main(void) {
    /* ---- v1 prefab, two instances with different overrides ---- */
    ZScene src; z_scene_init(&src, "src");
    ZEntity enemy = make_enemy_source(&src, false);
    CHECK(z_prefab_save(&src, enemy, "t_enemy.zprefab"), "save v1");
    z_scene_free(&src);

    ZScene s; z_scene_init(&s, "scene");
    ZEntity a = z_prefab_instantiate(&s, "t_enemy.zprefab", 0), b = z_prefab_instantiate(&s, "t_enemy.zprefab", 0);
    z_entity_get(&s, a)->transform.position = (ZVec2){10, 0};
    z_entity_get(&s, b)->transform.position = (ZVec2){20, 0};
    ZEntity a_gun = child_named(&s, a, "Gun"), b_gun = child_named(&s, b, "Gun");
    z_scene_update_overrides(&s);
    CHECK(z_entity_get(&s, a)->override_mask == Z_OVR_TRANSFORM, "a fresh instance only owns its placement, mask=%x", z_entity_get(&s, a)->override_mask);
    CHECK(z_entity_get(&s, a_gun)->override_mask == 0, "untouched child has no overrides");

    z_entity_get(&s, a_gun)->sprite.color = (ZColor){0, 0, 1, 1};           /* override on A's gun */
    z_entity_get(&s, b)->sprite.color = (ZColor){0, 1, 0, 1};               /* override on B's root */
    snprintf(z_entity_get(&s, b)->name, 64, "BigBoss");                      /* name override */
    z_scene_update_overrides(&s);
    CHECK(z_entity_get(&s, a_gun)->override_mask == Z_COMP_SPRITE, "sprite override detected on the child: %x", z_entity_get(&s, a_gun)->override_mask);
    CHECK((z_entity_get(&s, b)->override_mask & (Z_COMP_SPRITE | Z_OVR_NAME)) == (Z_COMP_SPRITE | Z_OVR_NAME), "sprite + name overrides on B's root: %x", z_entity_get(&s, b)->override_mask);
    CHECK(z_entity_get(&s, b_gun)->override_mask == 0, "B's gun untouched");

    /* user adds a child to A */
    ZEntity hat = z_entity_create(&s, "Hat", a);
    z_entity_get(&s, hat)->transform.position = (ZVec2){0, 3};

    /* ---- prefab changes to v2: refresh keeps overrides, takes the rest ---- */
    ZScene src2; z_scene_init(&src2, "src2");
    ZEntity enemy2 = make_enemy_source(&src2, true);
    z_prefab_save(&src2, enemy2, "t_enemy.zprefab");
    z_scene_free(&src2);
    int n = z_scene_refresh_prefabs(&s);
    CHECK(n == 2, "two top-level instances refreshed, got %d", n);
    /* handles changed: find the new roots */
    ZEntity na = Z_NULL_ENTITY, nb = Z_NULL_ENTITY;
    Z_SCENE_FOREACH(&s, e) {
        const ZEntityData *d = z_entity_get(&s, e);
        if (d->prefab[0] && NEAR(d->transform.position.x, 10)) na = e;
        if (d->prefab[0] && NEAR(d->transform.position.x, 20)) nb = e;
    }
    CHECK(na && nb, "instances keep their placement");
    ZEntityData *ra = z_entity_get(&s, na), *rb = z_entity_get(&s, nb);
    CHECK((ra->mask & Z_COMP_RIGIDBODY) && (rb->mask & Z_COMP_RIGIDBODY), "both instances received the rigidbody added to the prefab");
    ZEntity ga = child_named(&s, na, "Gun"), gb = child_named(&s, nb, "Gun");
    CHECK(ga && NEAR(z_entity_get(&s, ga)->transform.position.x, 2) && NEAR(z_entity_get(&s, ga)->transform.position.y, 0.5f), "gun position updated from the prefab");
    CHECK(NEAR(z_entity_get(&s, ga)->sprite.color.b, 1), "A's gun keeps its colour override");
    CHECK(gb && NEAR(z_entity_get(&s, gb)->sprite.color.r, 0.5f), "B's gun (no override) follows the prefab");
    CHECK(NEAR(rb->sprite.color.g, 1) && !strcmp(rb->name, "BigBoss"), "B's root keeps colour + name overrides");
    CHECK(!strcmp(ra->name, "Enemy"), "A's name follows the prefab");
    CHECK(child_named(&s, na, "Hat") != Z_NULL_ENTITY, "child added to the instance survives the refresh");

    /* ---- revert a single part ---- */
    CHECK(z_prefab_revert_part(&s, ga, Z_COMP_SPRITE), "revert sprite");
    CHECK(NEAR(z_entity_get(&s, ga)->sprite.color.r, 0.5f) && z_entity_get(&s, ga)->override_mask == 0, "sprite back to the prefab value");
    CHECK(!z_prefab_revert_part(&s, na, Z_OVR_TRANSFORM), "an instance root cannot revert its placement");

    /* ---- full revert drops overrides ---- */
    ZEntity rb2 = z_prefab_refresh(&s, nb, false);
    CHECK(NEAR(z_entity_get(&s, rb2)->sprite.color.g, 0) && !strcmp(z_entity_get(&s, rb2)->name, "Enemy") && NEAR(z_entity_get(&s, rb2)->transform.position.x, 20), "revert-all keeps only the placement");

    /* ---- apply: instance -> prefab, then clear ---- */
    ZEntityData *ad = z_entity_get(&s, na);
    ad->sprite.color = (ZColor){0.2f, 0.2f, 0.9f, 1};
    CHECK(z_prefab_save(&s, na, "t_enemy.zprefab"), "apply (save instance as prefab)");
    z_prefab_clear_overrides(&s, na);
    CHECK(z_entity_get(&s, na)->override_mask == 0, "after apply the instance has no overrides");
    z_scene_refresh_prefabs(&s);   /* editor order: save, clear own masks, refresh others (their stored masks), then recompute */
    int blue = 0;
    Z_SCENE_FOREACH(&s, e) if (z_entity_get(&s, e)->prefab[0] && NEAR(z_entity_get(&s, e)->sprite.color.b, 0.9f)) blue++;
    CHECK(blue == 2, "other instances picked up the applied change (%d blue roots)", blue);

    /* ---- serialization of masks and links ---- */
    ZEntity rr = Z_NULL_ENTITY;
    Z_SCENE_FOREACH(&s, e) if (z_entity_get(&s, e)->prefab[0] && NEAR(z_entity_get(&s, e)->transform.position.x, 10)) rr = e;
    ZEntity rg = child_named(&s, rr, "Gun");
    z_entity_get(&s, rg)->sprite.color = (ZColor){1, 1, 0, 1};
    z_scene_update_overrides(&s);
    CHECK(z_scene_save(&s, "t_ovr.zscene"), "save scene");
    ZScene l; z_scene_init(&l, "l");
    CHECK(z_scene_load(&l, "t_ovr.zscene"), "load scene");
    ZEntity lr = Z_NULL_ENTITY;
    Z_SCENE_FOREACH(&l, e) if (z_entity_get(&l, e)->prefab[0] && NEAR(z_entity_get(&l, e)->transform.position.x, 10)) lr = e;
    ZEntity lg = lr ? child_named(&l, lr, "Gun") : Z_NULL_ENTITY;
    CHECK(lr && !strcmp(z_entity_get(&l, lr)->prefab, "t_enemy.zprefab") && lg && z_entity_get(&l, lg)->override_mask == Z_COMP_SPRITE, "links and override masks survive save/load");
    z_scene_free(&l);
    z_scene_free(&s);

    /* ---- nested prefabs ---- */
    {
        ZScene ns; z_scene_init(&ns, "n");
        ZEntity squad = z_entity_create(&ns, "Squad", 0);
        ZEntity e1 = z_prefab_instantiate(&ns, "t_enemy.zprefab", squad), e2 = z_prefab_instantiate(&ns, "t_enemy.zprefab", squad);
        z_entity_get(&ns, e1)->transform.position = (ZVec2){-1, 0};
        z_entity_get(&ns, e2)->transform.position = (ZVec2){1, 0};
        z_entity_get(&ns, e2)->sprite.color = (ZColor){0, 1, 1, 1};     /* an override that lives inside the Squad prefab */
        z_scene_update_overrides(&ns);
        CHECK(z_prefab_save(&ns, squad, "t_squad.zprefab"), "save nested prefab");
        z_scene_free(&ns);

        ZScene g; z_scene_init(&g, "g");
        ZEntity inst = z_prefab_instantiate(&g, "t_squad.zprefab", 0);
        int links = 0;
        Z_SCENE_FOREACH(&g, e) if (z_entity_get(&g, e)->prefab[0]) links++;
        CHECK(links == 3, "squad root + two nested enemy roots keep their links (%d)", links);
        ZEntity c1 = z_entity_get(&g, inst)->first_child, c2 = z_entity_get(&g, c1)->next_sibling;
        CHECK(NEAR(z_entity_get(&g, c2)->sprite.color.g, 1) && NEAR(z_entity_get(&g, c2)->sprite.color.b, 1) && NEAR(z_entity_get(&g, c1)->sprite.color.b, 0.9f), "nested override preserved, sibling unaffected");

        /* change the inner prefab: re-instantiating the outer prefab must pick it up */
        ZScene src3; z_scene_init(&src3, "src3");
        ZEntity e3 = make_enemy_source(&src3, true);
        z_entity_get(&src3, e3)->transform.scale = (ZVec2){3, 3};
        z_entity_get(&src3, e3)->sprite.color = (ZColor){0.9f, 0.1f, 0.9f, 1};
        z_prefab_save(&src3, e3, "t_enemy.zprefab");
        z_scene_free(&src3);
        ZEntity inst2 = z_prefab_instantiate(&g, "t_squad.zprefab", 0);
        ZEntity d1 = z_entity_get(&g, inst2)->first_child, d2 = z_entity_get(&g, d1)->next_sibling;
        CHECK(NEAR(z_entity_get(&g, d1)->sprite.color.r, 0.9f) && NEAR(z_entity_get(&g, d1)->transform.position.x, -1), "nested instance follows its own prefab (colour) and keeps its placement in the squad");
        CHECK(NEAR(z_entity_get(&g, d2)->sprite.color.g, 1) && NEAR(z_entity_get(&g, d2)->sprite.color.r, 0), "nested instance keeps the override stored in the outer prefab");
        z_scene_free(&g);
    }

    /* ---- a prefab that contains itself must not recurse forever ---- */
    {
        ZScene cs; z_scene_init(&cs, "c");
        ZEntity root = z_entity_create(&cs, "Loop", 0);
        z_prefab_save(&cs, root, "t_loop.zprefab");
        ZEntity inner = z_prefab_instantiate(&cs, "t_loop.zprefab", root);   /* instance of itself inside itself */
        (void)inner;
        z_prefab_save(&cs, root, "t_loop.zprefab");
        ZScene t; z_scene_init(&t, "t");
        ZEntity e = z_prefab_instantiate(&t, "t_loop.zprefab", 0);
        CHECK(e != Z_NULL_ENTITY && t.count - t.free_count < 100, "self-containing prefab terminates (%d entities)", t.count - t.free_count);
        z_scene_free(&t); z_scene_free(&cs);
    }

    printf(failures ? "%d FAILURES\n" : "prefab overrides: all checks passed\n", failures);
    return failures != 0;
}
