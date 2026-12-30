#if defined(__linux__) || defined(__unix__)

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <unistd.h>
#include "platform_internal.h"
#include <wchar.h>
/* zephyra/gl.h is not included here: GLX pulls in the system GL headers. */

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <GL/glx.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>

#ifndef GLX_CONTEXT_MAJOR_VERSION_ARB
#define GLX_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define GLX_CONTEXT_MINOR_VERSION_ARB 0x2092
#define GLX_CONTEXT_PROFILE_MASK_ARB 0x9126
#define GLX_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001
#endif

typedef GLXContext (*PFNCREATECTX)(Display *, GLXFBConfig, GLXContext, Bool, const int *);

struct ZWindow {
    Display *dpy;
    Window win;
    Colormap cmap;
    GLXContext ctx;
    XIM im;
    XIC ic;
    wchar_t preedit[256];
    int preedit_length;
    Atom wm_delete, net_wm_name, utf8, clipboard, targets, sel_prop;
    int width, height;
    bool focused, fullscreen, resizable;
    char *clip_out;   /* text we own for CLIPBOARD */
    char *clip_in;    /* last text fetched */
    Cursor cursors[8];
    ZEventQueue queue;
    ZInput input;
};

static int translate_key(KeySym ks) {
    if (ks >= XK_a && ks <= XK_z) return (int)(ks - XK_a) + Z_KEY_A;
    if (ks >= XK_A && ks <= XK_Z) return (int)(ks - XK_A) + Z_KEY_A;
    if (ks >= XK_0 && ks <= XK_9) return (int)(ks - XK_0) + Z_KEY_0;
    if (ks >= XK_F1 && ks <= XK_F12) return (int)(ks - XK_F1) + Z_KEY_F1;
    switch (ks) {
    case XK_space: return Z_KEY_SPACE;
    case XK_apostrophe: return Z_KEY_APOSTROPHE;
    case XK_comma: return Z_KEY_COMMA;
    case XK_minus: return Z_KEY_MINUS;
    case XK_period: return Z_KEY_PERIOD;
    case XK_slash: return Z_KEY_SLASH;
    case XK_semicolon: return Z_KEY_SEMICOLON;
    case XK_equal: return Z_KEY_EQUAL;
    case XK_bracketleft: return Z_KEY_LBRACKET;
    case XK_backslash: return Z_KEY_BACKSLASH;
    case XK_bracketright: return Z_KEY_RBRACKET;
    case XK_grave: return Z_KEY_GRAVE;
    case XK_Escape: return Z_KEY_ESCAPE;
    case XK_Return: case XK_KP_Enter: return Z_KEY_ENTER;
    case XK_Tab: return Z_KEY_TAB;
    case XK_BackSpace: return Z_KEY_BACKSPACE;
    case XK_Insert: return Z_KEY_INSERT;
    case XK_Delete: return Z_KEY_DELETE;
    case XK_Right: return Z_KEY_RIGHT;
    case XK_Left: return Z_KEY_LEFT;
    case XK_Down: return Z_KEY_DOWN;
    case XK_Up: return Z_KEY_UP;
    case XK_Page_Up: return Z_KEY_PAGE_UP;
    case XK_Page_Down: return Z_KEY_PAGE_DOWN;
    case XK_Home: return Z_KEY_HOME;
    case XK_End: return Z_KEY_END;
    case XK_Caps_Lock: return Z_KEY_CAPS_LOCK;
    case XK_Shift_L: return Z_KEY_LSHIFT;
    case XK_Shift_R: return Z_KEY_RSHIFT;
    case XK_Control_L: return Z_KEY_LCTRL;
    case XK_Control_R: return Z_KEY_RCTRL;
    case XK_Alt_L: return Z_KEY_LALT;
    case XK_Alt_R: case XK_ISO_Level3_Shift: return Z_KEY_RALT;
    case XK_Super_L: return Z_KEY_LSUPER;
    case XK_Super_R: return Z_KEY_RSUPER;
    case XK_Menu: return Z_KEY_MENU;
    default: return Z_KEY_UNKNOWN;
    }
}

static int translate_mods(unsigned state) {
    int m = 0;
    if (state & ShiftMask) m |= Z_MOD_SHIFT;
    if (state & ControlMask) m |= Z_MOD_CTRL;
    if (state & Mod1Mask) m |= Z_MOD_ALT;
    if (state & Mod4Mask) m |= Z_MOD_SUPER;
    return m;
}

static void push(ZWindow *w, ZEvent e) { z_queue_push(&w->queue, &e); }

