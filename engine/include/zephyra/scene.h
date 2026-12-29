/* Zephyra Engine - scene graph / entity-component storage and scene rendering. */
#ifndef ZEPHYRA_SCENE_H
#define ZEPHYRA_SCENE_H
#include "zephyra/ai_types.h"

#include "zephyra/sprite2d.h"
#include "zephyra/animation3d_types.h"
#include "zephyra/renderer.h"
#include "zephyra/scene_opt.h"
#include "zephyra/lighting3d_types.h"
#include "zephyra/render_pipeline.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Entity handle: low 20 bits = slot index + 1, high 12 bits = generation. 0 = null. */
typedef uint32_t ZEntity;
#define Z_NULL_ENTITY 0u

typedef enum ZComponentBit {
    Z_COMP_SPRITE = 1u << 0,
    Z_COMP_CAMERA = 1u << 1,
    Z_COMP_RIGIDBODY = 1u << 2,
    Z_COMP_COLLIDER = 1u << 3,
    Z_COMP_SCRIPT = 1u << 4,
    Z_COMP_AUDIO = 1u << 5,
    Z_COMP_ANIMATOR = 1u << 6,
    Z_COMP_UI = 1u << 7,
    Z_COMP_PARTICLES = 1u << 8,
    Z_COMP_TILEMAP = 1u << 9,
    Z_COMP_TIMELINE = 1u << 10,
    Z_COMP_LIGHT = 1u << 11,
    Z_COMP_JOINT = 1u << 12,
    Z_COMP_MESH = 1u << 13,
    Z_COMP_COLLIDER3D = 1u << 14,
    Z_COMP_BODY3D = 1u << 15,
    Z_COMP_TERRAIN = 1u << 16,
    Z_COMP_NAVMESH = 1u << 17,
    Z_COMP_LIGHT_PROBE = 1u << 18,
    Z_COMP_AI = 1u << 19,
    Z_COMP_FOLDER = 1u << 20, /* editor hierarchy folder; identity transform */
    Z_COMP_LEVEL_SOURCE = 1u << 23 /* editor authoring source; runtime uses baked data */
} ZComponentBit;

/* Position / rotation / scale. 2D scenes only use the first three fields. In 3D, `rotation` is the rotation around Z and
 * rot_x / rot_y complete the Euler angles (matrix = T * Rz * Ry * Rx * S); z and scale_z are the third axis. */
typedef struct ZTransform {
    ZVec2 position;
    float rotation; /* degrees, counter-clockwise */
    ZVec2 scale;
    float z;
    float rot_x, rot_y;
    float scale_z;
} ZTransform;

typedef struct ZSprite {
    char texture[256];  /* path relative to the working directory; empty = white */
    ZColor color;
    ZVec2 size;         /* world units at scale 1; (0,0) = texture size / pixels_per_unit */
    float pixels_per_unit;
    int layer;          /* sorting layer / z-order, higher draws on top */
    bool flip_x, flip_y;
    bool unlit;         /* drawn after the lighting pass: not darkened (emissive) */
    char normal_map[256];   /* optional tangent-space normal map (same layout as the texture): lights shade the surface; rotation is ignored */
    ZSprite2D advanced;
} ZSprite;

/* Full-screen effects applied to what a camera sees (before the UI is drawn). Neutral values: saturation/contrast 1,
 * brightness 0, tint white. */
typedef struct ZPostFX {
    bool enabled;
    bool bloom;
    float bloom_threshold, bloom_intensity;
    float vignette;             /* 0 = off, 1 = strong */
    float saturation, contrast, brightness;
    ZColor tint;
    float scanlines;            /* 0..1 CRT lines */
    float aberration;           /* chromatic aberration, fraction of the screen width (e.g. 0.004) */
    float pixelate;             /* 0 = off, otherwise the block size in screen pixels */
} ZPostFX;

