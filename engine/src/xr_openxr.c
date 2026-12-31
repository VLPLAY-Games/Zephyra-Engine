#include "zephyra/xr.h"
#include <stdio.h>
#include <limits.h>
#define XR_NO_PROTOTYPES
#define XR_USE_GRAPHICS_API_OPENGL
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <unknwn.h>
#ifndef Z_XR_DISPATCH_ONLY
#include <GL/gl.h>
#define XR_USE_PLATFORM_WIN32
#endif
#else
#include <dlfcn.h>
#ifndef Z_XR_DISPATCH_ONLY
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <GL/glx.h>
#define XR_USE_PLATFORM_XLIB
#endif
#endif
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#define XR_FUNCTIONS(F)                                                                                                \
    F(DestroyInstance)                                                                                                 \
    F(GetInstanceProperties)                                                                                           \
    F(GetSystem)                                                                                                       \
    F(EnumerateEnvironmentBlendModes)                                                                                  \
    F(EnumerateViewConfigurationViews)                                                                                 \
    F(GetOpenGLGraphicsRequirementsKHR)                                                                                \
    F(CreateSession) F(DestroySession) F(EnumerateReferenceSpaces) F(CreateReferenceSpace) F(DestroySpace)             \
        F(EnumerateSwapchainFormats) F(CreateSwapchain) F(DestroySwapchain) F(EnumerateSwapchainImages) F(PollEvent)   \
            F(BeginSession) F(EndSession) F(WaitFrame) F(BeginFrame) F(EndFrame) F(LocateViews) F(LocateSpace)         \
                F(AcquireSwapchainImage) F(WaitSwapchainImage) F(ReleaseSwapchainImage) F(StringToPath)                \
                    F(PathToString) F(CreateActionSet) F(DestroyActionSet) F(CreateAction)                             \
                        F(SuggestInteractionProfileBindings) F(AttachSessionActionSets) F(CreateActionSpace)           \
                            F(SyncActions) F(GetActionStateBoolean) F(GetActionStateFloat) F(GetActionStateVector2f)   \
                                F(GetActionStatePose) F(GetCurrentInteractionProfile) F(ApplyHapticFeedback)           \
                                    F(StopHapticFeedback)
