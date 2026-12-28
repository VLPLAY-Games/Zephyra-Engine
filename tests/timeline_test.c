/* Headless timeline and Delay-node checks. */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.01f)

int main(void) {
    z_audio_init_offline(48000);

    /* ---- file format and editing ---- */
    ZTimeline tl;
    z_timeline_init(&tl);
    tl.duration = 2.0f;
    tl.track_count = 3;
    ZTrack *pos = &tl.tracks[0], *col = &tl.tracks[1], *fx = &tl.tracks[2];
    pos->type = Z_TRACK_POSITION; snprintf(pos->target, 64, "Mover");
    col->type = Z_TRACK_COLOR; snprintf(col->target, 64, "Mover");
    fx->type = Z_TRACK_BURST; snprintf(fx->target, 64, "Sparks");
    z_timeline_add_key(pos, &(ZKeyframe){2.0f, Z_INTERP_LINEAR, {10, 20, 0, 0}, ""});
    z_timeline_add_key(pos, &(ZKeyframe){0.0f, Z_INTERP_LINEAR, {0, 0, 0, 0}, ""});   /* inserted out of order */
    z_timeline_add_key(col, &(ZKeyframe){0.0f, Z_INTERP_STEP, {1, 0, 0, 1}, ""});
    z_timeline_add_key(col, &(ZKeyframe){1.0f, Z_INTERP_SMOOTH, {0, 1, 0, 1}, ""});
    z_timeline_add_key(col, &(ZKeyframe){2.0f, Z_INTERP_LINEAR, {0, 0, 1, 1}, ""});
    z_timeline_add_key(fx, &(ZKeyframe){0.5f, Z_INTERP_LINEAR, {7, 0, 0, 0}, ""});
    CHECK(pos->keys[0].time == 0 && pos->keys[1].time == 2, "keys are kept in time order");
    CHECK(z_timeline_save(&tl, "t.ztimeline"), "save");
    ZTimeline ld;
    CHECK(z_timeline_load(&ld, "t.ztimeline") && ld.track_count == 3 && ld.duration == 2 && ld.tracks[1].key_count == 3 && ld.tracks[1].keys[1].interp == Z_INTERP_SMOOTH
          && !strcmp(ld.tracks[2].target, "Sparks") && ld.tracks[2].keys[0].v[0] == 7, "round trip");

    const char *invalid[] = {
        "", "ZTIMELINE 99\n", "ZTIMELINEbroken\n", "ZTIMELINE 1\nduration nan\n",
        "ZTIMELINE 1\nduration 0\n", "ZTIMELINE 1\nloop 2\n",
        "ZTIMELINE 1\ntrack -1 \"\"\n", "ZTIMELINE 1\ntrack 999 \"\"\n",
        "ZTIMELINE 1\nkey 0 0 0 0 0 0 \"\"\n",
        "ZTIMELINE 1\ntrack 0 \"Mover\"\nkey 0 99 0 0 0 0 \"\"\n",
        "ZTIMELINE 1\ntrack 0 \"Mover\"\nkey 0 0 nan 0 0 0 \"\"\n",
        "ZTIMELINE 1\ntrack 0 \"Mover\"\nkey 0 0 0\n"
    };
    ZTimeline *snapshot = z_alloc(sizeof *snapshot);
    memcpy(snapshot, &ld, sizeof ld);
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        CHECK(z_write_file("invalid.ztimeline", invalid[i], strlen(invalid[i])), "write invalid fixture");
        CHECK(!z_timeline_load(&ld, "invalid.ztimeline"), "reject invalid timeline %zu", i);
        CHECK(!memcmp(snapshot, &ld, sizeof ld), "preserve timeline after failure %zu", i);
    }
    z_free(snapshot);
    char oversized[512];
    int used = snprintf(oversized, sizeof oversized, "ZTIMELINE 1\n");
    for (int i = 0; i <= Z_TL_MAX_TRACKS; ++i)
        used += snprintf(oversized + used, sizeof oversized - (size_t)used, "track 0 \"\"\n");
    CHECK(z_write_file("invalid.ztimeline", oversized, (size_t)used), "write oversized tracks");
    CHECK(!z_timeline_load(&ld, "invalid.ztimeline"), "reject track overflow");
    char *many_keys = z_alloc(8192);
    used = snprintf(many_keys, 8192, "ZTIMELINE 1\ntrack 0 \"\"\n");
    for (int i = 0; i <= Z_TL_MAX_KEYS; ++i)
        used += snprintf(many_keys + used, 8192 - (size_t)used, "key %d 0 0 0 0 0 \"\"\n", i);
    CHECK(z_write_file("invalid.ztimeline", many_keys, (size_t)used), "write oversized keys");
    CHECK(!z_timeline_load(&ld, "invalid.ztimeline"), "reject key overflow");
    z_free(many_keys);

    /* ---- sampling ---- */
    ZScene s; z_scene_init(&s, "t");
    ZEntity mover = z_entity_create(&s, "Mover", 0);
    z_entity_get(&s, mover)->mask |= Z_COMP_SPRITE;
    ZEntity sparks = z_entity_create(&s, "Sparks", 0);
    z_entity_add_particles(z_entity_get(&s, sparks));
    z_entity_get(&s, sparks)->particles.playing = false;
    z_timeline_apply(&s, &ld, 0, 0, 1.0f, false);
    ZEntityData *md = z_entity_get(&s, mover);
    CHECK(NEAR(md->transform.position.x, 5) && NEAR(md->transform.position.y, 10), "linear position at t=1: %g %g", md->transform.position.x, md->transform.position.y);
    CHECK(NEAR(md->sprite.color.g, 1) && NEAR(md->sprite.color.r, 0), "colour at a key");
    z_timeline_apply(&s, &ld, 0, 0, 0.5f, false);
    CHECK(NEAR(z_entity_get(&s, mover)->sprite.color.r, 1.0f), "step interpolation keeps the previous key until the next one");
    z_timeline_apply(&s, &ld, 0, 0, 1.5f, false);
    CHECK(NEAR(z_entity_get(&s, mover)->sprite.color.g, 0.5f) && NEAR(z_entity_get(&s, mover)->sprite.color.b, 0.5f), "linear colour t=1.5");
    z_timeline_apply(&s, &ld, 0, 0, 99.0f, false);
    CHECK(NEAR(z_entity_get(&s, mover)->transform.position.x, 10), "clamps after the last key");
    CHECK(z_particles_count(sparks) == 0, "events do not fire while scrubbing");

    /* ---- component playback + events ---- */
    ZEntity dir = z_entity_create(&s, "Director", 0);
    z_entity_add_timeline(z_entity_get(&s, dir));
    snprintf(z_entity_get(&s, dir)->timeline.asset, 256, "t.ztimeline");
    for (int i = 0; i < 30; i++) z_timelines_update(&s, 1.0f / 30.0f);   /* 1 second */
    CHECK(NEAR(z_entity_get(&s, mover)->transform.position.x, 5), "after 1 s the mover is halfway: %g", z_entity_get(&s, mover)->transform.position.x);
    z_particles_update(&s, 0.0f, false);
    CHECK(z_particles_count(sparks) == 7, "burst event fired once at t=0.5 (%d particles)", z_particles_count(sparks));
    for (int i = 0; i < 60; i++) z_timelines_update(&s, 1.0f / 30.0f);
    CHECK(!z_entity_get(&s, dir)->timeline.playing && NEAR(z_entity_get(&s, mover)->transform.position.x, 10), "non-looping timeline stops at the end");
    z_particles_update(&s, 0.0f, false);
    CHECK(z_particles_count(sparks) == 7, "the burst did not fire again");
    z_scene_save(&s, "t_tl.zscene");
    ZScene s2; z_scene_init(&s2, "x");
    z_scene_load(&s2, "t_tl.zscene");
    bool found = false;
    for (int i = 0; i < s2.count; i++) if (s2.slots[i].alive && (s2.slots[i].mask & Z_COMP_TIMELINE)) found = !strcmp(s2.slots[i].timeline.asset, "t.ztimeline") && s2.slots[i].timeline.play_on_start;
    CHECK(found, "timeline component survives save/load");
    z_scene_free(&s2);
    z_scene_free(&s);
    z_particles_reset();

    /* looping wraps and refires events */
    ld.loop = true;
    z_timeline_save(&ld, "t_loop.ztimeline");
    ZScene ls; z_scene_init(&ls, "l");
    ZEntity sp2 = z_entity_create(&ls, "Sparks", 0);
    z_entity_add_particles(z_entity_get(&ls, sp2));
    z_entity_get(&ls, sp2)->particles.playing = false;
    z_entity_get(&ls, sp2)->particles.max_particles = 1000;
    ZEntity d2 = z_entity_create(&ls, "Director", 0);
    z_entity_add_timeline(z_entity_get(&ls, d2));
    snprintf(z_entity_get(&ls, d2)->timeline.asset, 256, "t_loop.ztimeline");
    for (int i = 0; i < 130; i++) z_timelines_update(&ls, 1.0f / 30.0f);   /* 4.33 s = two full loops + 0.33 */
    z_particles_update(&ls, 0.0f, false);
    CHECK(z_timeline_get("t_loop.ztimeline")->loop && z_entity_get(&ls, d2)->timeline.playing, "looping timeline keeps playing");
    CHECK(z_particles_count(sp2) == 14, "burst fired once per loop (2 loops) -> %d", z_particles_count(sp2));
    z_scene_free(&ls);
    z_particles_reset();

    /* ---- Delay nodes (interpreter) ---- */
    {
        ZGraph g; z_graph_init(&g, "delay");
        z_graph_add_var(&g, "v", 0);
        int st = z_graph_add_node(&g, ZN_ON_START, 0, 0);
        int s1 = z_graph_add_node(&g, ZN_SET_VAR, 0, 0), d1 = z_graph_add_node(&g, ZN_DELAY, 0, 0), s2n = z_graph_add_node(&g, ZN_SET_VAR, 0, 0);
        int d2n = z_graph_add_node(&g, ZN_DELAY, 0, 0), s3 = z_graph_add_node(&g, ZN_SET_VAR, 0, 0);
        z_graph_find_node(&g, s1)->defaults[1] = 1; z_graph_find_node(&g, s2n)->defaults[1] = 2; z_graph_find_node(&g, s3)->defaults[1] = 3;
        z_graph_find_node(&g, d1)->defaults[1] = 0.5f; z_graph_find_node(&g, d2n)->defaults[1] = 0.25f;
        z_graph_connect(&g, st, 0, s1, 0); z_graph_connect(&g, s1, 0, d1, 0); z_graph_connect(&g, d1, 0, s2n, 0);
        z_graph_connect(&g, s2n, 0, d2n, 0); z_graph_connect(&g, d2n, 0, s3, 0);
        z_graph_save(&g, "t_delay.zgraph");
        /* second graph: a delay that gets cancelled by a second Start event */
        ZGraph c; z_graph_init(&c, "cancel");
        z_graph_add_var(&c, "v", 0);
        int e1 = z_graph_add_node(&c, ZN_ON_START, 0, 0), dd = z_graph_add_node(&c, ZN_DELAY, 0, 0), sv = z_graph_add_node(&c, ZN_SET_VAR, 0, 0);
        int e2 = z_graph_add_node(&c, ZN_ON_START, 0, 0), cc = z_graph_add_node(&c, ZN_CANCEL_DELAYS, 0, 0);
        z_graph_find_node(&c, sv)->defaults[1] = 9; z_graph_find_node(&c, dd)->defaults[1] = 0.3f;
        z_graph_connect(&c, e1, 0, dd, 0); z_graph_connect(&c, dd, 0, sv, 0); z_graph_connect(&c, e2, 0, cc, 0);
        z_graph_save(&c, "t_cancel.zgraph");
        z_graph_free(&g); z_graph_free(&c);

        ZScene ds; z_scene_init(&ds, "d");
        ZEntity a = z_entity_create(&ds, "A", 0), b = z_entity_create(&ds, "B", 0);
        z_entity_get(&ds, a)->mask |= Z_COMP_SCRIPT; z_entity_get(&ds, b)->mask |= Z_COMP_SCRIPT;
        snprintf(z_entity_get(&ds, a)->script.graph, 256, "t_delay.zgraph");
        snprintf(z_entity_get(&ds, b)->script.graph, 256, "t_cancel.zgraph");
        ZInput in; memset(&in, 0, sizeof in);
        ZRuntime rt; z_runtime_init(&rt, &ds, &in);
        z_runtime_update(&rt, 0.016f);
        CHECK(NEAR(z_entity_get(&ds, a)->script.vars[0], 1), "before the delay: v = %g", z_entity_get(&ds, a)->script.vars[0]);
        for (int i = 0; i < 28; i++) z_runtime_update(&rt, 0.016f);   /* ~0.46 s */
        CHECK(NEAR(z_entity_get(&ds, a)->script.vars[0], 1), "still waiting at 0.46 s: v = %g", z_entity_get(&ds, a)->script.vars[0]);
        for (int i = 0; i < 6; i++) z_runtime_update(&rt, 0.016f);    /* ~0.56 s */
        CHECK(NEAR(z_entity_get(&ds, a)->script.vars[0], 2), "after 0.5 s: v = %g", z_entity_get(&ds, a)->script.vars[0]);
        for (int i = 0; i < 20; i++) z_runtime_update(&rt, 0.016f);   /* ~0.88 s */
        CHECK(NEAR(z_entity_get(&ds, a)->script.vars[0], 3), "after 0.75 s: v = %g", z_entity_get(&ds, a)->script.vars[0]);
        CHECK(NEAR(z_entity_get(&ds, b)->script.vars[0], 0), "cancelled delay never fires: v = %g", z_entity_get(&ds, b)->script.vars[0]);
        CHECK(rt.timer_count == 0, "no timers left");
        z_entity_destroy(&ds, a);
        z_runtime_free(&rt);
        z_scene_free(&ds);
    }

    z_audio_shutdown();
    printf(failures ? "%d FAILURES\n" : "timeline+delay: all checks passed\n", failures);
    return failures != 0;
}