typedef struct ZCamera {
    float ortho_size;   /* half of the vertical view height, world units */
    ZColor clear_color;
    bool primary;
    /* following (runtime, see z_cameras_update) */
    char follow[64];            /* entity name to follow; empty = none */
    ZVec2 follow_offset;
    float follow_speed;         /* 1/s, 0 = snap to the target */
    ZVec2 dead_zone;            /* half extents the target may move inside before the camera follows */
    bool use_bounds;
    ZRect bounds;               /* world rectangle the view is kept inside */
    float zoom_target;          /* > 0: ortho_size eases towards this */
    float zoom_speed;
    float shake_max;            /* world units of shake at full trauma */
    float shake_decay;          /* trauma lost per second */
    float trauma, shake_clock, shake_x, shake_y;   /* runtime */
    ZPostFX fx;                 /* post-processing, see z_scene_render_final */
    /* 3D: a perspective camera makes the scene render as 3D (see render3d.h) */
    char look_at[64];
    float follow_z, look_speed, collision_radius; /* perspective rig; collider ray clearance */
    bool perspective;
    float fov;                  /* vertical field of view, degrees */
    float near_clip, far_clip;
    /* extra views (minimap, split-screen): see z_scene_render_cameras */
    bool viewport_enabled;
    ZRect viewport;             /* normalised screen rectangle, origin bottom-left */
    int depth;                  /* draw order of extra views, low first */
    bool border;                /* outline around an extra view */
} ZCamera;

typedef enum ZBodyType { Z_BODY_STATIC, Z_BODY_DYNAMIC, Z_BODY_KINEMATIC } ZBodyType;

typedef struct ZRigidbody {
    ZBodyType type;
    float mass;
    float gravity_scale;
    float linear_drag, angular_drag;
    bool fixed_rotation;
    ZVec2 velocity;             /* runtime state, kept in the component */
    float angular_velocity;     /* radians / second */
    bool can_sleep;             /* dynamic bodies at rest for 0.5 s stop being simulated until something moves them */
    bool continuous;            /* fast bodies are stopped by the first solid thing on their path instead of tunnelling */
    bool asleep;                /* runtime */
    float sleep_time;           /* runtime */
} ZRigidbody;

typedef enum ZShapeType { Z_SHAPE_BOX, Z_SHAPE_CIRCLE } ZShapeType;

typedef struct ZCollider {
    ZShapeType shape;
    ZVec2 size;                 /* box: full extents in local units (scaled by transform) */
    float radius;               /* circle: local units */
    ZVec2 offset;
    bool is_trigger;
    float friction, restitution;
    bool casts_shadow;  /* blocks shadow-casting lights */
    int layer;          /* collision layer 0..31 */
    uint32_t mask;      /* layers this collider collides with (bit per layer) */
    bool one_way;       /* box only: solid only when approached from above (local +Y) */
} ZCollider;

#include "zephyra/value.h"
#define Z_SCRIPT_MAX_VARS 16
#define Z_SCRIPT_MAX_TEXTS 6

/* Visual script attached to an entity; the graph lives in a .zgraph asset. */
typedef struct ZScript {
    char graph[256];
    ZValue values[Z_SCRIPT_MAX_VARS];
    char value_names[Z_SCRIPT_MAX_VARS][32];
    int value_count;
    float vars[Z_SCRIPT_MAX_VARS];  /* runtime instance variables */
    struct { char name[24]; char value[64]; } texts[Z_SCRIPT_MAX_TEXTS];   /* runtime text variables, created by name on first use */
    float arrays[4][32]; /* runtime, bounded numeric arrays */
    int exposed_count;
    struct { char name[32]; float value; bool typed; ZValue data; } exposed[Z_SCRIPT_MAX_VARS];
    bool initialized;
    bool started;
} ZScript;

typedef struct ZAudioSource {
    char clip[256];
    float volume;
    bool loop, play_on_start;
    bool started;           /* runtime */
    int voice;              /* runtime */
    int bus;                /* ZAudioBus */
    bool spatial;           /* positional: volume and pan follow the distance to the listener (the primary camera) */
    float min_dist, max_dist;
    bool streaming, hrtf;
    bool use_asset_defaults;
    float asset_gain; /* transient inherited volume for spatial updates */
    struct ZAudioStream *stream; /* runtime-owned, never serialized */
} ZAudioSource;

