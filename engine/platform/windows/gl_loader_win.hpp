#pragma once

// Mini-loader OpenGL 3.3 Core para Windows usando SDL_GL_GetProcAddress.
// Mantem 100% de compatibilidade com gl_renderer.cpp sem dependencias externas de glad no Windows.

#include <SDL2/SDL.h>
#include <SDL2/SDL_opengl.h>

namespace rio_gl_win {

inline PFNGLCREATESHADERPROC p_glCreateShader = nullptr;
inline PFNGLSHADERSOURCEPROC p_glShaderSource = nullptr;
inline PFNGLCOMPILESHADERPROC p_glCompileShader = nullptr;
inline PFNGLGETSHADERIVPROC p_glGetShaderiv = nullptr;
inline PFNGLGETSHADERINFOLOGPROC p_glGetShaderInfoLog = nullptr;
inline PFNGLDELETESHADERPROC p_glDeleteShader = nullptr;

inline PFNGLCREATEPROGRAMPROC p_glCreateProgram = nullptr;
inline PFNGLATTACHSHADERPROC p_glAttachShader = nullptr;
inline PFNGLLINKPROGRAMPROC p_glLinkProgram = nullptr;
inline PFNGLGETPROGRAMIVPROC p_glGetProgramiv = nullptr;
inline PFNGLGETPROGRAMINFOLOGPROC p_glGetProgramInfoLog = nullptr;
inline PFNGLDELETEPROGRAMPROC p_glDeleteProgram = nullptr;
inline PFNGLUSEPROGRAMPROC p_glUseProgram = nullptr;
inline PFNGLGETUNIFORMLOCATIONPROC p_glGetUniformLocation = nullptr;
inline PFNGLUNIFORM1IPROC p_glUniform1i = nullptr;
inline PFNGLUNIFORM1FPROC p_glUniform1f = nullptr;
inline PFNGLUNIFORM3FPROC p_glUniform3f = nullptr;
inline PFNGLUNIFORMMATRIX4FVPROC p_glUniformMatrix4fv = nullptr;

inline PFNGLGENVERTEXARRAYSPROC p_glGenVertexArrays = nullptr;
inline PFNGLBINDVERTEXARRAYPROC p_glBindVertexArray = nullptr;
inline PFNGLDELETEVERTEXARRAYSPROC p_glDeleteVertexArrays = nullptr;

inline PFNGLGENBUFFERSPROC p_glGenBuffers = nullptr;
inline PFNGLBINDBUFFERPROC p_glBindBuffer = nullptr;
inline PFNGLBUFFERDATAPROC p_glBufferData = nullptr;
inline PFNGLBUFFERSUBDATAPROC p_glBufferSubData = nullptr;
inline PFNGLDELETEBUFFERSPROC p_glDeleteBuffers = nullptr;

inline PFNGLUNIFORM2FPROC p_glUniform2f = nullptr;
inline PFNGLUNIFORM4FPROC p_glUniform4f = nullptr;

inline PFNGLENABLEVERTEXATTRIBARRAYPROC p_glEnableVertexAttribArray = nullptr;
inline PFNGLVERTEXATTRIBPOINTERPROC p_glVertexAttribPointer = nullptr;

inline PFNGLACTIVETEXTUREPROC p_glActiveTexture = nullptr;
inline PFNGLGENERATEMIPMAPPROC p_glGenerateMipmap = nullptr;

template <typename T>
inline bool load_fn(T& out, const char* name) {
    out = reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
    return out != nullptr;
}

inline bool load_all_gl33() {
    return load_fn(p_glCreateShader, "glCreateShader") &&
           load_fn(p_glShaderSource, "glShaderSource") &&
           load_fn(p_glCompileShader, "glCompileShader") &&
           load_fn(p_glGetShaderiv, "glGetShaderiv") &&
           load_fn(p_glGetShaderInfoLog, "glGetShaderInfoLog") &&
           load_fn(p_glDeleteShader, "glDeleteShader") &&
           load_fn(p_glCreateProgram, "glCreateProgram") &&
           load_fn(p_glAttachShader, "glAttachShader") &&
           load_fn(p_glLinkProgram, "glLinkProgram") &&
           load_fn(p_glGetProgramiv, "glGetProgramiv") &&
           load_fn(p_glGetProgramInfoLog, "glGetProgramInfoLog") &&
           load_fn(p_glDeleteProgram, "glDeleteProgram") &&
           load_fn(p_glUseProgram, "glUseProgram") &&
           load_fn(p_glGetUniformLocation, "glGetUniformLocation") &&
           load_fn(p_glUniform1i, "glUniform1i") &&
           load_fn(p_glUniform1f, "glUniform1f") &&
           load_fn(p_glUniform2f, "glUniform2f") &&
           load_fn(p_glUniform3f, "glUniform3f") &&
           load_fn(p_glUniform4f, "glUniform4f") &&
           load_fn(p_glUniformMatrix4fv, "glUniformMatrix4fv") &&
           load_fn(p_glGenVertexArrays, "glGenVertexArrays") &&
           load_fn(p_glBindVertexArray, "glBindVertexArray") &&
           load_fn(p_glDeleteVertexArrays, "glDeleteVertexArrays") &&
           load_fn(p_glGenBuffers, "glGenBuffers") &&
           load_fn(p_glBindBuffer, "glBindBuffer") &&
           load_fn(p_glBufferData, "glBufferData") &&
           load_fn(p_glBufferSubData, "glBufferSubData") &&
           load_fn(p_glDeleteBuffers, "glDeleteBuffers") &&
           load_fn(p_glEnableVertexAttribArray, "glEnableVertexAttribArray") &&
           load_fn(p_glVertexAttribPointer, "glVertexAttribPointer") &&
           load_fn(p_glActiveTexture, "glActiveTexture") &&
           load_fn(p_glGenerateMipmap, "glGenerateMipmap");
}

}  // namespace rio_gl_win

