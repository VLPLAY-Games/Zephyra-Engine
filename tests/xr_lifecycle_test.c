/* Dispatch fixture: exercises production state machine without a headset/loader.
 * Real loader/graphics binding acceptance is a separate hardware test. */
#include "../engine/src/xr_openxr.c"
#include "../engine/src/xr_app.c"
#define REQUIRE(c)                                                                                                     \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c);                                                            \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)
static int pending, starts, ends, frames, acquires, releases, stops;
static bool tracking = true, pressed = true, wait_failure, locate_failure;
static XrSessionState next_state;
static XrResult XRAPI_PTR poll_event(XrInstance i, XrEventDataBuffer *event) {
    (void)i;
    if (!pending)
        return XR_EVENT_UNAVAILABLE;
    pending--;
    if (pending == 7) {
        XrEventDataReferenceSpaceChangePending *c = (void *)event;
        *c = (XrEventDataReferenceSpaceChangePending){XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING};
        c->session = (XrSession)(uintptr_t)2;
        c->referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        c->changeTime = 500;
        pending = 0;
        return XR_SUCCESS;
    }
    XrEventDataSessionStateChanged *s = (void *)event;
    *s = (XrEventDataSessionStateChanged){XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED};
    s->session = (XrSession)(uintptr_t)2;
    s->state = next_state;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR begin_session(XrSession s, const XrSessionBeginInfo *i) {
    (void)s;
    REQUIRE(i->primaryViewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO);
    starts++;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR end_session(XrSession s) {
    (void)s;
    ends++;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR wait_frame(XrSession s, const XrFrameWaitInfo *w, XrFrameState *f) {
    (void)s;
    (void)w;
    f->predictedDisplayTime = 100 + frames * 100;
    f->predictedDisplayPeriod = 100;
    f->shouldRender = true;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR begin_frame(XrSession s, const XrFrameBeginInfo *b) {
    (void)s;
    (void)b;
    frames++;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR end_frame(XrSession s, const XrFrameEndInfo *e) {
    (void)s;
    REQUIRE(e->layerCount == 0);
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR sync_actions(XrSession s, const XrActionsSyncInfo *i) {
    (void)s;
    REQUIRE(i->countActiveActionSets == 1);
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR locate_space(XrSpace s, XrSpace b, XrTime t, XrSpaceLocation *l) {
    (void)s;
    (void)b;
    REQUIRE(t > 0);
    if (locate_failure)
        return XR_ERROR_RUNTIME_FAILURE;
    l->pose = identity();
    l->locationFlags = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    if (tracking)
        l->locationFlags |= XR_SPACE_LOCATION_POSITION_TRACKED_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR locate_views(XrSession s, const XrViewLocateInfo *i, XrViewState *state, uint32_t capacity,
                                       uint32_t *count, XrView *v) {
    (void)s;
    REQUIRE(i->displayTime > 0 && capacity == 2);
    *count = 2;
    state->viewStateFlags = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    for (int e = 0; e < 2; e++) {
        v[e].pose = identity();
        v[e].fov = (XrFovf){-.7f, .7f, .7f, -.7f};
    }
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR get_pose(XrSession s, const XrActionStateGetInfo *i, XrActionStatePose *p) {
    (void)s;
    (void)i;
    p->isActive = true;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR get_boolean(XrSession s, const XrActionStateGetInfo *i, XrActionStateBoolean *p) {
    (void)s;
    (void)i;
    p->isActive = true;
    p->currentState = pressed;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR get_float(XrSession s, const XrActionStateGetInfo *i, XrActionStateFloat *p) {
    (void)s;
    (void)i;
    p->isActive = true;
    p->currentState = .75f;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR get_vector(XrSession s, const XrActionStateGetInfo *i, XrActionStateVector2f *p) {
    (void)s;
    (void)i;
    p->isActive = true;
    p->currentState = (XrVector2f){.4f, .5f};
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR get_profile(XrSession s, XrPath hand, XrInteractionProfileState *p) {
    (void)s;
    (void)hand;
    p->interactionProfile = XR_NULL_PATH;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR stop_haptic(XrSession s, const XrHapticActionInfo *i) {
    (void)s;
    (void)i;
    stops++;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR haptic(XrSession s, const XrHapticActionInfo *i, const XrHapticBaseHeader *h) {
    (void)s;
    (void)i;
    const XrHapticVibration *v = (const void *)h;
    REQUIRE(v->amplitude <= 1 && v->duration > 0);
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR acquire(XrSwapchain s, const XrSwapchainImageAcquireInfo *i, uint32_t *index) {
    (void)s;
    (void)i;
    *index = 0;
    acquires++;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR wait_image(XrSwapchain s, const XrSwapchainImageWaitInfo *i) {
    (void)s;
    (void)i;
    return wait_failure ? XR_ERROR_RUNTIME_FAILURE : XR_SUCCESS;
}
static XrResult XRAPI_PTR release_image(XrSwapchain s, const XrSwapchainImageReleaseInfo *i) {
    (void)s;
    (void)i;
    releases++;
    return XR_SUCCESS;
}
static ZXr fixture(void) {
    ZXr x = {0};
    x.instance = (XrInstance)(uintptr_t)1;
    x.session = (XrSession)(uintptr_t)2;
    x.local = (XrSpace)(uintptr_t)3;
    x.base = x.local;
    x.view = (XrSpace)(uintptr_t)4;
    x.PollEvent = poll_event;
    x.BeginSession = begin_session;
    x.EndSession = end_session;
    x.WaitFrame = wait_frame;
    x.BeginFrame = begin_frame;
    x.EndFrame = end_frame;
    x.SyncActions = sync_actions;
    x.LocateSpace = locate_space;
    x.LocateViews = locate_views;
    x.GetActionStatePose = get_pose;
    x.GetActionStateBoolean = get_boolean;
    x.GetActionStateFloat = get_float;
    x.GetActionStateVector2f = get_vector;
    x.GetCurrentInteractionProfile = get_profile;
    x.StopHapticFeedback = stop_haptic;
    x.ApplyHapticFeedback = haptic;
    x.AcquireSwapchainImage = acquire;
    x.WaitSwapchainImage = wait_image;
    x.ReleaseSwapchainImage = release_image;
    x.haptic = (XrAction)(uintptr_t)5;
    return x;
}
static bool offer_gl = true;
static int destroyed_instances;
static XrResult XRAPI_PTR enumerate_extensions(const char *layer, uint32_t capacity, uint32_t *count,
                                               XrExtensionProperties *properties) {
    (void)layer;
    *count = offer_gl ? 1 : 0;
    if (capacity && offer_gl) {
        strcpy(properties[0].extensionName, XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);
        properties[0].extensionVersion = 10;
    }
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR create_instance(const XrInstanceCreateInfo *ci, XrInstance *instance) {
    REQUIRE(ci->enabledExtensionCount == 1 &&
            !strcmp(ci->enabledExtensionNames[0], XR_KHR_OPENGL_ENABLE_EXTENSION_NAME));
    REQUIRE(ci->applicationInfo.apiVersion == XR_MAKE_VERSION(1, 0, 0));
    *instance = (XrInstance)(uintptr_t)1;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR destroy_instance(XrInstance i) {
    (void)i;
    destroyed_instances++;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR instance_properties(XrInstance i, XrInstanceProperties *p) {
    (void)i;
    strcpy(p->runtimeName, "Fixture");
    p->runtimeVersion = XR_MAKE_VERSION(1, 0, 1);
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR get_system(XrInstance i, const XrSystemGetInfo *info, XrSystemId *system) {
    (void)i;
    REQUIRE(info->formFactor == XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY);
    *system = 1;
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR requirements(XrInstance i, XrSystemId system, XrGraphicsRequirementsOpenGLKHR *r) {
    (void)i;
    (void)system;
    r->minApiVersionSupported = XR_MAKE_VERSION(3, 3, 0);
    r->maxApiVersionSupported = XR_MAKE_VERSION(4, 6, 0);
    return XR_SUCCESS;
}
static XrResult XRAPI_PTR unused_function(void) { return XR_ERROR_FUNCTION_UNSUPPORTED; }
static XrResult XRAPI_PTR get_proc(XrInstance i, const char *name, PFN_xrVoidFunction *out) {
    (void)i;
    *out = (PFN_xrVoidFunction)unused_function;
#define ENTRY(n, f)                                                                                                    \
    if (!strcmp(name, "xr" #n))                                                                                        \
        *out = (PFN_xrVoidFunction)f;
    ENTRY(EnumerateInstanceExtensionProperties, enumerate_extensions)
    ENTRY(CreateInstance, create_instance)
    ENTRY(DestroyInstance, destroy_instance)
    ENTRY(GetInstanceProperties, instance_properties)
    ENTRY(GetSystem, get_system) ENTRY(GetOpenGLGraphicsRequirementsKHR, requirements)
#undef ENTRY
        return XR_SUCCESS;
}
static void bootstrap_test(void) {
    ZXr *x = calloc(1, sizeof *x);
    REQUIRE(x);
    x->get = get_proc;
    offer_gl = false;
    REQUIRE(!setup(x, NULL) && strstr(x->error, "XR_KHR_opengl_enable"));
    REQUIRE(!x->instance);
    z_xr_destroy(x);
    x = calloc(1, sizeof *x);
    REQUIRE(x);
    x->get = get_proc;
    offer_gl = true;
    REQUIRE(!setup(x, NULL) && strstr(x->error, "current window GL context"));
    REQUIRE(x->instance && strstr(x->runtime, "Fixture"));
    z_xr_destroy(x);
    REQUIRE(destroyed_instances == 1);
}
static void app_detach_test(void) {
    ZScene scene;
    z_scene_init(&scene, "XR scene replacement");
    ZXrApp app = {0};
    z_xr_rig_init(&app.rig);
    app.scene = &scene;
    app.previous_render = scene.render_settings;
    scene.render_settings.exposure = 2.5f;
    app.controller[0] = z_entity_create(&scene, "temporary controller", 0);
    ZEntity controller = app.controller[0];
    z_xr_app_scene_will_change(&app);
    REQUIRE(!app.scene && !z_entity_valid(&scene, controller) && app.settings.render.exposure == 2.5f);
    REQUIRE(scene.render_settings.exposure == app.previous_render.exposure);
    z_scene_free(&scene);
    /* Partial factory teardown must not save uninitialized map overrides. */
    ZXrApp *partial = calloc(1, sizeof *partial);
    REQUIRE(partial);
    strcpy(partial->user_settings, "xr-incomplete-factory");
    z_xr_app_destroy(partial);
    REQUIRE(!z_file_exists("xr-incomplete-factory.0.zinput"));
}
int main(void) {
    app_detach_test();
    bootstrap_test();
    ZXr x = fixture();
    ZXrFrame f;
    ZXrImage image;
    REQUIRE(z_xr_begin(&x, &f) && !f.running);
    REQUIRE(!z_xr_end(&x));
    pending = 1;
    next_state = XR_SESSION_STATE_READY;
    REQUIRE(z_xr_begin(&x, &f) && f.running && !f.focused && starts == 1);
    REQUIRE(!z_xr_begin(&x, &f));
    REQUIRE(z_xr_end(&x));
    pending = 1;
    next_state = XR_SESSION_STATE_FOCUSED;
    REQUIRE(z_xr_begin(&x, &f));
    REQUIRE(f.focused && f.hands[0].select_pressed && f.hands[0].active);
    REQUIRE(z_xr_haptic(&x, 0, 2, .01f, 0));
    REQUIRE(!z_xr_haptic(&x, 0, NAN, .01f, 0));
    REQUIRE(!z_xr_haptic(&x, 2, 1, .01f, 0));
    XrSwapchainImageOpenGLKHR images[1] = {{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR, NULL, 17}};
    x.images[0] = images;
    x.image_count[0] = 1;
    x.width[0] = 100;
    x.height[0] = 100;
    wait_failure = true;
    REQUIRE(!z_xr_acquire(&x, 0, &image));
    REQUIRE(!z_xr_end(&x));
    wait_failure = false;
    REQUIRE(z_xr_acquire(&x, 0, &image));
    REQUIRE(image.texture == 17 && acquires == 1);
    REQUIRE(!z_xr_acquire(&x, 0, &image));
    REQUIRE(z_xr_release(&x, 0) && releases == 1);
    REQUIRE(!z_xr_release(&x, 0));
    REQUIRE(z_xr_end(&x));
    tracking = false;
    REQUIRE(z_xr_begin(&x, &f));
    REQUIRE(f.hands[0].select_released && !f.hands[0].active);
    REQUIRE(!z_xr_haptic(&x, 0, 1, .01f, 0));
    REQUIRE(z_xr_end(&x));
    tracking = true;
    pending = 8;
    REQUIRE(z_xr_begin(&x, &f));
    REQUIRE(!f.reference_changed);
    REQUIRE(z_xr_end(&x));
    REQUIRE(z_xr_begin(&x, &f));
    REQUIRE(f.reference_changed);
    REQUIRE(z_xr_end(&x));
    pending = 1;
    next_state = XR_SESSION_STATE_VISIBLE;
    REQUIRE(z_xr_begin(&x, &f));
    REQUIRE(!f.focused && f.hands[0].select_released);
    REQUIRE(z_xr_end(&x));
    pending = 1;
    next_state = XR_SESSION_STATE_STOPPING;
    REQUIRE(z_xr_begin(&x, &f) && !f.running && ends == 1);
    REQUIRE(stops > 0);
    pending = 1;
    next_state = XR_SESSION_STATE_READY;
    REQUIRE(z_xr_begin(&x, &f) && starts == 2);
    REQUIRE(z_xr_end(&x));
    locate_failure = true;
    REQUIRE(!z_xr_begin(&x, &f) && !x.begun);
    locate_failure = false;
    pending = 1;
    next_state = XR_SESSION_STATE_LOSS_PENDING;
    REQUIRE(z_xr_begin(&x, &f) && f.loss_pending && !f.running);
    REQUIRE(!z_xr_use_stage(&x, true));
    REQUIRE(z_xr_use_stage(&x, false));
    ZXr *out = (ZXr *)(uintptr_t)1;
    char error[512];
    REQUIRE(!z_xr_create(NULL, &out, error, sizeof error) && out == NULL && error[0]);
    puts("OpenXR lifecycle/frames/focus/tracking/swapchain failure checks passed");
    return 0;
}
