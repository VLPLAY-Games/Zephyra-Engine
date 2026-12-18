/* Material assets and a bounded, cycle-checked shader DAG. CPU authoring requires no GL. */
#ifndef ZEPHYRA_MATERIAL_H
#define ZEPHYRA_MATERIAL_H
#include "zephyra/core.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_MATERIAL_PARAMETERS 16
#define Z_MATERIAL_TEXTURES 4
#define Z_MATERIAL_NODES 128
#define Z_MATERIAL_INPUTS 8
#define Z_MATERIAL_ERROR 2048
/* Graph values are RGBA vectors. Scalar operations broadcast .x; surface scalar
 * outputs consume .x, vector outputs consume .xyz. Explicit channel nodes unpack. */
typedef enum ZMaterialNodeType {
    ZMN_OUTPUT, ZMN_CONSTANT, ZMN_PARAMETER, ZMN_UV, ZMN_TIME,
    ZMN_POSITION, ZMN_WORLD_POSITION, ZMN_NORMAL, ZMN_VIEW,
    ZMN_BASE_COLOR, ZMN_EMISSION, ZMN_METALLIC, ZMN_ROUGHNESS,
    ZMN_TEXTURE, ZMN_ADD, ZMN_SUBTRACT, ZMN_MULTIPLY, ZMN_DIVIDE,
    ZMN_MIX, ZMN_CLAMP, ZMN_POWER, ZMN_SINE, ZMN_COSINE, ZMN_ABS,
    ZMN_FRACT, ZMN_ONE_MINUS, ZMN_NORMALIZE, ZMN_DOT, ZMN_SMOOTHSTEP,
    ZMN_CHANNEL, ZMN_COMBINE, ZMN_CHECKER, ZMN_FRESNEL, ZMN_NORMAL_MAP,
    ZMN_COUNT
} ZMaterialNodeType;
typedef struct ZMaterialNodeDef { const char *key,*name; int inputs; const char *pins[8]; } ZMaterialNodeDef;
typedef struct ZMaterialNode {
    int id; ZMaterialNodeType type; float x,y;
    int input[8];           /* upstream node IDs; -1 = node-specific default */
    float value[4];         /* constant / parameter default */
    int slot;              /* parameter / texture slot, channel index */
    bool srgb;             /* texture: decode RGB from sRGB into linear */
    char name[32];          /* parameter label */
} ZMaterialNode;
typedef struct ZMaterialGraph {
    char name[64]; ZMaterialNode nodes[Z_MATERIAL_NODES]; int count,next_id;
} ZMaterialGraph;
typedef enum ZMaterialMode { Z_MATERIAL_OPAQUE, Z_MATERIAL_MASKED, Z_MATERIAL_TRANSPARENT } ZMaterialMode;
typedef enum ZMaterialShader { Z_MATERIAL_BUILTIN, Z_MATERIAL_GRAPH, Z_MATERIAL_GLSL } ZMaterialShader;
typedef struct ZMaterial {
    char name[64]; ZMaterialShader shader_kind; char shader[256];
    char albedo[256],normal_map[256];
    ZColor color,emission; float metallic,roughness,alpha_cutoff,bounds_padding;
    ZMaterialMode mode; bool double_sided,unlit,instancing;
    uint32_t parameter_overrides;
    float parameters[Z_MATERIAL_PARAMETERS][4];
    char textures[Z_MATERIAL_TEXTURES][256];
} ZMaterial;
typedef struct ZMaterialSource {
    char *glsl; uint64_t hash; bool deforms_vertices,object_space;
    float defaults[Z_MATERIAL_PARAMETERS][4]; char names[Z_MATERIAL_PARAMETERS][32];
} ZMaterialSource;
const ZMaterialNodeDef *z_material_node_def(ZMaterialNodeType type);
void z_material_defaults(ZMaterial *material);
void z_material_graph_init(ZMaterialGraph *graph,const char *name);
ZMaterialNode *z_material_graph_node(ZMaterialGraph *graph,int id);
int z_material_graph_add(ZMaterialGraph *graph,ZMaterialNodeType type,float x,float y);
void z_material_graph_remove(ZMaterialGraph *graph,int id);
bool z_material_graph_connect(ZMaterialGraph *graph,int from,int to,int input,char *error);
bool z_material_graph_validate(const ZMaterialGraph *graph,char *error);
bool z_material_graph_load(ZMaterialGraph *graph,const char *path,char *error);
bool z_material_graph_save(const ZMaterialGraph *graph,const char *path);
bool z_material_graph_compile(const ZMaterialGraph *graph,ZMaterialSource *source,char *error);
void z_material_source_free(ZMaterialSource *source);
bool z_material_load(ZMaterial *material,const char *path,char *error);
bool z_material_save(const ZMaterial *material,const char *path);
/* Loads/compiles graph or a GLSL hook file. On failure the previous source is preserved. */
bool z_material_source_load(const ZMaterial *material,ZMaterialSource *source,char *error);
/* Hash source/asset bytes, not timestamps: same-size edits in the same second are visible. */
uint64_t z_material_hash(const void *bytes,size_t size);
#ifdef __cplusplus
}
#endif
#endif
