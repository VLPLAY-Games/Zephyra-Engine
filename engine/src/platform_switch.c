#include "platform_internal.h"
#include <switch.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

struct ZWindow {
    EGLDisplay display;
    EGLSurface surface;
    EGLContext context;
    ZInput input;
    bool close;
};

static void *resolve(const char *name) { return (void *)eglGetProcAddress(name); }

void z_window_destroy(ZWindow *w) {
    if (!w) return;
    if (w->display) {
        eglMakeCurrent(w->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (w->context) eglDestroyContext(w->display, w->context);
        if (w->surface) eglDestroySurface(w->display, w->surface);
        eglTerminate(w->display);
    }
    free(w);
}

ZWindow *z_window_create(const char *title, int width, int height) {
    ZWindow *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    EGLint attrs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                      EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24,
                      EGL_STENCIL_SIZE, 8, EGL_NONE};
    EGLint profile[] = {EGL_CONTEXT_MAJOR_VERSION_KHR, 3, EGL_CONTEXT_MINOR_VERSION_KHR, 3,
                        EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR, EGL_NONE};
    EGLConfig config;
    EGLint count;
    w->display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!w->display || !eglInitialize(w->display, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API) ||
        !eglChooseConfig(w->display, attrs, &config, 1, &count) || !count) goto fail;
    NWindow *native = nwindowGetDefault();
    if (R_FAILED(nwindowSetDimensions(native, 1280, 720))) goto fail;
    w->surface = eglCreateWindowSurface(w->display, config, native, NULL);
    if (!w->surface) goto fail;
    w->context = eglCreateContext(w->display, config, EGL_NO_CONTEXT, profile);
    if (!w->context || !eglMakeCurrent(w->display, w->surface, w->surface, w->context) ||
        !z_gl_load(resolve)) goto fail;
    return w;
fail:
    Z_ERROR("Switch OpenGL 3.3 initialization failed (EGL %x)", eglGetError());
    z_window_destroy(w);
    return NULL;
}

void z_window_new_frame(ZWindow *w) {
    z_input_new_frame(&w->input);
    if (!appletMainLoop()) w->close = true;
}
bool z_window_poll(ZWindow *w, ZEvent *out) {
    if (!w->close) return false;
    w->close = false;
    *out = (ZEvent){.type = Z_EVENT_CLOSE};
    return true;
}
void z_window_swap(ZWindow *w) {
    if (!eglSwapBuffers(w->display, w->surface)) w->close = true;
}
void z_window_size(ZWindow *w, int *x, int *y) {
    // Mesa may return zero surface dimensions before the first buffer is acquired.
    u32 width, height;
    if (R_FAILED(nwindowGetDimensions(nwindowGetDefault(), &width, &height)) || !width || !height) {
        width = 1280;
        height = 720;
    }
    if (x) *x = (int)width;
    if (y) *y = (int)height;
}
void z_window_set_vsync(ZWindow *w, bool on) { eglSwapInterval(w->display, on); }
const ZInput *z_window_input(const ZWindow *w) { return &w->input; }

/* The system owns the fullscreen surface. Desktop controls are unavailable. */
bool z_window_is_fullscreen(const ZWindow *w) { return true; }
void z_window_set_fullscreen(ZWindow *w, bool on) {}
void z_window_set_resizable(ZWindow *w, bool on) {}
void z_window_set_cursor(ZWindow *w, ZCursor cursor) {}
void z_window_set_title(ZWindow *w, const char *title) {}
void z_window_set_icon(ZWindow *w, const unsigned char *rgba, int x, int y) {}
void z_window_resize(ZWindow *w, int x, int y) {}
const char *z_clipboard_get(ZWindow *w) { return ""; }
void z_clipboard_set(ZWindow *w, const char *text) {}

bool z_window_bind_context(ZWindow *owner, ZWindow *drawable) { return owner && owner == drawable; }
void z_window_set_owner(ZWindow *w, ZWindow *owner) { (void)w; (void)owner; }
void z_window_focus(ZWindow *w) { (void)w; }

void z_window_show(ZWindow *w, bool visible) { (void)w; (void)visible; }

bool z_window_get_placement(ZWindow *w, ZWindowPlacement *p) { (void)w; (void)p; return false; }
void z_window_set_placement(ZWindow *w, const ZWindowPlacement *p) { (void)w; (void)p; }

ZWindowState z_window_state(ZWindow *w) { (void)w; return Z_WINDOW_NORMAL; }
void z_window_set_state(ZWindow *w, ZWindowState state) { (void)w; (void)state; }

bool z_window_pointer(ZWindow *w, float *x, float *y, bool *down) { (void)w; if(x)*x=0; if(y)*y=0; if(down)*down=false; return false; }

void z_window_set_decorated(ZWindow*w,bool on){(void)w;(void)on;}
void z_window_begin_move(ZWindow*w){(void)w;}
void z_window_begin_resize(ZWindow*w){(void)w;}
void z_window_ime_position(ZWindow *w,int x,int y,int line_height){(void)w;(void)x;(void)y;(void)line_height;}
