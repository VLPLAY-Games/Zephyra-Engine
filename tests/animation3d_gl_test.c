#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <stdio.h>
static int failures;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)
static unsigned char gpu[160 * 160 * 4], cpu[160 * 160 * 4];
static void draw(ZScene *s, ZRenderView3D *v, unsigned char *out) {
    z_render3d_scene(s, v, 160, 160);
    glReadPixels(0, 0, 160, 160, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK(glGetError() == 0);
}
int main(int argc, char **argv) {
    if (argc < 2)
        return 1;
    ZWindow *w = z_window_create("3D animation GPU reference", 160, 160);
    if (!w)
        return 77;
    CHECK(z_renderer_init());
    ZRenderTarget rt = {0};
    CHECK(z_rt_create(&rt, 160, 160));
    z_rt_bind(&rt, 160, 160);
    ZScene s;
    z_scene_init(&s, "GPU skin");
    s.lighting3d.ssao = false;
    ZEntity e = z_entity_create(&s, "Animated", 0);
    ZEntityData *d = z_entity_get(&s, e);
    char path[512];
    snprintf(path, sizeof path, "%s/examples/gameplay/Character.gltf", argv[1]);
    z_entity_add_mesh(d, path);
    snprintf(d->mesh.animator3d.controller, 256, "%s/examples/gameplay/Locomotion.zanim3d", argv[1]);
    d->mesh.unlit = true;
    d->mesh.cast_shadow = false;
    CHECK(z_anim3d_set_parameter(&s, e, "Speed", 1));
    z_models_update(&s, .25f);
    const ZModel *m = z_model_get(path);
    CHECK(m != NULL);
    ZMat4 nodes[8], joints[64];
    CHECK(z_anim3d_entity_world(&s, e, m, nodes));
    z_model_skin_matrices(m, 0, nodes, joints);
    ZVec3 positions[8];
    CHECK(z_pose3_skin_cpu(m->parts[0].mesh, joints, 4, positions));
    FILE *obj = fopen("animation3d-reference.obj", "wb");
    CHECK(obj != NULL);
    if (obj) {
        for (int i = 0; i < 8; i++)
            fprintf(obj, "v %.9g %.9g %.9g\n", positions[i].x, positions[i].y, positions[i].z);
        const ZMesh *mesh = m->parts[0].mesh;
        for (int i = 0; i < mesh->index_count; i += 3)
            fprintf(obj, "f %u %u %u\n", mesh->indices[i] + 1, mesh->indices[i + 1] + 1, mesh->indices[i + 2] + 1);
        fclose(obj);
    }
    ZRenderView3D view = {0};
    view.view = z_mat4_look_at(z_v3(0, 1, 5), z_v3(0, 1, 0), z_v3(0, 1, 0));
    view.proj = z_mat4_perspective(45 * Z_DEG2RAD, 1, .1f, 30);
    view.eye = z_v3(0, 1, 5);
    view.clear = (ZColor){0, 0, 0, 1};
    view.exposure = 1;
    draw(&s, &view, gpu);
    CHECK(z_render3d_stats().shader_errors == 0);
    d->active = false;
    ZEntity reference = z_entity_create(&s, "CPU reference", 0);
    ZEntityData *r = z_entity_get(&s, reference);
    z_entity_add_mesh(r, "animation3d-reference.obj");
    r->mesh.unlit = true;
    r->mesh.cast_shadow = false;
    r->mesh.double_sided = true;
    r->mesh.color = m->parts[0].mat.color;
    draw(&s, &view, cpu);
    int mismatches = 0, lit = 0;
    for (int i = 0; i < 160 * 160; i++) {
        if (gpu[i * 4 + 1] > 40)
            lit++;
        for (int k = 0; k < 3; k++)
            if (abs((int)gpu[i * 4 + k] - (int)cpu[i * 4 + k]) > 2) {
                mismatches++;
                break;
            }
    }
    CHECK(lit > 100);
    CHECK(mismatches < 8);
    printf("CPU/GPU skin reference: %d lit pixels, %d mismatches\n", lit, mismatches);
    z_scene_free(&s);
    z_render3d_shutdown();
    z_mesh_cache_clear();
    z_rt_destroy(&rt);
    z_renderer_shutdown();
    z_window_destroy(w);
    remove("animation3d-reference.obj");
    return failures ? 1 : 0;
}
