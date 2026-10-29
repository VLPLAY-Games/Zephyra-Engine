/* glTF: embedded buffers, hierarchy, skinning and keyframe animation, GLB container, cache. */
#include <stdio.h>
#include "zephyra/zephyra.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 2e-3f)

static unsigned char buf[2048];
static size_t blen;
static size_t push(const void *d, size_t n) { size_t at = blen; memcpy(buf + blen, d, n); blen += n; while (blen % 4) buf[blen++] = 0; return at; }

static char *b64(const unsigned char *d, size_t n) {
    static const char *T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *o = malloc(n / 3 * 4 + 8);
    size_t k = 0;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)d[i] << 16 | (i + 1 < n ? (unsigned)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0u);
        o[k++] = T[v >> 18]; o[k++] = T[(v >> 12) & 63]; o[k++] = i + 1 < n ? T[(v >> 6) & 63] : '='; o[k++] = i + 2 < n ? T[v & 63] : '=';
    }
    o[k] = 0;
    return o;
}

int main(void) {
    /* a bar from x=0 to x=2: bone 0 at the origin holds the left vertices, bone 1 at (2,0,0) the right ones */
    float pos[12] = {0, 0, 0, 0, 1, 0, 2, 0, 0, 2, 1, 0};
    unsigned char joints[16] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    float weights[16] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    unsigned short idx[6] = {0, 2, 1, 1, 2, 3};
    float ibm[32];
    memset(ibm, 0, sizeof ibm);
    ibm[0] = ibm[5] = ibm[10] = ibm[15] = 1;
    ibm[16] = ibm[21] = ibm[26] = ibm[31] = 1; ibm[28] = -2;   /* inverse bind of bone 1: translate(-2,0,0) */
    float times[2] = {0, 1};
    float s = sqrtf(0.5f);
    float rots[8] = {0, 0, 0, 1, 0, 0, s, s};   /* identity -> 90 degrees about Z */
    size_t o_pos = push(pos, sizeof pos), o_j = push(joints, sizeof joints), o_w = push(weights, sizeof weights), o_i = push(idx, sizeof idx);
    size_t o_ibm = push(ibm, sizeof ibm), o_t = push(times, sizeof times), o_r = push(rots, sizeof rots);
    char *data = b64(buf, blen);
    char json[8192];
    snprintf(json, sizeof json,
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,3]}],"
        "\"nodes\":[{\"name\":\"Root\",\"children\":[1,2]},{\"name\":\"BoneA\"},{\"name\":\"BoneB\",\"translation\":[2,0,0]},{\"name\":\"Bar\",\"mesh\":0,\"skin\":0}],"
        "\"skins\":[{\"joints\":[1,2],\"inverseBindMatrices\":4}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"JOINTS_0\":1,\"WEIGHTS_0\":2},\"indices\":3,\"material\":0}]}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.2,0.4,0.6,1],\"metallicFactor\":0.3,\"roughnessFactor\":0.7},\"doubleSided\":true}],"
        "\"animations\":[{\"name\":\"Bend\",\"samplers\":[{\"input\":5,\"output\":6,\"interpolation\":\"LINEAR\"}],\"channels\":[{\"sampler\":0,\"target\":{\"node\":2,\"path\":\"rotation\"}}]}],"
        "\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5121,\"count\":4,\"type\":\"VEC4\"},"
        "{\"bufferView\":2,\"componentType\":5126,\"count\":4,\"type\":\"VEC4\"},"
        "{\"bufferView\":3,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"},"
        "{\"bufferView\":4,\"componentType\":5126,\"count\":2,\"type\":\"MAT4\"},"
        "{\"bufferView\":5,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\"},"
        "{\"bufferView\":6,\"componentType\":5126,\"count\":2,\"type\":\"VEC4\"}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":16},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":64},"
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":12},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":128},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":8},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":32}],"
        "\"buffers\":[{\"byteLength\":%zu,\"uri\":\"data:application/octet-stream;base64,%s\"}]}",
        o_pos, o_j, o_w, o_i, o_ibm, o_t, o_r, blen, data);
    z_write_file("bar.gltf", json, strlen(json));

    ZModel *m = z_model_load("bar.gltf");
    CHECK(m != NULL, "model loads");
    if (m) {
        CHECK(m->node_count == 4 && m->part_count == 1 && m->skin_count == 1 && m->anim_count == 1, "counts: %d nodes %d parts %d skins %d anims", m->node_count, m->part_count, m->skin_count, m->anim_count);
        CHECK(!strcmp(m->nodes[2].name, "BoneB") && m->nodes[2].parent == 0 && m->nodes[3].parent == -1 && NEAR(m->nodes[2].t.x, 2), "node hierarchy");
        const ZModelPart *p = &m->parts[0];
        CHECK(p->skin == 0 && p->mesh->vertex_count == 4 && p->mesh->index_count == 6 && p->mesh->skin_joints && NEAR(p->mesh->skin_joints[8], 1.0f) && NEAR(p->mesh->skin_weights[0], 1.0f), "skinned mesh data");
        CHECK(NEAR(p->mat.color.g, 0.4f) && NEAR(p->mat.metallic, 0.3f) && NEAR(p->mat.roughness, 0.7f) && p->mat.double_sided, "material factors");
        CHECK(NEAR(m->bounds_max.x, 2) && NEAR(m->bounds_max.y, 1), "bounds");
        CHECK(z_model_anim_index(m, "Bend") == 0 && z_model_anim_index(m, "Nope") == -1 && NEAR(m->anims[0].duration, 1.0f), "animation clip");

        ZMat4 world[4], joint[2];
        for (int step = 0; step <= 2; step++) {
            float t = step * 0.5f;
            z_model_pose(m, 0, t, false, world);
            z_model_skin_matrices(m, 0, world, joint);
            /* skin vertex 3 (right top, bone B) on the CPU */
            ZVec3 v = z_mat4_point3(joint[1], z_v3(2, 1, 0));
            float ang = t * 90.0f * Z_DEG2RAD;
            ZVec3 want = z_v3(2 - sinf(ang), cosf(ang), 0);
            CHECK(NEAR(v.x, want.x) && NEAR(v.y, want.y), "t=%.1f: vertex at (%f,%f), expected (%f,%f)", t, v.x, v.y, want.x, want.y);
        }
        z_model_pose(m, 0, 5.0f, true, world);   /* looping: 5 s is back at 0 */
        z_model_skin_matrices(m, 0, world, joint);
        ZVec3 v0 = z_mat4_point3(joint[1], z_v3(2, 1, 0));
        CHECK(NEAR(v0.x, 2) && NEAR(v0.y, 1), "loop wraps to the first key");
        z_model_pose(m, 0, 5.0f, false, world);
        z_model_skin_matrices(m, 0, world, joint);
        v0 = z_mat4_point3(joint[1], z_v3(2, 1, 0));
        CHECK(NEAR(v0.x, 1) && NEAR(v0.y, 0), "non-looping clamps at the last key");
        z_model_pose(m, -1, 0, false, world);
        z_model_skin_matrices(m, 0, world, joint);
        v0 = z_mat4_point3(joint[1], z_v3(2, 1, 0));
        CHECK(NEAR(v0.x, 2) && NEAR(v0.y, 1), "bind pose leaves the mesh untouched");
        z_model_free(m);
    }
    /* GLB container with the same JSON and an external BIN chunk */
    {
        size_t jl = strlen(json), jpad = (jl + 3) & ~3u;
        unsigned char *glb = calloc(1, 12 + 8 + jpad + 8 + blen + 8);
        uint32_t total = (uint32_t)(12 + 8 + jpad + 8 + blen), u;
        memcpy(glb, "glTF", 4); u = 2; memcpy(glb + 4, &u, 4); memcpy(glb + 8, &total, 4);
        u = (uint32_t)jpad; memcpy(glb + 12, &u, 4); u = 0x4E4F534Au; memcpy(glb + 16, &u, 4); memcpy(glb + 20, json, jl);
        memset(glb + 20 + jl, ' ', jpad - jl);
        u = (uint32_t)blen; memcpy(glb + 20 + jpad, &u, 4); u = 0x004E4942u; memcpy(glb + 24 + jpad, &u, 4); memcpy(glb + 28 + jpad, buf, blen);
        /* the JSON refers to a data URI; point buffer 0 at the BIN chunk instead by dropping the uri */
        char *uri = strstr((char *)(glb + 20), ",\"uri\":");
        if (uri) { char *end = strchr(uri + 8, '"'); end = end ? strchr(end + 1, '"') : NULL; if (end) memset(uri, ' ', (size_t)(end - uri) + 1); }
        z_write_file("bar.glb", glb, total);
        free(glb);
        ZModel *g = z_model_load("bar.glb");
        CHECK(g && g->part_count == 1 && g->anim_count == 1 && g->parts[0].mesh->vertex_count == 4, "GLB loads (binary chunk)");
        z_model_free(g);
    }
    CHECK(z_model_get("bar.gltf") == z_model_get("bar.gltf") && z_model_get("bar.gltf") != NULL && z_model_get("missing.gltf") == NULL, "cache");
    CHECK(z_model_is_path("a/b.GLB") && z_model_is_path("x.gltf") && !z_model_is_path("x.obj"), "extensions");
    { /* scene wiring: bounds of a model entity, animation clock, round trip */
        ZScene sc; z_scene_init(&sc, "t");
        ZEntity e = z_entity_create(&sc, "Bar", 0);
        z_entity_add_mesh(z_entity_get(&sc, e), "bar.gltf");
        ZMeshRenderer *mr = &z_entity_get(&sc, e)->mesh;
        snprintf(mr->anim, sizeof mr->anim, "Bend"); mr->anim_playing = true; mr->anim_loop = false; mr->anim_speed = 2.0f;
        z_models_update(&sc, 0.2f);
        CHECK(NEAR(mr->anim_time, 0.4f), "anim clock advances with speed: %f", mr->anim_time);
        z_models_update(&sc, 2.0f);
        CHECK(NEAR(mr->anim_time, 1.0f) && !mr->anim_playing, "non-looping clip stops at its end");
        ZVec3 lo, hi;
        CHECK(z_entity_mesh_bounds(&sc, e, &lo, &hi) && NEAR(hi.x, 2), "model bounds");
        CHECK(z_scene_pick_mesh(&sc, z_v3(1, 0.5f, 5), z_v3(0, 0, -1), NULL) == e, "model picked by its bounds");
        z_scene_save(&sc, "gl.zscene");
        ZScene l; z_scene_init(&l, "x");
        z_scene_load(&l, "gl.zscene");
        const ZMeshRenderer *lm = &z_entity_get_const(&l, z_scene_find_name(&l, "Bar"))->mesh;
        CHECK(!strcmp(lm->anim, "Bend") && lm->anim_speed == 2.0f && !lm->anim_loop && !strcmp(lm->mesh, "bar.gltf"), "animation settings round trip");
        remove("gl.zscene");
        z_scene_free(&sc); z_scene_free(&l);
    }
    z_model_cache_clear();
    if (!getenv("ZEPHYRA_KEEP")) { remove("bar.gltf"); remove("bar.glb"); }
    free(data);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("glTF tests passed\n");
    return 0;
}
