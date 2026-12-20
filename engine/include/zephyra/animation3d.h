#ifndef ZEPHYRA_ANIMATION3D_H
#define ZEPHYRA_ANIMATION3D_H
#include "zephyra/model.h"
#include "zephyra/animation3d_types.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_ANIM3D_NODES 64
#define Z_ANIM3D_STATES 32
#define Z_ANIM3D_TRANSITIONS 64
#define Z_ANIM3D_EVENTS 64
#define Z_ANIM3D_BONES 256
#define Z_ANIM3D_LAYERS 4

typedef struct ZPose3 {
    ZVec3 t, s;
    float r[4];
} ZPose3;
/* Caller-owned buffers, including an N-byte traversal scratch, never allocate. */
void z_pose3_bind(const ZModel *m, ZPose3 *pose);
bool z_pose3_sample(const ZModel *m, int clip, double time, bool loop, ZPose3 *pose);
bool z_pose3_world(const ZModel *m, const ZPose3 *pose, ZMat4 *world, unsigned char *scratch);
void z_pose3_blend(const ZPose3 *a, const ZPose3 *b, float weight, const float *mask, int count, ZPose3 *out);
void z_pose3_additive(const ZPose3 *base, const ZPose3 *add, const ZPose3 *reference, float weight, const float *mask,
                      int count, ZPose3 *out);
/* CPU reference matches GPU's four-weight position skinning. */
bool z_pose3_skin_cpu(const ZMesh *mesh, const ZMat4 *joints, int joint_count, ZVec3 *positions);
/* Chain indices are parent-connected. IK rotates bones, preserving local bone
 * translations/scales. Targets and poles are in model space. */
bool z_ik3_two_bone(const ZModel *model, ZPose3 *pose, int root, int mid, int tip, ZVec3 target, ZVec3 pole,
                    float weight);
bool z_ik3_limit(const ZModel *model, ZPose3 *pose, int bone, ZVec3 axis, float max_swing_degrees,
                 float max_twist_degrees);
bool z_ik3_fabrik(const ZModel *model, ZPose3 *pose, const int *chain, int count, ZVec3 target, int iterations,
                  float tolerance, float weight);

typedef struct ZRetarget3D {
    int count;
    int source[Z_ANIM3D_BONES], target[Z_ANIM3D_BONES];
    float root_scale;
} ZRetarget3D;
bool z_retarget3d_by_name(const ZModel *source, const ZModel *target, ZRetarget3D *map);
bool z_retarget3d_load(ZRetarget3D *map, const char *path, const ZModel *source, const ZModel *target);
bool z_retarget3d_pose(const ZModel *source, const ZPose3 *source_pose, const ZModel *target, const ZRetarget3D *map,
                       ZPose3 *out);

enum { Z_ANIM3D_CLIP, Z_ANIM3D_BLEND1D, Z_ANIM3D_BLEND2D };
typedef struct ZAnim3DNode {
    int type, param_x, param_y, count;
    int children[8];
    ZVec2 points[8];
    char clip[48], source[256], retarget[256];
    float speed;
    bool loop;
} ZAnim3DNode;
typedef struct ZAnim3DState {
    char name[48];
    int node;
    bool sync;
} ZAnim3DState;
typedef struct ZAnim3DCondition {
    int param, op;
    float value;
} ZAnim3DCondition; /* 0 >, 1 <, 2 >=, 3 <=, 4 ==, 5 != */
typedef struct ZAnim3DTransition {
    int from, to, count;
    float duration, exit_time;
    bool interrupt;
    ZAnim3DCondition conditions[4];
} ZAnim3DTransition;
typedef struct ZAnim3DEvent {
    char clip[48], name[48];
    float time, value;
} ZAnim3DEvent;
typedef struct ZAnim3DLayer {
    int node, weight_param;
    float weight;
    bool additive;
    float mask[Z_ANIM3D_BONES];
} ZAnim3DLayer;
typedef struct ZAnim3DIK {
    int type, count, chain[32];
    int iterations;
    float tolerance;
    float max_swing[32], max_twist[32]; /* degrees; zero = unrestricted */
} ZAnim3DIK;
typedef struct ZAnim3DAsset {
    char parameters[Z_ANIM3D_PARAMS][32];
    float defaults[Z_ANIM3D_PARAMS];
    unsigned triggers;
    int parameter_count, node_count, state_count, transition_count, event_count, layer_count, ik_count;
    int initial_state, root_node;
    ZAnim3DNode nodes[Z_ANIM3D_NODES];
    ZAnim3DState states[Z_ANIM3D_STATES];
    ZAnim3DTransition transitions[Z_ANIM3D_TRANSITIONS];
    ZAnim3DEvent events[Z_ANIM3D_EVENTS];
    ZAnim3DLayer layers[Z_ANIM3D_LAYERS];
    ZAnim3DIK ik[Z_ANIM3D_IK];
} ZAnim3DAsset;
void z_anim3d_asset_default(ZAnim3DAsset *a);
bool z_anim3d_asset_validate(const ZAnim3DAsset *a);
bool z_anim3d_asset_load(ZAnim3DAsset *a, const char *path);
bool z_anim3d_asset_save(const ZAnim3DAsset *a, const char *path);
const ZAnim3DAsset *z_anim3d_asset_get(const char *path);
void z_anim3d_cache_clear(void);
/* Per-scene runtime. Resource changes recreate the cache outside steady-state
 * graph evaluation. Events are a bounded queue with an explicit dropped count. */
typedef struct ZAnim3DEmitted {
    ZEntity entity;
    char name[48];
    float value;
    uint64_t occurrences;
} ZAnim3DEmitted;
bool z_anim3d_set_parameter(ZScene *s, ZEntity e, const char *name, float value);
bool z_anim3d_trigger(ZScene *s, ZEntity e, const char *name);
const char *z_anim3d_state(const ZScene *s, ZEntity e);
bool z_anim3d_root_delta(const ZScene *s, ZEntity e, ZVec3 *translation, float rotation[4]);
int z_anim3d_events(ZScene *s, ZAnim3DEmitted *out, int capacity, unsigned *dropped);
void z_anim3d_update(ZScene *scene, float dt);
/* Render path uses the cached composed/IK pose; false => legacy model clip. */
bool z_anim3d_entity_world(const ZScene *scene, ZEntity e, const ZModel *model, ZMat4 *world);
void z_anim3d_scene_free(ZScene *scene);
#ifdef __cplusplus
}
#endif
#endif
