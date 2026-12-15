// Windows client entry point. Win32 window, fixed-timestep simulation,
// Raw Input mouse look, free-fly camera and a test scene drawn through the
// backend-independent IRenderer (Direct3D 11 here, Vulkan on Android later).

#include <windows.h>

#include <DirectXMath.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "content/Content.h"
#include "core/Config.h"
#include "core/Log.h"
#include "game/Camera.h"
#include "input/Input.h"
#include "render/IRenderer.h"
#include "render/Quality.h"
#include "render/RendererFactory.h"

using namespace DirectX;

namespace {

constexpr double kTickRate = 64.0;
constexpr double kTickDt = 1.0 / kTickRate;

struct App {
    HWND hwnd = nullptr;
    core::Config cfg;
    input::Input input;
    std::unique_ptr<render::IRenderer> renderer;
    bool active = true;
    bool minimized = false;
    bool borderless = false;
    WINDOWPLACEMENT windowedPlacement{};
} g;

std::string ExeDir() {
    char path[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, path, MAX_PATH);
    std::string s(path, n);
    const size_t k = s.find_last_of("\\/");
    return k == std::string::npos ? std::string() : s.substr(0, k + 1);
}

render::Mat4 ToMat4(FXMMATRIX m) {
    XMFLOAT4X4 f;
    XMStoreFloat4x4(&f, m);
    render::Mat4 out;
    static_assert(sizeof(out) == sizeof(f), "Mat4 must match the XMFLOAT4X4 layout");
    std::memcpy(out.m, &f, sizeof(f));
    return out;
}

void ToggleBorderless() {
    const LONG_PTR style = GetWindowLongPtrA(g.hwnd, GWL_STYLE);
    if (!g.borderless) {
        g.windowedPlacement.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(g.hwnd, &g.windowedPlacement);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoA(MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongPtrA(g.hwnd, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW));
        SetWindowPos(g.hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        SetWindowLongPtrA(g.hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(g.hwnd, &g.windowedPlacement);
        SetWindowPos(g.hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    g.borderless = !g.borderless;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            g.input.SetCaptured(false);
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            g.minimized = (wp == SIZE_MINIMIZED);
            if (!g.minimized && g.renderer && g.renderer->Ready()) {
                g.renderer->Resize(LOWORD(lp), HIWORD(lp));
                g.input.ApplyClip();
            }
            return 0;
        case WM_MOVE:
            g.input.ApplyClip();
            return 0;
        case WM_ACTIVATE:
            g.active = (LOWORD(wp) != WA_INACTIVE);
            if (!g.active) {
                g.input.SetCaptured(false);
                g.input.ClearKeys();
            }
            break;
        case WM_KILLFOCUS:
            g.input.ClearKeys();
            break;
        case WM_KEYDOWN:
            g.input.OnKey(wp, true);
            return 0;
        case WM_KEYUP:
            g.input.OnKey(wp, false);
            return 0;
        case WM_SYSKEYDOWN:
            g.input.OnKey(wp, true);
            break;  // let Alt+F4 through
        case WM_SYSKEYUP:
            g.input.OnKey(wp, false);
            break;
        case WM_LBUTTONDOWN:
            if (g.active && !g.input.Captured()) g.input.SetCaptured(true);
            return 0;
        case WM_INPUT:
            g.input.OnRawInput(lp);
            break;  // DefWindowProc must clean up raw input
        case WM_ERASEBKGND:
            return 1;
        default:
            break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

// Test scene: ground with a 1 m grid, spinning cube, ring of crates, walls, steps.
void DrawScene(render::IRenderer& r, float spin) {
    auto box = [&](float x, float y, float z, float sx, float sy, float sz, float rotY, render::Float3 c,
                   bool grid = false) {
        r.DrawBox(ToMat4(XMMatrixScaling(sx, sy, sz) * XMMatrixRotationY(rotY) * XMMatrixTranslation(x, y, z)), c,
                  grid);
    };

    box(0.0f, -0.25f, 0.0f, 120.0f, 0.5f, 120.0f, 0.0f, {0.50f, 0.52f, 0.54f}, true);

    box(0.0f, 1.6f, 0.0f, 1.4f, 1.4f, 1.4f, spin, {0.90f, 0.42f, 0.22f});

    for (int i = 0; i < 12; ++i) {
        const float a = static_cast<float>(i) * XM_2PI / 12.0f;
        const float size = 1.0f + 0.5f * static_cast<float>(i % 3);
        const render::Float3 col =
            (i % 2 == 0) ? render::Float3{0.55f, 0.45f, 0.30f} : render::Float3{0.35f, 0.42f, 0.30f};
        box(std::cos(a) * 14.0f, size * 0.5f, std::sin(a) * 14.0f, size, size, size, a * 2.0f, col);
    }

    const render::Float3 wall{0.62f, 0.60f, 0.56f};
    box(0.0f, 2.0f, 30.0f, 60.0f, 4.0f, 1.0f, 0.0f, wall);
    box(0.0f, 2.0f, -30.0f, 60.0f, 4.0f, 1.0f, 0.0f, wall);
    box(30.0f, 2.0f, 0.0f, 1.0f, 4.0f, 60.0f, 0.0f, wall);
    box(-30.0f, 2.0f, 0.0f, 1.0f, 4.0f, 60.0f, 0.0f, wall);

    for (int i = 0; i < 5; ++i) {
        const float h = 0.25f * static_cast<float>(i + 1);
        box(-8.0f + static_cast<float>(i) * 1.2f, h * 0.5f, 22.0f, 1.2f, h, 4.0f, 0.0f, {0.70f, 0.70f, 0.72f});
    }
}

// Logs the catalogue sizes and checks that the configured mode and map exist
// and fit together. Falls back to the first valid combination.
void ApplyContentSelection(core::Config& cfg) {
    const content::SkinDatabase& skins = content::SkinDatabase::Instance();
    core::Log("Content: %zu weapons, %zu modes, %zu maps, %zu skins (%zu weapon/skin items)",
              content::Weapons().size(), content::Modes().size(), content::Maps().size(), skins.All().size(),
              skins.ItemCount());

    const int modeIndex = content::ModeIndexOf(cfg.mode);
    const content::MapDef* map = content::FindMap(cfg.map);
    if (modeIndex < 0 || !map || !content::MapSupportsMode(*map, static_cast<unsigned>(modeIndex))) {
        core::Log("Config: mode '%s' on map '%s' is not available, falling back to defuse / harbor_yard",
                  cfg.mode.c_str(), cfg.map.c_str());
        cfg.mode = "defuse";
        cfg.map = "harbor_yard";
    }
    core::Log("Selected mode '%s' on map '%s'", cfg.mode.c_str(), cfg.map.c_str());
}

render::QualityTier PickQualityTier(const core::Config& cfg) {
    render::QualityTier tier = render::QualityTier::High;  // desktop default; GPU detection comes later
    if (cfg.quality != "auto" && !render::ParseTier(cfg.quality, tier)) {
        core::Log("Config: unknown quality '%s', using 'high'", cfg.quality.c_str());
    }
    return tier;
}

}  // namespace

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int) {
    g.cfg.Load(ExeDir() + "config.json");
    ApplyContentSelection(g.cfg);

    const render::QualityTier tier = PickQualityTier(g.cfg);
    const render::QualitySettings quality = render::GetQualitySettings(tier);
    core::Log("Quality tier: %s (render scale %.2f, target %d fps)", render::TierName(tier), quality.renderScale,
              quality.targetFps);
    int fpsLimit = g.cfg.fpsLimit;
    if (fpsLimit == 0) fpsLimit = quality.targetFps;  // mobile tiers cap the frame rate by default

    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.lpszClassName = "TacticalFPSWindow";
    if (!RegisterClassExA(&wc)) return 1;

    RECT rc{0, 0, g.cfg.width, g.cfg.height};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    const int winW = rc.right - rc.left;
    const int winH = rc.bottom - rc.top;
    const int posX = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    const int posY = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

    g.hwnd = CreateWindowExA(0, wc.lpszClassName, "Tactical FPS", WS_OVERLAPPEDWINDOW, posX < 0 ? 0 : posX,
                             posY < 0 ? 0 : posY, winW, winH, nullptr, nullptr, hInstance, nullptr);
    if (!g.hwnd) return 1;

    const render::Backend backend = render::DefaultBackend();
    g.renderer = render::CreateRenderer(backend);
    RECT client{};
    GetClientRect(g.hwnd, &client);
    render::NativeWindow native;
    native.handle = g.hwnd;
    if (!g.renderer ||
        !g.renderer->Init(native, client.right - client.left, client.bottom - client.top, g.cfg.vsync)) {
        MessageBoxA(g.hwnd, "Failed to initialise the renderer. See game.log for details.", "Tactical FPS",
                    MB_OK | MB_ICONERROR);
        return 1;
    }
    core::Log("Renderer backend: %s", render::BackendName(backend));
    if (!g.input.Init(g.hwnd)) core::Log("Raw Input registration failed");

    ShowWindow(g.hwnd, SW_SHOW);
    if (g.cfg.borderless) ToggleBorderless();
    SetForegroundWindow(g.hwnd);

    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    auto now = [&]() {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return static_cast<double>(t.QuadPart) / static_cast<double>(freq.QuadPart);
    };

    // Simulation state. The simulation runs at a fixed 64 Hz; rendering
    // interpolates between the last two ticks.
    game::Camera cam;
    XMFLOAT3 pos{0.0f, 1.7f, -8.0f};
    XMFLOAT3 prevPos = pos;
    float spin = 0.0f;
    float prevSpin = 0.0f;

    double last = now();
    double accumulator = 0.0;
    double titleTimer = 0.0;
    int titleFrames = 0;
    bool running = true;

    while (running) {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!running) break;

        if (g.minimized) {
            Sleep(50);
            last = now();
            continue;
        }

        const double frameStart = now();
        double dt = frameStart - last;
        last = frameStart;
        if (dt > 0.25) dt = 0.25;  // avoid the spiral of death after a stall
        accumulator += dt;

        if (g.input.Pressed(VK_F11)) ToggleBorderless();
        if (g.input.Pressed(VK_ESCAPE)) g.input.SetCaptured(!g.input.Captured());
        if (g.input.Pressed('V')) g.renderer->SetVSync(!g.renderer->VSync());

        if (g.input.Captured()) {
            float mx = 0.0f;
            float my = 0.0f;
            g.input.ConsumeMouse(mx, my);
            cam.Look(mx, my, g.cfg.sensitivity);
        }

        while (accumulator >= kTickDt) {
            prevPos = pos;
            prevSpin = spin;

            if (g.input.Captured()) {
                const float fx = std::sin(cam.yaw);
                const float fz = std::cos(cam.yaw);
                float wx = 0.0f;
                float wz = 0.0f;
                float wy = 0.0f;
                if (g.input.Down('W')) { wx += fx; wz += fz; }
                if (g.input.Down('S')) { wx -= fx; wz -= fz; }
                if (g.input.Down('D')) { wx += fz; wz -= fx; }
                if (g.input.Down('A')) { wx -= fz; wz += fx; }
                if (g.input.Down(VK_SPACE)) wy += 1.0f;
                if (g.input.Down(VK_CONTROL)) wy -= 1.0f;

                const float len = std::sqrt(wx * wx + wz * wz);
                if (len > 0.0f) { wx /= len; wz /= len; }
                const float speed = g.input.Down(VK_SHIFT) ? 2.5f : 6.0f;  // Shift = walk
                pos.x += wx * speed * static_cast<float>(kTickDt);
                pos.z += wz * speed * static_cast<float>(kTickDt);
                pos.y += wy * speed * static_cast<float>(kTickDt);
                if (pos.y < 0.5f) pos.y = 0.5f;
            }

            spin += 0.8f * static_cast<float>(kTickDt);
            accumulator -= kTickDt;
        }

        const float alpha = static_cast<float>(accumulator / kTickDt);
        const XMFLOAT3 eye{prevPos.x + (pos.x - prevPos.x) * alpha, prevPos.y + (pos.y - prevPos.y) * alpha,
                           prevPos.z + (pos.z - prevPos.z) * alpha};
        const float spinNow = prevSpin + (spin - prevSpin) * alpha;

        g.renderer->BeginFrame(ToMat4(cam.View(XMLoadFloat3(&eye))),
                               ToMat4(game::Camera::Projection(g.cfg.fov, g.renderer->Aspect())),
                               render::Float3{eye.x, eye.y, eye.z});
        DrawScene(*g.renderer, spinNow);
        g.renderer->EndFrame();

        // FPS limiter (config "fpsLimit" or the tier's target; 0 = off)
        if (fpsLimit > 0) {
            const double target = frameStart + 1.0 / static_cast<double>(fpsLimit);
            while (now() < target) YieldProcessor();
        }

        // Window title as a temporary FPS overlay (replaced by an in-game HUD later)
        ++titleFrames;
        titleTimer += dt;
        if (titleTimer >= 0.5) {
            char title[200];
            const double fps = titleFrames / titleTimer;
            std::snprintf(title, sizeof(title),
                          "Tactical FPS | %.0f FPS | %.2f ms | tick %.0f Hz | %s | VSync %s | %s", fps, 1000.0 / fps,
                          kTickRate, render::TierName(tier), g.renderer->VSync() ? "on" : "off",
                          g.input.Captured() ? "Esc: release mouse" : "click: capture mouse");
            SetWindowTextA(g.hwnd, title);
            titleTimer = 0.0;
            titleFrames = 0;
        }
    }

    g.renderer.reset();
    return 0;
}
