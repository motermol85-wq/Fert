#pragma once
// OpenGL ES 3.0 backend for Android (EGL window surface). Implements the same IRenderer as the D3D11 backend.
#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <vector>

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
    void DrawGradient2D(float x, float y, float w, float h, const float (*c)[4]) override;
    int CreateMesh(const MeshVertex* vertices, size_t vertexCount, const uint32_t* indices, size_t indexCount) override;
    void DrawMesh(int mesh, const Mat4& world, const Float3 colors[3], bool grid = false) override;
    void DrawBoxBlend(const Mat4& world, const Float3& color, float alpha, Blend mode) override;
    void DrawSprite(const Float3& center, float size, const float* rgba, float seed, int kind, Blend mode) override;
    bool DrawSurfaceSprite(const Float3& center, const Float3& u, const Float3& v, const float* rgba, float seed, int kind) override;
    bool fxSurf_ = false;
    void SetOccluders(const float (*boxes)[6], int count) override;
    void SetBrightness(float b) override;
    void SetInteriors(const float (*regions)[4], int count) override;
    void SetCamera(const Mat4& view, const Mat4& proj, const Float3& eye) override;
    void ClearDepth() override;
    int Width() const override { return width_; }
    int Height() const override { return height_; }

private:
    void Shutdown();
    bool BuildResources();
    GLuint Compile(GLenum type, const char* src);
    GLuint Link(const char* vs, const char* fs);
    void Use3dProgram();
    void Enter3d();
    void EnterBlend(Blend mode);
    void FlushRects();
    void DrawIndexed(const Mat4& world, const Float3 colors[3]);

    void* window_ = nullptr;
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLSurface surface_ = EGL_NO_SURFACE;
    EGLContext context_ = EGL_NO_CONTEXT;
    int width_ = 0, height_ = 0;
    bool vsync_ = true;
    bool ready_ = false;
    bool inFrame_ = false;
    int mode_ = 0;  // 0 none, 1 opaque 3D, 2 2D, 3 blended 3D (avoids redundant GL state changes)
    Blend blend_ = Blend::Alpha;
    bool hasStencil_ = false;
    float occMin_[12 * 3] = {}, occMax_[12 * 3] = {};
    int occN_ = 0;
    float exposure_ = 1.0f;
    GLuint progFx_ = 0, vaoFx_ = 0;
    GLint fxVP_ = -1, fxC_ = -1, fxR_ = -1, fxU_ = -1, fxS_ = -1, fxCol_ = -1, fxSeed_ = -1, fxKind_ = -1;
    Float3 camRight_{1, 0, 0}, camUp_{0, 1, 0};
    int fxBlend_ = -1;
    GLint uBMin_ = -1, uBMax_ = -1, uBoxN_ = -1, uExposure_ = -1;
    float shade_[8] = {1, 1, -1, -1, 1, 1, -1, -1};  // two interior regions; empty by default

    struct GpuMesh {
        GLuint vao = 0, vbo = 0, ibo = 0;
        GLsizei count = 0;
    };
    std::vector<GpuMesh> meshes_;
    std::vector<float> batch_;  // 2D rectangles: 6 vertices of (x, y, r, g, b, a)
    GLuint vbo2d_ = 0;

    GLuint prog3d_ = 0, prog2d_ = 0, vao_ = 0, vbo_ = 0, ibo_ = 0, vao2d_ = 0;
    GLint uWorld_ = -1, uVP_ = -1, uNormal_ = -1, uColor_ = -1, uGrid_ = -1, uEye_ = -1;
    GLint uUnlit_ = -1, uAlpha_ = -1, uShade_ = -1;
    GLint uScreen_ = -1;
    Mat4 viewProj_{};
    Float3 eye_{0, 0, 0};
};

}  // namespace render
