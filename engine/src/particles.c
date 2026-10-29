#include "zephyra/particles.h"

#include <stdio.h>

typedef struct Particle {
    ZVec2 pos, vel;
    float age, life, rot, rot_vel;
    float z, vz;
} Particle;

typedef struct State {
    ZEntity e;
    Particle *p;
    int count, cap;
    float accum, last_time;
    uint32_t rng;
    bool started;
} State;

static State *g_states;
static int g_state_count, g_state_cap;

static float rnd(State *s) {
    s->rng = s->rng * 1664525u + 1013904223u;
    return (float)(s->rng >> 8) / 16777216.0f;
}
static float rnd_range(State *s, float a, float b) { return a + (b - a) * rnd(s); }

static State *state_get(ZEntity e, bool create) {
    for (int i = 0; i < g_state_count; i++) if (g_states[i].e == e) return &g_states[i];
    if (!create) return NULL;
    if (g_state_count == g_state_cap) {
        g_state_cap = g_state_cap ? g_state_cap * 2 : 16;
        g_states = z_realloc(g_states, sizeof(State) * (size_t)g_state_cap);
    }
    State *s = &g_states[g_state_count++];
    memset(s, 0, sizeof *s);
    s->e = e;
    s->rng = 0x9E3779B9u ^ (e * 2654435761u);
    return s;
}

static void state_free(int i) {
    z_free(g_states[i].p);
    g_states[i] = g_states[--g_state_count];
}

void z_particles_reset(void) {
    for (int i = 0; i < g_state_count; i++) z_free(g_states[i].p);
    g_state_count = 0;
}

int z_particles_count(ZEntity e) {
    State *s = state_get(e, false);
    return s ? s->count : 0;
}

/* ------------------------------------------------------------------ presets */

const char *z_particles_preset_name(ZParticlePreset p) {
    static const char *names[] = {"Fire", "Smoke", "Sparks", "Explosion", "Snow", "Magic"};
    return p >= 0 && p < Z_PARTICLES_PRESET_COUNT ? names[p] : "";
}

void z_particles_apply_preset(ZParticles *ps, ZParticlePreset preset) {
    char tex[256];
    snprintf(tex, sizeof tex, "%s", ps->texture);
    int layer = ps->layer;
    *ps = (ZParticles){0};
    snprintf(ps->texture, sizeof ps->texture, "%s", tex);
    ps->layer = layer;
    ps->playing = ps->loop = ps->world_space = true;
    ps->max_particles = 500;
    ps->duration = 5;
    ps->angle = 90; ps->spread = 30;
    switch (preset) {
    case Z_PARTICLES_FIRE:
        ps->additive = true; ps->unlit = true; ps->rate = 60; ps->life_min = 0.5f; ps->life_max = 1.0f; ps->speed_min = 0.8f; ps->speed_max = 1.8f;
        ps->spread = 25; ps->radius = 0.15f; ps->gravity = (ZVec2){0, 1.2f}; ps->size_start = 0.35f; ps->size_end = 0.05f;
        ps->color_start = (ZColor){1.0f, 0.65f, 0.15f, 0.9f}; ps->color_end = (ZColor){0.9f, 0.1f, 0.0f, 0.0f};
        break;
    case Z_PARTICLES_SMOKE:
        ps->rate = 15; ps->life_min = 1.5f; ps->life_max = 2.5f; ps->speed_min = 0.3f; ps->speed_max = 0.7f; ps->spread = 40;
        ps->radius = 0.2f; ps->gravity = (ZVec2){0.2f, 0.4f}; ps->size_start = 0.3f; ps->size_end = 1.1f; ps->rot_speed = 25;
        ps->color_start = (ZColor){0.5f, 0.5f, 0.5f, 0.55f}; ps->color_end = (ZColor){0.2f, 0.2f, 0.2f, 0};
        break;
    case Z_PARTICLES_SPARKS:
        ps->additive = true; ps->unlit = true; ps->rate = 40; ps->life_min = 0.3f; ps->life_max = 0.8f; ps->speed_min = 2; ps->speed_max = 5; ps->spread = 70;
        ps->gravity = (ZVec2){0, -6}; ps->size_start = 0.09f; ps->size_end = 0.02f;
        ps->color_start = (ZColor){1, 0.9f, 0.5f, 1}; ps->color_end = (ZColor){1, 0.4f, 0.1f, 0};
        break;
    case Z_PARTICLES_EXPLOSION:
        ps->additive = true; ps->unlit = true; ps->loop = false; ps->auto_destroy = false; ps->rate = 0; ps->burst = 80; ps->duration = 0.1f;
        ps->life_min = 0.4f; ps->life_max = 0.9f; ps->speed_min = 2; ps->speed_max = 7; ps->spread = 360; ps->gravity = (ZVec2){0, -2};
        ps->size_start = 0.3f; ps->size_end = 0.02f;
        ps->color_start = (ZColor){1, 0.8f, 0.3f, 1}; ps->color_end = (ZColor){0.8f, 0.1f, 0, 0};
        break;
    case Z_PARTICLES_SNOW:
        ps->rate = 40; ps->life_min = 4; ps->life_max = 6; ps->speed_min = 0.3f; ps->speed_max = 0.8f; ps->angle = -90; ps->spread = 40;
        ps->radius = 6; ps->gravity = (ZVec2){0.3f, -0.2f}; ps->size_start = 0.1f; ps->size_end = 0.08f; ps->max_particles = 600;
        ps->color_start = (ZColor){1, 1, 1, 0.9f}; ps->color_end = (ZColor){1, 1, 1, 0.2f};
        break;
    default:
        ps->additive = true; ps->unlit = true; ps->rate = 30; ps->life_min = 0.8f; ps->life_max = 1.6f; ps->speed_min = 0.3f; ps->speed_max = 1.0f; ps->spread = 360;
        ps->radius = 0.4f; ps->gravity = (ZVec2){0, 0.5f}; ps->size_start = 0.12f; ps->size_end = 0.0f;
        ps->color_start = (ZColor){0.5f, 0.8f, 1, 1}; ps->color_end = (ZColor){0.7f, 0.3f, 1, 0};
        break;
    }
}

