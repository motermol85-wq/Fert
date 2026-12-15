#include "render/d3d11/D3D11Renderer.h"

#include <d3dcompiler.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "core/Log.h"

#define HR_CHECK(expr)                                                                         \
    do {                                                                                       \
        const HRESULT hr_ = (expr);                                                            \
        if (FAILED(hr_)) {                                                                     \
            core::Log("FAILED 0x%08lX at %s:%d: %s", static_cast<unsigned long>(hr_), __FILE__, \
                      __LINE__, #expr);                                                        \
            return false;                                                                      \
        }                                                                                      \
    } while (0)

namespace render {

using namespace DirectX;

namespace {

// Stage-1 shader: hemisphere ambient + one directional light + blinn-phong
// highlight + exponential fog. Output is linear; the back buffer view is sRGB.
const char* kShaderSrc = R"hlsl(
cbuffer PerObject : register(b0)
{
    float4x4 World;
    float4x4 ViewProj;
    float4   Color;     // sRGB albedo
    float4   LightDir;  // direction the light travels
    float4   Eye;       // xyz = camera position, w = 1 for ground grid
};

struct VSIn  { float3 pos : POSITION; float3 nrm : NORMAL; };
struct PSIn  { float4 pos : SV_POSITION; float3 nrm : NORMAL; float3 wpos : TEXCOORD0; };

PSIn VS(VSIn i)
{
    PSIn o;
    float4 w = mul(float4(i.pos, 1.0), World);
    o.wpos = w.xyz;
    o.pos  = mul(w, ViewProj);
    o.nrm  = normalize(mul(float4(i.nrm, 0.0), World).xyz);
    return o;
}

float4 PS(PSIn i) : SV_Target
{
    float3 albedo = pow(saturate(Color.rgb), 2.2);
    if (Eye.w > 0.5)
    {
        float2 g = abs(frac(i.wpos.xz) - 0.5);
        float lineMask = smoothstep(0.485, 0.5, max(g.x, g.y));
        albedo = lerp(albedo, albedo * 0.45, lineMask);
    }

    float3 n = normalize(i.nrm);
    float3 L = normalize(-LightDir.xyz);
    float3 V = normalize(Eye.xyz - i.wpos);
    float3 H = normalize(L + V);

    float ndl  = saturate(dot(n, L));
    float3 hemi = lerp(float3(0.05, 0.045, 0.04), float3(0.10, 0.13, 0.20), n.y * 0.5 + 0.5);
    float spec = pow(saturate(dot(n, H)), 48.0) * 0.20 * ndl;

    float3 c = albedo * (hemi + ndl * float3(1.00, 0.93, 0.80) * 1.6) + spec;

    float dist = length(Eye.xyz - i.wpos);
    float fog  = 1.0 - exp(-dist * 0.012);
    c = lerp(c, float3(0.10, 0.13, 0.18), saturate(fog));

    return float4(c, 1.0);
}
)hlsl";

struct Vertex {
    float px, py, pz;
    float nx, ny, nz;
};

static_assert(sizeof(Mat4) == sizeof(XMFLOAT4X4), "Mat4 must match the XMFLOAT4X4 layout");

XMMATRIX ToXM(const Mat4& m) {
    XMFLOAT4X4 f;
    std::memcpy(&f, m.m, sizeof(f));
    return XMLoadFloat4x4(&f);
}

struct ObjectCB {
    XMFLOAT4X4 world;
    XMFLOAT4X4 viewProj;
    XMFLOAT4 color;
    XMFLOAT4 lightDir;
    XMFLOAT4 eye;
};
static_assert(sizeof(ObjectCB) % 16 == 0, "constant buffer size must be a multiple of 16");

bool CompileShader(const char* entry, const char* target, ComPtr<ID3DBlob>& out) {
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
    flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
    flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif
    ComPtr<ID3DBlob> err;
    const HRESULT hr = D3DCompile(kShaderSrc, std::strlen(kShaderSrc), "builtin.hlsl", nullptr, nullptr, entry,
                                  target, flags, 0, &out, &err);
    if (FAILED(hr)) {
        core::Log("Shader %s failed: %s", entry,
                  err ? static_cast<const char*>(err->GetBufferPointer()) : "(no message)");
        return false;
    }
    return true;
}

// Builds a unit cube (24 vertices, 36 indices). Triangles are wound clockwise
// when seen from outside, which is the Direct3D default front face.
void BuildCube(std::vector<Vertex>& vs, std::vector<uint16_t>& is) {
    static const float kNormals[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static const float kCorners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};

    for (int f = 0; f < 6; ++f) {
        const float* n = kNormals[f];
        float u[3] = {0, 0, 0};
        if (std::fabs(n[1]) > 0.5f) u[0] = 1.0f; else u[1] = 1.0f;
        const float v[3] = {n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0]};

        const uint16_t base = static_cast<uint16_t>(vs.size());
        float p[4][3];
        for (int k = 0; k < 4; ++k) {
            for (int a = 0; a < 3; ++a) p[k][a] = 0.5f * (n[a] + kCorners[k][0] * u[a] + kCorners[k][1] * v[a]);
            vs.push_back({p[k][0], p[k][1], p[k][2], n[0], n[1], n[2]});
        }

        // For a clockwise triangle in a left-handed system the plain
        // cross product (b - a) x (c - a) points along the outward normal.
        const float a[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
        const float b[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
        const float c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        const bool outward = (c[0] * n[0] + c[1] * n[1] + c[2] * n[2]) > 0.0f;

        if (outward) {
            const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
            for (uint16_t i : idx) is.push_back(static_cast<uint16_t>(base + i));
        } else {
            const uint16_t idx[6] = {0, 2, 1, 0, 3, 2};
            for (uint16_t i : idx) is.push_back(static_cast<uint16_t>(base + i));
        }
    }
}

}  // namespace

bool D3D11Renderer::Init(const NativeWindow& window, int width, int height, bool vsync) {
    hwnd_ = static_cast<HWND>(window.handle);
    width_ = width;
    height_ = height;
    vsync_ = vsync;

    UINT flags = 0;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL got{};

    auto create = [&](UINT f, const D3D_FEATURE_LEVEL* lv, UINT n) {
        return D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, f, lv, n, D3D11_SDK_VERSION, &dev_,
                                 &got, &ctx_);
    };

    HRESULT hr = create(flags, levels, 2);
    if (hr == E_INVALIDARG) hr = create(flags, levels + 1, 1);  // runtime without 11.1
    if (FAILED(hr) && (flags & D3D11_CREATE_DEVICE_DEBUG)) {    // debug layer not installed
        flags &= ~static_cast<UINT>(D3D11_CREATE_DEVICE_DEBUG);
        hr = create(flags, levels, 2);
        if (hr == E_INVALIDARG) hr = create(flags, levels + 1, 1);
    }
    HR_CHECK(hr);
    core::Log("D3D11 device created, feature level 0x%04X", static_cast<unsigned>(got));

    ComPtr<IDXGIDevice> dxgiDevice;
    HR_CHECK(dev_.As(&dxgiDevice));
    ComPtr<IDXGIAdapter> adapter;
    HR_CHECK(dxgiDevice->GetAdapter(&adapter));
    ComPtr<IDXGIFactory2> factory;
    HR_CHECK(adapter->GetParent(IID_PPV_ARGS(&factory)));

    ComPtr<IDXGIFactory5> factory5;
    BOOL tearing = FALSE;
    if (SUCCEEDED(factory.As(&factory5))) {
        if (FAILED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing)))) {
            tearing = FALSE;
        }
    }
    tearing_ = (tearing == TRUE);
    core::Log("Tearing (uncapped present) supported: %d", tearing_ ? 1 : 0);

    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = static_cast<UINT>(width_);
    sd.Height = static_cast<UINT>(height_);
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.Flags = tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    HR_CHECK(factory->CreateSwapChainForHwnd(dev_.Get(), hwnd_, &sd, nullptr, nullptr, &sc_));
    factory->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);

    if (!CreateTargets()) return false;
    if (!CreatePipeline()) return false;

    ready_ = true;
    return true;
}

