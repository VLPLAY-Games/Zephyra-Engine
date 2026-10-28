#include "zephyra/gl.h"
#include "zephyra/core.h"

#define Z_GL_DEFINE(ret, name, args) ret (*name) args;
Z_GL_FUNCS(Z_GL_DEFINE)
#undef Z_GL_DEFINE

bool z_gl_load(ZGLLoader loader) {
    bool ok = true;
#define Z_GL_LOAD(ret, name, args)                                  \
    name = (ret (*) args)loader(#name);                             \
    if (!name) { Z_ERROR("OpenGL: missing entry point " #name); ok = false; }
    Z_GL_FUNCS(Z_GL_LOAD)
#undef Z_GL_LOAD
    return ok;
}
