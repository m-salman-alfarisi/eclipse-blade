#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>

// OpenGL 3.3 Core + WGL Extension Function Pointers
#define GL_FUNC_LIST(X) \
    X(PFNGLCREATESHADERPROC,            glCreateShader) \
    X(PFNGLSHADERSOURCEPROC,            glShaderSource) \
    X(PFNGLCOMPILESHADERPROC,           glCompileShader) \
    X(PFNGLGETSHADERIVPROC,             glGetShaderiv) \
    X(PFNGLGETSHADERINFOLOGPROC,        glGetShaderInfoLog) \
    X(PFNGLDELETESHADERPROC,            glDeleteShader) \
    X(PFNGLCREATEPROGRAMPROC,           glCreateProgram) \
    X(PFNGLATTACHSHADERPROC,            glAttachShader) \
    X(PFNGLLINKPROGRAMPROC,             glLinkProgram) \
    X(PFNGLGETPROGRAMIVPROC,            glGetProgramiv) \
    X(PFNGLGETPROGRAMINFOLOGPROC,       glGetProgramInfoLog) \
    X(PFNGLDELETEPROGRAMPROC,           glDeleteProgram) \
    X(PFNGLUSEPROGRAMPROC,              glUseProgram) \
    X(PFNGLGETUNIFORMLOCATIONPROC,      glGetUniformLocation) \
    X(PFNGLUNIFORM1IPROC,               glUniform1i) \
    X(PFNGLUNIFORM1FPROC,               glUniform1f) \
    X(PFNGLUNIFORM1FVPROC,              glUniform1fv) \
    X(PFNGLUNIFORM2FPROC,               glUniform2f) \
    X(PFNGLUNIFORM3FPROC,               glUniform3f) \
    X(PFNGLUNIFORM4FPROC,               glUniform4f) \
    X(PFNGLUNIFORM2FVPROC,              glUniform2fv) \
    X(PFNGLUNIFORM3FVPROC,              glUniform3fv) \
    X(PFNGLUNIFORM4FVPROC,              glUniform4fv) \
    X(PFNGLUNIFORMMATRIX4FVPROC,        glUniformMatrix4fv) \
    X(PFNGLGENVERTEXARRAYSPROC,         glGenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC,         glBindVertexArray) \
    X(PFNGLDELETEVERTEXARRAYSPROC,      glDeleteVertexArrays) \
    X(PFNGLGENBUFFERSPROC,              glGenBuffers) \
    X(PFNGLBINDBUFFERPROC,              glBindBuffer) \
    X(PFNGLBUFFERDATAPROC,              glBufferData) \
    X(PFNGLBUFFERSUBDATAPROC,           glBufferSubData) \
    X(PFNGLDELETEBUFFERSPROC,           glDeleteBuffers) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLVERTEXATTRIBPOINTERPROC,     glVertexAttribPointer) \
    X(PFNGLGENFRAMEBUFFERSPROC,         glGenFramebuffers) \
    X(PFNGLBINDFRAMEBUFFERPROC,         glBindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC,    glFramebufferTexture2D) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC,  glCheckFramebufferStatus) \
    X(PFNGLDELETEFRAMEBUFFERSPROC,      glDeleteFramebuffers) \
    X(PFNGLACTIVETEXTUREPROC,           glActiveTexture) \
    X(PFNGLBLENDFUNCSEPARATEPROC,       glBlendFuncSeparate) \
    X(PFNGLBLENDEQUATIONPROC,           glBlendEquation) \
    X(PFNGLGENERATEMIPMAPPROC,          glGenerateMipmap)

#define DECLARE_GL_FUNC(type, name) inline type name = nullptr;
GL_FUNC_LIST(DECLARE_GL_FUNC)
#undef DECLARE_GL_FUNC

inline PFNWGLCREATECONTEXTATTRIBSARBPROC wglCreateContextAttribsARB = nullptr;
inline PFNWGLCHOOSEPIXELFORMATARBPROC    wglChoosePixelFormatARB    = nullptr;
inline PFNWGLSWAPINTERVALEXTPROC         wglSwapIntervalEXT         = nullptr;

inline bool loadGLFunctions() {
    HMODULE ogl = GetModuleHandleA("opengl32.dll");
    auto getProc = [&](const char* name) -> void* {
        void* p = (void*)wglGetProcAddress(name);
        if (!p || p == (void*)0x1 || p == (void*)0x2 || p == (void*)0x3 || p == (void*)-1) {
            if (ogl) p = (void*)GetProcAddress(ogl, name);
        }
        return p;
    };

    bool ok = true;
#define LOAD_GL_FUNC(type, name) \
    name = (type)getProc(#name); \
    if (!name) ok = false;
    GL_FUNC_LIST(LOAD_GL_FUNC)
#undef LOAD_GL_FUNC

    wglSwapIntervalEXT = (PFNWGLSWAPINTERVALEXTPROC)getProc("wglSwapIntervalEXT");
    return ok;
}
