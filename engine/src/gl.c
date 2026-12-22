#include "zephyra/gl.h"
#include "zephyra/core.h"

#define Z_GL_DEFINE(ret, name, args) ret (*name) args;
Z_GL_FUNCS(Z_GL_DEFINE)
#undef Z_GL_DEFINE

void (*g_glQueryCounter)(GLuint,GLenum);
void (*g_glGetQueryObjectui64v)(GLuint,GLenum,uint64_t*);
bool z_gl_load(ZGLLoader loader) {
    g_glQueryCounter=(void(*)(GLuint,GLenum))loader("glQueryCounter");
    g_glGetQueryObjectui64v=(void(*)(GLuint,GLenum,uint64_t*))loader("glGetQueryObjectui64v");
    bool ok = true;
#define Z_GL_LOAD(ret, name, args)                                  \
    name = (ret (*) args)loader(#name);                             \
    if (!name) { Z_ERROR("OpenGL: missing entry point " #name); ok = false; }
    Z_GL_FUNCS(Z_GL_LOAD)
#undef Z_GL_LOAD
    return ok;
}
