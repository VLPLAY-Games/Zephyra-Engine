/* Fake compositor/dispatch with real GL and the production stereo renderer. */
#define Z_XR_DISPATCH_ONLY
#define main xr_lifecycle_fixture_main
#include "xr_lifecycle_test.c"
#undef main
#include "zephyra/xr_render.h"
#include "zephyra/renderer.h"
#include "zephyra/gl.h"
static int submissions;
static XrResult XRAPI_PTR stereo_end(XrSession session, const XrFrameEndInfo *end) {
    (void)session;
    REQUIRE(end->layerCount == 1);
    const XrCompositionLayerProjection *layer = (const void *)end->layers[0];
    REQUIRE(layer->viewCount == 2);
    for (unsigned e = 0; e < 2; e++) {
        REQUIRE(fabsf(layer->views[e].pose.position.x - (e ? .032f : -.032f)) < .001f);
        REQUIRE(layer->views[e].subImage.imageRect.extent.width == 128);
    }
    submissions++;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR stereo_views(XrSession session, const XrViewLocateInfo *info, XrViewState *state,
                                       uint32_t cap, uint32_t *count, XrView *views) {
    XrResult result = locate_views(session, info, state, cap, count, views);
    for (unsigned e = 0; e < 2; e++)
        views[e].pose.position.x = e ? .032f : -.032f;
    return result;
}
static XrResult XRAPI_PTR stereo_wait(XrSession s, const XrFrameWaitInfo *i, XrFrameState *f) {
    (void)s;
    (void)i;
    f->predictedDisplayTime = (frames + 1) * 11111111LL;
    f->predictedDisplayPeriod = 11111111;
    f->shouldRender = true;
    return XR_SUCCESS;
}
int main(void) {
    ZWindow *window = z_window_create("XR stereo graph fixture", 128, 128);
    REQUIRE(window);
    REQUIRE(z_renderer_init());
    ZXr x = fixture();
    x.running = true;
    x.state = XR_SESSION_STATE_FOCUSED;
    x.EndFrame = stereo_end;
    x.LocateViews = stereo_views;
    x.WaitFrame = stereo_wait;
    GLuint textures[2];
    glGenTextures(2, textures);
    XrSwapchainImageOpenGLKHR images[2] = {{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR}, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR}};
    for (unsigned e = 0; e < 2; e++) {
        glBindTexture(GL_TEXTURE_2D, textures[e]);
        glTexImage2D(GL_TEXTURE_2D, 0, 0x8C43, 128, 128, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        images[e].image = textures[e];
        x.images[e] = &images[e];
        x.image_count[e] = 1;
        x.width[e] = x.height[e] = 128;
        x.chains[e] = (XrSwapchain)(uintptr_t)(e + 1);
    }
    ZScene scene;
    z_scene_init(&scene, "Stereo");
    ZEntity cube = z_entity_create(&scene, "cube", 0);
    ZEntityData *d = z_entity_get(&scene, cube);
    z_entity_add_mesh(d, "primitive:cube");
    d->mesh.unlit = true;
    d->mesh.color = (ZColor){1, .1f, .05f, 1};
    d->transform.z = -2;
    ZXrStereo *stereo = z_xr_stereo_create();
    REQUIRE(stereo);
    ZXrRig rig;
    z_xr_rig_init(&rig);
    ZRenderPipeline pipeline;
    z_render_pipeline_init(&pipeline);
    z_xr_render_defaults(&pipeline.settings);
    pipeline.settings.post.aa = Z_AA_TAA;
    ZRenderTarget mirror = {0};
    REQUIRE(z_rt_create(&mirror, 128, 128));
    z_rt_set_depth(&mirror, true);
    ZXrFrame f;
    for (int i = 0; i < 7; i++) {
        REQUIRE(z_xr_begin(&x, &f));
        z_xr_rig_update(&rig, &f, .01f);
        rig.origin.x = .01f * i;
        if (i == 2) {
            pipeline.settings.post.ssr = true;
            pipeline.settings.post.motion_blur = true;
            pipeline.settings.post.dof = true;
            pipeline.settings.post.fog = true;
        }
        if (i == 3)
            pipeline.settings.post.aa = Z_AA_MSAA;
        if (i == 4)
            pipeline.settings.post.aa = Z_AA_FXAA;
        if (i == 5)
            pipeline.settings.post.aa = Z_AA_NONE;
        z_rt_bind(&mirror, 0, 0);
        REQUIRE(z_xr_stereo_render(stereo, &x, &f, &rig, &scene, &pipeline, .05f, 100, i * .01f, false, NULL, NULL, 128,
                                   128));
        ZXrTiming t = z_xr_stereo_timing(stereo);
        if (i == 1)
            REQUIRE(t.eyes[0].temporal_history_used && t.eyes[1].temporal_history_used);
        if (i == 3)
            REQUIRE(t.eyes[0].msaa_samples >= 2 && t.eyes[1].msaa_samples >= 2);
        if (i == 2)
            REQUIRE(t.eyes[0].post_passes >= 4 && t.eyes[1].post_passes >= 4);
        unsigned char pixel[4];
        glReadPixels(64, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        REQUIRE(pixel[0] > pixel[2]);
    }
    REQUIRE(submissions == 7 && acquires == 14 && releases == 14);
    ZXrTiming timing = z_xr_stereo_timing(stereo);
    REQUIRE(timing.frames == 7 && timing.budget_ms > 11 && timing.budget_ms < 12);
    GLuint read;
    glGenFramebuffers(1, &read);
    unsigned char pixels[2][128 * 128 * 4];
    for (unsigned e = 0; e < 2; e++) {
        glBindFramebuffer(GL_FRAMEBUFFER, read);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[e], 0);
        glReadPixels(0, 0, 128, 128, GL_RGBA, GL_UNSIGNED_BYTE, pixels[e]);
    }
    REQUIRE(memcmp(pixels[0], pixels[1], sizeof pixels[0]) != 0);
    REQUIRE(glGetError() == 0);
    z_xr_stereo_destroy(stereo);
    glDeleteFramebuffers(1, &read);
    glDeleteTextures(2, textures);
    z_rt_destroy(&mirror);
    z_scene_free(&scene);
    z_render3d_shutdown();
    z_renderer_shutdown();
    z_window_destroy(window);
    puts("Stereo graph/eye histories/effects/MSAA/projection submission/mirror/timing checks passed");
    return 0;
}