static void push_utf8(ZWindow *w, const char *s, int n) {
    for (int i = 0; i < n;) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp; int len;
        if (c < 0x80) { cp = c; len = 1; }
        else if ((c >> 5) == 6) { cp = c & 0x1F; len = 2; }
        else if ((c >> 4) == 14) { cp = c & 0x0F; len = 3; }
        else if ((c >> 3) == 30) { cp = c & 0x07; len = 4; }
        else { i++; continue; }
        for (int k = 1; k < len && i + k < n; k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
        i += len;
        if (cp >= 32 && cp != 127) push(w, (ZEvent){.type = Z_EVENT_CHAR, .codepoint = cp});
    }
}

/* XIM preedit is transient: commit remains exclusively Xutf8LookupString. */
static void preedit_emit(ZWindow *w,int caret,bool active){
    ZEvent e={.type=Z_EVENT_COMPOSITION,.down=active,.cursor=caret};int out=0;
    for(int i=0;i<w->preedit_length && out<251;i++){uint32_t c=(uint32_t)w->preedit[i];
        if(c<128)e.text[out++]=(char)c;
        else if(c<2048){e.text[out++]=(char)(192|(c>>6));e.text[out++]=(char)(128|(c&63));}
        else if(c<65536){e.text[out++]=(char)(224|(c>>12));e.text[out++]=(char)(128|((c>>6)&63));e.text[out++]=(char)(128|(c&63));}
        else {e.text[out++]=(char)(240|(c>>18));e.text[out++]=(char)(128|((c>>12)&63));e.text[out++]=(char)(128|((c>>6)&63));e.text[out++]=(char)(128|(c&63));}}
    push(w,e);
}
static int preedit_start(XIC ic,XPointer client,XPointer data){(void)ic;(void)data;ZWindow *w=(ZWindow*)client;w->preedit_length=0;preedit_emit(w,0,true);return 255;}
static void preedit_done(XIC ic,XPointer client,XPointer data){(void)ic;(void)data;ZWindow *w=(ZWindow*)client;w->preedit_length=0;preedit_emit(w,0,false);}
static void preedit_draw(XIC ic,XPointer client,XPointer call){(void)ic;ZWindow *w=(ZWindow*)client;XIMPreeditDrawCallbackStruct *d=(XIMPreeditDrawCallbackStruct*)call;
    if(!d)return;
    int first=d->chg_first,removed=d->chg_length;if(first<0||first>w->preedit_length||removed<0)return;
    if(removed>w->preedit_length-first)removed=w->preedit_length-first;
    wchar_t inserted[256];int n=0;if(d->text){if(d->text->encoding_is_wchar){n=d->text->length;if(n>255)n=255;memcpy(inserted,d->text->string.wide_char,(size_t)n*sizeof(wchar_t));}
        else if(d->text->string.multi_byte){mbstate_t state={0};const char *p=d->text->string.multi_byte;size_t left=(size_t)d->text->length*MB_CUR_MAX;
            while(left&&n<d->text->length&&n<255){wchar_t c;size_t size=mbrtowc(&c,p,left,&state);if(size==(size_t)-1||size==(size_t)-2||!size)break;inserted[n++]=c;p+=size;left-=size;}}}
    int tail=w->preedit_length-first-removed;if(n>255-first-tail)n=255-first-tail;
    memmove(w->preedit+first+n,w->preedit+first+removed,(size_t)tail*sizeof(wchar_t));memcpy(w->preedit+first,inserted,(size_t)n*sizeof(wchar_t));w->preedit_length=first+n+tail;preedit_emit(w,d->caret,true);
}
static void preedit_caret(XIC ic,XPointer client,XPointer call){(void)ic;ZWindow *w=(ZWindow*)client;XIMPreeditCaretCallbackStruct *c=(XIMPreeditCaretCallbackStruct*)call;if(c)preedit_emit(w,c->position,true);}

static void *gl_loader(const char *name) { return (void *)glXGetProcAddressARB((const GLubyte *)name); }

static int x_error_handler(Display *d, XErrorEvent *e) { (void)d; (void)e; return 0; }