/* --------------------------------------------------------------- simulation */

static void spawn(State *s, const ZParticles *ps, ZMat4 world, int count) {
    float base_rot = atan2f(world.m[1], world.m[0]) * Z_RAD2DEG;
    int cap = ps->max_particles > 0 ? ps->max_particles : 100;
    if (cap > 5000) cap = 5000;
    for (int i = 0; i < count && s->count < cap; i++) {
        if (s->count == s->cap) {
            s->cap = s->cap ? s->cap * 2 : 64;
            s->p = z_realloc(s->p, sizeof(Particle) * (size_t)s->cap);
        }
        Particle *p = &s->p[s->count++];
        if (ps->mode3d) {   /* cone around the local +Y axis, spherical spawn volume, everything in world space */
            float half = ps->spread * 0.5f * Z_DEG2RAD;
            float cz = 1.0f - rnd(s) * (1.0f - cosf(half)), sz = sqrtf(fmaxf(0.0f, 1.0f - cz * cz)), ph = rnd(s) * 2 * Z_PI;
            ZVec3 dl = z_v3(sz * cosf(ph), cz, sz * sinf(ph));
            ZVec3 dw = z_v3_norm(z_mat4_dir3(world, dl));
            float speed3 = rnd_range(s, ps->speed_min, ps->speed_max);
            float u = rnd(s) * 2 - 1, th = rnd(s) * 2 * Z_PI, rr = ps->radius * cbrtf(rnd(s)), sq = sqrtf(fmaxf(0.0f, 1 - u * u));
            p->pos = z_v2(world.m[12] + rr * sq * cosf(th), world.m[13] + rr * u);
            p->z = world.m[14] + rr * sq * sinf(th);
            p->vel = z_v2(dw.x * speed3, dw.y * speed3);
            p->vz = dw.z * speed3;
            p->age = 0;
            p->life = rnd_range(s, ps->life_min, ps->life_max);
            if (p->life < 0.01f) p->life = 0.01f;
            p->rot = rnd(s) * 360.0f; p->rot_vel = ps->rot_speed;
            continue;
        }
        p->z = p->vz = 0;
        float a = (ps->angle + base_rot + (rnd(s) - 0.5f) * ps->spread) * Z_DEG2RAD;
        float speed = rnd_range(s, ps->speed_min, ps->speed_max);
        float ra = rnd(s) * 2 * Z_PI, rr = ps->radius * sqrtf(rnd(s));
        ZVec2 off = z_v2(cosf(ra) * rr, sinf(ra) * rr);
        ZVec2 origin = ps->world_space ? z_v2(world.m[12], world.m[13]) : z_v2(0, 0);
        p->pos = z_v2_add(origin, off);
        p->vel = z_v2(cosf(a) * speed, sinf(a) * speed);
        if (!ps->world_space) p->vel = z_v2_rotate(p->vel, -base_rot * Z_DEG2RAD);   /* local space: stay in emitter frame */
        p->age = 0;
        p->life = rnd_range(s, ps->life_min, ps->life_max);
        if (p->life < 0.01f) p->life = 0.01f;
        p->rot = rnd(s) * 360.0f;
        p->rot_vel = ps->rot_speed;
    }
}

