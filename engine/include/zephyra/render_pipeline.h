/* Serializable pipeline policy plus per-call, graph-tracked extension passes. */
#ifndef ZEPHYRA_RENDER_PIPELINE_H
#define ZEPHYRA_RENDER_PIPELINE_H
#include "zephyra/core.h"
#include "zephyra/render_graph.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum ZToneMapping { Z_TONEMAP_ACES, Z_TONEMAP_REINHARD, Z_TONEMAP_LINEAR } ZToneMapping;
typedef enum ZAntiAliasing { Z_AA_NONE, Z_AA_FXAA, Z_AA_TAA, Z_AA_MSAA } ZAntiAliasing;
typedef struct ZPost3D {
    ZAntiAliasing aa;
    int msaa_samples; /* 2, 4 or 8, clamped to device support */
    bool motion_blur, dof, ssr, fog;
    float taa_weight, shutter, max_blur_pixels;
    float focus_distance, focus_range, aperture;
    float ssr_strength, ssr_distance, ssr_thickness;
    float fog_density, fog_height, fog_falloff, fog_distance, fog_anisotropy;
    float fog_color[3];
    float lut_strength;
    char lut[256]; /* standard 3D .cube; display-referred RGB after tone mapping */
} ZPost3D;
void z_post3d_defaults(ZPost3D *post);
bool z_post3d_validate(const ZPost3D *post);
bool z_post3d_encode(const ZPost3D *post, char *text, size_t capacity);
bool z_post3d_decode(ZPost3D *post, const char *text);
/* CUBE data is red-fastest, suitable for GL_TEXTURE_3D. Initialize to zero. */
typedef struct ZColorLUT { int size; float domain_min[3],domain_max[3]; float *rgb; } ZColorLUT;
bool z_color_lut_load(ZColorLUT *lut, const char *path);
void z_color_lut_free(ZColorLUT *lut);
void z_color_lut_sample(const ZColorLUT *lut,const float rgb[3],float out[3]);
typedef struct ZRenderPipelineSettings {
    bool shadows,depth_prepass,ssao,sky,transparent,bloom,instancing,static_batching;
    int batch_limit;                /* 2..4096 instances per draw */
    ZToneMapping tone_mapping;
    float exposure;                /* multiplier, positive; composes with the view's exposure */
    ZPost3D post;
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