bool D3D11Renderer::CreateTargets() {
    ComPtr<ID3D11Texture2D> backBuffer;
    HR_CHECK(sc_->GetBuffer(0, IID_PPV_ARGS(&backBuffer)));

    D3D11_RENDER_TARGET_VIEW_DESC rd{};
    rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;  // sRGB view on a UNORM flip-model buffer
    rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    HR_CHECK(dev_->CreateRenderTargetView(backBuffer.Get(), &rd, &rtv_));

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(width_);
    td.Height = static_cast<UINT>(height_);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_D32_FLOAT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> depthTex;
    HR_CHECK(dev_->CreateTexture2D(&td, nullptr, &depthTex));
    HR_CHECK(dev_->CreateDepthStencilView(depthTex.Get(), nullptr, &dsv_));
    return true;
}

bool D3D11Renderer::CreatePipeline() {
    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    if (!CompileShader("VS", "vs_5_0", vsBlob)) return false;
    if (!CompileShader("PS", "ps_5_0", psBlob)) return false;
    HR_CHECK(dev_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_));
    HR_CHECK(dev_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_));

    const D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    HR_CHECK(dev_->CreateInputLayout(il, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout_));

    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
    BuildCube(vertices, indices);

    D3D11_BUFFER_DESC bd{};
    D3D11_SUBRESOURCE_DATA sd{};

    bd.ByteWidth = static_cast<UINT>(vertices.size() * sizeof(Vertex));
    bd.Usage = D3D11_USAGE_IMMUTABLE;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    sd.pSysMem = vertices.data();
    HR_CHECK(dev_->CreateBuffer(&bd, &sd, &vb_));

    bd = {};
    bd.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint16_t));
    bd.Usage = D3D11_USAGE_IMMUTABLE;
    bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    sd.pSysMem = indices.data();
    HR_CHECK(dev_->CreateBuffer(&bd, &sd, &ib_));

    bd = {};
    bd.ByteWidth = sizeof(ObjectCB);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    HR_CHECK(dev_->CreateBuffer(&bd, nullptr, &cb_));

    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_BACK;
    rs.FrontCounterClockwise = FALSE;
    rs.DepthClipEnable = TRUE;
    HR_CHECK(dev_->CreateRasterizerState(&rs, &raster_));

    D3D11_DEPTH_STENCIL_DESC ds{};
    ds.DepthEnable = TRUE;
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    ds.DepthFunc = D3D11_COMPARISON_LESS;
    HR_CHECK(dev_->CreateDepthStencilState(&ds, &depth_));
    return true;
}

