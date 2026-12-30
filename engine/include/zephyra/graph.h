/* Zephyra Engine - visual scripting graphs (Blueprint-style nodes).
 *
 * A graph is data: nodes + links. It can be interpreted directly by the
 * engine (editor play mode) or compiled to C by z_graph_to_c() for shipping
 * builds. Both paths share the script API in script.h, so behaviour matches.
 * Arithmetic wires carry floats; bool values are 0/1. Typed composite/wide
 * variable pins carry script-local copy handles rather than lossy numeric data. */
#ifndef ZEPHYRA_GRAPH_H
#define ZEPHYRA_GRAPH_H

#include "zephyra/core.h"
#include "zephyra/value.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum ZPinType { Z_PIN_EXEC, Z_PIN_FLOAT, Z_PIN_BOOL, Z_PIN_INT, Z_PIN_STRING, Z_PIN_CHAR, Z_PIN_ENTITY, Z_PIN_VEC3, Z_PIN_ARRAY, Z_PIN_DOUBLE, Z_PIN_INT64, Z_PIN_ACTOR_CLASS, Z_PIN_WIDGET, Z_PIN_STRUCT, Z_PIN_ENUM } ZPinType;

typedef enum ZNodeType {
    /* events */
    ZN_ON_START, ZN_ON_UPDATE, ZN_ON_COLLISION_ENTER, ZN_ON_COLLISION_EXIT, ZN_ON_TRIGGER_ENTER, ZN_ON_KEY_PRESSED, ZN_ON_UI_CLICK,
    /* flow */
    ZN_BRANCH, ZN_SEQUENCE, ZN_REPEAT,
    /* variables */
    ZN_GET_VAR, ZN_SET_VAR,
    /* math */
    ZN_ADD, ZN_SUB, ZN_MUL, ZN_DIV, ZN_MIN, ZN_MAX, ZN_ABS, ZN_SIN, ZN_COS, ZN_SQRT, ZN_CLAMP, ZN_LERP, ZN_RANDOM,
    /* logic */
    ZN_GREATER, ZN_LESS, ZN_EQUAL, ZN_AND, ZN_OR, ZN_NOT,
    /* input & time */
    ZN_KEY_DOWN, ZN_KEY_AXIS, ZN_DELTA_TIME, ZN_TIME,
    /* transform */
    ZN_GET_POS_X, ZN_GET_POS_Y, ZN_SET_POSITION, ZN_TRANSLATE, ZN_GET_ROTATION, ZN_SET_ROTATION, ZN_ROTATE,
    ZN_SET_SCALE, ZN_DESTROY_SELF, ZN_DESTROY_OTHER, ZN_SET_ACTIVE,
    /* physics */
    ZN_GET_VEL_X, ZN_GET_VEL_Y, ZN_SET_VELOCITY, ZN_SET_VEL_X, ZN_SET_VEL_Y, ZN_ADD_IMPULSE,
    /* misc */
    ZN_SET_COLOR, ZN_OTHER_NAME_IS, ZN_PRINT,
    /* audio & animation */
    ZN_PLAY_SOUND, ZN_STOP_SOUNDS, ZN_PLAY_ANIMATION, ZN_STOP_ANIMATION, ZN_SET_ANIM_SPEED, ZN_SET_FLIP_X,
    /* UI, prefabs, game flow */
    ZN_SET_UI_TEXT, ZN_SET_ACTIVE_BY_NAME, ZN_SPAWN_PREFAB, ZN_LOAD_SCENE, ZN_QUIT_GAME,
    /* particles & tilemaps */
    ZN_PLAY_PARTICLES, ZN_STOP_PARTICLES, ZN_EMIT_BURST, ZN_SET_TILE, ZN_GET_TILE,
    /* timing */
    ZN_DELAY, ZN_CANCEL_DELAYS, ZN_PLAY_TIMELINE, ZN_STOP_TIMELINE,
    /* camera & lights */
    ZN_CAMERA_SHAKE, ZN_SET_CAMERA_ZOOM, ZN_SET_CAMERA_TARGET, ZN_SET_LIGHT_INTENSITY,
    /* saves & settings */
    ZN_SET_SAVED, ZN_GET_SAVED, ZN_HAS_SAVED, ZN_SAVE_TO_DISK, ZN_LOAD_SLOT, ZN_DELETE_SAVE, ZN_SET_FULLSCREEN, ZN_SET_VOLUME,
    /* input actions & physics queries */
    ZN_PLAY_MUSIC, ZN_STOP_MUSIC, ZN_SET_BUS_VOLUME, ZN_SET_LANGUAGE, ZN_MOVE_ALONG_PATH, ZN_SET_ANIM_PARAM, ZN_SAVE_UI_TEXT, ZN_SET_UI_VALUE, ZN_GET_UI_VALUE,
    ZN_ACTION_VALUE, ZN_ACTION_DOWN, ZN_ACTION_PRESSED, ZN_ACTION_AXIS, ZN_RAYCAST_HIT, ZN_RAYCAST_DISTANCE,
    /* user functions */
    ZN_FUNCTION, ZN_CALL_FUNCTION,
    /* 3D */
    ZN_NAV_MOVE3, ZN_PLAY_MODEL_ANIM, ZN_SET_VELOCITY3, ZN_MOVE3, ZN_ADD_IMPULSE3, ZN_GET_VEL_Y3, ZN_RAYCAST3_HIT, ZN_RAYCAST3_DISTANCE, ZN_IS_GROUNDED3,
    ZN_GET_POS_Z, ZN_SET_POSITION3, ZN_TRANSLATE3, ZN_ROTATE3, ZN_SET_ROTATION3, ZN_SET_SCALE3, ZN_SET_MESH_COLOR,
    /* text variables */
    ZN_TEXT_SET, ZN_TEXT_FROM_UI, ZN_TEXT_TO_UI, ZN_TEXT_TO_SAVE, ZN_TEXT_FROM_SAVE, ZN_TEXT_EQUALS, ZN_TEXT_LENGTH,
    ZN_EVENT_VALUE, ZN_TO_INT,
    ZN_ARRAY_GET, ZN_ARRAY_SET, ZN_ARRAY_CLEAR, ZN_RENDER_SET, ZN_RENDER_GET, ZN_RENDER_SAVE, ZN_RENDER_LOAD, ZN_LUT_SET,
    ZN_FILE_READ_PROJECT, ZN_FILE_READ_USER, ZN_FILE_WRITE_USER, ZN_SET_RESOLUTION,
    ZN_FLOOR, ZN_CEIL, ZN_ATAN2, ZN_MOD,
    ZN_CALL_PARENT,
    ZN_ACTOR_FIND, ZN_ACTOR_COUNT, ZN_ACTOR_GET, ZN_ACTOR_SET, ZN_VALUE_TEXT_GET, ZN_VALUE_TEXT_SET, ZN_VALUE_COPY,
    ZN_VALUE_LENGTH, ZN_VALUE_RESIZE,
    ZN_ON_SCENE_END, ZN_SCENE_OBJECT, ZN_SCENE_INSTANCE, ZN_SCENE_ADDITIVE, ZN_SCENE_UNLOAD,
    ZN_ACTOR_REFERENCE, ZN_CLASS_LITERAL, ZN_CLASS_MATCH,
    ZN_STRUCT_GET, ZN_STRUCT_WITH, ZN_ENUM_EQUAL,
    ZN_PURE_CALL,
    ZN_OBJECT_VALID, ZN_WIDGET_VALID, ZN_ACTOR_IS_A, ZN_WIDGET_CREATE, ZN_WIDGET_ATTACH, ZN_WIDGET_REMOVE,
    ZN_REFERENCE_GET, ZN_REFERENCE_SET,
    ZN_TYPED_ARRAY_GET, ZN_TYPED_ARRAY_WITH, ZN_TYPED_ARRAY_LENGTH,
    ZN_COUNT
} ZNodeType;

