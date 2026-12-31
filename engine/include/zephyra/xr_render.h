#ifndef ZEPHYRA_XR_RENDER_H
#define ZEPHYRA_XR_RENDER_H
#include "zephyra/xr_rig.h"
#include "zephyra/render3d.h"
#include "zephyra/render_pipeline.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZXrStereo ZXrStereo;
typedef struct ZXrTiming {
    double cpu_ms, gpu_ms, budget_ms;
    bool gpu_valid;
    uint64_t frames, over_budget, display_gaps;
    ZRender3DStats eyes[2];
} ZXrTiming;
ZXrStereo *z_xr_stereo_create(void);
void z_xr_stereo_destroy(ZXrStereo *);
ZMat4 z_xr_projection(const ZXrView *, float near_z, float far_z);
ZXrPose z_xr_world_pose(const ZXrRig *, ZXrPose);
/* Conservative defaults: MSAA4, no temporal blur/DoF/SSR. Explicit project
 * policy can enable stereo effects; histories remain independent per eye. */
void z_xr_render_defaults(ZRenderPipelineSettings *);
/* Caller begins frame. This renders and ends it, including non-renderable
 * frames. Optional Canvas is drawn per eye after HDR/post. Mirror targets the
 * framebuffer bound on entry. No compositor distortion/reprojection in engine. */
bool z_xr_stereo_render(ZXrStereo *, ZXr *, const ZXrFrame *, const ZXrRig *, const ZScene *, const ZRenderPipeline *,
                        float near_z, float far_z, float time, bool reset_history, ZXrCanvasRenderer *,
                        const ZXrCanvas *, int mirror_width, int mirror_height);
ZXrTiming z_xr_stereo_timing(const ZXrStereo *);
#ifdef __cplusplus
}
#endif
#endif
