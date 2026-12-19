/* Native 2D assets. Coordinates: rig/world +Y up; atlas/mesh UV origin top-left. */
#ifndef ZEPHYRA_SPRITE2D_H
#define ZEPHYRA_SPRITE2D_H
#include "zephyra/renderer.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_ATLAS_REGIONS 1024
#define Z_SKEL2D_BONES 128
#define Z_SKEL2D_MESHES 64
#define Z_SKEL2D_VERTICES 4096
#define Z_SKEL2D_INDICES 16384
#define Z_SKEL2D_CLIPS 32
#define Z_SKEL2D_KEYS 4096

typedef struct ZAtlasRegion { char name[64]; ZRect pixels; } ZAtlasRegion;
typedef struct ZSpriteAtlas {
    char texture[256], normal_map[256];
    int width, height, count;
    ZAtlasRegion regions[Z_ATLAS_REGIONS];
} ZSpriteAtlas;
/* Transactional strict loaders; paths are relative to working directory like other engine assets. */
bool z_sprite_atlas_load(ZSpriteAtlas *out, const char *path);
const ZSpriteAtlas *z_sprite_atlas_get(const char *path);
const ZAtlasRegion *z_sprite_atlas_region(const ZSpriteAtlas *a, const char *name);
ZRect z_sprite_atlas_uv(const ZSpriteAtlas *a, const ZAtlasRegion *r);
void z_sprite2d_cache_clear(void); /* CPU atlas / skeleton caches; no GL required */

typedef struct ZSliceBorders { float left, right, top, bottom; } ZSliceBorders;
typedef struct ZSpritePatch { ZVec2 center, size; ZRect uv; } ZSpritePatch;
/* Source borders in pixels; destination borders / ppu, proportionally compressed when too small.
 * uv may cover one atlas region. Output bottom-to-top, left-to-right. Degenerate patches omitted. */
int z_sprite_nine_slice(ZSpritePatch out[9], ZVec2 size, ZVec2 source_pixels,
                        ZRect uv, ZSliceBorders borders, float ppu);
void z_draw_nine_slice(const ZTexture *tex, ZMat4 model, ZVec2 size, ZColor color,
                      ZRect uv, ZSliceBorders borders, float ppu, bool flip_x, bool flip_y);
/* Indexed triangle geometry shares the quad batch buffer; validates before emitting. */
bool z_draw_sprite_mesh(const ZTexture *tex, ZMat4 model, const ZVec2 *positions,
                       const ZVec2 *uv, int vertex_count, const uint16_t *indices,
                       int index_count, ZColor color);

typedef struct ZSpriteEffect { char shader[256]; float time, params[4]; } ZSpriteEffect;
/* Flushes only on state changes. NULL restores default. Region clamps z_sprite_sample().
 * Fragment hook: vec4 z_sprite_effect(vec4 color, vec2 uv, vec2 localUV,
 *                                   float time, vec4 params).
 * z_sprite_sample(vec2 uv) returns tinted texels, zero outside region. */
void z_draw_set_sprite_effect(const ZSpriteEffect *effect, ZRect region);
/* Normal pass preserves normal RGB while matching albedo/effect alpha. NULL restores color rendering. */
void z_draw_set_sprite_normal_source(const ZTexture *albedo);
bool z_sprite_effect_reload(const char *path); /* failure retains last working GL program */
void z_sprite_effect_cache_clear(void); /* needs GL context; also called by renderer shutdown */

typedef struct ZBone2D { char name[64]; int parent; ZVec2 position, scale; float rotation; } ZBone2D;
typedef struct ZSkinVertex2D { ZVec2 position, uv; uint16_t bones[4]; float weights[4]; } ZSkinVertex2D;
typedef struct ZSkinMesh2D {
    char name[64], skin[64]; int slot, first_vertex, vertex_count, first_index, index_count;
    ZColor color;
} ZSkinMesh2D;
typedef struct ZBoneKey2D { int clip, bone; float time; ZVec2 position, scale; float rotation; } ZBoneKey2D;
typedef struct ZClip2D { char name[64]; float duration; bool loop; } ZClip2D;
typedef struct ZSkeleton2D {
    char texture[256], normal_map[256];
    int bone_count, mesh_count, vertex_count, index_count, clip_count, key_count;
    ZBone2D bones[Z_SKEL2D_BONES];
    ZSkinMesh2D meshes[Z_SKEL2D_MESHES];
    ZSkinVertex2D vertices[Z_SKEL2D_VERTICES];
    uint16_t indices[Z_SKEL2D_INDICES]; /* local to each mesh */
    ZClip2D clips[Z_SKEL2D_CLIPS];
    ZBoneKey2D keys[Z_SKEL2D_KEYS];
    ZMat4 inverse_bind[Z_SKEL2D_BONES];
} ZSkeleton2D;
bool z_skeleton2d_load(ZSkeleton2D *out, const char *path);
const ZSkeleton2D *z_skeleton2d_get(const char *path);
int z_skeleton2d_clip(const ZSkeleton2D *s, const char *name);
/* Local TRS keys, shortest-arc rotations, linear translation/scale; missing tracks use bind pose.
 * blend: 0 = clip A, 1 = B. -1 = bind. Caller owns output arrays of bone_count/vertex_count. */
void z_skeleton2d_pose(const ZSkeleton2D *s, int clip_a, float time_a, int clip_b,
                       float time_b, float blend, ZMat4 *skin_matrices);
void z_skeleton2d_skin(const ZSkeleton2D *s, const ZMat4 *matrices, ZVec2 *positions);
/* Optional properties on Sprite Renderer. Zero initialisation keeps ordinary sprite behavior. */
typedef struct ZSprite2D {
    char atlas[256], region[64];
    ZSliceBorders slice; /* all zero = ordinary quad */
    char skeleton[256], clip[64], skin[64];
    float time, speed; /* speed 0 defaults to 1; pause explicitly */
    bool paused;
    char previous_clip[64]; float previous_time, fade_elapsed, fade_duration;
    ZSpriteEffect effect;
} ZSprite2D;
void z_sprite2d_play(ZSprite2D *state, const char *clip, float fade_seconds);
void z_sprite2d_update(ZSprite2D *state, float dt);
/* Draw skinned slot meshes in slot order; skin "" is default, named skins replace same slots.
 * Returns posed local AABB for editor picking/culling, also works without GL. */
bool z_skeleton2d_bounds(const ZSkeleton2D *s, const ZSprite2D *state, ZRect *bounds);
bool z_skeleton2d_hit(const ZSkeleton2D *s, const ZSprite2D *state, ZVec2 point);
void z_draw_skeleton2d(const ZSkeleton2D *s, const ZSprite2D *state, ZMat4 model,
                       ZColor tint, bool normals, bool flip_x, bool flip_y);
#ifdef __cplusplus
}
#endif
#endif