enum { ZP_VAR = 1, ZP_KEY = 2, ZP_KEY2 = 4, ZP_TEXT = 8, ZP_AUDIO = 16, ZP_ANIM = 32, ZP_TEXT2 = 64, ZP_PREFAB = 128, ZP_SCENE = 256 };   /* which extra parameters a node uses */

#define Z_NODE_MAX_IN 5
#define Z_NODE_MAX_OUT 3
#define Z_GRAPH_MAX_NODES 512
#define Z_GRAPH_MAX_VARS 16

typedef struct ZPinDef { const char *name; ZPinType type; float def; } ZPinDef;

typedef struct ZNodeDef {
    const char *key;        /* stable identifier used in files and generated code */
    const char *title;
    const char *category;
    int n_in, n_out;
    ZPinDef in[Z_NODE_MAX_IN], out[Z_NODE_MAX_OUT];
    unsigned params;
} ZNodeDef;

typedef struct ZGraphNode {
    int id;
    ZNodeType type;
    float x, y;                 /* position in the editor canvas */
    int ivalue, ivalue2;        /* variable index / key codes */
    char text[128];             /* label / entity name / asset path */
    char text2[128];            /* second string (e.g. text prefix) */
    float defaults[Z_NODE_MAX_IN];   /* values of unconnected data inputs */
} ZGraphNode;

