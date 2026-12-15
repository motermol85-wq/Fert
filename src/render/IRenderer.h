#pragma once
// Backend-independent renderer interface. Game code talks only to this;
// Direct3D 11 (PC) and Vulkan (Android) implement it.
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

inline const char* BackendName(Backend b) {
    switch (b) {
        case Backend::D3D11: return "Direct3D 11";
        case Backend::Vulkan: return "Vulkan";
        case Backend::GLES3: return "OpenGL ES 3";
    }
    return "?";
}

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
    virtual int Width() const { return 0; }
    virtual int Height() const { return 0; }
};

}  // namespace render