ZWindow *z_window_create(const char *title, int width, int height) {
    setlocale(LC_ALL, "");
    setlocale(LC_NUMERIC, "C");   /* keep file formats and parsing locale independent */
    ZWindow *w = z_alloc(sizeof *w);
    w->dpy = XOpenDisplay(NULL);
    if (!w->dpy) { Z_ERROR("X11: cannot open display"); z_free(w); return NULL; }
    XSetErrorHandler(x_error_handler);
    int screen = DefaultScreen(w->dpy);
    Window root = RootWindow(w->dpy, screen);

    static const int fb_attribs[] = {
        GLX_X_RENDERABLE, True, GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT, GLX_RENDER_TYPE, GLX_RGBA_BIT,
        GLX_X_VISUAL_TYPE, GLX_TRUE_COLOR, GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8,
        GLX_ALPHA_SIZE, 8, GLX_DEPTH_SIZE, 24, GLX_DOUBLEBUFFER, True, None};
    int count = 0;
    GLXFBConfig *fbs = glXChooseFBConfig(w->dpy, screen, fb_attribs, &count);
    if (!fbs || !count) { Z_ERROR("GLX: no suitable framebuffer config"); XCloseDisplay(w->dpy); z_free(w); return NULL; }
    GLXFBConfig fb = fbs[0];
    XFree(fbs);
    XVisualInfo *vi = glXGetVisualFromFBConfig(w->dpy, fb);

    w->cmap = XCreateColormap(w->dpy, root, vi->visual, AllocNone);
    XSetWindowAttributes swa = {0};
    swa.colormap = w->cmap;
    swa.event_mask = KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | StructureNotifyMask | FocusChangeMask | EnterWindowMask |
                     LeaveWindowMask | PropertyChangeMask;
    w->win = XCreateWindow(w->dpy, root, 0, 0, (unsigned)width, (unsigned)height, 0, vi->depth,
                           InputOutput, vi->visual, CWColormap | CWEventMask, &swa);
    XFree(vi);

    w->wm_delete = XInternAtom(w->dpy, "WM_DELETE_WINDOW", False);
    w->net_wm_name = XInternAtom(w->dpy, "_NET_WM_NAME", False);
    w->utf8 = XInternAtom(w->dpy, "UTF8_STRING", False);
    w->clipboard = XInternAtom(w->dpy, "CLIPBOARD", False);
    w->targets = XInternAtom(w->dpy, "TARGETS", False);
    w->sel_prop = XInternAtom(w->dpy, "ZEPHYRA_SELECTION", False);
    XSetWMProtocols(w->dpy, w->win, &w->wm_delete, 1);
#ifdef __linux__
    char executable[4096];
    ssize_t len = readlink("/proc/self/exe", executable, sizeof executable - 1);
    if (len > 0 && (size_t)len < sizeof executable - 1) {
        executable[len] = 0;
        char *name = strrchr(executable, '/');
        name = name ? name + 1 : executable;
        XClassHint hint = {name, name};
        XSetClassHint(w->dpy, w->win, &hint);
    }
    unsigned long pid = (unsigned long)getpid();
    XChangeProperty(w->dpy, w->win, XInternAtom(w->dpy, "_NET_WM_PID", False),
                    XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&pid, 1);
    char hostname[256] = {0};
    if (!gethostname(hostname, sizeof hostname - 1)) {
        XTextProperty machine = {(unsigned char *)hostname, XA_STRING, 8, strlen(hostname)};
        XSetWMClientMachine(w->dpy, w->win, &machine);
    }
#endif
    z_window_set_title(w, title);

    /* Context: prefer 3.3 core. */
    PFNCREATECTX create_ctx = (PFNCREATECTX)glXGetProcAddressARB((const GLubyte *)"glXCreateContextAttribsARB");
    static const int ctx_attribs[] = {GLX_CONTEXT_MAJOR_VERSION_ARB, 3, GLX_CONTEXT_MINOR_VERSION_ARB, 3,
                                      GLX_CONTEXT_PROFILE_MASK_ARB, GLX_CONTEXT_CORE_PROFILE_BIT_ARB, None};
    w->ctx = create_ctx ? create_ctx(w->dpy, fb, NULL, True, ctx_attribs) : NULL;
    XSync(w->dpy, False);
    if (!w->ctx) { Z_ERROR("GLX: failed to create OpenGL 3.3 core context"); XDestroyWindow(w->dpy, w->win); XCloseDisplay(w->dpy); z_free(w); return NULL; }

    XMapWindow(w->dpy, w->win);
    glXMakeCurrent(w->dpy, w->win, w->ctx);
    if (!z_gl_load(gl_loader)) { Z_ERROR("OpenGL loader failed"); z_window_destroy(w); return NULL; }
    {   /* resolved by name: our loader defines variables called glGetString etc. */
        const unsigned char *(*get_string)(unsigned) = (const unsigned char *(*)(unsigned))gl_loader("glGetString");
        if (get_string) Z_INFO("OpenGL %s | %s", get_string(GL_VERSION), get_string(GL_RENDERER));
    }

    /* Input method for UTF-8 text entry. */
    XSetLocaleModifiers("");
    w->im = XOpenIM(w->dpy, NULL, NULL, NULL);
    if(w->im){
        XIMStyles *styles=NULL;bool callbacks=false;
        if(!XGetIMValues(w->im,XNQueryInputStyle,&styles,NULL)&&styles){
            for(unsigned i=0;i<styles->count_styles;i++)
                if(styles->supported_styles[i]==(XIMPreeditCallbacks|XIMStatusNothing))callbacks=true;
            XFree(styles);
        }
        if(callbacks){
            XICCallback start={(XPointer)w,preedit_start};
            XIMCallback done={(XPointer)w,(XIMProc)preedit_done},draw={(XPointer)w,(XIMProc)preedit_draw},caret={(XPointer)w,(XIMProc)preedit_caret};
            XVaNestedList attrs=XVaCreateNestedList(0,XNPreeditStartCallback,&start,XNPreeditDoneCallback,&done,XNPreeditDrawCallback,&draw,XNPreeditCaretCallback,&caret,NULL);
            w->ic=XCreateIC(w->im,XNInputStyle,XIMPreeditCallbacks|XIMStatusNothing,XNClientWindow,w->win,XNFocusWindow,w->win,XNPreeditAttributes,attrs,NULL);XFree(attrs);
        }
        if(!w->ic)w->ic=XCreateIC(w->im,XNInputStyle,XIMPreeditNothing|XIMStatusNothing,XNClientWindow,w->win,XNFocusWindow,w->win,NULL);
    }

    static const unsigned shapes[] = {XC_left_ptr, XC_xterm, XC_hand2, XC_sb_h_double_arrow,
                                      XC_sb_v_double_arrow, XC_fleur, XC_crosshair, XC_X_cursor};
    for (int i = 0; i < 8; i++) w->cursors[i] = XCreateFontCursor(w->dpy, shapes[i]);

    XWindowAttributes attr;
    XGetWindowAttributes(w->dpy, w->win, &attr);
    w->width = attr.width; w->height = attr.height;
    w->focused = true;
    w->resizable = true;
    float scale = 1;
    const char *resources = XResourceManagerString(w->dpy);
    const char *dpi_text = resources ? strstr(resources, "Xft.dpi:") : NULL;
    if (dpi_text) {
        float dpi = strtof(dpi_text + 8, NULL);
        if (dpi >= 48 && dpi <= 768) scale = dpi/96.0f;
    }
    push(w, (ZEvent){.type = Z_EVENT_DPI, .x = scale, .y = scale});
    return w;
}

