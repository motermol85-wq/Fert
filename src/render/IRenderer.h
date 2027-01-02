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

// Procedural look of a surface (the shader draws joints, bricks, ribs, grain...).
enum Surface : int {
    kSurfPlain = 0, kSurfConcrete = 1, kSurfBrick = 2, kSurfRibbed = 3, kSurfWood = 4, kSurfGround = 5,
    kSurfPaint = 6, kSurfCloth = 7, kSurfGlass = 8, kSurfGlow = 9, kSurfWeapon = 10, kSurfFacade = 11, kSurfPaper = 12,
    kSurfCar = 13,
    kSurfGore = 14  // open wounds: MeshVertex::mat is a GoreMat, colours 0 / 1 are skin and head cover
};

// Full screen "body camera" processing of the 3D picture (the HUD is drawn on top, untouched).
struct PostFx {
    bool enabled = false;
    float sceneScale = 1.0f;  // 3D resolution relative to the surface
    float time = 0.0f;
    float distortion = 0.0f;  // wide-angle barrel distortion
    float chroma = 0.0f;      // colour fringing toward the edges
    float grain = 0.0f;       // sensor noise
    float vignette = 0.0f;
    float scan = 0.0f;        // scan lines
    float bloom = 0.0f;
    float hurt = 0.0f;        // signal tearing after a hit
    float skew = 0.0f;        // rolling shutter lean while turning
    float motionX = 0.0f, motionY = 0.0f;  // motion blur, in screen widths / heights
};

// HWND on Windows, ANativeWindow* on Android.
struct NativeWindow {
    void* handle = nullptr;
};

enum class BoxShape : uint8_t { Cube, Soft, Taper, Chest, Round, Count };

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
    // A unit box with its edges taken off, for figures: softened, narrowing toward +z (limbs, z from -0.5 to 0.5),
    // narrowing toward -y (chests) or nearly round. Renderers without them draw the plain box.
    virtual void DrawShape(BoxShape shape, const Mat4& world, const Float3& color) {
        (void)shape;
        DrawBox(world, color);
    }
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
    // A lit mesh of window panes: see-through, with reflections added on top. No depth writes.
    virtual void DrawMeshGlass(int mesh, const Mat4& world, const Float3 colors[3]) {
        (void)mesh; (void)world; (void)colors;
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
    // Post processing for the frame that is about to begin. False: not supported (draw overlays by hand).
    virtual bool SetPostFx(const PostFx& fx) { (void)fx; return false; }
    // Applies the post processing; everything drawn afterwards goes straight to the screen.
    virtual void EndScene() {}
    // A full procedural sky (gradient, sun, clouds) behind everything already drawn. False: not supported.
    virtual bool DrawSkyDome(const Float3& forward, const Float3& right, const Float3& up, float tanX, float tanY, float time) {
        (void)forward; (void)right; (void)up; (void)tanX; (void)tanY; (void)time;
        return false;
    }
    virtual bool HasSkyDome() const { return false; }
    // Baked lighting of the static level: RGBA8, R = sun visibility, G = ambient occlusion, B = lamp light.
    // Meshes drawn with `lit` carry their texel position in MeshVertex::mat as u + 2048 * v.
    virtual bool SetLightmap(const uint8_t* rgba, int width, int height) {
        (void)rgba; (void)width; (void)height;
        return false;
    }
    virtual void SetBakedShadows(bool enabled) { (void)enabled; }
    virtual void SetSurface(int surface, bool lit = false) { (void)surface; (void)lit; }
    // Light reaching a moving object: sun visibility 0..1 and ambient factor.
    virtual void SetProbe(float sun, float ambient) { (void)sun; (void)ambient; }
    // Wind in a hanging sheet (mesh space: top edge at y = 0, facing +z). amplitude 0 = rigid again.
    virtual void SetFlutter(float amplitude, float time, float height, float halfWidth) {
        (void)amplitude; (void)time; (void)height; (void)halfWidth;
    }
    // A short lived point light (muzzle flash, explosion). radius 0 switches it off.
    virtual void SetFlashLight(const Float3& pos, const Float3& color, float radius) { (void)pos; (void)color; (void)radius; }
    // A second, small view of the scene kept in a texture (a monitor showing a security camera). Called before
    // BeginFrame: everything drawn until EndScreen goes into the texture. False: not supported.
    virtual bool BeginScreen(int width, int height, const Mat4& view, const Mat4& proj, const Float3& eye) {
        (void)width; (void)height; (void)view; (void)proj; (void)eye;
        return false;
    }
    virtual void EndScreen() {}
    // Shows that texture on a quad in the world: centre and half-extent vectors to the viewer's right and up.
    // False when there is no picture yet.
    virtual bool DrawScreen(const Float3& center, const Float3& right, const Float3& up, float time) {
        (void)center; (void)right; (void)up; (void)time;
        return false;
    }
    virtual int Width() const { return 0; }
    virtual int Height() const { return 0; }
};

}  // namespace render