#define Z_CTRL_MAX_PARAMS 8

typedef struct ZAnimator {
    char clip[256];         /* .zanim asset; overrides the sprite texture while set */
    float time, speed;
    bool playing;
    char controller[256];   /* optional .zctrl state machine that switches clips (see animation.h) */
    int state;              /* runtime: current controller state */
    bool ctrl_init;         /* runtime */
    float params[Z_CTRL_MAX_PARAMS];   /* runtime parameter values */
} ZAnimator;

typedef enum ZUIType { Z_UI_PANEL, Z_UI_TEXT, Z_UI_IMAGE, Z_UI_BUTTON, Z_UI_SCROLL,
                Z_UI_SLIDER, Z_UI_TOGGLE, Z_UI_PROGRESS, Z_UI_INPUT } ZUIType;

/* Automatic arrangement of an element's UI children (their own anchor/offset/pivot are then ignored). */
typedef enum ZUILayout { Z_LAYOUT_NONE, Z_LAYOUT_VERTICAL, Z_LAYOUT_HORIZONTAL, Z_LAYOUT_GRID,
    Z_LAYOUT_FLEX_ROW, Z_LAYOUT_FLEX_COLUMN } ZUILayout;

/* Anchor presets, laid out like a numpad grid. Stretch fills the parent minus `offset` margins. */
typedef enum ZUIAnchor {
    Z_ANCHOR_TOP_LEFT, Z_ANCHOR_TOP, Z_ANCHOR_TOP_RIGHT,
    Z_ANCHOR_LEFT, Z_ANCHOR_CENTER, Z_ANCHOR_RIGHT,
    Z_ANCHOR_BOTTOM_LEFT, Z_ANCHOR_BOTTOM, Z_ANCHOR_BOTTOM_RIGHT,
    Z_ANCHOR_STRETCH
} ZUIAnchor;

/* Screen-space UI element (pixels, y down). The entity Transform is ignored. */
typedef struct ZUI {
    ZUIType type;
    int anchor;
    ZVec2 offset;           /* pixels from the anchor point (stretch: margin) */
    ZVec2 size;             /* pixels */
    ZVec2 pivot;            /* 0..1 inside the element, (0.5,0.5) = centre */
    ZColor color;
    char text[128];
    char font[256];         /* empty = Assets/Fonts/default.ttf */
    char image[256];
    float font_size;
    int align;              /* 0 left, 1 centre, 2 right */
    ZColor hover_color, pressed_color;
    bool interactable;
    int layout;             /* ZUILayout */
    float spacing;
    ZVec2 padding;
    ZVec2 cell;             /* grid cell size, pixels */
    int columns;            /* grid columns, 0 = as many as fit */
    bool fit_children;      /* vertical/horizontal: children fill the cross axis */
    float scroll_x, scroll_y;   /* scroll views: content offset in pixels */
    /* widgets: slider / progress bar (value between min and max), toggle (checked) */
    float value, min_value, max_value;
    bool checked;
    ZColor fill_color;      /* slider / progress fill, toggle check mark */
    bool wrap;              /* text: break lines at spaces to fit the width */
    float border;           /* images and buttons: 9-slice border in image pixels, 0 = stretch */
    int max_chars;          /* text input: 0 = as many as fit in `text` */
    char hint[48];          /* text input: greyed text while empty */
    bool focused;           /* runtime: text input has the keyboard */
    bool hovered, pressed;  /* runtime */
    /* Flex subset: basis <= 0 uses size; max <= 0 is unbounded; logical pixels. */
    float flex_grow, flex_shrink, flex_basis;
    ZVec2 min_size, max_size, margin;
    bool flex_wrap;
    int justify; /* 0 start, 1 center, 2 end, 3 space-between, 4 space-around */
    int cross_align; /* 0 start, 1 center, 2 end, 3 stretch */
    int align_self; /* 0 inherit, 1 start, 2 center, 3 end, 4 stretch */
    int caret; /* runtime UTF-8 byte offset, clamped to shaped cluster */
    char style_name[48];
    unsigned style_overrides;
    char preedit[256]; /* runtime only; never committed to text until IME commit */
    int preedit_cursor;
    float text_scroll; /* runtime caret-following offset in display pixels */
} ZUI;