#define MAX_DEATHS 256
typedef struct Deaths { ZVec2 pos[MAX_DEATHS]; int count; } Deaths;

static void step_state(State *s, const ZParticles *ps, float dt, ZMat4 world, Deaths *deaths) {
    for (int i = 0; i < s->count;) {
        Particle *p = &s->p[i];
        p->age += dt;
        if (p->age >= p->life) {
            if (deaths && ps->sub_emitter[0] && deaths->count < MAX_DEATHS)
                deaths->pos[deaths->count++] = ps->world_space ? p->pos : z_mat4_point(world, p->pos);
            *p = s->p[--s->count];
            continue;
        }
        p->vel = z_v2_add(p->vel, z_v2_mul(ps->gravity, dt));
        p->vz += ps->gravity_z * dt;
        p->z += p->vz * dt;
        p->pos = z_v2_add(p->pos, z_v2_mul(p->vel, dt));
        if (ps->floor_enabled && ps->world_space && p->pos.y < ps->floor_y && p->vel.y < 0) {
            p->pos.y = ps->floor_y;
            p->vel.y = -p->vel.y * z_clamp(ps->bounce, 0, 1);
            p->vel.x *= 0.8f;
        }
        p->rot += p->rot_vel * dt;
        i++;
    }
}

void z_particles_burst(ZScene *scene, ZEntity e, int count) {
    ZEntityData *d = z_entity_get(scene, e);
    if (d && (d->mask & Z_COMP_PARTICLES)) d->particles.pending_burst += count;
}

void z_particles_restart(ZScene *scene, ZEntity e) {
    ZEntityData *d = z_entity_get(scene, e);
    if (!d || !(d->mask & Z_COMP_PARTICLES)) return;
    State *s = state_get(e, false);
    if (s) { s->count = 0; s->accum = 0; s->started = false; }
    d->particles.time = 0;
    d->particles.playing = true;
}