void D3D11Renderer::Resize(int width, int height) {
    if (!sc_ || width <= 0 || height <= 0) return;
    width_ = width;
    height_ = height;

    ctx_->OMSetRenderTargets(0, nullptr, nullptr);
    rtv_.Reset();
    dsv_.Reset();
    ctx_->Flush();

    const HRESULT hr = sc_->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height),
                                          DXGI_FORMAT_UNKNOWN,
                                          tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0);
    if (FAILED(hr)) {
        core::Log("ResizeBuffers failed: 0x%08lX", static_cast<unsigned long>(hr));
        return;
    }
    CreateTargets();
}

void D3D11Renderer::BeginFrame(const Mat4& view, const Mat4& proj, const Float3& eye) {
    if (!rtv_ || !dsv_) return;

    XMStoreFloat4x4(&viewProj_, XMMatrixTranspose(ToXM(view) * ToXM(proj)));
    eye_ = XMFLOAT3(eye.x, eye.y, eye.z);

    const float clear[4] = {0.10f, 0.13f, 0.18f, 1.0f};  // linear; matches fog colour
    ctx_->OMSetRenderTargets(1, rtv_.GetAddressOf(), dsv_.Get());
    ctx_->ClearRenderTargetView(rtv_.Get(), clear);
    ctx_->ClearDepthStencilView(dsv_.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    const D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_), 0.0f, 1.0f};
    ctx_->RSSetViewports(1, &vp);
    ctx_->RSSetState(raster_.Get());
    ctx_->OMSetDepthStencilState(depth_.Get(), 0);

    ctx_->IASetInputLayout(layout_.Get());
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const UINT stride = sizeof(Vertex);
    const UINT offset = 0;
    ctx_->IASetVertexBuffers(0, 1, vb_.GetAddressOf(), &stride, &offset);
    ctx_->IASetIndexBuffer(ib_.Get(), DXGI_FORMAT_R16_UINT, 0);

    ctx_->VSSetShader(vs_.Get(), nullptr, 0);
    ctx_->PSSetShader(ps_.Get(), nullptr, 0);
    ctx_->VSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    ctx_->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
}

void D3D11Renderer::DrawBox(const Mat4& world, const Float3& color, bool grid) {
    if (!rtv_) return;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;

    ObjectCB cb{};
    XMStoreFloat4x4(&cb.world, XMMatrixTranspose(ToXM(world)));
    cb.viewProj = viewProj_;
    cb.color = XMFLOAT4(color.x, color.y, color.z, 1.0f);
    cb.lightDir = XMFLOAT4(-0.45f, -0.85f, 0.35f, 0.0f);
    cb.eye = XMFLOAT4(eye_.x, eye_.y, eye_.z, grid ? 1.0f : 0.0f);
    std::memcpy(mapped.pData, &cb, sizeof(cb));
    ctx_->Unmap(cb_.Get(), 0);

    ctx_->DrawIndexed(36, 0, 0);
}

void D3D11Renderer::EndFrame() {
    if (!sc_ || deviceLost_) return;

    const UINT syncInterval = vsync_ ? 1 : 0;
    const UINT flags = (!vsync_ && tearing_) ? DXGI_PRESENT_ALLOW_TEARING : 0;
    const HRESULT hr = sc_->Present(syncInterval, flags);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        deviceLost_ = true;
        core::Log("Device lost, reason 0x%08lX", static_cast<unsigned long>(dev_->GetDeviceRemovedReason()));
    }
}

}  // namespace render