void z_window_destroy(ZWindow *w) {
    if (!w) return;
    for (int i = 0; i < 8; i++) if (w->cursors[i]) XFreeCursor(w->dpy, w->cursors[i]);
    if (w->ic) XDestroyIC(w->ic);
    if (w->im) XCloseIM(w->im);
    glXMakeCurrent(w->dpy, None, NULL);
    if (w->ctx) glXDestroyContext(w->dpy, w->ctx);
    XDestroyWindow(w->dpy, w->win);
    XFreeColormap(w->dpy, w->cmap);
    XCloseDisplay(w->dpy);
    z_free(w->clip_out);
    z_free(w->clip_in);
    z_free(w);
}

void z_window_set_title(ZWindow *w, const char *title) {
    XStoreName(w->dpy, w->win, title);
    XChangeProperty(w->dpy, w->win, w->net_wm_name, w->utf8, 8, PropModeReplace,
                    (const unsigned char *)title, (int)strlen(title));
}

void z_window_size(ZWindow *w, int *width, int *height) {
    if (width) *width = w->width;
    if (height) *height = w->height;
}

void z_window_swap(ZWindow *w) { glXSwapBuffers(w->dpy, w->win); }

void z_window_set_vsync(ZWindow *w, bool on) {
    typedef void (*SwapEXT)(Display *, GLXDrawable, int);
    typedef int (*SwapSGI)(int);
    SwapEXT ext = (SwapEXT)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalEXT");
    if (ext) { ext(w->dpy, w->win, on ? 1 : 0); return; }
    SwapSGI sgi = (SwapSGI)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalSGI");
    if (!sgi) sgi = (SwapSGI)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalMESA");
    if (sgi) sgi(on ? 1 : 0);
}

void z_window_set_cursor(ZWindow *w, ZCursor c) {
    XDefineCursor(w->dpy, w->win, w->cursors[c]);
}

void z_window_set_fullscreen(ZWindow *w, bool on) {
    if (w->fullscreen == on) return;
    w->fullscreen = on;
    Atom state = XInternAtom(w->dpy, "_NET_WM_STATE", False), fs = XInternAtom(w->dpy, "_NET_WM_STATE_FULLSCREEN", False);
    XEvent ev = {0};
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w->win;
    ev.xclient.message_type = state;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = on ? 1 : 0;   /* _NET_WM_STATE_ADD / REMOVE */
    ev.xclient.data.l[1] = (long)fs;
    ev.xclient.data.l[3] = 1;
    XSendEvent(w->dpy, DefaultRootWindow(w->dpy), False, SubstructureNotifyMask | SubstructureRedirectMask, &ev);
    XFlush(w->dpy);
}

bool z_window_is_fullscreen(const ZWindow *w) { return w->fullscreen; }

