/* Serializable pipeline policy plus per-call, graph-tracked extension passes. */
#ifndef ZEPHYRA_RENDER_PIPELINE_H
#define ZEPHYRA_RENDER_PIPELINE_H
#include "zephyra/core.h"
#include "zephyra/render_graph.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum ZToneMapping { Z_TONEMAP_ACES, Z_TONEMAP_REINHARD, Z_TONEMAP_LINEAR } ZToneMapping;
typedef struct ZRenderPipelineSettings {
    bool shadows,depth_prepass,ssao,sky,transparent,bloom,instancing,static_batching;
    int batch_limit;                /* 2..4096 instances per draw */
    ZToneMapping tone_mapping;
    float exposure;                /* multiplier, positive; composes with the view's exposure */
} ZRenderPipelineSettings;
typedef enum ZRenderPipelineStage {
    Z_RENDER_AFTER_DEPTH,Z_RENDER_BEFORE_OPAQUE,Z_RENDER_AFTER_OPAQUE,
    Z_RENDER_AFTER_TRANSPARENT,Z_RENDER_BEFORE_POST,Z_RENDER_AFTER_POST,Z_RENDER_STAGE_COUNT
} ZRenderPipelineStage;
enum {
    Z_RENDER_HDR=1u<<0,Z_RENDER_DEPTH=1u<<1,Z_RENDER_AO=1u<<2,
    Z_RENDER_SHADOWS=1u<<3,Z_RENDER_OUTPUT=1u<<4,Z_RENDER_SCRATCH=1u<<5
};
struct ZScene; struct ZRenderView3D;
typedef struct ZRenderPipelineContext {
    const struct ZScene *scene; const struct ZRenderView3D *view;
    int width,height,viewport[4];
    uint32_t hdr_fbo,hdr_color,depth,ao,shadow_array,output_fbo,scratch_fbo,scratch_color;
} ZRenderPipelineContext;
typedef void (*ZRenderPipelineExecute)(const ZRenderPipelineContext *context,void *user);
typedef struct ZRenderPipelinePass {
    char name[64]; ZRenderPipelineStage stage;
    uint32_t reads,writes;          /* Z_RENDER_* resource access; scratch is initially undefined */
    ZRenderPipelineExecute execute; void *user;
} ZRenderPipelinePass;
#define Z_RENDER_PIPELINE_PASSES 8
typedef struct ZRenderPipeline {
    ZRenderPipelineSettings settings;
    ZRenderPipelinePass passes[Z_RENDER_PIPELINE_PASSES]; int pass_count;
} ZRenderPipeline;
void z_render_pipeline_defaults(ZRenderPipelineSettings *settings);
void z_render_pipeline_init(ZRenderPipeline *pipeline);
bool z_render_pipeline_validate(const ZRenderPipelineSettings *settings);
bool z_render_pipeline_load(ZRenderPipelineSettings *settings,const char *path);
bool z_render_pipeline_save(const ZRenderPipelineSettings *settings,const char *path);
bool z_render_pipeline_add(ZRenderPipeline *pipeline,const ZRenderPipelinePass *pass);
#ifdef __cplusplus
}
#endif
#endif
