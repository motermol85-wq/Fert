// Host-only EGL shim: "window" surfaces become pbuffers on Mesa's surfaceless platform.
#pragma once
#include <cstdint>
typedef void* EGLDisplay; typedef void* EGLConfig; typedef void* EGLContext; typedef void* EGLSurface; typedef void* EGLNativeWindowType;
typedef void* EGLNativeDisplayType; typedef int EGLint; typedef unsigned EGLBoolean;
#define EGL_NO_DISPLAY ((EGLDisplay)0)
#define EGL_NO_CONTEXT ((EGLContext)0)
#define EGL_NO_SURFACE ((EGLSurface)0)
#define EGL_DEFAULT_DISPLAY ((EGLNativeDisplayType)0)
#define EGL_NONE 0x3038
#define EGL_RED_SIZE 0x3024
#define EGL_GREEN_SIZE 0x3023
#define EGL_BLUE_SIZE 0x3022
#define EGL_DEPTH_SIZE 0x3025
#define EGL_STENCIL_SIZE 0x3026
#define EGL_SURFACE_TYPE 0x3033
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_WINDOW_BIT 0x0004
#define EGL_OPENGL_ES3_BIT 0x0040
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_NATIVE_VISUAL_ID 0x302E
#define EGL_WIDTH 0x3057
#define EGL_HEIGHT 0x3056
#define EGL_BAD_SURFACE 0x300D
#define EGL_BAD_NATIVE_WINDOW 0x300B
#define EGL_CONTEXT_LOST 0x300E
#define eglChooseConfig shim_eglChooseConfig
#define eglCreateContext shim_eglCreateContext
#define eglCreateWindowSurface shim_eglCreateWindowSurface
#define eglDestroyContext shim_eglDestroyContext
#define eglDestroySurface shim_eglDestroySurface
#define eglGetConfigAttrib shim_eglGetConfigAttrib
#define eglGetDisplay shim_eglGetDisplay
#define eglInitialize shim_eglInitialize
#define eglMakeCurrent shim_eglMakeCurrent
#define eglQuerySurface shim_eglQuerySurface
#define eglSwapBuffers shim_eglSwapBuffers
#define eglSwapInterval shim_eglSwapInterval
#define eglTerminate shim_eglTerminate
#define eglGetError shim_eglGetError
#define eglGetProcAddress shim_eglGetProcAddress
extern "C" {
EGLBoolean eglChooseConfig(EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint*);
EGLContext eglCreateContext(EGLDisplay, EGLConfig, EGLContext, const EGLint*);
EGLSurface eglCreateWindowSurface(EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint*);
EGLBoolean eglDestroyContext(EGLDisplay, EGLContext); EGLBoolean eglDestroySurface(EGLDisplay, EGLSurface);
EGLBoolean eglGetConfigAttrib(EGLDisplay, EGLConfig, EGLint, EGLint*); EGLDisplay eglGetDisplay(EGLNativeDisplayType);
EGLBoolean eglInitialize(EGLDisplay, EGLint*, EGLint*); EGLBoolean eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
EGLBoolean eglQuerySurface(EGLDisplay, EGLSurface, EGLint, EGLint*); EGLBoolean eglSwapBuffers(EGLDisplay, EGLSurface);
EGLBoolean eglSwapInterval(EGLDisplay, EGLint); EGLBoolean eglTerminate(EGLDisplay); EGLint eglGetError();
typedef void (*__eglMustCastToProperFunctionPointerType)(void);
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char*);
}