/* Particle emitter. Runtime particles live in the engine (see particles.h), not in the scene. */
typedef struct ZParticles {
    char texture[256];          /* empty = soft white square */
    bool playing, loop, world_space, additive, auto_destroy;
    int max_particles;
    float rate;                 /* particles per second */
    int burst;                  /* emitted at start and whenever a loop restarts */
    float duration;             /* seconds per loop cycle (non-looping: stops emitting after it) */
    float life_min, life_max;
    float speed_min, speed_max;
    float angle, spread;        /* emission direction (degrees, 0 = +X) and cone width */
    float radius;               /* spawn inside a circle of this radius */
    ZVec2 gravity;
    float size_start, size_end;
    ZColor color_start, color_end;
    float rot_speed;            /* degrees / second */
    int layer;
    bool unlit;                 /* not darkened by lighting (glowing effects) */
    /* sub-emitter: when a particle dies, `sub_count` particles are emitted by the emitter entity called `sub_emitter`
     * (give that emitter Playing off, rate 0, burst 0) from the particle's position */
    char sub_emitter[64];
    int sub_count;
    /* 3D: billboards in world space; emit in a cone around the entity's local +Y axis (spread = full cone angle) with a spherical spawn radius */
    bool mode3d;
    float gravity_z;
    /* floor: particles bounce off a horizontal world line */
    bool floor_enabled;
    float floor_y, bounce;
    int pending_burst;          /* runtime */
    float time;                 /* runtime: emitter clock */
} ZParticles;

#define Z_TILE_EMPTY (-1)
#define Z_TILE_SOLID_BYTES 64   /* solid flags for tile indices 0..511 */

#define Z_TERRAIN_COUNT 4

/* Auto-tiling terrain: 16 tiles chosen by which 4-neighbours (N=1, E=2, S=4, W=8) hold the same terrain. */
typedef struct ZTerrain {
    char name[16];
    bool enabled;
    int16_t tiles[16];          /* tile index for each neighbour mask */
} ZTerrain;

/* Grid of tiles. Cell (0,0) is the bottom-left corner at the entity's origin, y grows up. */
typedef struct ZTilemap {
    char tileset[256];          /* image holding the tiles, row 0 = top row */
    int tile_w, tile_h;         /* tile size in the image, pixels */
    int width, height;          /* cells */
    float cell_size;            /* world units per cell */
    bool collide;               /* solid tiles become static colliders */
    bool casts_shadow;          /* solid tiles block shadow-casting lights */
    int layer;
    int projection;             /* ZTilemapProjection: orthogonal, isometric (2:1 diamonds) or hexagonal (pointy-top, odd rows shifted) */
    unsigned char solid[Z_TILE_SOLID_BYTES];
    ZTerrain terrains[Z_TERRAIN_COUNT];
    int16_t *tiles;             /* width*height, owned by the scene; Z_TILE_EMPTY for none */
} ZTilemap;

/* Plays a .ztimeline asset: keyframed tracks that drive other entities by name. */
typedef struct ZTimelinePlayer {
    char asset[256];
    float speed;
    bool play_on_start;
    bool playing, started;      /* runtime */
    float time;                 /* runtime */
} ZTimelinePlayer;

/* Prefab override bits: a Z_COMP_* bit means "this component differs from the prefab, keep it on refresh". */
enum { Z_OVR_TRANSFORM = 1u << 20, Z_OVR_NAME = 1u << 21, Z_OVR_ACTIVE = 1u << 22 };

/* 3D scenes: Global = ambient colour, Directional shines along its -Z axis (like cameras), Point / Spot use `radius` as range. */
typedef enum ZLightType { Z_LIGHT_POINT, Z_LIGHT_SPOT, Z_LIGHT_GLOBAL, Z_LIGHT_DIRECTIONAL } ZLightType;

