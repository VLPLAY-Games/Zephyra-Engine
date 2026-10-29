/* Particle sub-emitters and floor bounce. */
#include <stdio.h>
#include "zephyra/particles.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

int main(void) {
    ZScene s; z_scene_init(&s, "t");
    ZEntity main_e = z_entity_create(&s, "Rocket", 0), sub_e = z_entity_create(&s, "Spark", 0);
    ZEntityData *m = z_entity_get(&s, main_e), *sd = z_entity_get(&s, sub_e);
    z_entity_add_particles(m); z_entity_add_particles(sd);
    ZParticles *mp = &m->particles, *sp = &sd->particles;
    mp->playing = true; mp->loop = true; mp->rate = 0; mp->burst = 1; mp->duration = 0.01f;
    mp->life_min = mp->life_max = 0.3f; mp->speed_min = mp->speed_max = 0; mp->gravity = (ZVec2){0, 0}; mp->radius = 0;
    mp->world_space = true; mp->max_particles = 1;
    snprintf(mp->sub_emitter, sizeof mp->sub_emitter, "Spark"); mp->sub_count = 7;
    m->transform.position = (ZVec2){5, 2};
    sp->playing = false; sp->rate = 0; sp->burst = 0; sp->world_space = true; sp->life_min = sp->life_max = 5; sp->speed_min = sp->speed_max = 0; sp->max_particles = 100;
    mp->loop = false; mp->duration = 0.01f;
    z_particles_reset();
    for (int i = 0; i < 40; i++) z_particles_update(&s, 0.016f, false);   /* 0.64 s: the one rocket particle (0.3 s) has died */
    CHECK(z_particles_count(main_e) == 0, "rocket particle died: %d", z_particles_count(main_e));
    CHECK(z_particles_count(sub_e) == 7, "sub-emitter emitted 7 particles, got %d", z_particles_count(sub_e));

    /* floor bounce */
    ZEntity f = z_entity_create(&s, "Ball", 0);
    ZEntityData *fd = z_entity_get(&s, f);
    z_entity_add_particles(fd);
    ZParticles *fp = &fd->particles;
    fp->playing = true; fp->loop = false; fp->rate = 0; fp->burst = 1; fp->duration = 0.01f; fp->world_space = true;
    fp->life_min = fp->life_max = 10; fp->speed_min = fp->speed_max = 0; fp->gravity = (ZVec2){0, -10}; fp->radius = 0; fp->max_particles = 1;
    fp->floor_enabled = true; fp->floor_y = 0; fp->bounce = 0.6f;
    fd->transform.position = (ZVec2){0, 2};
    float min_y = 1e9f;
    int ok_count = 0;
    bool bounced = false;
    for (int i = 0; i < 300; i++) {
        z_particles_update(&s, 0.016f, false);
        ok_count += z_particles_count(f);
        ZVec2 pp;
        if (z_particles_position(f, 0, &pp)) { min_y = fminf(min_y, pp.y); if (min_y <= 0.0f) bounced |= pp.y > 0.05f; }
    }
    CHECK(min_y >= 0.0f && bounced, "the particle never goes below the floor (min y %f) and keeps bouncing", min_y);
    CHECK(ok_count == 300, "ball particle alive for the whole test");
    z_scene_save(&s, "psub.zscene");
    ZScene l; z_scene_init(&l, "x");
    z_scene_load(&l, "psub.zscene");
    const ZParticles *lp = &z_entity_get_const(&l, z_scene_find_name(&l, "Rocket"))->particles;
    const ZParticles *lf = &z_entity_get_const(&l, z_scene_find_name(&l, "Ball"))->particles;
    CHECK(!strcmp(lp->sub_emitter, "Spark") && lp->sub_count == 7 && lf->floor_enabled && lf->bounce == 0.6f, "round trip");
    {   /* normal map and light softness persist */
        ZEntity sp = z_entity_create(&s, "Normal", 0);
        ZEntityData *spd = z_entity_get(&s, sp);
        spd->mask |= Z_COMP_SPRITE; spd->sprite.pixels_per_unit = 100;
        snprintf(spd->sprite.texture, sizeof spd->sprite.texture, "a b.png");
        snprintf(spd->sprite.normal_map, sizeof spd->sprite.normal_map, "n m.png");
        ZEntity li = z_entity_create(&s, "Lamp", 0);
        z_entity_add_light(z_entity_get(&s, li), Z_LIGHT_POINT);
        z_entity_get(&s, li)->light.softness = 0.35f; z_entity_get(&s, li)->light.shadows = true;
        z_scene_save(&s, "psub.zscene");
        ZScene l2; z_scene_init(&l2, "y");
        z_scene_load(&l2, "psub.zscene");
        const ZEntityData *a = z_entity_get_const(&l2, z_scene_find_name(&l2, "Normal")), *b = z_entity_get_const(&l2, z_scene_find_name(&l2, "Lamp"));
        CHECK(!strcmp(a->sprite.texture, "a b.png") && !strcmp(a->sprite.normal_map, "n m.png"), "texture and normal map round trip");
        CHECK(b->light.softness == 0.35f && b->light.shadows, "light softness round trip");
        z_scene_free(&l2);
    }
    remove("psub.zscene");
    z_scene_free(&s); z_scene_free(&l);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("particle tests passed\n");
    return 0;
}
