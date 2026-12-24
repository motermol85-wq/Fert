// Backs the host EGL shim with Mesa's surfaceless platform + pbuffers.
#include <dlfcn.h>
#include <cstdio>
#include <vector>
#undef eglChooseConfig
#include <cstdint>
typedef void* H; typedef int I; typedef unsigned U;
int g_shim_w = 1280, g_shim_h = 576;
namespace {
void* lib() { static void* l = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL); return l; }
template <class F> F fn(const char* n) { return reinterpret_cast<F>(dlsym(lib(), n)); }
}
extern "C" {
void* shim_eglGetProcAddress(const char* n) { return reinterpret_cast<void*>(fn<void* (*)(const char*)>("eglGetProcAddress")(n)); }
H shim_eglGetDisplay(H) {
    auto gp = fn<void* (*)(const char*)>("eglGetProcAddress");
    auto g = reinterpret_cast<H (*)(U, void*, const I*)>(gp("eglGetPlatformDisplayEXT"));
    return g(0x31DD, nullptr, nullptr);
}
U shim_eglInitialize(H d, I* a, I* b) { return fn<U (*)(H, I*, I*)>("eglInitialize")(d, a, b); }
U shim_eglChooseConfig(H d, const I* attrs, H* cfg, I n, I* num) {
    std::vector<I> a;
    for (const I* p = attrs; *p != 0x3038; p += 2) {
        a.push_back(p[0]);
        a.push_back(p[0] == 0x3033 ? 0x0001 : p[1]);  // window -> pbuffer
    }
    a.push_back(0x3038);
    fn<U (*)(U)>("eglBindAPI")(0x30A0);
    return fn<U (*)(H, const I*, H*, I, I*)>("eglChooseConfig")(d, a.data(), cfg, n, num);
}
H shim_eglCreateContext(H d, H c, H s, const I* a) { return fn<H (*)(H, H, H, const I*)>("eglCreateContext")(d, c, s, a); }
H shim_eglCreateWindowSurface(H d, H c, H, const I*) {
    const I a[] = {0x3057, g_shim_w, 0x3056, g_shim_h, 0x3038};
    return fn<H (*)(H, H, const I*)>("eglCreatePbufferSurface")(d, c, a);
}
U shim_eglDestroyContext(H d, H c) { return fn<U (*)(H, H)>("eglDestroyContext")(d, c); }
U shim_eglDestroySurface(H d, H s) { return fn<U (*)(H, H)>("eglDestroySurface")(d, s); }
U shim_eglGetConfigAttrib(H d, H c, I a, I* v) { return fn<U (*)(H, H, I, I*)>("eglGetConfigAttrib")(d, c, a, v); }
U shim_eglMakeCurrent(H d, H a, H b, H c) { return fn<U (*)(H, H, H, H)>("eglMakeCurrent")(d, a, b, c); }
U shim_eglQuerySurface(H d, H s, I a, I* v) { return fn<U (*)(H, H, I, I*)>("eglQuerySurface")(d, s, a, v); }
U shim_eglSwapBuffers(H, H) { return 1; }
U shim_eglSwapInterval(H, I) { return 1; }
U shim_eglTerminate(H d) { return fn<U (*)(H)>("eglTerminate")(d); }
I shim_eglGetError() { return fn<I (*)()>("eglGetError")(); }
}