/* 2D light. Lighting is on as soon as a scene contains any Light; Global lights provide the ambient colour. */
typedef struct ZLight {
    int type;                   /* ZLightType */
    ZColor color;
    float intensity;
    float radius;               /* world units (point / spot) */
    float falloff;              /* attenuation exponent: 1 = linear, higher = tighter core */
    float angle;                /* spot direction, degrees relative to the entity rotation (0 = +X) */
    float cone;                 /* spot full opening angle, degrees */
    float cone_soft;            /* spot edge softness, degrees */
    bool shadows;               /* occluded by shadow-casting colliders / tilemaps */
    float softness;             /* radius of the light source in world units: > 0 gives soft shadow edges (penumbra) */
    bool bake_only;             /* 3D: direct light is baked into lightmaps/probes, omitted at runtime */
} ZLight;

typedef enum ZJointType {
    Z_JOINT_DISTANCE,   /* keeps a distance (rigid rod, or spring when frequency > 0) */
    Z_JOINT_ROPE,       /* only limits the maximum distance */
    Z_JOINT_PIN         /* the two anchor points stay together (hinge) */
} ZJointType;

/* Connects this entity's body to another entity (by name). A target without a body is a fixed point in the world. */
typedef struct ZJoint {
    int type;                   /* ZJointType */
    char target[64];            /* entity name; empty = a fixed world point at target_anchor */
    ZVec2 anchor;               /* on this body, local units */
    ZVec2 target_anchor;        /* on the target, local units (or the world point when there is no target) */
    float length;               /* distance / rope */
    float frequency;            /* distance: spring Hz, 0 = rigid */
    float damping;              /* spring damping ratio, 0..1 */
    bool collide_connected;     /* the two bodies may still collide with each other */
    /* pin joints: angular motor and limits (angle of this body relative to the target, degrees) */
    bool motor;
    float motor_speed;          /* degrees / second */
    float max_torque;           /* per second; 0 = unlimited */
    bool limit;
    float lower, upper;         /* degrees */
} ZJoint;

/* A mesh with a PBR (metallic / roughness) material. `mesh` is a model file (.obj) or "primitive:cube|sphere|plane|quad|cylinder|capsule|cone". */
typedef struct ZMeshRenderer {
    char mesh[256];
    char texture[256];          /* albedo, multiplied by `color`; empty = white */
    char normal_map[256];       /* tangent-space normal map, optional */
    ZColor color;
    float metallic, roughness;
    ZColor emissive;
    ZVec2 uv_scale;
    bool cast_shadow, receive_shadow, double_sided, unlit;
    /* glTF models: animation clip played by this renderer */
    char anim[48];
    float anim_time, anim_speed;
    bool anim_playing, anim_loop;
    char lightmap[256];         /* baked .zlm irradiance + generated UV2, empty = dynamic */
    char material[256];         /* shared .zmat asset; empty uses inline PBR fields */
    uint32_t material_overrides;
    float material_parameters[16][4]; /* per-renderer property block; x/xyz/rgba conventions match graphs */
    bool static_batch;         /* explicitly allow merging immutable, non-skinned geometry */
    ZSceneOptimization optimization;
    ZAnimator3D animator3d;
} ZMeshRenderer;

/* Heightfield terrain, centred on the entity (x / z in -size/2..size/2), heights 0..height upwards. Heights come from a .zheight file
 * (float grid) or are generated from fractal noise; colours are blended by height and slope. */
typedef struct ZTerrain3D {
    int res;                    /* vertices per side (17..513) */
    ZVec2 size;                 /* world extent in x and z */
    float height;               /* world height of a normalised height of 1 */
    char heightmap[256];        /* .zheight asset; empty = procedural noise */
    int seed, octaves;
    float noise_scale, persistence;
    ZColor color_sand, color_grass, color_rock, color_snow;
    float sand_level, snow_level;       /* normalised heights */
    float rock_slope;                   /* 0..1: slope (1 - normal.y) where rock takes over */
    char texture[256];                  /* optional detail texture multiplied over the colours, tiled `tiling` times */
    float tiling;
    float roughness;
    char layer_weights[256];    /* RGBA weights, normalized at sampling; empty = procedural colours */
    char layer_textures[4][256];
    float layer_tiling[4];
    char lightmap[256];         /* optional baked irradiance atlas */
} ZTerrain3D;