void z_window_resize(ZWindow*w,int width,int height){if(!w||width<1||height<1)return;XResizeWindow(w->dpy,w->win,(unsigned)width,(unsigned)height);XFlush(w->dpy);}
void z_window_set_resizable(ZWindow *w, bool on) {
    w->resizable = on;
    XSizeHints *h = XAllocSizeHints();
    h->flags = PWinGravity;
    h->win_gravity = NorthWestGravity;
    if (!on) {   /* a fixed min = max size keeps window managers from resizing it */
        h->flags |= PMinSize | PMaxSize;
        h->min_width = h->max_width = w->width;
        h->min_height = h->max_height = w->height;
    }
    XSetWMNormalHints(w->dpy, w->win, h);
    XFree(h);
}

void z_window_set_icon(ZWindow *w, const unsigned char *rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return;
    size_t n = (size_t)width * (size_t)height;
    long *data = z_alloc(sizeof(long) * (n + 2));
    data[0] = width;
    data[1] = height;
    for (size_t i = 0; i < n; i++) {
        const unsigned char *p = rgba + i * 4;
        data[2 + i] = ((long)p[3] << 24) | ((long)p[0] << 16) | ((long)p[1] << 8) | (long)p[2];   /* ARGB */
    }
    Atom icon = XInternAtom(w->dpy, "_NET_WM_ICON", False);
    XChangeProperty(w->dpy, w->win, icon, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)data, (int)(n + 2));
    z_free(data);
}

void z_window_new_frame(ZWindow *w) { z_input_new_frame(&w->input); }

const ZInput *z_window_input(const ZWindow *w) { return &w->input; }

/* -------------------------------------------------------------- clipboard */

static void handle_selection_request(ZWindow *w, XSelectionRequestEvent *rq) {
    XSelectionEvent r = {.type = SelectionNotify, .display = rq->display, .requestor = rq->requestor,
                         .selection = rq->selection, .target = rq->target, .property = None, .time = rq->time};
    if (rq->target == w->targets) {
        Atom list[] = {w->targets, w->utf8, XA_STRING};
        XChangeProperty(w->dpy, rq->requestor, rq->property, XA_ATOM, 32, PropModeReplace, (unsigned char *)list, 3);
        r.property = rq->property;
    } else if ((rq->target == w->utf8 || rq->target == XA_STRING) && w->clip_out) {
        XChangeProperty(w->dpy, rq->requestor, rq->property, rq->target, 8, PropModeReplace,
                        (unsigned char *)w->clip_out, (int)strlen(w->clip_out));
        r.property = rq->property;
    }
    XSendEvent(w->dpy, rq->requestor, False, 0, (XEvent *)&r);
}

void z_clipboard_set(ZWindow *w, const char *text) {
    z_free(w->clip_out);
    w->clip_out = strcpy(z_alloc(strlen(text) + 1), text);
    XSetSelectionOwner(w->dpy, w->clipboard, w->win, CurrentTime);
}

const char *z_clipboard_get(ZWindow *w) {
    z_free(w->clip_in);
    w->clip_in = NULL;
    if (XGetSelectionOwner(w->dpy, w->clipboard) == w->win) return w->clip_out ? w->clip_out : "";
    XConvertSelection(w->dpy, w->clipboard, w->utf8, w->sel_prop, w->win, CurrentTime);
    double deadline = z_time_now() + 0.2;
    while (z_time_now() < deadline) {
        XEvent ev;
        if (!XCheckTypedWindowEvent(w->dpy, w->win, SelectionNotify, &ev)) continue;
        if (ev.xselection.property == None) break;
        Atom type; int fmt; unsigned long n, rest; unsigned char *data = NULL;
        XGetWindowProperty(w->dpy, w->win, w->sel_prop, 0, 1 << 20, True, AnyPropertyType, &type, &fmt, &n, &rest, &data);
        if (data) { w->clip_in = strcpy(z_alloc(n + 1), (char *)data); XFree(data); }
        break;
    }
    return w->clip_in ? w->clip_in : "";
}

/* ----------------------------------------------------------------- events */

