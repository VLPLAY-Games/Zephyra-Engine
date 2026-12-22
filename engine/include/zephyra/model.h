/* Zephyra Engine - glTF 2.0 models (.gltf / .glb): meshes with PBR materials, node hierarchy, skins and keyframe animation. */
#ifndef ZEPHYRA_MODEL_H
#define ZEPHYRA_MODEL_H

#include "zephyra/mesh.h"
#include "zephyra/renderer.h"
#include "zephyra/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Z_MODEL_MAX_JOINTS 64

typedef struct ZModelNode {
    char name[48];
    int parent;                 /* -1 for roots */
    ZVec3 t, s;
    float r[4];                 /* quaternion x y z w */
} ZModelNode;

typedef struct ZModelSkin { int joint_count; int joints[Z_MODEL_MAX_JOINTS]; ZMat4 inverse_bind[Z_MODEL_MAX_JOINTS]; } ZModelSkin;

typedef struct ZModelPart {
    ZMesh *mesh;                /* skinned parts carry joint indices / weights */
    int node;                   /* node that carries the mesh (its world matrix places non-skinned parts) */
    int skin;                   /* -1 when not skinned */
    ZMeshRenderer mat;          /* factors of the glTF material (texture paths unused) */
    ZTexture *color_tex, *normal_tex;
    unsigned char *color_image, *normal_image; /* encoded offline export sources, CPU load only */
    size_t color_image_size, normal_image_size;
} ZModelPart;

typedef struct ZModelChannel { int node, path, linear; int count; float *times, *values; } ZModelChannel;   /* path: 0 translation, 1 rotation, 2 scale; linear: 0 STEP, 1 LINEAR, 2 CUBICSPLINE (triplet tangents/value) */
typedef struct ZModelAnim { char name[48]; float duration; ZModelChannel *channels; int channel_count; } ZModelAnim;

typedef struct ZModel {
    char path[256];
    ZModelPart *parts; int part_count;
    ZModelNode *nodes; int node_count;
    ZModelSkin *skins; int skin_count;
    ZModelAnim *anims; int anim_count;
    ZTexture *textures; int texture_count;
    ZVec3 bounds_min, bounds_max;
} ZModel;

const ZModel *z_model_get(const char *path);          /* cached; NULL when missing / invalid */
void z_model_cache_clear(void);
bool z_model_is_path(const char *path);               /* ends with .gltf or .glb */
ZModel *z_model_load(const char *path);                /* uncached (tests) */
/* Geometry/material factors without uploading textures; safe for offline tools. */
ZModel *z_model_load_cpu(const char *path);
void z_model_free(ZModel *m);
int  z_model_anim_index(const ZModel *m, const char *name);   /* -1 if missing */

/* World matrices of every node (model space) at `time` of animation `anim` (-1 = bind pose). out has node_count entries. */
void z_model_pose(const ZModel *m, int anim, float time, bool loop, ZMat4 *out);
/* Joint matrices (world joint * inverse bind) of a skin for a posed model. out has skin->joint_count entries. */
void z_model_skin_matrices(const ZModel *m, int skin, const ZMat4 *node_world, ZMat4 *out);

/* Advances the animation clock of every Mesh Renderer that plays a model animation. */
void z_models_update(ZScene *scene, float dt);

#ifdef __cplusplus
}
#endif
#endif
