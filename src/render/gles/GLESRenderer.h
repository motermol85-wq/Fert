#pragma once
// OpenGL ES 3.0 backend for Android (EGL window surface). Implements the same IRenderer as the D3D11 backend.
#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <cstdint>
#include <string>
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
    void DrawShape(BoxShape shape, const Mat4& world, const Float3& color) override;
    void EndFrame() override;
    void DrawRect2D(float x, float y, float w, float h, float r, float g, float b, float a) override;
    void DrawGradient2D(float x, float y, float w, float h, const float (*c)[4]) override;
    int CreateMesh(const MeshVertex* vertices, size_t vertexCount, const uint32_t* indices, size_t indexCount) override;
    void DrawMesh(int mesh, const Mat4& world, const Float3 colors[3], bool grid = false) override;
    void DrawMeshGlass(int mesh, const Mat4& world, const Float3 colors[3]) override;
    void DrawBoxBlend(const Mat4& world, const Float3& color, float alpha, Blend mode) override;
    void DrawSprite(const Float3& center, float size, const float* rgba, float seed, int kind, Blend mode) override;
    bool DrawSurfaceSprite(const Float3& center, const Float3& u, const Float3& v, const float* rgba, float seed, int kind) override;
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
    bool BeginScreen(int width, int height, const Mat4& view, const Mat4& proj, const Float3& eye) override;
    void EndScreen() override;
    bool DrawScreen(const Float3& center, const Float3& right, const Float3& up, float time) override;
    // size of whatever is being drawn into right now (a monitor picture, the offscreen scene, or the screen)
    int Width() const override { return monitorActive_ ? monitorW_ : sceneActive_ ? sceneW_ : width_; }
    int Height() const override { return monitorActive_ ? monitorH_ : sceneActive_ ? sceneH_ : height_; }

private:
    // The world shader, compiled once per material (with and without the baked lightmap) from the same
    // source: a phone GPU runs a small program far faster than one that branches over every material.
    struct World {
        GLuint id = 0;
        bool failed = false;
        GLint world = -1, vp = -1, normal = -1, colors = -1, eye = -1, alpha = -1, unlit = -1, lit = -1, surf = -1, baked = -1,
              probe = -1, lmInv = -1, flashPos = -1, flashCol = -1, flashR = -1, flutter = -1, exposure = -1, boxN = -1, bMin = -1,
              bMax = -1, gMin = -1, gMax = -1;
        // what this program was last told
        uint32_t rev = 0;
        int surfSent = -1, litSent = -1, unlitSent = -1;
        float probeSent[2] = {-1.0f, -1.0f};
        float flutterSent[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
    };
    // blood, smoke and fire sprites, likewise one program per kind
    struct Fx {
        GLuint id = 0;
        bool failed = false;
        GLint vp = -1, c = -1, r = -1, u = -1, s = -1, col = -1, seed = -1, kind = -1;
        uint32_t rev = 0;
    };

    void Shutdown();
    bool BuildResources();
    GLuint Compile(GLenum type, const char* src);
    GLuint Link(const char* vs, const char* fs);
    bool BuildWorld(World& p, int surf, int lit, bool flat, bool instanced = false);
    void BuildShapes();
    World* BoxProgram(int surf);
    void FlushBoxes();
    World& WorldFor(int surf, bool lit);
    World& Flat();
    void Use(World& p);
    void Material(World& p, int surf, bool lit, bool unlit);
    bool BuildFx(Fx& f, int kind);
    Fx& FxFor(int kind);
    void UseFx(Fx& f);
    void EnterSprites();
    void Enter3d();
    void EnterBlend(Blend mode);
    void FlushRects();
    void DrawIndexed(const World& p, const Mat4& world, const Float3 colors[3]);
    bool EnsureScene(int w, int h);
    void DropScene();
    bool EnsureMonitor(int w, int h);

    // offscreen scene for the body camera processing
    PostFx postFx_{};
    GLuint progPost_ = 0, progSky_ = 0, fbo_ = 0, sceneTex_ = 0, sceneDepth_ = 0, lmTex_ = 0;
    int sceneW_ = 0, sceneH_ = 0, lmW_ = 0, lmH_ = 0;
    bool sceneActive_ = false, postBroken_ = false, baked_ = true;
    static constexpr int kPostUniforms = 14;
    GLint post_[kPostUniforms] = {};
    GLint skyF_ = -1, skyR_ = -1, skyU_ = -1, skyTan_ = -1, skyTime_ = -1, skyExp_ = -1, skyDepth_ = -1;
    // the picture on the guard's monitor
    GLuint progMonitor_ = 0, monitorFbo_ = 0, monitorTex_ = 0, monitorDepth_ = 0;
    GLint monVp_ = -1, monC_ = -1, monR_ = -1, monU_ = -1, monTex_ = -1, monTime_ = -1;
    int monitorW_ = 0, monitorH_ = 0;
    bool monitorActive_ = false, monitorDrawn_ = false, monitorBroken_ = false;
    float flutter_[4] = {0, 0, 1, 1};
    int surf_ = 0;
    bool lit_ = false;
    float probe_[2] = {1.0f, 1.0f};
    int drawnSurf_ = 0;  // material of the last solid draw: blended shapes keep it
    bool drawnLit_ = false;
    uint32_t rev_ = 1;  // goes up whenever the camera or the lights change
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
    float grpMin_[4 * 3] = {}, grpMax_[4 * 3] = {};  // around each three of them
    int occN_ = 0;
    float exposure_ = 1.0f;
    static constexpr int kFxKinds = 9;
    Fx fx_[kFxKinds], fxAll_;
    Fx* curFx_ = nullptr;
    GLuint vaoFx_ = 0;
    Float3 camRight_{1, 0, 0}, camUp_{0, 1, 0};
    int fxBlend_ = -1;

    // A large mesh is cut into ground cells, so that the parts outside the view are never submitted.
    struct Chunk {
        GLsizei first = 0, count = 0;  // range in the index buffer
        float mid[3]{}, half[3]{};     // bounds
    };
    struct GpuMesh {
        std::vector<Chunk> chunks;
        GLuint vao = 0, vbo = 0, ibo = 0;
        GLsizei count = 0;
    };
    std::vector<GpuMesh> meshes_;
    void DrawChunks(const GpuMesh& m, const Mat4& world);
    std::vector<float> batch_;  // 2D rectangles: 6 vertices of (x, y, r, g, b, a)
    GLuint vbo2d_ = 0;

    static constexpr int kSurfaceCount = 15;
    World world_[kSurfaceCount][2], flat_, generic_;  // generic_: every material in one, if a variant will not compile

    // Boxes are not drawn one by one: they are gathered and drawn as instances, a few calls for all figures.
    static constexpr int kShapes = static_cast<int>(BoxShape::Count);
    static constexpr int kInstanceFloats = 26;  // axes and origin 12, normal matrix 9, colour 3, probe 2
    struct Shape {
        GLuint vao = 0, vbo = 0, ibo = 0;
        GLsizei count = 0;
    };
    Shape shapes_[kShapes];
    GLuint vboInst_ = 0;
    World boxes_[kSurfaceCount];
    std::vector<float> boxBatch_[kSurfaceCount][kShapes];
    int boxPending_ = 0;
    World* cur_ = nullptr;
    GLuint prog2d_ = 0, vao_ = 0, vbo_ = 0, ibo_ = 0, vao2d_ = 0;
    GLint uScreen_ = -1;
    Mat4 viewProj_{};
    Float3 eye_{0, 0, 0};
};

}  // namespace render
