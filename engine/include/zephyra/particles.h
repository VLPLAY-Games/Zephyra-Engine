/* Zephyra Engine - 2D particle systems. */
#ifndef ZEPHYRA_PARTICLES_H
#define ZEPHYRA_PARTICLES_H

#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum ZParticlePreset { Z_PARTICLES_FIRE, Z_PARTICLES_SMOKE, Z_PARTICLES_SPARKS, Z_PARTICLES_EXPLOSION,
                               Z_PARTICLES_SNOW, Z_PARTICLES_MAGIC, Z_PARTICLES_PRESET_COUNT } ZParticlePreset;
const char *z_particles_preset_name(ZParticlePreset p);
void z_particles_apply_preset(ZParticles *ps, ZParticlePreset p);

/* Advances every emitter and its live particles. With allow_destroy, entities of finished
 * auto-destroy emitters are removed from the scene. Call once per frame (runtime or editor preview). */
void z_particles_update(ZScene *scene, float dt, bool allow_destroy);
void z_particles_burst(ZScene *scene, ZEntity e, int count);
void z_particles_restart(ZScene *scene, ZEntity e);   /* clears live particles, resets the emitter clock, plays */
void z_particles_reset(void);                         /* drops all runtime particle state */
int  z_particles_count(ZEntity e);                    /* live particles of an emitter */
bool z_particles_position(ZEntity e, int index, ZVec2 *out);   /* world position of a live particle (world-space emitters) */
typedef struct ZParticleQuad { ZVec3 pos; float size, rot; ZColor color; } ZParticleQuad;
/* Live particles of a 3D emitter as camera-facing quads (world space). Free the result with z_free. Returns the count. */
int z_particles_quads3d(const ZScene *scene, ZEntity e, ZParticleQuad **out);
void z_particles_render(const ZScene *scene, ZEntity e);

#ifdef __cplusplus
}
#endif
#endif