/* Navigation Mesh component: the box (centred on the entity) in which walkable ground is baked, plus the agent shape. */
typedef struct ZNavMeshSettings {
    ZVec3 size;
    float cell, agent_radius, agent_height, max_slope, step_height;
} ZNavMeshSettings;

typedef enum ZShape3D { Z_SHAPE3_BOX, Z_SHAPE3_SPHERE, Z_SHAPE3_CAPSULE } ZShape3D;

/* 3D collider: box (size = full extents), sphere (radius) or capsule (radius, total height along local Y). Sizes are scaled by the transform. */
typedef struct ZCollider3D {
    int shape;                  /* ZShape3D */
    ZVec3 size;
    float radius, height;
    ZVec3 offset;
    bool is_trigger;
    float friction, restitution;
    int layer;
    uint32_t mask;
} ZCollider3D;

typedef struct ZBody3D {
    ZBodyType type;
    float mass;
    float gravity_scale;
    float linear_drag, angular_drag;
    bool freeze_rot[3];         /* lock rotation around X / Y / Z (characters: all three) */
    ZVec3 velocity, angular_velocity;   /* runtime state, kept in the component */
} ZBody3D;

typedef struct ZEntityData {
    uint64_t persistent_id; /* serialized identity, independent of slot/generation */
    uint64_t prefab_source_id; /* identity in the originating prefab */
    uint32_t gen;       /* current generation of this slot */
    bool alive;
    bool active;
    char name[64];
    char tag[32];       /* free-form tag for lookups (z_scene_find_tag) */
    uint32_t mask;      /* ZComponentBit flags */
    ZEntity parent, first_child, next_sibling, prev_sibling;
    ZTransform transform;
    ZSprite sprite;
    ZCamera camera;
    ZRigidbody body;
    ZCollider collider;
    ZScript script;
    ZAudioSource audio;
    ZAnimator animator;
    ZUI ui;
    char level_source[256]; /* .zbrush / .zspline / .zscatter; optional authoring component */
    char prefab[256];       /* set on the root of a prefab instance: source .zprefab */
    ZParticles particles;
    ZTilemap tilemap;
    ZTimelinePlayer timeline;
    uint32_t override_mask; /* prefab instance parts that differ from the prefab */
    ZLight light;
    ZJoint joint;
    ZMeshRenderer mesh;
    ZCollider3D collider3d;
    ZBody3D body3d;
    ZTerrain3D terrain;
    ZNavMeshSettings navmesh;
    ZAISettings ai;
    ZLightProbe light_probe;
    uint64_t scene_instance; /* transient additive ownership; 0 primary */
} ZEntityData;

typedef struct ZSceneEntityReference { uint64_t source_id; ZEntity entity; } ZSceneEntityReference;
typedef struct ZSceneMount {
    uint64_t instance;
    char graph[256];
    ZSceneEntityReference *references;
    int count;
} ZSceneMount;
typedef struct ZScene {
    char name[64];
    char scene_script[256]; /* explicit scene-owned graph, never an entity */
    ZSceneMount *mounts;
    int mount_count;
    uint64_t next_instance;
    uint64_t next_persistent_id;
    ZEntityData *slots;
    int count, capacity;      /* slots in use / allocated */
    int *free_list;
    int free_count, free_capacity;
    ZEntity root_first;       /* first root entity (linked through next_sibling) */
    ZEntity root_last;
    void *animation3d_runtime; /* scene-owned transient pose/event cache */
    ZLighting3D lighting3d;
    ZRenderPipelineSettings render_settings;
    char render_pipeline[256];  /* optional .zpipeline; empty uses render_settings */
} ZScene;

