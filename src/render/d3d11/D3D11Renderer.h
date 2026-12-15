#pragma once
#include <d3d11.h>
#include <dxgi1_5.h>
#include <DirectXMath.h>
#include <wrl/client.h>

#include "render/IRenderer.h"

namespace render {

using Microsoft::WRL::ComPtr;

// Direct3D 11 backend: flip-model swap chain, depth buffer, one lit box mesh
// drawn with per-object world matrices.
class D3D11Renderer final : public IRenderer {
public:
    bool Init(const NativeWindow& window, int width, int height, bool vsync) override;
    void Resize(int width, int height) override;

    void SetVSync(bool v) override { vsync_ = v; }
    bool VSync() const override { return vsync_; }
    bool Ready() const override { return ready_; }
    float Aspect() const override {
        return height_ > 0 ? static_cast<float>(width_) / static_cast<float>(height_) : 1.0f;
    }

    void BeginFrame(const Mat4& view, const Mat4& proj, const Float3& eye) override;
    void DrawBox(const Mat4& world, const Float3& color, bool grid) override;
    void EndFrame() override;

private:
    bool CreateTargets();
    bool CreatePipeline();

    HWND hwnd_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    bool vsync_ = false;
    bool tearing_ = false;
    bool ready_ = false;
    bool deviceLost_ = false;

    ComPtr<ID3D11Device> dev_;
    ComPtr<ID3D11DeviceContext> ctx_;
    ComPtr<IDXGISwapChain1> sc_;
    ComPtr<ID3D11RenderTargetView> rtv_;
    ComPtr<ID3D11DepthStencilView> dsv_;

    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> ps_;
    ComPtr<ID3D11InputLayout> layout_;
    ComPtr<ID3D11Buffer> vb_;
    ComPtr<ID3D11Buffer> ib_;
    ComPtr<ID3D11Buffer> cb_;
    ComPtr<ID3D11RasterizerState> raster_;
    ComPtr<ID3D11DepthStencilState> depth_;

    DirectX::XMFLOAT4X4 viewProj_{};  // already transposed for HLSL
    DirectX::XMFLOAT3 eye_{};
};

}  // namespace render
