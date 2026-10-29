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
    { /* 3D emitter: particles fly along the emitter's local +Y, gravity_z pulls on Z, quads come out in world space */
        ZScene s3; z_scene_init(&s3, "t");
        ZEntity em = z_entity_create(&s3, "Fountain", 0);
        ZEntityData *ed = z_entity_get(&s3, em);
        z_entity_add_particles(ed);
        ZParticles *p3 = &ed->particles;
        p3->mode3d = true; p3->playing = true; p3->loop = true; p3->rate = 0; p3->burst = 20; p3->duration = 100;
        p3->life_min = p3->life_max = 5; p3->speed_min = p3->speed_max = 4; p3->spread = 0; p3->radius = 0; p3->gravity = (ZVec2){0, 0}; p3->gravity_z = 0;
        p3->max_particles = 50; p3->size_start = p3->size_end = 0.5f;
        ed->transform.rot_x = 90; ed->transform.z = 1.0f;     /* local +Y becomes world +Z */
        ed->transform.position = (ZVec2){2, 3};
        z_particles_reset();
        for (int i = 0; i < 30; i++) z_particles_update(&s3, 0.016f, false);
        ZParticleQuad *q;
        int n3 = z_particles_quads3d(&s3, em, &q);
        CHECK(n3 == 20, "20 particles, got %d", n3);
        float t = 30 * 0.016f;
        CHECK(n3 > 0 && fabsf(q[0].pos.x - 2) < 1e-3f && fabsf(q[0].pos.y - 3) < 1e-3f && fabsf(q[0].pos.z - (1.0f + 4 * t)) < 0.05f, "flies along world +Z: z=%f", q[0].pos.z);
        z_free(q);
        p3->gravity_z = -10;
        z_particles_restart(&s3, em);
        for (int i = 0; i < 40; i++) z_particles_update(&s3, 0.016f, false);
        n3 = z_particles_quads3d(&s3, em, &q);
        float tt = 40 * 0.016f;
        CHECK(n3 > 0 && q[0].pos.z < 1.0f + 4 * tt - 1.0f, "gravity_z bends the path: z=%f", n3 ? q[0].pos.z : 0);
        z_free(q);
        p3->spread = 60; p3->speed_min = p3->speed_max = 5;
        z_particles_restart(&s3, em);
        z_particles_update(&s3, 0.016f, false);
        n3 = z_particles_quads3d(&s3, em, &q);
        int spread_ok = 0;
        for (int i = 0; i < n3; i++) { ZVec3 d = z_v3_sub(q[i].pos, z_v3(2, 3, 1)); float l = z_v3_len(d); if (l > 0.01f && d.z / l > cosf(31 * Z_DEG2RAD) - 0.001f) spread_ok++; }
        CHECK(n3 == 20 && spread_ok == 20, "a 60 degree cone keeps every particle within 30 degrees of the axis (%d / %d)", spread_ok, n3);
        z_free(q);
        z_scene_save(&s3, "p3.zscene");
        ZScene l3; z_scene_init(&l3, "x");
        z_scene_load(&l3, "p3.zscene");
        const ZParticles *lp3 = &z_entity_get_const(&l3, z_scene_find_name(&l3, "Fountain"))->particles;
        CHECK(lp3->mode3d && lp3->gravity_z == -10, "3D particle settings round trip");
        remove("p3.zscene");
        z_scene_free(&s3); z_scene_free(&l3);
    }
    z_scene_free(&s); z_scene_free(&l);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("particle tests passed\n");
    return 0;
}