static void process_event(ZWindow *w, XEvent *ev) {
    switch (ev->type) {
    case ClientMessage:
        if ((Atom)ev->xclient.data.l[0] == w->wm_delete) push(w, (ZEvent){.type = Z_EVENT_CLOSE});
        break;
    case ConfigureNotify:
        if (ev->xconfigure.width != w->width || ev->xconfigure.height != w->height) {
            w->width = ev->xconfigure.width; w->height = ev->xconfigure.height;
            push(w, (ZEvent){.type = Z_EVENT_RESIZE, .x = (float)w->width, .y = (float)w->height});
        }
        break;
    case FocusIn:
        w->focused = true;
        if (w->ic) XSetICFocus(w->ic);
        push(w, (ZEvent){.type = Z_EVENT_FOCUS, .down = true});
        break;
    case FocusOut:
        w->focused = false;
        if (w->ic) XUnsetICFocus(w->ic);
        push(w, (ZEvent){.type = Z_EVENT_FOCUS, .down = false});
        break;
    case KeyPress:
    case KeyRelease: {
        bool down = ev->type == KeyPress, repeat = false;
        if (!down && XEventsQueued(w->dpy, QueuedAfterReading)) { /* X11 auto-repeat = release+press pair */
            XEvent next;
            XPeekEvent(w->dpy, &next);
            if (next.type == KeyPress && next.xkey.time == ev->xkey.time && next.xkey.keycode == ev->xkey.keycode) {
                XNextEvent(w->dpy, &next);
                down = true; repeat = true;
            }
        }
        KeySym ks = XkbKeycodeToKeysym(w->dpy, (KeyCode)ev->xkey.keycode, 0, 0);
        int mods = translate_mods(ev->xkey.state);
        push(w, (ZEvent){.type = Z_EVENT_KEY, .key = translate_key(ks), .down = down, .repeat = repeat, .mods = mods});
        if (down && w->ic) {
            char buf[64]; Status st;
            int n = Xutf8LookupString(w->ic, &ev->xkey, buf, sizeof buf, NULL, &st);
            if(st==XBufferOverflow && n>0 && n<=4096){char *large=z_alloc((size_t)n+1);int actual=Xutf8LookupString(w->ic,&ev->xkey,large,n+1,NULL,&st);
                if(actual>0&&(st==XLookupChars||st==XLookupBoth))push_utf8(w,large,actual);
                z_free(large);
            }else if (n > 0 && (st == XLookupChars || st == XLookupBoth)) push_utf8(w, buf, n);
        } else if (down) {
            char buf[16];
            int n = XLookupString(&ev->xkey, buf, sizeof buf, NULL, NULL);
            if (n > 0) push_utf8(w, buf, n);
        }
        break;
    }
    case ButtonPress:
    case ButtonRelease: {
        bool down = ev->type == ButtonPress;
        unsigned b = ev->xbutton.button;
        if (b >= 4 && b <= 7) {
            if (down) push(w, (ZEvent){.type = Z_EVENT_SCROLL, .x = b == 6 ? 1.f : b == 7 ? -1.f : 0.f, .y = b == 4 ? 1.f : b == 5 ? -1.f : 0.f});
        } else {
            int zb = b == 1 ? Z_MOUSE_LEFT : b == 3 ? Z_MOUSE_RIGHT : b == 2 ? Z_MOUSE_MIDDLE : (int)b - 1;
            push(w, (ZEvent){.type = Z_EVENT_MOUSE_BUTTON, .button = zb, .down = down, .x = (float)ev->xbutton.x, .y = (float)ev->xbutton.y,
                             .mods = translate_mods(ev->xbutton.state)});
        }
        break;
    }
    case MotionNotify:
        push(w, (ZEvent){.type = Z_EVENT_MOUSE_MOVE, .x = (float)ev->xmotion.x, .y = (float)ev->xmotion.y});
        break;
    case SelectionRequest: handle_selection_request(w, &ev->xselectionrequest); break;
    default: break;
    }
}

bool z_window_poll(ZWindow *w, ZEvent *out) {
    while (XPending(w->dpy)) {
        XEvent ev;
        XNextEvent(w->dpy, &ev);
        if (XFilterEvent(&ev, None)) continue;
        process_event(w, &ev);
    }
    if (!z_queue_pop(&w->queue, out)) return false;
    z_input_apply(&w->input, out);
    return true;
}


