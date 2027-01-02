// Host-only declarations of the GLES 3 subset the renderer uses (real values), so the Android renderer
// can run against Mesa llvmpipe for screenshots. Not used by any real build.
#pragma once
#include <cstddef>
#include <cstdint>
typedef unsigned GLenum, GLuint, GLbitfield; typedef int GLint, GLsizei; typedef float GLfloat;
typedef unsigned char GLboolean; typedef char GLchar; typedef ptrdiff_t GLsizeiptr;
#define GL_FALSE 0
#define GL_TRUE 1
#define GL_NO_ERROR 0
#define GL_FLOAT 0x1406
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_BYTE 0x1401
#define GL_RGBA 0x1908
#define GL_TRIANGLES 0x0004
#define GL_TRIANGLE_STRIP 0x0005
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW 0x88E4
#define GL_STREAM_DRAW 0x88E0
#define GL_RENDERER 0x1F01
#define GL_VENDOR 0x1F00
#define GL_VERSION 0x1F02
#define GL_SCISSOR_TEST 0x0C11
#define GL_DEPTH_TEST 0x0B71
#define GL_STENCIL_TEST 0x0B90
#define GL_BLEND 0x0BE2
#define GL_CULL_FACE 0x0B44
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEPTH_BUFFER_BIT 0x0100
#define GL_STENCIL_BUFFER_BIT 0x0400
#define GL_LEQUAL 0x0203
#define GL_EQUAL 0x0202
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_ONE 1
#define GL_KEEP 0x1E00
#define GL_INCR 0x1E02
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE1 0x84C1
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_LINEAR 0x2601
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_RGBA8 0x8058
#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_MAX_SAMPLES 0x8D57
#define GL_EXTENSIONS 0x1F03
#define GL_COLOR 0x1800
#define GL_DEPTH 0x1801
#define GL_STENCIL 0x1802
#define GL_TEXTURE_MAX_LEVEL 0x813D
extern "C" {
void glGenTextures(GLsizei, GLuint*); void glBindTexture(GLenum, GLuint); void glActiveTexture(GLenum);
void glTexImage2D(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*); void glTexParameteri(GLenum, GLenum, GLint);
void glGenerateMipmap(GLenum); void glDeleteTextures(GLsizei, const GLuint*);
void glGenFramebuffers(GLsizei, GLuint*); void glBindFramebuffer(GLenum, GLuint); void glDeleteFramebuffers(GLsizei, const GLuint*);
void glFramebufferTexture2D(GLenum, GLenum, GLenum, GLuint, GLint); GLenum glCheckFramebufferStatus(GLenum);
void glGenRenderbuffers(GLsizei, GLuint*); void glBindRenderbuffer(GLenum, GLuint); void glDeleteRenderbuffers(GLsizei, const GLuint*);
void glRenderbufferStorage(GLenum, GLenum, GLsizei, GLsizei); void glFramebufferRenderbuffer(GLenum, GLenum, GLenum, GLuint);
void glInvalidateFramebuffer(GLenum, GLsizei, const GLenum*); void glGetIntegerv(GLenum, GLint*);
void glAttachShader(GLuint, GLuint); void glBindBuffer(GLenum, GLuint); void glBindVertexArray(GLuint);
void glBlendFunc(GLenum, GLenum); void glBufferData(GLenum, GLsizeiptr, const void*, GLenum); void glClear(GLbitfield);
void glClearColor(GLfloat, GLfloat, GLfloat, GLfloat); void glClearDepthf(GLfloat); void glClearStencil(GLint);
void glCompileShader(GLuint); GLuint glCreateProgram(); GLuint glCreateShader(GLenum); void glDeleteProgram(GLuint);
void glDeleteShader(GLuint); void glDepthFunc(GLenum); void glDepthMask(GLboolean); void glDisable(GLenum);
void glDrawArrays(GLenum, GLint, GLsizei); void glDrawElements(GLenum, GLsizei, GLenum, const void*); void glEnable(GLenum);
void glDrawElementsInstanced(GLenum, GLsizei, GLenum, const void*, GLsizei); void glVertexAttribDivisor(GLuint, GLuint);
void glEnableVertexAttribArray(GLuint); void glGenBuffers(GLsizei, GLuint*); void glGenVertexArrays(GLsizei, GLuint*);
GLenum glGetError(); void glGetProgramInfoLog(GLuint, GLsizei, GLsizei*, GLchar*); void glGetProgramiv(GLuint, GLenum, GLint*);
void glGetShaderInfoLog(GLuint, GLsizei, GLsizei*, GLchar*); void glGetShaderiv(GLuint, GLenum, GLint*);
const unsigned char* glGetString(GLenum); GLint glGetUniformLocation(GLuint, const GLchar*); void glLinkProgram(GLuint);
void glShaderSource(GLuint, GLsizei, const GLchar* const*, const GLint*); void glStencilFunc(GLenum, GLint, GLuint);
void glStencilMask(GLuint); void glStencilOp(GLenum, GLenum, GLenum); void glUniform1f(GLint, GLfloat);
void glUniform2f(GLint, GLfloat, GLfloat); void glUniform3f(GLint, GLfloat, GLfloat, GLfloat);
void glUniform4f(GLint, GLfloat, GLfloat, GLfloat, GLfloat); void glUniform1i(GLint, GLint); void glUniform3fv(GLint, GLsizei, const GLfloat*); void glUniform4fv(GLint, GLsizei, const GLfloat*);
void glUniformMatrix3fv(GLint, GLsizei, GLboolean, const GLfloat*); void glUniformMatrix4fv(GLint, GLsizei, GLboolean, const GLfloat*);
void glUseProgram(GLuint); void glVertexAttrib1f(GLuint, GLfloat);
void glVertexAttribPointer(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*); void glViewport(GLint, GLint, GLsizei, GLsizei);
void glReadPixels(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
}