typedef struct ZGraphLink { int from_node, from_pin, to_node, to_pin; char from_parameter[32],to_parameter[32]; } ZGraphLink;

enum { Z_VAR_GLOBAL, Z_VAR_INPUT, Z_VAR_OUTPUT, Z_VAR_LOCAL };
typedef struct ZGraphVar { char name[32]; float def; ZValue value; char owner[64]; int role; } ZGraphVar;

typedef struct ZGraph {
    char name[64];
    char path[256];
    char parent[256]; /* project-relative graph class, empty for legacy graphs */
    ZGraphNode *nodes; int node_count, node_cap;
    ZGraphLink *links; int link_count, link_cap;
    ZGraphVar vars[Z_GRAPH_MAX_VARS]; int var_count;
    int next_id;
} ZGraph;

struct ZGraph;struct ZGraphNode;
const ZNodeDef *z_node_def(ZNodeType t);
int z_graph_parameter_pin(const struct ZGraph*,const struct ZGraphNode*,bool output,const char *name);
void z_graph_rebind_parameters(struct ZGraph*,const struct ZGraph *before);
int z_graph_parameters(const struct ZGraph*,const char *function,int role,ZGraphVar *out,int capacity);
int z_graph_pin_count(const struct ZGraph*,const struct ZGraphNode*,bool output);
const char *z_graph_pin_name(const struct ZGraph*,const struct ZGraphNode*,bool output,int pin);
ZPinType z_graph_pin_type(const struct ZGraph *graph,const struct ZGraphNode *node,bool output,int pin);
bool z_node_is_event(ZNodeType t);

void z_graph_init(ZGraph *g, const char *name);
void z_graph_free(ZGraph *g);
int  z_graph_add_node(ZGraph *g, ZNodeType type, float x, float y);   /* returns node id, -1 if full */
void z_graph_remove_node(ZGraph *g, int id);
ZGraphNode *z_graph_find_node(const ZGraph *g, int id);
/* Connects output pin -> input pin if the pin kinds are compatible. An input
 * accepts one link; an exec output feeds one node. Returns false if refused. */
bool z_graph_connect(ZGraph *g, int from_node, int from_pin, int to_node, int to_pin);
void z_graph_disconnect(ZGraph *g, int to_node, int to_pin);         /* removes the link into an input */
void z_graph_remove_link_at(ZGraph *g, int index);
const ZGraphLink *z_graph_link_into(const ZGraph *g, int node, int in_pin);
const ZGraphLink *z_graph_link_from(const ZGraph *g, int node, int out_pin);
int  z_graph_add_var(ZGraph *g, const char *name, float def);        /* index or -1 */

bool z_graph_save(const ZGraph *g, const char *path);
bool z_graph_load(ZGraph *g, const char *path);
/* Resolves inheritance into an independent executable graph; output must be initialized. */
bool z_graph_resolve(const ZGraph *local, ZGraph *out);

/* Keys offered by key nodes. */
int z_graph_key_count(void);
int z_graph_key_code(int index);
const char *z_graph_key_name(int index);
int z_graph_key_index(int code);

/* Generates C source for the graph. `ident` must be a valid C identifier
 * fragment; the vtable is named zg_<ident>_vtable. Free with z_free. */
char *z_graph_to_c(const ZGraph *g, const char *ident);
char *z_graph_compile(const ZGraph *g, const char *ident, int *problem_node, char *error, size_t capacity);

bool z_graph_value_schema(const ZGraph*,const ZGraphNode*,int,ZValue*);
#ifdef __cplusplus
}
#endif
#endif
