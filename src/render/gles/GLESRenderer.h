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
    bool SetPostFx(const PostFx& fx) override;
    void EndScene() override;
    bool HasSkyDome() const override { return progSky_ != 0; }
    bool DrawSkyDome(const Float3& forward, const Float3& right, const Float3& up, float tanX, float tanY, float time) override;
    bool SetLightmap(const uint8_t* rgba, int width, int height) override;
    void SetBakedShadows(bool enabled) override;
    void SetSurface(int surface, bool lit = false) override;
    void SetProbe(float sun, float ambient) override;
    void SetFlutter(float amplitude, float time, float height, float halfWidth) override;
    void SetFlashLight(const Float3& pos, const Float3& color, float radius) override;
    void SetCamera(const Mat4& view, const Mat4& proj, const Float3& eye) override;
    void ClearDepth() override;
    // size of whatever is being drawn into right now (the offscreen scene, then the screen)
    int Width() const override { return sceneActive_ ? sceneW_ : width_; }
    int Height() const override { return sceneActive_ ? sceneH_ : height_; }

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
    void UploadSurface(bool force);
    bool EnsureScene(int w, int h);
    void DropScene();

    // offscreen scene for the body camera processing
    PostFx postFx_{};
    GLuint progPost_ = 0, progSky_ = 0, fbo_ = 0, sceneTex_ = 0, sceneDepth_ = 0, lmTex_ = 0;
    int sceneW_ = 0, sceneH_ = 0, lmW_ = 0, lmH_ = 0;
    bool sceneActive_ = false, postBroken_ = false, baked_ = true;
    static constexpr int kPostUniforms = 14;
    GLint post_[kPostUniforms] = {};
    GLint skyF_ = -1, skyR_ = -1, skyU_ = -1, skyTan_ = -1, skyTime_ = -1, skyExp_ = -1, skyDepth_ = -1;
    GLint uLit_ = -1, uSurf_ = -1, uBaked_ = -1, uProbe_ = -1, uLmInv_ = -1, uFlashPos_ = -1, uFlashCol_ = -1, uFlashR_ = -1, uFlutter_ = -1;
    float flutter_[4] = {0, 0, 1, 1};
    int surf_ = 0, surfSent_ = -1, litSent_ = -1;
    bool lit_ = false;
    float probe_[2] = {1.0f, 1.0f}, probeSent_[2] = {-1.0f, -1.0f};
    Float3 flashPos_{0, 0, 0}, flashCol_{0, 0, 0};
    float flashR_ = 0.0f;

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

    struct GpuMesh {
        GLuint vao = 0, vbo = 0, ibo = 0;
        GLsizei count = 0;
    };
    std::vector<GpuMesh> meshes_;
    std::vector<float> batch_;  // 2D rectangles: 6 vertices of (x, y, r, g, b, a)
    GLuint vbo2d_ = 0;

    GLuint prog3d_ = 0, prog2d_ = 0, vao_ = 0, vbo_ = 0, ibo_ = 0, vao2d_ = 0;
    GLint uWorld_ = -1, uVP_ = -1, uNormal_ = -1, uColor_ = -1, uEye_ = -1;
    GLint uUnlit_ = -1, uAlpha_ = -1;
    GLint uScreen_ = -1;
    Mat4 viewProj_{};
    Float3 eye_{0, 0, 0};
};

}  // namespace render
