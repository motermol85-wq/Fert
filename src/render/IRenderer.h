#pragma once
// Backend-independent renderer interface. Game code talks only to this;
// Direct3D 11 (PC) and Vulkan (Android) implement it.
#include <cstddef>
#include <cstdint>

namespace render {

struct Float3 {
    float x, y, z;
};

// 4x4 matrix, 16 floats, row-major, row-vector convention (v * M).
// Same memory layout as DirectX::XMFLOAT4X4.
struct Mat4 {
    float m[16];
};

enum class Backend : uint8_t { D3D11, Vulkan, GLES3 };
enum class Blend : uint8_t { Alpha, Add, Shadow };

inline const char* BackendName(Backend b) {
    switch (b) {
        case Backend::D3D11: return "Direct3D 11";
        case Backend::Vulkan: return "Vulkan";
        case Backend::GLES3: return "OpenGL ES 3";
    }
    return "?";
}

// Vertex of an indexed triangle mesh. `mat` selects one of three colours given at draw time.
struct MeshVertex {
    float p[3];
    float n[3];
    float mat;
};

// HWND on Windows, ANativeWindow* on Android.
struct NativeWindow {
    void* handle = nullptr;
};

class IRenderer {
public:
    virtual ~IRenderer() = default;

    virtual bool Init(const NativeWindow& window, int width, int height, bool vsync) = 0;
    virtual void Resize(int width, int height) = 0;

    virtual void SetVSync(bool enabled) = 0;
    virtual bool VSync() const = 0;
    virtual bool Ready() const = 0;
    virtual float Aspect() const = 0;

    virtual void BeginFrame(const Mat4& view, const Mat4& proj, const Float3& eye) = 0;
    // Unit box centred at the origin, transformed by `world`. Colour is sRGB, 0..1.
    virtual void DrawBox(const Mat4& world, const Float3& color, bool grid = false) = 0;
    virtual void EndFrame() = 0;

    // Flat 2D rectangle in pixels (origin top-left, size of the render surface), alpha blended.
    // Used for touch controls and the HUD. Backends without 2D support ignore it.
    virtual void DrawRect2D(float x, float y, float w, float h, float r, float g, float b, float a) {
        (void)x; (void)y; (void)w; (void)h; (void)r; (void)g; (void)b; (void)a;
    }
    // Gradient quad: per-corner RGBA in the order top-left, top-right, bottom-right, bottom-left.
    virtual void DrawGradient2D(float x, float y, float w, float h, const float (*c)[4]) {
        (void)x; (void)y; (void)w; (void)h; (void)c;
    }
    // Static indexed meshes (weapons). CreateMesh returns a handle, or -1 when unsupported / failed.
    virtual int CreateMesh(const MeshVertex* vertices, size_t vertexCount, const uint32_t* indices, size_t indexCount) {
        (void)vertices; (void)vertexCount; (void)indices; (void)indexCount;
        return -1;
    }
    // grid: paint panel lines and grit (used for the merged level geometry).
    virtual void DrawMesh(int mesh, const Mat4& world, const Float3 colors[3], bool grid = false) {
        (void)mesh; (void)world; (void)colors; (void)grid;
    }
    // Translucent unlit box (shadows, light shafts, blood). Drawn after the opaque geometry, no depth writes.
    // Shadow: alpha blended, and a pixel is darkened only once per frame (overlapping shadows do not stack).
    virtual void DrawBoxBlend(const Mat4& world, const Float3& color, float alpha, Blend mode) {
        (void)world; (void)color; (void)alpha; (void)mode;
    }
    // Axis-aligned regions (minX, minZ, maxX, maxZ) that are roofed over: the sun does not reach them.
    virtual void SetInteriors(const float (*regions)[4], int count) {
        (void)regions; (void)count;
    }
    // Ray traced sun shadows: up to 12 nearby boxes (minX,minY,minZ,maxX,maxY,maxZ) tested per pixel in the shader.
    virtual void SetOccluders(const float (*boxes)[6], int count) {
        (void)boxes; (void)count;
    }
    virtual void SetBrightness(float b) { (void)b; }
    // Soft round camera-facing sprite (smoke, fire, muzzle flash). kind 0: billowing smoke, 1: hot fire / flash core.
    virtual void DrawSprite(const Float3& center, float size, const float* rgba, float seed, int kind, Blend mode) {
        (void)center; (void)size; (void)rgba; (void)seed; (void)kind; (void)mode;
    }
    // A quad lying on a surface (blood splatter): centre, two half-extent vectors, colour/alpha, seed, kind (4 floor splat, 5 wall splat with drips, 6 pool).
    // Returns false when the renderer cannot draw it, so the caller can fall back to boxes.
    virtual bool DrawSurfaceSprite(const Float3& center, const Float3& u, const Float3& v, const float* rgba, float seed, int kind) {
        (void)center; (void)u; (void)v; (void)rgba; (void)seed; (void)kind;
        return false;
    }
    // Changes the camera in the middle of a frame (e.g. a separate projection for the weapon model).
    virtual void SetCamera(const Mat4& view, const Mat4& proj, const Float3& eye) {
        (void)view; (void)proj; (void)eye;
    }
    virtual void ClearDepth() {}
    virtual int Width() const { return 0; }
    virtual int Height() const { return 0; }
};

}  // namespace render