/* Runtime/composite mounts are transient; standalone scene serialization keeps its own graph. */
uint64_t z_scene_mount(ZScene *world, const ZScene *source);
bool z_scene_unmount(ZScene *world, uint64_t instance);
ZEntity z_scene_resolve_object(const ZScene *world, uint64_t instance, uint64_t source_id);
void z_scene_init(ZScene *s, const char *name);
void z_scene_free(ZScene *s);
void z_scene_clear(ZScene *s);
void z_scene_copy(ZScene *dst, const ZScene *src);   /* deep copy; dst is (re)initialised */

ZEntity z_entity_create(ZScene *s, const char *name, ZEntity parent);
ZEntity z_scene_find_id(const ZScene *s, uint64_t id);
size_t z_scene_memory_usage(const ZScene *s);
ZEntity z_scene_find_name(const ZScene *s, const char *name);   /* first live entity with this name */
int     z_scene_find_tag(const ZScene *s, const char *tag, ZEntity *out, int max);   /* entities with this tag */
ZEntity z_entity_duplicate(ZScene *s, ZEntity e);    /* deep (children included) */
void    z_entity_destroy(ZScene *s, ZEntity e);      /* destroys children too */
bool    z_entity_valid(const ZScene *s, ZEntity e);
ZEntityData *z_entity_get(ZScene *s, ZEntity e);     /* NULL when invalid */
const ZEntityData *z_entity_get_const(const ZScene *s, ZEntity e);

/* Moves e under new_parent (Z_NULL_ENTITY = root) before `before` (or last).
 * keep_world preserves the world transform. Returns false for cycles. */
bool    z_entity_set_parent(ZScene *s, ZEntity e, ZEntity new_parent, ZEntity before, bool keep_world);
bool    z_entity_is_descendant(const ZScene *s, ZEntity e, ZEntity ancestor);

ZMat4   z_entity_local_matrix(const ZScene *s, ZEntity e);
ZMat4   z_entity_world_matrix(const ZScene *s, ZEntity e);
bool    z_entity_active_in_hierarchy(const ZScene *s, ZEntity e);
void    z_entity_set_world_position(ZScene *s, ZEntity e, ZVec2 world_pos);
ZVec3   z_entity_world_position3(const ZScene *s, ZEntity e);
void    z_entity_set_world_position3(ZScene *s, ZEntity e, ZVec3 world_pos);
bool    z_scene_is_3d(const ZScene *s);   /* the primary camera is a perspective camera */

/* Iteration over all live entities in creation order. */
#define Z_SCENE_FOREACH(scene, ent)                                                         \
    for (int _i = 0; _i < (scene)->count; _i++)                                             \
        if ((scene)->slots[_i].alive)                                                       \
            for (ZEntity ent = z_entity_handle(&(scene)->slots[_i], _i), _once = 1; _once; _once = 0)

static inline ZEntity z_entity_handle(const ZEntityData *d, int index) {
    return ((d->gen & 0xFFFu) << 20) | (uint32_t)(index + 1);
}

/* Rendering. Draws every active sprite sorted by layer then hierarchy order.
 * Caller binds the target and calls z_renderer_begin/end around it. */
void z_scene_render(const ZScene *s);
/* Same, restricted to lit or unlit (emissive) items; used by the lighting pass. */
enum { Z_PASS_ALL = 0, Z_PASS_LIT = 1, Z_PASS_UNLIT = 2, Z_PASS_NORMALS = 3 };   /* NORMALS draws the normal maps of lit sprites */
bool z_scene_has_normal_maps(const ZScene *s);
void z_scene_render_pass(const ZScene *s, int pass);
ZEntity z_scene_primary_camera(const ZScene *s);
/* World-space size of a sprite (explicit size, else texture size / pixels_per_unit). */
ZVec2   z_sprite_size(const ZSprite *sp);
/* Returns the topmost sprite entity under world point p, or Z_NULL_ENTITY. */
ZEntity z_scene_pick(const ZScene *s, ZVec2 p);
/* View-projection for a camera entity rendering into an aspect ratio. */
ZMat4   z_camera_view_proj(const ZScene *s, ZEntity cam, float aspect);   /* includes the current shake offset */

/* Camera behaviour: follow target with smoothing / dead zone, bounds, zoom easing, shake decay.
 * aspect = view width / height (needed to keep the view inside the bounds). */