struct ZXr {
#ifdef _WIN32
    HMODULE loader;
#else
    void *loader;
#endif
    PFN_xrGetInstanceProcAddr get;
#define DECL(n) PFN_xr##n n;
    XR_FUNCTIONS(DECL)
#undef DECL
    XrInstance instance;
    XrSystemId system;
    XrSession session;
    XrSpace local, stage, view, base, grip[2], aim[2];
    XrSwapchain chains[2];
    XrSwapchainImageOpenGLKHR *images[2];
    uint32_t image_count[2], image_index[2], width[2], height[2];
    bool acquired[2], waited[2], running, begun, stage_available, loss, exit, changed, renderable, hand_active[2];
    XrEventDataReferenceSpaceChangePending reference_changes[8];
    unsigned reference_change_count;
    ZXrPose manual_reference_delta;
    XrSessionState state;
    XrTime time;
    XrDuration period;
    XrActionSet actions;
    XrAction grip_action, aim_action, select, menu, trigger, squeeze, stick, haptic;
    XrPath hand[2];
    bool down[2];
    char error[512], runtime[256];
    XrExtensionProperties *extensions;
    uint32_t extension_count;
};
static bool fail(ZXr *x, const char *operation, XrResult result) {
    snprintf(x->error, sizeof x->error, "OpenXR %s failed (%d). Desktop mode remains available.", operation,
             (int)result);
    return false;
}
#define CHECK(x, n, args)                                                                                              \
    do {                                                                                                               \
        XrResult result = (x)->n args;                                                                                 \
        if (XR_FAILED(result))                                                                                         \
            return fail(x, #n, result);                                                                                \
    } while (0)
static XrPosef identity(void) {
    XrPosef p = {{0, 0, 0, 1}, {0, 0, 0}};
    return p;
}
static ZXrPose pose(XrPosef p, XrSpaceLocationFlags flags) {
    ZXrPose r = {0};
    r.position = (ZVec3){p.position.x, p.position.y, p.position.z};
    r.rotation[0] = p.orientation.x;
    r.rotation[1] = p.orientation.y;
    r.rotation[2] = p.orientation.z;
    r.rotation[3] = p.orientation.w;
    r.position_valid = (flags & XR_SPACE_LOCATION_POSITION_VALID_BIT) != 0;
    r.orientation_valid = (flags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) != 0;
    r.tracked = (flags & (XR_SPACE_LOCATION_POSITION_TRACKED_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT)) ==
                (XR_SPACE_LOCATION_POSITION_TRACKED_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT);
    return r;
}
static XrPath path(ZXr *x, const char *name) {
    XrPath p = XR_NULL_PATH;
    if (XR_FAILED(x->StringToPath(x->instance, name, &p)))
        return XR_NULL_PATH;
    return p;
}
static bool action(ZXr *x, XrAction *out, const char *name, XrActionType type) {
    XrActionCreateInfo ci = {XR_TYPE_ACTION_CREATE_INFO};
    ci.actionType = type;
    snprintf(ci.actionName, sizeof ci.actionName, "%s", name);
    snprintf(ci.localizedActionName, sizeof ci.localizedActionName, "%s", name);
    ci.countSubactionPaths = 2;
    ci.subactionPaths = x->hand;
    CHECK(x, CreateAction, (x->actions, &ci, out));
    return true;
}
static bool bindings(ZXr *x, const char *profile, bool simple, bool vive, bool index, bool microsoft) {
    XrActionSuggestedBinding b[24];
    uint32_t count = 0;
    for (unsigned h = 0; h < 2; h++) {
        char s[256];
        const char *side = h ? "right" : "left";
#define B(a, suffix)                                                                                                   \
    do {                                                                                                               \
        snprintf(s, sizeof s, "/user/hand/%s/%s", side, suffix);                                                       \
        XrPath p = path(x, s);                                                                                         \
        if (!p)                                                                                                        \
            return fail(x, "binding path", XR_ERROR_PATH_INVALID);                                                     \
        b[count++] = (XrActionSuggestedBinding){x->a, p};                                                              \
    } while (0)
        B(grip_action, "input/grip/pose");
        B(aim_action, "input/aim/pose");
        B(haptic, "output/haptic");
        if (simple) {
            B(select, "input/select/click");
            B(menu, "input/menu/click");
        } else {
            B(trigger, "input/trigger/value");
            if (vive) {
                B(select, "input/trigger/click");
                B(squeeze, "input/squeeze/click");
                B(stick, "input/trackpad");
                B(menu, "input/menu/click");
            } else {
                B(stick, "input/thumbstick");
                if (index) {
                    B(select, "input/trigger/click");
                    B(squeeze, "input/squeeze/value");
                    B(menu, "input/b/click");
                } else if (microsoft) {
                    B(select, "input/trigger/value");
                    B(squeeze, "input/squeeze/click");
                    B(menu, "input/menu/click");
                } else {
                    B(select, "input/trigger/value");
                    B(squeeze, "input/squeeze/value");
                    if (!h) {
                        B(menu, "input/menu/click");
                    }
                }
            }
        }
#undef B
    }
    XrInteractionProfileSuggestedBinding ci = {XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    ci.interactionProfile = path(x, profile);
    ci.countSuggestedBindings = count;
    ci.suggestedBindings = b;
    XrResult r = x->SuggestInteractionProfileBindings(x->instance, &ci);
    /* Profiles not supported by an installed runtime are optional. */
    if (r == XR_ERROR_PATH_UNSUPPORTED)
        return true;
    if (XR_FAILED(r))
        return fail(x, "SuggestInteractionProfileBindings", r);
    return true;
}
static bool init_actions(ZXr *x) {
    x->hand[0] = path(x, "/user/hand/left");
    x->hand[1] = path(x, "/user/hand/right");
    if (!x->hand[0] || !x->hand[1])
        return fail(x, "hand paths", XR_ERROR_PATH_INVALID);
    XrActionSetCreateInfo set = {XR_TYPE_ACTION_SET_CREATE_INFO};
    strcpy(set.actionSetName, "gameplay");
    strcpy(set.localizedActionSetName, "Gameplay");
    CHECK(x, CreateActionSet, (x->instance, &set, &x->actions));
    if (!action(x, &x->grip_action, "grip_pose", XR_ACTION_TYPE_POSE_INPUT) ||
        !action(x, &x->aim_action, "aim_pose", XR_ACTION_TYPE_POSE_INPUT) ||
        !action(x, &x->select, "select", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !action(x, &x->menu, "menu", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !action(x, &x->trigger, "trigger", XR_ACTION_TYPE_FLOAT_INPUT) ||
        !action(x, &x->squeeze, "squeeze", XR_ACTION_TYPE_FLOAT_INPUT) ||
        !action(x, &x->stick, "stick", XR_ACTION_TYPE_VECTOR2F_INPUT) ||
        !action(x, &x->haptic, "haptic", XR_ACTION_TYPE_VIBRATION_OUTPUT))
        return false;
    if (!bindings(x, "/interaction_profiles/khr/simple_controller", true, false, false, false) ||
        !bindings(x, "/interaction_profiles/oculus/touch_controller", false, false, false, false) ||
        !bindings(x, "/interaction_profiles/htc/vive_controller", false, true, false, false) ||
        !bindings(x, "/interaction_profiles/valve/index_controller", false, false, true, false) ||
        !bindings(x, "/interaction_profiles/microsoft/motion_controller", false, false, false, true))
        return false;
    XrSessionActionSetsAttachInfo attach = {XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = 1;
    attach.actionSets = &x->actions;
    CHECK(x, AttachSessionActionSets, (x->session, &attach));
    for (unsigned h = 0; h < 2; h++) {
        XrActionSpaceCreateInfo ci = {XR_TYPE_ACTION_SPACE_CREATE_INFO};
        ci.subactionPath = x->hand[h];
        ci.poseInActionSpace = identity();
        ci.action = x->grip_action;
        CHECK(x, CreateActionSpace, (x->session, &ci, &x->grip[h]));
        ci.action = x->aim_action;
        CHECK(x, CreateActionSpace, (x->session, &ci, &x->aim[h]));
    }
    return true;
}
static bool setup(ZXr *x, ZWindow *window) {
    if (!x->get) {
#ifdef _WIN32
        x->loader = LoadLibraryExW(L"openxr_loader.dll", NULL, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (x->loader) {
            FARPROC address = GetProcAddress(x->loader, "xrGetInstanceProcAddr");
            _Static_assert(sizeof address == sizeof x->get, "Windows loader pointer size");
            memcpy(&x->get, &address, sizeof address);
        }
#else
        x->loader = dlopen("libopenxr_loader.so.1", RTLD_NOW | RTLD_LOCAL);
        if (x->loader)
            x->get = (PFN_xrGetInstanceProcAddr)dlsym(x->loader, "xrGetInstanceProcAddr");
#endif
    }
    if (!x->get)
        return fail(x, "loader missing: install an OpenXR loader and select an active runtime",
                    XR_ERROR_RUNTIME_UNAVAILABLE);
    PFN_xrEnumerateInstanceExtensionProperties enumerate = NULL;
    PFN_xrCreateInstance create = NULL;
    if (XR_FAILED(x->get(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", (PFN_xrVoidFunction *)&enumerate)) ||
        XR_FAILED(x->get(XR_NULL_HANDLE, "xrCreateInstance", (PFN_xrVoidFunction *)&create)) || !enumerate || !create)
        return fail(x, "loader entry points", XR_ERROR_FUNCTION_UNSUPPORTED);
    uint32_t n = 0;
    XrResult r = enumerate(NULL, 0, &n, NULL);
    if (XR_FAILED(r) || n > 4096)
        return fail(x, "extension enumeration", r);
    XrExtensionProperties *ext = calloc(n ? n : 1, sizeof *ext);
    if (!ext)
        return fail(x, "allocation", XR_ERROR_OUT_OF_MEMORY);
    for (uint32_t i = 0; i < n; i++)
        ext[i].type = XR_TYPE_EXTENSION_PROPERTIES;
    r = enumerate(NULL, n, &n, ext);
    bool gl = false;
    if (XR_SUCCEEDED(r))
        for (uint32_t i = 0; i < n; i++)
            if (!strcmp(ext[i].extensionName, XR_KHR_OPENGL_ENABLE_EXTENSION_NAME))
                gl = true;
    if (XR_FAILED(r)) {
        free(ext);
        return fail(x, "extension enumeration", r);
    }
    x->extensions = ext;
    x->extension_count = n;
    if (!gl)
        return fail(x, "runtime has no XR_KHR_opengl_enable binding", XR_ERROR_EXTENSION_NOT_PRESENT);
    const char *extensions[] = {XR_KHR_OPENGL_ENABLE_EXTENSION_NAME};
    XrInstanceCreateInfo ci = {XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy(ci.applicationInfo.applicationName, "Zephyra");
    strcpy(ci.applicationInfo.engineName, "Zephyra");
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    ci.enabledExtensionCount = 1;
    ci.enabledExtensionNames = extensions;
    r = create(&ci, &x->instance);
    if (XR_FAILED(r))
        return fail(x, "CreateInstance", r);
#define LOAD(n)                                                                                                        \
    do {                                                                                                               \
        if (XR_FAILED(x->get(x->instance, "xr" #n, (PFN_xrVoidFunction *)&x->n)) || !x->n)                             \
            return fail(x, "load xr" #n, XR_ERROR_FUNCTION_UNSUPPORTED);                                               \
    } while (0);
    XR_FUNCTIONS(LOAD)
#undef LOAD
    XrInstanceProperties props = {XR_TYPE_INSTANCE_PROPERTIES};
    CHECK(x, GetInstanceProperties, (x->instance, &props));
    snprintf(x->runtime, sizeof x->runtime, "%s %u.%u.%u", props.runtimeName,
             (unsigned)XR_VERSION_MAJOR(props.runtimeVersion), (unsigned)XR_VERSION_MINOR(props.runtimeVersion),
             (unsigned)XR_VERSION_PATCH(props.runtimeVersion));
    XrSystemGetInfo system = {XR_TYPE_SYSTEM_GET_INFO};
    system.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    CHECK(x, GetSystem, (x->instance, &system, &x->system));
    XrGraphicsRequirementsOpenGLKHR req = {XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
    CHECK(x, GetOpenGLGraphicsRequirementsKHR, (x->instance, x->system, &req));
    if (!window || !z_window_bind_context(window, window))
        return fail(x, "current window GL context", XR_ERROR_GRAPHICS_DEVICE_INVALID);
    int major = 0, minor = 0;
    extern void z_xr_gl_version(int *, int *);
    z_xr_gl_version(&major, &minor);
    XrVersion version = XR_MAKE_VERSION(major, minor, 0);
    if (version < req.minApiVersionSupported || version > req.maxApiVersionSupported) {
        snprintf(x->error, sizeof x->error,
                 "OpenXR requires GL %u.%u through %u.%u; window has GL %d.%d. Use desktop mode or an XR-compatible "
                 "context.",
                 (unsigned)XR_VERSION_MAJOR(req.minApiVersionSupported),
                 (unsigned)XR_VERSION_MINOR(req.minApiVersionSupported),
                 (unsigned)XR_VERSION_MAJOR(req.maxApiVersionSupported),
                 (unsigned)XR_VERSION_MINOR(req.maxApiVersionSupported), major, minor);
        return false;
    }
    XrSessionCreateInfo session = {XR_TYPE_SESSION_CREATE_INFO};
    session.systemId = x->system;
#ifdef Z_XR_DISPATCH_ONLY
    return fail(x, "dispatch fixture has no native graphics binding", XR_ERROR_GRAPHICS_DEVICE_INVALID);
#else
#ifdef _WIN32
    XrGraphicsBindingOpenGLWin32KHR binding = {XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR};
    binding.hDC = wglGetCurrentDC();
    binding.hGLRC = wglGetCurrentContext();
    session.next = &binding;
#else
    XrGraphicsBindingOpenGLXlibKHR binding = {XR_TYPE_GRAPHICS_BINDING_OPENGL_XLIB_KHR};
    binding.xDisplay = glXGetCurrentDisplay();
    binding.glxContext = glXGetCurrentContext();
    binding.glxDrawable = glXGetCurrentDrawable();
    int config_id = 0, count = 0, screen = 0;
    if (!binding.xDisplay || !binding.glxContext ||
        glXQueryContext(binding.xDisplay, binding.glxContext, GLX_FBCONFIG_ID, &config_id))
        return fail(x, "GLX context", XR_ERROR_GRAPHICS_DEVICE_INVALID);
    if (glXQueryContext(binding.xDisplay, binding.glxContext, GLX_SCREEN, &screen))
        return fail(x, "GLX screen", XR_ERROR_GRAPHICS_DEVICE_INVALID);
    int attrs[] = {GLX_FBCONFIG_ID, config_id, None};
    GLXFBConfig *configs = glXChooseFBConfig(binding.xDisplay, screen, attrs, &count);
    if (!configs || count < 1) {
        if (configs)
            XFree(configs);
        return fail(x, "GLX FBConfig", XR_ERROR_GRAPHICS_DEVICE_INVALID);
    }
    binding.glxFBConfig = configs[0];
    XVisualInfo *visual = glXGetVisualFromFBConfig(binding.xDisplay, configs[0]);
    if (!visual) {
        XFree(configs);
        return fail(x, "GLX visual", XR_ERROR_GRAPHICS_DEVICE_INVALID);
    }
    binding.visualid = (uint32_t)visual->visualid;
    XFree(visual);
    XFree(configs);
    session.next = &binding;
#endif
#endif
    CHECK(x, CreateSession, (x->instance, &session, &x->session));
    XrReferenceSpaceCreateInfo space = {XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    space.poseInReferenceSpace = identity();
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    CHECK(x, CreateReferenceSpace, (x->session, &space, &x->local));
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    CHECK(x, CreateReferenceSpace, (x->session, &space, &x->view));
    XrReferenceSpaceType spaces[16];
    n = 0;
    CHECK(x, EnumerateReferenceSpaces, (x->session, 0, &n, NULL));
    if (n > 16)
        return fail(x, "reference space count", XR_ERROR_LIMIT_REACHED);
    CHECK(x, EnumerateReferenceSpaces, (x->session, 16, &n, spaces));
    for (uint32_t i = 0; i < n; i++)
        if (spaces[i] == XR_REFERENCE_SPACE_TYPE_STAGE) {
            space.referenceSpaceType = spaces[i];
            CHECK(x, CreateReferenceSpace, (x->session, &space, &x->stage));
            x->stage_available = true;
        }
    x->base = x->local;
    XrEnvironmentBlendMode modes[16];
    uint32_t mode_count = 0;
    CHECK(x, EnumerateEnvironmentBlendModes,
          (x->instance, x->system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &mode_count, NULL));
    if (mode_count > 16)
        return fail(x, "blend mode count", XR_ERROR_LIMIT_REACHED);
    CHECK(x, EnumerateEnvironmentBlendModes,
          (x->instance, x->system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 16, &mode_count, modes));
    bool opaque = false;
    for (uint32_t i = 0; i < mode_count; i++)
        if (modes[i] == XR_ENVIRONMENT_BLEND_MODE_OPAQUE)
            opaque = true;
    if (!opaque)
        return fail(x, "opaque desktop VR composition unavailable", XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED);
    XrViewConfigurationView views[2] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    n = 0;
    CHECK(x, EnumerateViewConfigurationViews,
          (x->instance, x->system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &n, NULL));
    if (n != 2)
        return fail(x, "stereo views", XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED);
    CHECK(x, EnumerateViewConfigurationViews,
          (x->instance, x->system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &n, views));
    int64_t formats[128];
    n = 0;
    CHECK(x, EnumerateSwapchainFormats, (x->session, 0, &n, NULL));
    if (n > 128)
        return fail(x, "swapchain format count", XR_ERROR_LIMIT_REACHED);
    CHECK(x, EnumerateSwapchainFormats, (x->session, 128, &n, formats));
    int64_t format = 0;
    for (uint32_t i = 0; i < n; i++)
        if (formats[i] == 0x8C43)
            format = formats[i]; /* GL_SRGB8_ALPHA8 */
    if (!format)
        return fail(x, "sRGB8 alpha swapchain format unavailable", XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED);
    for (unsigned e = 0; e < 2; e++) {
        x->width[e] = views[e].recommendedImageRectWidth;
        x->height[e] = views[e].recommendedImageRectHeight;
        XrSwapchainCreateInfo sc = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        sc.format = format;
        sc.sampleCount = 1;
        sc.width = x->width[e];
        sc.height = x->height[e];
        sc.faceCount = 1;
        sc.arraySize = 1;
        sc.mipCount = 1;
        CHECK(x, CreateSwapchain, (x->session, &sc, &x->chains[e]));
        CHECK(x, EnumerateSwapchainImages, (x->chains[e], 0, &x->image_count[e], NULL));
        if (!x->image_count[e] || x->image_count[e] > 256)
            return fail(x, "swapchain image count", XR_ERROR_LIMIT_REACHED);
        x->images[e] = calloc(x->image_count[e], sizeof *x->images[e]);
        if (!x->images[e])
            return fail(x, "images allocation", XR_ERROR_OUT_OF_MEMORY);
        for (uint32_t i = 0; i < x->image_count[e]; i++)
            x->images[e][i].type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR;
        CHECK(x, EnumerateSwapchainImages,
              (x->chains[e], x->image_count[e], &x->image_count[e], (XrSwapchainImageBaseHeader *)x->images[e]));
    }
    return init_actions(x);
}
bool z_xr_create(ZWindow *window, ZXr **out, char *error, size_t capacity) {
    if (!out) {
        if (error && capacity)
            snprintf(error, capacity, "OpenXR output pointer is required");
        return false;
    }
    *out = NULL;
    ZXr *x = calloc(1, sizeof *x);
    if (!x) {
        if (error && capacity)
            snprintf(error, capacity, "OpenXR allocation failed");
        return false;
    }
    if (!setup(x, window)) {
        if (error && capacity)
            snprintf(error, capacity, "%s", x->error);
        z_xr_destroy(x);
        return false;
    }
    *out = x;
    if (error && capacity)
        *error = 0;
    return true;
}
const char *z_xr_error(const ZXr *x) { return x ? x->error : "OpenXR is not initialized"; }
const char *z_xr_runtime(const ZXr *x) { return x ? x->runtime : ""; }
unsigned z_xr_extension_count(const ZXr *x) { return x ? x->extension_count : 0; }
const char *z_xr_extension_name(const ZXr *x, unsigned index) {
    return x && index < x->extension_count ? x->extensions[index].extensionName : "";
}
bool z_xr_extension_available(const ZXr *x, const char *name) {
    if (!x || !name)
        return false;
    for (unsigned i = 0; i < x->extension_count; i++)
        if (!strcmp(name, x->extensions[i].extensionName))
            return true;
    return false;
}
static void stop_haptics(ZXr *x) {
    if (!x->StopHapticFeedback || !x->haptic)
        return;
    for (unsigned h = 0; h < 2; h++) {
        XrHapticActionInfo i = {XR_TYPE_HAPTIC_ACTION_INFO};
        i.action = x->haptic;
        i.subactionPath = x->hand[h];
        x->StopHapticFeedback(x->session, &i);
    }
}
void z_xr_destroy(ZXr *x) {
    if (!x)
        return;
    stop_haptics(x);
    for (unsigned h = 0; h < 2; h++) {
        if (x->acquired[h] && !x->waited[h] && x->WaitSwapchainImage) {
            XrSwapchainImageWaitInfo w = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            w.timeout = XR_INFINITE_DURATION;
            x->waited[h] = XR_SUCCEEDED(x->WaitSwapchainImage(x->chains[h], &w));
        }
        if (x->acquired[h] && x->waited[h]) {
            XrSwapchainImageReleaseInfo i = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            x->ReleaseSwapchainImage(x->chains[h], &i);
        }
        if (x->grip[h] && x->DestroySpace)
            x->DestroySpace(x->grip[h]);
        if (x->aim[h] && x->DestroySpace)
            x->DestroySpace(x->aim[h]);
    }
    if (x->begun && x->EndFrame) {
        XrFrameEndInfo i = {XR_TYPE_FRAME_END_INFO};
        i.displayTime = x->time;
        i.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        x->EndFrame(x->session, &i);
    }
    for (unsigned e = 0; e < 2; e++) {
        if (x->chains[e] && x->DestroySwapchain)
            x->DestroySwapchain(x->chains[e]);
        free(x->images[e]);
    }
    if (x->local && x->DestroySpace)
        x->DestroySpace(x->local);
    if (x->stage && x->DestroySpace)
        x->DestroySpace(x->stage);
    if (x->view && x->DestroySpace)
        x->DestroySpace(x->view);
    if (x->session && x->DestroySession)
        x->DestroySession(x->session);
    if (x->actions && x->DestroyActionSet)
        x->DestroyActionSet(x->actions);
    if (x->instance && x->DestroyInstance)
        x->DestroyInstance(x->instance);
#ifdef _WIN32
    if (x->loader)
        FreeLibrary(x->loader);
#else
    if (x->loader)
        dlclose(x->loader);
#endif
    free(x->extensions);
    free(x);
}
static bool locate(ZXr *x, XrSpace space, ZXrPose *out) {
    XrSpaceLocation l = {XR_TYPE_SPACE_LOCATION};
    CHECK(x, LocateSpace, (space, x->base, x->time, &l));
    *out = pose(l.pose, l.locationFlags);
    return true;
}
static bool hand_state(ZXr *x, unsigned h, ZXrHand *out, bool focused) {
    XrActionStateGetInfo get = {XR_TYPE_ACTION_STATE_GET_INFO};
    get.subactionPath = x->hand[h];
    bool previous = x->down[h];
    if (focused) {
        XrActionStatePose p = {XR_TYPE_ACTION_STATE_POSE};
        get.action = x->grip_action;
        CHECK(x, GetActionStatePose, (x->session, &get, &p));
        if (p.isActive && !locate(x, x->grip[h], &out->grip))
            return false;
        get.action = x->aim_action;
        CHECK(x, GetActionStatePose, (x->session, &get, &p));
        if (p.isActive && !locate(x, x->aim[h], &out->aim))
            return false;
        out->active = out->grip.position_valid && out->grip.orientation_valid && out->grip.tracked;
        if (out->active) {
            XrActionStateBoolean b = {XR_TYPE_ACTION_STATE_BOOLEAN};
            get.action = x->select;
            CHECK(x, GetActionStateBoolean, (x->session, &get, &b));
            out->select = b.isActive && b.currentState;
            get.action = x->menu;
            CHECK(x, GetActionStateBoolean, (x->session, &get, &b));
            out->menu = b.isActive && b.currentState;
            XrActionStateFloat f = {XR_TYPE_ACTION_STATE_FLOAT};
            get.action = x->trigger;
            CHECK(x, GetActionStateFloat, (x->session, &get, &f));
            if (f.isActive)
                out->trigger = f.currentState;
            get.action = x->squeeze;
            CHECK(x, GetActionStateFloat, (x->session, &get, &f));
            if (f.isActive)
                out->squeeze = f.currentState;
            XrActionStateVector2f v = {XR_TYPE_ACTION_STATE_VECTOR2F};
            get.action = x->stick;
            CHECK(x, GetActionStateVector2f, (x->session, &get, &v));
            if (v.isActive)
                out->stick = (ZVec2){v.currentState.x, v.currentState.y};
        }
    }
    x->hand_active[h] = out->active;
    out->select_pressed = out->select && !previous;
    out->select_released = !out->select && previous;
    x->down[h] = out->select;
    XrInteractionProfileState profile = {XR_TYPE_INTERACTION_PROFILE_STATE};
    CHECK(x, GetCurrentInteractionProfile, (x->session, x->hand[h], &profile));
    if (profile.interactionProfile) {
        uint32_t n = 0;
        CHECK(x, PathToString, (x->instance, profile.interactionProfile, sizeof out->profile, &n, out->profile));
    }
    if (!out->active) {
        XrHapticActionInfo info = {XR_TYPE_HAPTIC_ACTION_INFO};
        info.action = x->haptic;
        info.subactionPath = x->hand[h];
        x->StopHapticFeedback(x->session, &info);
    }
    return true;
}
bool z_xr_begin(ZXr *x, ZXrFrame *out) {
    if (!x || !out)
        return false;
    memset(out, 0, sizeof *out);
    if (x->begun)
        return fail(x, "frame already begun", XR_ERROR_CALL_ORDER_INVALID);
    XrEventDataBuffer event = {XR_TYPE_EVENT_DATA_BUFFER};
    XrResult r;
    while ((r = x->PollEvent(x->instance, &event)) == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
            x->loss = true;
            x->running = false;
            stop_haptics(x);
        } else if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            XrEventDataReferenceSpaceChangePending *change = (XrEventDataReferenceSpaceChangePending *)&event;
            if (change->session == x->session &&
                change->referenceSpaceType ==
                    (x->base == x->stage ? XR_REFERENCE_SPACE_TYPE_STAGE : XR_REFERENCE_SPACE_TYPE_LOCAL)) {
                if (x->reference_change_count == 8)
                    return fail(x, "too many pending reference changes: restart XR", XR_ERROR_LIMIT_REACHED);
                unsigned at = x->reference_change_count++;
                while (at && x->reference_changes[at - 1].changeTime > change->changeTime) {
                    x->reference_changes[at] = x->reference_changes[at - 1];
                    at--;
                }
                x->reference_changes[at] = *change;
            }
        } else if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            XrEventDataSessionStateChanged *s = (XrEventDataSessionStateChanged *)&event;
            if (s->session == x->session) {
                x->state = s->state;
                if (s->state == XR_SESSION_STATE_READY && !x->running) {
                    XrSessionBeginInfo b = {XR_TYPE_SESSION_BEGIN_INFO};
                    b.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    CHECK(x, BeginSession, (x->session, &b));
                    x->running = true;
                }
                if (s->state == XR_SESSION_STATE_STOPPING) {
                    stop_haptics(x);
                    if (x->running) {
                        CHECK(x, EndSession, (x->session));
                    }
                    x->running = false;
                }
                if (s->state == XR_SESSION_STATE_LOSS_PENDING) {
                    x->loss = true;
                    x->running = false;
                    stop_haptics(x);
                }
                if (s->state == XR_SESSION_STATE_EXITING) {
                    x->exit = true;
                    x->running = false;
                    stop_haptics(x);
                }
            }
        }
        event = (XrEventDataBuffer){XR_TYPE_EVENT_DATA_BUFFER};
    }
    if (XR_FAILED(r))
        return fail(x, "PollEvent", r);
    out->loss_pending = x->loss;
    out->exit_requested = x->exit;
    out->running = x->running;
    out->focused = x->state == XR_SESSION_STATE_FOCUSED;
    out->visible = out->focused || x->state == XR_SESSION_STATE_VISIBLE;
    out->stage_available = x->stage_available;
    out->reference_changed = x->changed;
    if (x->changed)
        out->reference_delta = x->manual_reference_delta;
    x->changed = false;
    if (!x->running) {
        for (unsigned h = 0; h < 2; h++) {
            out->hands[h].select_released = x->down[h];
            x->down[h] = false;
        }
        return true;
    }
    XrFrameWaitInfo wait = {XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState frame = {XR_TYPE_FRAME_STATE};
    CHECK(x, WaitFrame, (x->session, &wait, &frame));
    x->time = frame.predictedDisplayTime;
    x->period = frame.predictedDisplayPeriod;
    XrFrameBeginInfo begin = {XR_TYPE_FRAME_BEGIN_INFO};
    CHECK(x, BeginFrame, (x->session, &begin));
    x->begun = true;
    out->predicted_time = x->time;
    out->period = x->period;
    out->should_render = frame.shouldRender;
    x->renderable = frame.shouldRender;
    while (x->reference_change_count && x->time >= x->reference_changes[0].changeTime) {
        XrEventDataReferenceSpaceChangePending c = x->reference_changes[0];
        ZXrPose delta = {0};
        if (c.poseValid)
            delta = pose(c.poseInPreviousSpace,
                         XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT);
        /* Each change is handled in chronological order; the rig uses the last
         * previous world pose for continuity if several changes coalesce. */
        if (out->reference_changed)
            memset(&delta, 0, sizeof delta);
        out->reference_changed = true;
        out->reference_delta = delta;
        x->reference_change_count--;
        memmove(x->reference_changes, x->reference_changes + 1,
                x->reference_change_count * sizeof x->reference_changes[0]);
    }
    XrActiveActionSet active = {x->actions, XR_NULL_PATH};
    XrActionsSyncInfo sync = {XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    r = x->SyncActions(x->session, &sync);
    if (XR_FAILED(r))
        goto failed;
    if (!locate(x, x->view, &out->head))
        goto failed;
    XrView views[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
    uint32_t count = 0;
    XrViewLocateInfo info = {XR_TYPE_VIEW_LOCATE_INFO};
    info.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    info.displayTime = x->time;
    info.space = x->base;
    XrViewState state = {XR_TYPE_VIEW_STATE};
    r = x->LocateViews(x->session, &info, &state, 2, &count, views);
    if (XR_FAILED(r))
        goto failed;
    out->views_valid = count == 2 && (state.viewStateFlags &
                                      (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT)) ==
                                         (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT);
    for (unsigned e = 0; e < 2 && e < count; e++) {
        out->views[e].pose = pose(views[e].pose, (XrSpaceLocationFlags)state.viewStateFlags);
        out->views[e].left = views[e].fov.angleLeft;
        out->views[e].right = views[e].fov.angleRight;
        out->views[e].up = views[e].fov.angleUp;
        out->views[e].down = views[e].fov.angleDown;
        out->views[e].width = x->width[e];
        out->views[e].height = x->height[e];
    }
    for (unsigned h = 0; h < 2; h++)
        if (!hand_state(x, h, &out->hands[h],
                        out->focused && out->head.tracked && out->head.position_valid && out->head.orientation_valid))
            goto failed;
    return true;
failed:
    if (XR_FAILED(r))
        fail(x, "frame locate/sync", r);
    z_xr_end(x);
    return false;
}
bool z_xr_end(ZXr *x) {
    if (!x || !x->begun)
        return false;
    for (unsigned e = 0; e < 2; e++)
        if (x->acquired[e])
            return fail(x, "release swapchain images before end", XR_ERROR_CALL_ORDER_INVALID);
    XrFrameEndInfo end = {XR_TYPE_FRAME_END_INFO};
    end.displayTime = x->time;
    end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    XrResult r = x->EndFrame(x->session, &end);
    x->begun = false;
    if (XR_FAILED(r))
        return fail(x, "EndFrame", r);
    return true;
}
bool z_xr_end_projection(ZXr *x, const ZXrFrame *frame) {
    if (!x || !frame || !x->begun || !x->renderable || !frame->views_valid || frame->predicted_time != x->time)
        return false;
    for (unsigned e = 0; e < 2; e++)
        if (x->acquired[e])
            return fail(x, "release images before projection submission", XR_ERROR_CALL_ORDER_INVALID);
    XrCompositionLayerProjectionView views[2] = {{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},
                                                 {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
    for (unsigned e = 0; e < 2; e++) {
        ZXrView view = frame->views[e];
        views[e].pose =
            (XrPosef){{view.pose.rotation[0], view.pose.rotation[1], view.pose.rotation[2], view.pose.rotation[3]},
                      {view.pose.position.x, view.pose.position.y, view.pose.position.z}};
        views[e].fov = (XrFovf){view.left, view.right, view.up, view.down};
        views[e].subImage.swapchain = x->chains[e];
        views[e].subImage.imageRect.extent = (XrExtent2Di){(int32_t)x->width[e], (int32_t)x->height[e]};
    }
    XrCompositionLayerProjection layer = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space = x->base;
    layer.viewCount = 2;
    layer.views = views;
    const XrCompositionLayerBaseHeader *layers[] = {(const XrCompositionLayerBaseHeader *)&layer};
    XrFrameEndInfo end = {XR_TYPE_FRAME_END_INFO};
    end.displayTime = x->time;
    end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    end.layerCount = 1;
    end.layers = layers;
    XrResult result = x->EndFrame(x->session, &end);
    x->begun = false;
    if (XR_FAILED(result))
        return fail(x, "EndFrame projection", result);
    return true;
}
bool z_xr_acquire(ZXr *x, unsigned e, ZXrImage *out) {
    if (!x || e > 1 || !out || !x->begun || !x->renderable || (x->acquired[e] && x->waited[e]))
        return false;
    if (!x->acquired[e]) {
        XrSwapchainImageAcquireInfo a = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        CHECK(x, AcquireSwapchainImage, (x->chains[e], &a, &x->image_index[e]));
        x->acquired[e] = true;
    }
    XrSwapchainImageWaitInfo w = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    w.timeout = XR_INFINITE_DURATION;
    XrResult wait_result = x->WaitSwapchainImage(x->chains[e], &w);
    if (wait_result != XR_SUCCESS)
        return fail(x, "WaitSwapchainImage (retry acquire or stop XR)", wait_result);
    x->waited[e] = true;
    if (x->image_index[e] >= x->image_count[e])
        return fail(x, "swapchain image index", XR_ERROR_RUNTIME_FAILURE);
    *out = (ZXrImage){x->images[e][x->image_index[e]].image, x->width[e], x->height[e], x->image_index[e]};
    return true;
}
bool z_xr_release(ZXr *x, unsigned e) {
    if (!x || e > 1 || !x->acquired[e] || !x->waited[e])
        return false;
    XrSwapchainImageReleaseInfo r = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    CHECK(x, ReleaseSwapchainImage, (x->chains[e], &r));
    x->acquired[e] = x->waited[e] = false;
    return true;
}
bool z_xr_haptic(ZXr *x, unsigned h, float amplitude, float seconds, float frequency) {
    if (!x || h > 1 || !x->running || !x->hand_active[h] || x->state != XR_SESSION_STATE_FOCUSED ||
        !isfinite(amplitude) || !isfinite(seconds) || !isfinite(frequency) || seconds < 0 || seconds > 10 ||
        frequency < 0)
        return false;
    XrHapticActionInfo info = {XR_TYPE_HAPTIC_ACTION_INFO};
    info.action = x->haptic;
    info.subactionPath = x->hand[h];
    if (seconds == 0 || amplitude <= 0) {
        CHECK(x, StopHapticFeedback, (x->session, &info));
        return true;
    }
    XrHapticVibration v = {XR_TYPE_HAPTIC_VIBRATION};
    v.amplitude = z_clamp(amplitude, 0, 1);
    v.duration = (XrDuration)fmax(1.0, seconds * 1e9);
    v.frequency = frequency;
    CHECK(x, ApplyHapticFeedback, (x->session, &info, (const XrHapticBaseHeader *)&v));
    return true;
}
bool z_xr_use_stage(ZXr *x, bool stage) {
    if (!x || x->begun || (stage && !x->stage_available))
        return false;
    XrSpace next = stage ? x->stage : x->local;
    if (next != x->base) {
        memset(&x->manual_reference_delta, 0, sizeof x->manual_reference_delta);
        if (x->time > 0) {
            XrSpaceLocation location = {XR_TYPE_SPACE_LOCATION};
            XrResult result = x->LocateSpace(next, x->base, x->time, &location);
            if (XR_FAILED(result))
                return fail(x, "switch reference space", result);
            x->manual_reference_delta = pose(location.pose, location.locationFlags);
        }
        x->changed = true;
        x->reference_change_count = 0;
    }
    x->base = next;
    return true;
}