void z_particles_update(ZScene *scene, float dt, bool allow_destroy) {
    ZEntity dead[64];
    int ndead = 0;
    for (int i = 0; i < scene->count; i++) {
        ZEntityData *d = &scene->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_PARTICLES)) continue;
        ZEntity e = z_entity_handle(d, i);
        ZParticles *ps = &d->particles;
        bool active = z_entity_active_in_hierarchy(scene, e);
        State *s = state_get(e, active && (ps->playing || ps->pending_burst > 0));
        if (!s) continue;
        ZMat4 world = z_entity_world_matrix(scene, e);
        if (active) {
            if (ps->playing) {
                if (!s->started) { s->started = true; spawn(s, ps, world, ps->burst); }
                ps->time += dt;
                if (ps->time >= ps->duration && ps->duration > 0) {
                    if (ps->loop) { ps->time = fmodf(ps->time, ps->duration); spawn(s, ps, world, ps->burst); }
                    else ps->playing = false;
                }
                if (ps->playing && ps->rate > 0) {
                    s->accum += ps->rate * dt;
                    int n = (int)s->accum;
                    s->accum -= (float)n;
                    spawn(s, ps, world, n);
                }
            }
            if (ps->pending_burst > 0) { spawn(s, ps, world, ps->pending_burst); ps->pending_burst = 0; }
        }
        Deaths deaths = {{{0}}, 0};
        step_state(s, ps, dt, world, &deaths);
        if (deaths.count > 0) {
            ZEntity sub = z_scene_find_name(scene, ps->sub_emitter);
            ZEntityData *sd = z_entity_get(scene, sub);
            if (sd && (sd->mask & Z_COMP_PARTICLES) && sub != e) {
                State *ss = state_get(sub, true);
                ZMat4 sw = z_entity_world_matrix(scene, sub);
                int per = ps->sub_count > 0 ? ps->sub_count : 5;
                for (int k = 0; k < deaths.count; k++) {
                    ZMat4 at = sw;
                    at.m[12] = deaths.pos[k].x; at.m[13] = deaths.pos[k].y;
                    ss = state_get(sub, true);
                    spawn(ss, &sd->particles, at, per);
                    ss->started = true;
                }
            }
        }
        if (allow_destroy && ps->auto_destroy && !ps->playing && s->count == 0 && s->started && ndead < 64) dead[ndead++] = e;
    }
    for (int i = 0; i < ndead; i++) z_entity_destroy(scene, dead[i]);
    for (int i = g_state_count - 1; i >= 0; i--)   /* drop state of vanished entities */
        if (!z_entity_valid(scene, g_states[i].e)) state_free(i);
}

bool z_particles_position(ZEntity e, int index, ZVec2 *out) {
    State *s = state_get(e, false);
    if (!s || index < 0 || index >= s->count) return false;
    *out = s->p[index].pos;
    return true;
}

int z_particles_quads3d(const ZScene *scene, ZEntity e, ZParticleQuad **out) {
    const ZEntityData *d = z_entity_get_const(scene, e);
    State *s = state_get(e, false);
    *out = NULL;
    if (!d || !s || !s->count || !d->particles.mode3d) return 0;
    const ZParticles *ps = &d->particles;
    ZParticleQuad *q = z_alloc(sizeof(ZParticleQuad) * (size_t)s->count);
    for (int i = 0; i < s->count; i++) {
        const Particle *p = &s->p[i];
        float t = p->age / p->life;
        q[i].pos = z_v3(p->pos.x, p->pos.y, p->z);
        q[i].size = z_lerp(ps->size_start, ps->size_end, t);
        q[i].rot = p->rot * Z_DEG2RAD;
        q[i].color = (ZColor){z_lerp(ps->color_start.r, ps->color_end.r, t), z_lerp(ps->color_start.g, ps->color_end.g, t), z_lerp(ps->color_start.b, ps->color_end.b, t), z_lerp(ps->color_start.a, ps->color_end.a, t)};
    }
    *out = q;
    return s->count;
}

void z_particles_render(const ZScene *scene, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(scene, e);
    State *s = state_get(e, false);
    if (!d || !s || !s->count || d->particles.mode3d) return;
    const ZParticles *ps = &d->particles;
    const ZTexture *tex = ps->texture[0] ? z_texture_cache_get(ps->texture) : NULL;
    ZMat4 world = z_entity_world_matrix(scene, e);
    z_draw_set_blend(ps->additive ? Z_BLEND_ADDITIVE : Z_BLEND_ALPHA);
    for (int i = 0; i < s->count; i++) {
        const Particle *p = &s->p[i];
        float t = p->age / p->life;
        ZColor c = {z_lerp(ps->color_start.r, ps->color_end.r, t), z_lerp(ps->color_start.g, ps->color_end.g, t),
                    z_lerp(ps->color_start.b, ps->color_end.b, t), z_lerp(ps->color_start.a, ps->color_end.a, t)};
        float size = z_lerp(ps->size_start, ps->size_end, t);
        ZMat4 m = z_mat4_trs(p->pos, p->rot * Z_DEG2RAD, z_v2(1, 1));
        if (!ps->world_space) m = z_mat4_mul(world, m);
        z_draw_sprite(tex, m, z_v2(size, size), c, (ZRect){0, 0, 1, 1}, false, false);
    }
    z_draw_set_blend(Z_BLEND_ALPHA);
}