void    z_cameras_update(ZScene *s, float dt, float aspect);
void    z_camera_shake(ZScene *s, ZEntity cam, float amount);        /* adds trauma, 0..1 */
void    z_camera_defaults(ZCamera *c);
void    z_postfx_defaults(ZPostFX *f);

/* Default-initialises a component and sets its mask bit. */
void z_entity_add_rigidbody(ZEntityData *d);
void z_entity_add_collider(ZEntityData *d);
void z_entity_add_audio(ZEntityData *d);
void z_entity_add_animator(ZEntityData *d);
void z_entity_add_ui(ZEntityData *d, ZUIType type);
void z_entity_add_particles(ZEntityData *d);
void z_entity_add_collider3d(ZEntityData *d, ZShape3D shape);
void z_entity_add_ai(ZEntityData *d);
void z_entity_add_navmesh(ZEntityData *d);
void z_entity_add_terrain(ZEntityData *d);
void z_entity_add_body3d(ZEntityData *d);
void z_entity_add_mesh(ZEntityData *d, const char *mesh);   /* default white material */
void z_entity_add_joint(ZEntityData *d, ZJointType type);
void z_entity_add_light(ZEntityData *d, ZLightType type);
void z_entity_add_timeline(ZEntityData *d);
void z_entity_add_tilemap(ZEntityData *d, int width, int height);
void z_entity_remove_tilemap(ZEntityData *d);   /* frees the tile buffer */

/* Deep-copies the subtree under src_root of `src` into `dst` below dst_parent. Works across scenes. */
ZEntity z_entity_copy_tree(ZScene *dst, const ZScene *src, ZEntity src_root, ZEntity dst_parent);
/* World-space size of the entity's sprite, taking the current animation frame into account. */
ZVec2 z_entity_sprite_size(const ZScene *s, ZEntity e);
/* Posed local bounds, includes skeleton offset and flips. */
bool z_entity_sprite_bounds(const ZScene *s, ZEntity e, ZRect *bounds);

/* Prefabs: reusable entity trees stored as .zprefab (scene format with one root). */
bool z_prefab_variant_save(ZScene *s, ZEntity root, const char *path);
bool    z_prefab_save(const ZScene *s, ZEntity root, const char *path);
/* Instantiates the prefab below `parent`; the new root remembers its source in .prefab. */
ZEntity z_prefab_instantiate(ZScene *dst, const char *path, ZEntity parent);
void    z_prefab_cache_clear(void);

/* ---- prefab instances: nesting and overrides ----
 * Instances are stored expanded in scenes. Every entity of an instance remembers (override_mask) which of its
 * components/transform/name/active differ from the prefab; a refresh rebuilds the instance from the prefab file
 * and keeps exactly those parts. Prefabs may contain other prefab instances; those are refreshed recursively. */
ZEntity z_prefab_root_of(const ZScene *s, ZEntity e);          /* innermost prefab instance root containing e, or null */
uint32_t z_prefab_diff(const ZScene *s, ZEntity e);            /* override bits of e against its prefab (does not store them) */
void    z_scene_update_overrides(ZScene *s);                   /* recompute override_mask of every instance entity */
ZEntity z_prefab_refresh(ZScene *s, ZEntity root, bool keep_overrides);   /* returns the new root */
int     z_scene_refresh_prefabs(ZScene *s);                    /* refresh all top-level instances; returns how many */
bool    z_prefab_revert_part(ZScene *s, ZEntity e, uint32_t bit);         /* take one overridden part back from the prefab */
void    z_prefab_clear_overrides(ZScene *s, ZEntity root);     /* after applying: the instance equals its prefab */

/* Blend distinct source cameras into an output camera; world-space transforms. */
bool z_camera_blend(ZScene *scene,ZEntity output,ZEntity from,ZEntity to,float weight);

/* Scene (de)serialization: human readable, diff-friendly text (.zscene). */
bool z_scene_save(const ZScene *s, const char *path);
bool z_scene_load(ZScene *s, const char *path);

#ifdef __cplusplus
}
#endif
#endif
