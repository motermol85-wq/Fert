#pragma once
// OpenGL ES 3.0 backend for Android (EGL window surface). Implements the same IRenderer as the D3D11 backend.
#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include "render/IRenderer.h"

namespace render {

class GLESRenderer final : public IRenderer {
public:
    ~GLESRenderer() override;

    // `window` is an ANativeWindow*. width/height are the wanted back-buffer size (the caller applies
    // the quality tier's render scale); the OS scales the buffer to the screen.
    bool Init(const NativeWindow& window, int width, int height, bool vsync) override;
    void Resize(int width, int height) override;
    void SetVSync(bool enabled) override;
    bool VSync() const override { return vsync_; }
    bool Ready() const override { return ready_; }
    float Aspect() const override { return height_ > 0 ? static_cast<float>(width_) / static_cast<float>(height_) : 1.0f; }

    void BeginFrame(const Mat4& view, const Mat4& proj, const Float3& eye) override;
    void DrawBox(const Mat4& world, const Float3& color, bool grid = false) override;
    void EndFrame() override;
    void DrawRect2D(float x, float y, float w, float h, float r, float g, float b, float a) override;
    int Width() const override { return width_; }
    int Height() const override { return height_; }

private:
    void Shutdown();
    bool BuildResources();
    GLuint Compile(GLenum type, const char* src);
    GLuint Link(const char* vs, const char* fs);

    void* window_ = nullptr;
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLSurface surface_ = EGL_NO_SURFACE;
    EGLContext context_ = EGL_NO_CONTEXT;
    int width_ = 0, height_ = 0;
    bool vsync_ = true;
    bool ready_ = false;
    bool inFrame_ = false;
    int mode_ = 0;  // 0 none, 1 3D, 2 2D (avoids redundant GL state changes)

    GLuint prog3d_ = 0, prog2d_ = 0, vao_ = 0, vbo_ = 0, ibo_ = 0, vao2d_ = 0;
    GLint uWorld_ = -1, uVP_ = -1, uNormal_ = -1, uColor_ = -1, uGrid_ = -1, uEye_ = -1;
    GLint uRect_ = -1, uScreen_ = -1, uColor2d_ = -1;
    Mat4 viewProj_{};
    Float3 eye_{0, 0, 0};
};

}  // namespace render