#define glCreateShader             rio_gl_win::p_glCreateShader
#define glShaderSource             rio_gl_win::p_glShaderSource
#define glCompileShader            rio_gl_win::p_glCompileShader
#define glGetShaderiv              rio_gl_win::p_glGetShaderiv
#define glGetShaderInfoLog         rio_gl_win::p_glGetShaderInfoLog
#define glDeleteShader             rio_gl_win::p_glDeleteShader
#define glCreateProgram            rio_gl_win::p_glCreateProgram
#define glAttachShader             rio_gl_win::p_glAttachShader
#define glLinkProgram              rio_gl_win::p_glLinkProgram
#define glGetProgramiv             rio_gl_win::p_glGetProgramiv
#define glGetProgramInfoLog        rio_gl_win::p_glGetProgramInfoLog
#define glDeleteProgram            rio_gl_win::p_glDeleteProgram
#define glUseProgram               rio_gl_win::p_glUseProgram
#define glGetUniformLocation       rio_gl_win::p_glGetUniformLocation
#define glUniform1i                rio_gl_win::p_glUniform1i
#define glUniform1f                rio_gl_win::p_glUniform1f
#define glUniform2f                rio_gl_win::p_glUniform2f
#define glUniform3f                rio_gl_win::p_glUniform3f
#define glUniform4f                rio_gl_win::p_glUniform4f
#define glUniformMatrix4fv         rio_gl_win::p_glUniformMatrix4fv
#define glGenVertexArrays          rio_gl_win::p_glGenVertexArrays
#define glBindVertexArray          rio_gl_win::p_glBindVertexArray
#define glDeleteVertexArrays       rio_gl_win::p_glDeleteVertexArrays
#define glGenBuffers               rio_gl_win::p_glGenBuffers
#define glBindBuffer               rio_gl_win::p_glBindBuffer
#define glBufferData               rio_gl_win::p_glBufferData
#define glBufferSubData            rio_gl_win::p_glBufferSubData
#define glDeleteBuffers            rio_gl_win::p_glDeleteBuffers
#define glEnableVertexAttribArray  rio_gl_win::p_glEnableVertexAttribArray
#define glVertexAttribPointer      rio_gl_win::p_glVertexAttribPointer
#define glActiveTexture            rio_gl_win::p_glActiveTexture
#define glGenerateMipmap           rio_gl_win::p_glGenerateMipmap
