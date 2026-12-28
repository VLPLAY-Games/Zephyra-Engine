/* Animator controller: parameters, conditional transitions, exit time, any-state, file round trip, graph node. */
#include <stdio.h>
#include "zephyra/animation.h"
#include "zephyra/script.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

static void write_clip(const char *path, int cells, float fps, bool loop) {
    ZAnimClip c; z_anim_clip_default(&c);
    snprintf(c.texture, sizeof c.texture, "none.png");
    c.cols = cells; c.rows = 1; c.fps = fps; c.loop = loop;
    z_anim_clip_save(&c, path);
}

int main(void) {
    write_clip("idle.zanim", 4, 4, true);       /* 1 s loop */
    write_clip("run.zanim", 4, 8, true);
    write_clip("attack.zanim", 4, 8, false);    /* 0.5 s, plays once */

    ZAnimController c; z_anim_ctrl_default(&c);
    snprintf(c.param_names[0], 32, "speed"); snprintf(c.param_names[1], 32, "attack"); c.param_count = 2;
    snprintf(c.states[0].name, 32, "Idle"); snprintf(c.states[0].clip, 256, "idle.zanim"); c.states[0].speed = 1;
    snprintf(c.states[1].name, 32, "Run"); snprintf(c.states[1].clip, 256, "run.zanim"); c.states[1].speed = 1.5f;
    snprintf(c.states[2].name, 32, "Attack"); snprintf(c.states[2].clip, 256, "attack.zanim"); c.states[2].speed = 1;
    c.state_count = 3;
    c.transitions[0] = (ZAnimTransition){0, 1, false, 0, 1, {{0, Z_COND_GREATER, 0.1f}}};
    c.transitions[1] = (ZAnimTransition){1, 0, false, 0, 1, {{0, Z_COND_LESS, 0.1f}}};
    c.transitions[2] = (ZAnimTransition){-1, 2, false, 0, 1, {{1, Z_COND_GREATER, 0.5f}}};          /* any state -> attack */
    c.transitions[3] = (ZAnimTransition){2, 0, true, 1.0f, 0, {{0}}};                               /* attack -> idle after it finished */
    c.transition_count = 4;
    CHECK(z_anim_ctrl_save(&c, "player.zctrl"), "save");
    ZAnimController l;
    CHECK(z_anim_ctrl_load(&l, "player.zctrl") && l.state_count == 3 && l.transition_count == 4 && l.param_count == 2, "load");
    CHECK(l.transitions[3].has_exit_time && l.transitions[2].from == -1 && l.states[1].speed == 1.5f && !strcmp(l.states[2].clip, "attack.zanim"), "round trip");
    const char *invalid[] = {
        "ZCTRL 1\nparam nan \"speed\"\n",
        "ZCTRL 1\nstate nan \"Idle\" \"idle.zanim\"\n",
        "ZCTRL 1\nstate 1 \"Idle\"\n",
        "ZCTRL 1\ndefault -1\n",
        "ZCTRL 1\ntrans 0 1 0 0 -1\n",
        "ZCTRL 1\ntrans 0 1 0 0 5\n",
        "ZCTRL 1\ntrans 0 1 0 nan 0\n",
        "ZCTRL 1\ntrans 0 1 2 0 0\n",
        "ZCTRL 1\ntrans 0 1 0 0 1 0 0\n",
        "ZCTRL 1\nstate 1 \"Idle\" \"idle.zanim\"\ntrans -1 3 0 0 0\n",
        "ZCTRL 1\nstate 1 \"Idle\" \"idle.zanim\"\ntrans -1 0 0 0 1 0 0 1\n"
    };
    ZAnimController before;
    memcpy(&before, &l, sizeof l);
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        CHECK(z_write_file("invalid.zctrl", invalid[i], strlen(invalid[i])), "write invalid controller");
        CHECK(!z_anim_ctrl_load(&l, "invalid.zctrl"), "reject invalid controller %zu", i);
        CHECK(!memcmp(&before, &l, sizeof l), "preserve controller after failure %zu", i);
    }

    ZScene s; z_scene_init(&s, "t");
    ZEntity e = z_entity_create(&s, "hero", 0);
    ZEntityData *d = z_entity_get(&s, e);
    z_entity_add_animator(d);
    snprintf(d->animator.controller, sizeof d->animator.controller, "player.zctrl");
    z_animators_update(&s, 0.016f);
    CHECK(!strcmp(z_animator_state_name(&d->animator), "Idle") && !strcmp(d->animator.clip, "idle.zanim"), "starts in the default state");
    for (int i = 0; i < 30; i++) z_animators_update(&s, 0.016f);
    CHECK(!strcmp(z_animator_state_name(&d->animator), "Idle"), "stays idle");

    CHECK(z_animator_set_param(&d->animator, "speed", 3.0f) && !z_animator_set_param(&d->animator, "nope", 1), "set params");
    z_animators_update(&s, 0.016f);
    CHECK(!strcmp(z_animator_state_name(&d->animator), "Run") && d->animator.speed == 1.5f && d->animator.time == 0.0f + 0.016f * 1.5f, "idle -> run, time=%f", d->animator.time);
    z_animator_set_param(&d->animator, "speed", 0);
    z_animators_update(&s, 0.016f);
    CHECK(!strcmp(z_animator_state_name(&d->animator), "Idle"), "run -> idle");

    z_animator_set_param(&d->animator, "speed", 3.0f);
    z_animators_update(&s, 0.016f);               /* run */
    z_animator_set_param(&d->animator, "attack", 1);
    z_animators_update(&s, 0.016f);
    CHECK(!strcmp(z_animator_state_name(&d->animator), "Attack"), "any state -> attack");
    z_animator_set_param(&d->animator, "attack", 0);
    for (int i = 0; i < 20; i++) z_animators_update(&s, 0.016f);   /* 0.32 s: still attacking */
    CHECK(!strcmp(z_animator_state_name(&d->animator), "Attack"), "exit time not reached yet");
    for (int i = 0; i < 20; i++) z_animators_update(&s, 0.016f);   /* > 0.5 s */
    CHECK(!strcmp(z_animator_state_name(&d->animator), "Run") || !strcmp(z_animator_state_name(&d->animator), "Idle"), "left attack after the clip ended: %s", z_animator_state_name(&d->animator));
    CHECK(z_animator_get_param(&d->animator, "speed") == 3.0f, "param value kept");

    CHECK(z_scene_save(&s, "anim_ctrl.zscene"), "scene save");
    ZScene ls; z_scene_init(&ls, "x");
    CHECK(z_scene_load(&ls, "anim_ctrl.zscene"), "scene load");
    CHECK(!strcmp(z_entity_get_const(&ls, z_scene_find_name(&ls, "hero"))->animator.controller, "player.zctrl"), "controller path round trips");

    { /* graph node */
        ZGraph g; z_graph_init(&g, "ap");
        int st = z_graph_add_node(&g, ZN_ON_START, 0, 0), set = z_graph_add_node(&g, ZN_SET_ANIM_PARAM, 0, 0);
        snprintf(z_graph_find_node(&g, set)->text, 128, "attack"); z_graph_find_node(&g, set)->defaults[1] = 1;
        z_graph_connect(&g, st, 0, set, 0);
        z_graph_save(&g, "ap.zgraph"); z_graph_free(&g);
        ZEntity h2 = z_entity_create(&ls, "h2", 0);
        ZEntityData *hd = z_entity_get(&ls, h2);
        z_entity_add_animator(hd);
        snprintf(hd->animator.controller, sizeof hd->animator.controller, "player.zctrl");
        hd->mask |= Z_COMP_SCRIPT;
        snprintf(hd->script.graph, sizeof hd->script.graph, "ap.zgraph");
        ZRuntime rt; z_runtime_init(&rt, &ls, NULL);
        z_runtime_update(&rt, 0.016f);
        z_animators_update(&ls, 0.016f);
        CHECK(!strcmp(z_animator_state_name(&z_entity_get(&ls, h2)->animator), "Attack"), "script set the parameter and the machine reacted");
        z_runtime_free(&rt);
    }
    z_scene_free(&s); z_scene_free(&ls);
    const char *tmp[] = {"idle.zanim", "run.zanim", "attack.zanim", "player.zctrl", "anim_ctrl.zscene", "ap.zgraph"};
    for (size_t i = 0; i < Z_ARRAY_LEN(tmp); i++) remove(tmp[i]);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("animator controller tests passed\n");
    return 0;
}