bool z_window_bind_context(ZWindow *owner, ZWindow *drawable) {
    if (!owner || !drawable) return false;
    XSync(drawable->dpy, False);
    return glXMakeCurrent(owner->dpy, drawable->win, owner->ctx) != 0;
}
void z_window_set_owner(ZWindow *w, ZWindow *owner) {
    if (w && owner) { XSetTransientForHint(w->dpy, w->win, owner->win); XFlush(w->dpy); }
}
void z_window_focus(ZWindow *w) {
    if (!w) return;
    XMapRaised(w->dpy, w->win);
    XEvent event = {0}; event.xclient.type = ClientMessage; event.xclient.window = w->win;
    event.xclient.message_type = XInternAtom(w->dpy, "_NET_ACTIVE_WINDOW", False);
    event.xclient.format = 32; event.xclient.data.l[0] = 1; event.xclient.data.l[1] = CurrentTime;
    XSendEvent(w->dpy, DefaultRootWindow(w->dpy), False, SubstructureRedirectMask | SubstructureNotifyMask, &event);
    XFlush(w->dpy);
}
void z_window_show(ZWindow *w, bool visible) { if (w) { if (visible) XMapWindow(w->dpy, w->win); else XUnmapWindow(w->dpy, w->win); XFlush(w->dpy); } }
bool z_window_get_placement(ZWindow *w, ZWindowPlacement *p) {
    if (!w || !p) return false;
    Window child; int x, y;
    if (!XTranslateCoordinates(w->dpy, w->win, DefaultRootWindow(w->dpy), 0, 0, &x, &y, &child)) return false;
    Atom actual; int format; unsigned long count, remaining; unsigned char *data = NULL;
    Atom extents = XInternAtom(w->dpy, "_NET_FRAME_EXTENTS", False);
    if (XGetWindowProperty(w->dpy, w->win, extents, 0, 4, False, XA_CARDINAL, &actual, &format, &count, &remaining, &data) == Success && data) {
        if (format == 32 && count >= 4) { x -= (int)((unsigned long *)data)[0]; y -= (int)((unsigned long *)data)[2]; }
        XFree(data);
    }
    p->x = x; p->y = y; p->width = w->width; p->height = w->height;
    return p->width > 0 && p->height > 0;
}
void z_window_set_placement(ZWindow *w, const ZWindowPlacement *p) {
    if (!w || !p) return;
    int screen = DefaultScreen(w->dpy), sw = DisplayWidth(w->dpy, screen), sh = DisplayHeight(w->dpy, screen);
    int width = p->width, height = p->height, x = p->x, y = p->y;
    if (width < 480) width = 480;
    if (height < 320) height = 320;
    if (width > sw) width = sw;
    if (height > sh) height = sh;
    if (x < 0 || x > sw - 64) x = 0;
    if (y < 0 || y > sh - 64) y = 0;
    /* RandR 1.5 monitor ABI; optional system library, not a bundled dependency. */
    typedef struct { Atom name; Bool primary, automatic; int noutput, x, y, width, height, mwidth, mheight; XID *outputs; } Monitor;
    /* Xlib retains extension callbacks, so this optional library stays resident. */
    static void *randr;
    if (!randr) randr = dlopen("libXrandr.so.2", RTLD_LAZY | RTLD_LOCAL);
    if (randr) {
        typedef Status (*VersionFn)(Display *, int *, int *);
        typedef Monitor *(*MonitorsFn)(Display *, Window, Bool, int *);
        typedef void (*FreeFn)(Monitor *);
        VersionFn version = (VersionFn)dlsym(randr, "XRRQueryVersion");
        MonitorsFn monitors = (MonitorsFn)dlsym(randr, "XRRGetMonitors");
        FreeFn release = (FreeFn)dlsym(randr, "XRRFreeMonitors");
        int major = 0, minor = 0, count = 0;
        Monitor *list = NULL;
        if (version && monitors && release && version(w->dpy, &major, &minor) && (major > 1 || (major == 1 && minor >= 5))) list = monitors(w->dpy, DefaultRootWindow(w->dpy), True, &count);
        if (list && count > 0) {
            int chosen = -1; int64_t best = -1;
            for (int i = 0; i < count; ++i) {
                Monitor *m = &list[i]; if (m->width <= 0 || m->height <= 0) continue;
                int64_t left = x > m->x ? x : m->x, top = y > m->y ? y : m->y;
                int64_t right = (int64_t)x+width < (int64_t)m->x+m->width ? (int64_t)x+width : (int64_t)m->x+m->width;
                int64_t bottom = (int64_t)y+height < (int64_t)m->y+m->height ? (int64_t)y+height : (int64_t)m->y+m->height;
                int64_t area = right > left && bottom > top ? (right-left)*(bottom-top) : 0;
                if (area > best || (best == 0 && m->primary)) { chosen = i; best = area; }
            }
            if (chosen >= 0) {
                Monitor *m = &list[chosen];
                if (width > m->width) width = m->width;
                if (height > m->height) height = m->height;
                if (x < m->x) x = m->x;
                if ((int64_t)x+width > (int64_t)m->x+m->width) x = m->x+m->width-width;
                if (y < m->y) y = m->y;
                if ((int64_t)y+height > (int64_t)m->y+m->height) y = m->y+m->height-height;
            }
        }
        if (list && release) release(list);
    }
    XMoveResizeWindow(w->dpy, w->win, x, y, (unsigned)width, (unsigned)height);
    XFlush(w->dpy);
}
ZWindowState z_window_state(ZWindow *w) {
    if (!w) return Z_WINDOW_NORMAL;
    Atom actual; int format; unsigned long count, remaining; unsigned char *data = NULL;
    Atom wm = XInternAtom(w->dpy, "WM_STATE", False);
    if (XGetWindowProperty(w->dpy, w->win, wm, 0, 2, False, AnyPropertyType, &actual, &format, &count, &remaining, &data) == Success && data) {
        bool minimized = format == 32 && count && *(long *)data == IconicState;
        XFree(data); if (minimized) return Z_WINDOW_MINIMIZED;
    }
    data = NULL;
    Atom state = XInternAtom(w->dpy, "_NET_WM_STATE", False);
    Atom horizontal = XInternAtom(w->dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
    Atom vertical = XInternAtom(w->dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
    bool h = false, v = false;
    if (XGetWindowProperty(w->dpy, w->win, state, 0, 64, False, XA_ATOM, &actual, &format, &count, &remaining, &data) == Success && data) {
        if (format == 32) for (unsigned long i = 0; i < count; ++i) { h |= ((Atom *)data)[i] == horizontal; v |= ((Atom *)data)[i] == vertical; }
        XFree(data);
    }
    return h && v ? Z_WINDOW_MAXIMIZED : Z_WINDOW_NORMAL;
}
void z_window_set_state(ZWindow *w, ZWindowState state) {
    if (!w) return;
    if (state == Z_WINDOW_MINIMIZED) { XIconifyWindow(w->dpy, w->win, DefaultScreen(w->dpy)); XFlush(w->dpy); return; }
    XMapWindow(w->dpy, w->win);
    XEvent event = {0}; event.xclient.type = ClientMessage; event.xclient.window = w->win;
    event.xclient.message_type = XInternAtom(w->dpy, "_NET_WM_STATE", False); event.xclient.format = 32;
    event.xclient.data.l[0] = state == Z_WINDOW_MAXIMIZED ? 1 : 0;
    event.xclient.data.l[1] = XInternAtom(w->dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
    event.xclient.data.l[2] = XInternAtom(w->dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False); event.xclient.data.l[3] = 1;
    XSendEvent(w->dpy, DefaultRootWindow(w->dpy), False, SubstructureRedirectMask | SubstructureNotifyMask, &event); XFlush(w->dpy);
}
bool z_window_pointer(ZWindow *w, float *x, float *y, bool *down) {
    if (!w || !x || !y || !down) return false;
    Window root, child; int rx, ry, cx, cy; unsigned mask;
    if (!XQueryPointer(w->dpy, w->win, &root, &child, &rx, &ry, &cx, &cy, &mask)) return false;
    *x = (float)cx; *y = (float)cy; *down = (mask & Button1Mask) != 0;
    if (cx < 0 || cy < 0 || cx >= w->width || cy >= w->height) return false;
    Window top = w->win, parent, *children = NULL; unsigned count;
    for (int depth = 0; depth < 16; ++depth) {
        if (!XQueryTree(w->dpy, top, &root, &parent, &children, &count)) return false;
        if (children) XFree(children);
        children = NULL;
        if (parent == root || parent == None) break;
        top = parent;
    }
    Window hovered;
    if (!XQueryPointer(w->dpy, root, &root, &hovered, &rx, &ry, &cx, &cy, &mask)) return false;
    return hovered == top;
}

void z_window_set_decorated(ZWindow *w, bool decorated) {
    if (!w) return;
    struct { unsigned long flags, functions, decorations; long input; unsigned long status; } hints = {2,0,decorated?1:0,0,0};
    Atom motif=XInternAtom(w->dpy,"_MOTIF_WM_HINTS",False);
    XChangeProperty(w->dpy,w->win,motif,motif,32,PropModeReplace,(unsigned char*)&hints,5); XFlush(w->dpy);
}
static void chrome_move(ZWindow *w, long action) {
    if(!w) return;
    Window root,child; int rx,ry,x,y; unsigned mask;
    XQueryPointer(w->dpy,w->win,&root,&child,&rx,&ry,&x,&y,&mask);
    XUngrabPointer(w->dpy,CurrentTime);
    XEvent e={0}; e.xclient.type=ClientMessage; e.xclient.window=w->win;
    e.xclient.message_type=XInternAtom(w->dpy,"_NET_WM_MOVERESIZE",False); e.xclient.format=32;
    e.xclient.data.l[0]=rx; e.xclient.data.l[1]=ry; e.xclient.data.l[2]=action; e.xclient.data.l[3]=1; e.xclient.data.l[4]=1;
    XSendEvent(w->dpy,DefaultRootWindow(w->dpy),False,SubstructureRedirectMask|SubstructureNotifyMask,&e); XFlush(w->dpy);
}
void z_window_begin_move(ZWindow *w) { chrome_move(w,8); }
void z_window_begin_resize(ZWindow *w) { chrome_move(w,4); }

void z_window_ime_position(ZWindow *w,int x,int y,int line_height) {
    if(!w||!w->ic)return;
    XPoint spot={(short)x,(short)(y+line_height)};XVaNestedList attributes=XVaCreateNestedList(0,XNSpotLocation,&spot,NULL);
    if(attributes){XSetICValues(w->ic,XNPreeditAttributes,attributes,NULL);XFree(attributes);}
}
#endif
