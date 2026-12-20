/* Copy this folder to <project>/Assets/Gameplay, then generate the start scene. */
#include "zephyra/zephyra.h"
#include <stdio.h>
int main(int argc, char **argv) {
    ZScene s;
    z_scene_init(&s, "Input and animation 3D");
    s.lighting3d.ssao = false;
    for (int i = 0; i < 2; i++) {
        ZEntity e = z_entity_create(&s, i ? "Tall rig" : "Short rig", 0);
        ZEntityData *d = z_entity_get(&s, e);
        z_entity_add_mesh(d, i ? "Assets/Gameplay/TallCharacter.gltf" : "Assets/Gameplay/Character.gltf");
        d->transform.position.x = i ? .8f : -.8f;
        d->mesh.unlit = true;
        snprintf(d->mesh.animator3d.controller, 256, "%s",
                 i ? "Assets/Gameplay/RetargetLocomotion.zanim3d" : "Assets/Gameplay/Locomotion.zanim3d");
        d->mesh.animator3d.parameters[0] = 1;
        d->mesh.animator3d.parameter_overrides = 1;
    }
    ZEntity camera = z_entity_create(&s, "Camera", 0);
    ZEntityData *d = z_entity_get(&s, camera);
    d->mask |= Z_COMP_CAMERA;
    d->camera.primary = true;
    d->camera.perspective = true;
    d->camera.fov = 50;
    d->camera.near_clip = .1f;
    d->camera.far_clip = 100;
    d->camera.clear_color = (ZColor){.025f, .035f, .055f, 1};
    d->transform.position.y = 1.5f;
    d->transform.z = 7;
    bool ok = z_scene_save(&s, argc > 1 ? argv[1] : "examples/gameplay/Demo.zscene");
    z_scene_free(&s);
    return ok ? 0 : 1;
}
