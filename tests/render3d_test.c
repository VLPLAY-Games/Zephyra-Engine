/* 3D data: matrices, primitives, OBJ, picking maths, 3D transforms and scene round trip (no GL needed). */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-3f)

int main(void) {
    { /* matrices */
        ZMat4 m = z_mat4_trs3(z_v3(1, 2, 3), z_v3(20, 35, 50), z_v3(1.5f, 2, 0.5f));
        ZMat4 inv = z_mat4_inverse(m), id = z_mat4_mul(m, inv), ia = z_mat4_inverse_affine(m);
        float err = 0, err2 = 0;
        for (int i = 0; i < 16; i++) { err = fmaxf(err, fabsf(id.m[i] - (i % 5 == 0 ? 1.0f : 0.0f))); err2 = fmaxf(err2, fabsf(ia.m[i] - inv.m[i])); }
        CHECK(err < 1e-4f && err2 < 1e-4f, "inverse: %g, affine vs general: %g", err, err2);
        ZVec3 p, e, s;
        z_mat4_decompose(m, &p, &e, &s);
        CHECK(NEAR(p.x, 1) && NEAR(p.z, 3) && NEAR(e.x, 20) && NEAR(e.y, 35) && NEAR(e.z, 50) && NEAR(s.x, 1.5f) && NEAR(s.y, 2) && NEAR(s.z, 0.5f), "decompose: %g %g %g / %g %g %g", e.x, e.y, e.z, s.x, s.y, s.z);
        ZMat4 pm = z_mat4_perspective(60 * Z_DEG2RAD, 2.0f, 0.1f, 100);
        ZMat4 vp = z_mat4_mul(pm, z_mat4_look_at(z_v3(0, 0, 5), z_v3(0, 0, 0), z_v3(0, 1, 0)));
        float cx = vp.m[0] * 0 + vp.m[12], cw = vp.m[15];
        CHECK(NEAR(cx / cw, 0) && cw > 4.9f, "the origin projects to the screen centre");
        ZVec3 off = z_v3(1, 0, 0);
        float x = (vp.m[0] * off.x + vp.m[12]) / (vp.m[3] * off.x + vp.m[15]);
        CHECK(x > 0, "a point to the right projects right of centre (%f)", x);
        /* 2D matrices are untouched: the old trs and the 3D one agree */
        ZMat4 a2 = z_mat4_trs(z_v2(3, 4), 0.7f, z_v2(2, 3)), a3 = z_mat4_trs3(z_v3(3, 4, 0), z_v3(0, 0, 0.7f * Z_RAD2DEG), z_v3(2, 3, 1));
        float d2 = 0;
        for (int i = 0; i < 16; i++) d2 = fmaxf(d2, fabsf(a2.m[i] - a3.m[i]));
        CHECK(d2 < 1e-4f, "2D and 3D TRS agree for planar transforms: %g", d2);
    }
    { /* primitives: every triangle winds counter-clockwise around its normal, bounds are as documented */
        for (int i = 0; i < z_mesh_primitive_count(); i++) {
            char name[64];
            snprintf(name, sizeof name, "primitive:%s", z_mesh_primitive_name(i));
            const ZMesh *m = z_mesh_get(name);
            CHECK(m && m->vertex_count > 3 && m->index_count >= 6, "%s exists", name);
            if (!m) continue;
            int bad = 0;
            for (int t = 0; t + 2 < m->index_count; t += 3) {
                const ZVertex3 *a = &m->verts[m->indices[t]], *b = &m->verts[m->indices[t + 1]], *c = &m->verts[m->indices[t + 2]];
                ZVec3 n = z_v3_cross(z_v3(b->pos[0] - a->pos[0], b->pos[1] - a->pos[1], b->pos[2] - a->pos[2]), z_v3(c->pos[0] - a->pos[0], c->pos[1] - a->pos[1], c->pos[2] - a->pos[2]));
                if (z_v3_len(n) < 1e-6f) continue;   /* degenerate pole triangles */
                if (z_v3_dot(n, z_v3(a->normal[0], a->normal[1], a->normal[2])) <= 0) bad++;
            }
            CHECK(bad == 0, "%s: %d triangles wind against their normal", name, bad);
        }
        const ZMesh *cube = z_mesh_get("primitive:cube"), *caps = z_mesh_get("primitive:capsule"), *sph = z_mesh_get("primitive:sphere");
        CHECK(NEAR(cube->bounds_min.x, -0.5f) && NEAR(cube->bounds_max.z, 0.5f) && cube->vertex_count == 24 && cube->index_count == 36, "cube");
        CHECK(NEAR(caps->bounds_max.y, 1.0f) && NEAR(caps->bounds_min.y, -1.0f) && NEAR(sph->bounds_max.x, 0.5f), "capsule height 2, sphere diameter 1");
        CHECK(z_mesh_get("primitive:nope") == NULL, "unknown primitive");
        float t = z_mesh_raycast(cube, z_v3(0, 0, 5), z_v3(0, 0, -1));
        CHECK(NEAR(t, 4.5f), "ray hits the cube front at 4.5, got %f", t);
        CHECK(z_mesh_raycast(cube, z_v3(2, 0, 5), z_v3(0, 0, -1)) < 0, "ray beside the cube misses");
        t = z_mesh_raycast(sph, z_v3(0, 5, 0), z_v3(0, -1, 0));
        CHECK(t > 4.45f && t < 4.51f, "ray hits the sphere top: %f", t);
    }
    { /* OBJ: a quad with negative indices and no normals */
        const char *obj = "# test\nv 0 0 0\nv 2 0 0\nv 2 2 0\nv 0 2 0\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nf 1/1 2/2 3/3 4/4\nf -4 -3 -2\n";
        z_write_file("quad.obj", obj, strlen(obj));
        const ZMesh *m = z_mesh_get("quad.obj");
        CHECK(m && m->index_count == 9 && m->vertex_count == 7, "obj: %d vertices %d indices", m ? m->vertex_count : 0, m ? m->index_count : 0);
        if (m) CHECK(NEAR(m->verts[0].normal[2], 1.0f) && NEAR(m->bounds_max.x, 2.0f), "flat normals computed, bounds");
        remove("quad.obj");
    }
    { /* scene: 3D transform, camera, light, mesh, hierarchy and round trip */
        ZScene s; z_scene_init(&s, "t");
        ZEntity cam = z_entity_create(&s, "Camera", 0);
        ZEntityData *cd = z_entity_get(&s, cam);
        cd->mask |= Z_COMP_CAMERA; cd->camera.primary = true; cd->camera.ortho_size = 5;
        z_camera_defaults(&cd->camera);
        CHECK(!z_scene_is_3d(&s), "orthographic camera = 2D scene");
        cd->camera.perspective = true; cd->camera.fov = 70;
        cd->transform.z = 6; cd->transform.rot_x = -10;
        CHECK(z_scene_is_3d(&s), "perspective camera = 3D scene");
        ZEntity parent = z_entity_create(&s, "Parent", 0), child = z_entity_create(&s, "Child", parent);
        ZEntityData *pd = z_entity_get(&s, parent), *chd = z_entity_get(&s, child);
        pd->transform.position = (ZVec2){1, 0}; pd->transform.z = 2; pd->transform.rot_y = 90;
        z_entity_add_mesh(chd, "primitive:sphere");
        chd->transform.position = (ZVec2){0, 0}; chd->transform.z = -3;   /* 3 units forward along the parent's local -Z ... */
        ZVec3 wp = z_entity_world_position3(&s, child);
        CHECK(NEAR(wp.x, -2) && NEAR(wp.z, 2), "child follows a parent rotated 90 deg about Y: (%f, %f, %f)", wp.x, wp.y, wp.z);
        z_entity_set_world_position3(&s, child, z_v3(5, 1, 5));
        wp = z_entity_world_position3(&s, child);
        CHECK(NEAR(wp.x, 5) && NEAR(wp.y, 1) && NEAR(wp.z, 5), "set world position 3D");
        z_entity_set_parent(&s, child, Z_NULL_ENTITY, Z_NULL_ENTITY, true);
        wp = z_entity_world_position3(&s, child);
        CHECK(NEAR(wp.x, 5) && NEAR(wp.z, 5) && NEAR(z_entity_get(&s, child)->transform.z, 5), "unparenting keeps the world position");
        ZEntity sun = z_entity_create(&s, "Sun", 0);
        z_entity_add_light(z_entity_get(&s, sun), Z_LIGHT_DIRECTIONAL);
        z_entity_get(&s, sun)->light.shadows = true;
        ZMeshRenderer *mr = &z_entity_get(&s, child)->mesh;
        mr->metallic = 0.8f; mr->roughness = 0.2f; mr->color = (ZColor){1, 0.5f, 0.25f, 0.9f}; mr->double_sided = true;
        snprintf(mr->texture, sizeof mr->texture, "a b.png"); snprintf(mr->normal_map, sizeof mr->normal_map, "n.png");
        z_scene_save(&s, "r3d.zscene");
        ZScene l; z_scene_init(&l, "x");
        CHECK(z_scene_load(&l, "r3d.zscene"), "load");
        const ZEntityData *lc = z_entity_get_const(&l, z_scene_find_name(&l, "Child")), *lcam = z_entity_get_const(&l, z_scene_find_name(&l, "Camera")), *ls = z_entity_get_const(&l, z_scene_find_name(&l, "Sun"));
        CHECK(lc && (lc->mask & Z_COMP_MESH) && lc->mesh.metallic == 0.8f && lc->mesh.double_sided && !strcmp(lc->mesh.texture, "a b.png") && !strcmp(lc->mesh.normal_map, "n.png") &&
              !strcmp(lc->mesh.mesh, "primitive:sphere") && lc->mesh.color.a == 0.9f && lc->transform.z == 5, "mesh and transform round trip");
        CHECK(lcam->camera.perspective && lcam->camera.fov == 70 && lcam->transform.rot_x == -10 && lcam->transform.z == 6, "camera round trip");
        CHECK(ls->light.type == Z_LIGHT_DIRECTIONAL && ls->light.shadows, "light round trip");
        ZEntity dup = z_entity_duplicate(&s, child);
        CHECK(z_entity_get(&s, dup)->mesh.roughness == 0.2f && z_entity_get(&s, dup)->transform.z == 5, "duplicate keeps mesh and z");
        /* picking */
        z_entity_set_world_position3(&s, child, z_v3(0, 0, 0));
        float dist;
        ZEntity hit = z_scene_pick_mesh(&s, z_v3(0, 0, 10), z_v3(0, 0, -1), &dist);
        CHECK(hit != Z_NULL_ENTITY && NEAR(dist, 9.5f), "pick ray: %f", dist);
        ZVec3 lo, hi;
        CHECK(z_entity_mesh_bounds(&s, child, &lo, &hi) && NEAR(lo.x, -0.5f) && NEAR(hi.y, 0.5f), "world bounds");
        remove("r3d.zscene");
        z_scene_free(&s); z_scene_free(&l);
    }
    z_mesh_cache_clear();
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("3D data tests passed\n");
    return 0;
}
