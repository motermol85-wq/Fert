// Android entry point (NativeActivity + android_native_app_glue).
// Touch controls: left half = move stick, right half = look, buttons on the right = jump / fire.
#include <android/input.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <android/window.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <time.h>

#include <algorithm>
#include <cmath>
#include <memory>

#include "content/Content.h"
#include "core/Log.h"
#include "game/Math.h"
#include "game/Player.h"
#include "game/Scene.h"
#include "render/Quality.h"
#include "render/RendererFactory.h"

namespace {

double NowSeconds() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

enum class Role { None, Stick, Look, Jump, Fire };

struct Pointer {
    int id = -1;
    Role role = Role::None;
    float x = 0, y = 0;    // current, screen pixels
    float ox = 0, oy = 0;  // where it went down (stick origin)
    float lx = 0, ly = 0;  // previous (look delta)
};

struct App {
    android_app* app = nullptr;
    std::unique_ptr<render::IRenderer> renderer;
    render::QualityTier tier = render::QualityTier::MobileMid;
    render::QualitySettings quality{};
    bool hasWindow = false;
    bool focused = false;

    float screenW = 1, screenH = 1;  // physical screen in pixels (touch coordinate space)
    game::Player player;
    Pointer pointers[8];
    float lookDx = 0, lookDy = 0;  // accumulated this frame
    bool jumpHeld = false, fireHeld = false;

    double last = 0, accum = 0, spin = 0;
    double fpsTimer = 0;
    int fpsFrames = 0;
    float fps = 0;
};

constexpr double kTick = 1.0 / 64.0;

// ---- UI layout (all in screen pixels; unit = screen height) ----
void ButtonCenters(const App& a, float& jx, float& jy, float& fx, float& fy) {
    const float u = a.screenH;
    jx = a.screenW - 0.13f * u;
    jy = a.screenH - 0.50f * u;
    fx = a.screenW - 0.33f * u;
    fy = a.screenH - 0.20f * u;
}

bool InCircle(float x, float y, float cx, float cy, float r) {
    const float dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy <= r * r;
}

void HideSystemUi(android_app* app) {
    ANativeActivity_setWindowFlags(app->activity, AWINDOW_FLAG_KEEP_SCREEN_ON | AWINDOW_FLAG_FULLSCREEN, 0);

    JavaVM* vm = app->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
        attached = true;
    }
    if (env) {
        jobject activity = app->activity->clazz;
        jclass actCls = env->GetObjectClass(activity);
        jmethodID getWindow = env->GetMethodID(actCls, "getWindow", "()Landroid/view/Window;");
        jobject window = getWindow ? env->CallObjectMethod(activity, getWindow) : nullptr;
        if (window) {
            jclass winCls = env->GetObjectClass(window);
            jmethodID getDecor = env->GetMethodID(winCls, "getDecorView", "()Landroid/view/View;");
            jobject decor = getDecor ? env->CallObjectMethod(window, getDecor) : nullptr;
            if (decor) {
                jclass viewCls = env->GetObjectClass(decor);
                jmethodID setVis = env->GetMethodID(viewCls, "setSystemUiVisibility", "(I)V");
                // IMMERSIVE_STICKY | FULLSCREEN | HIDE_NAVIGATION | LAYOUT_* flags
                const jint flags = 0x1000 | 0x4 | 0x2 | 0x400 | 0x200 | 0x100;
                if (setVis) env->CallVoidMethod(decor, setVis, flags);
            }
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
    if (attached) vm->DetachCurrentThread();
}

void StartRenderer(App& a) {
    ANativeWindow* win = a.app->window;
    if (!win) return;
    // Physical size first: after setBuffersGeometry the window reports the (scaled) buffer size.
    a.screenW = static_cast<float>(ANativeWindow_getWidth(win));
    a.screenH = static_cast<float>(ANativeWindow_getHeight(win));
    a.quality = render::GetQualitySettings(a.tier);

    const int bw = std::max(320, static_cast<int>(a.screenW * a.quality.renderScale));
    const int bh = std::max(180, static_cast<int>(a.screenH * a.quality.renderScale));
    core::Log("Screen %.0fx%.0f, tier %s, render scale %.2f -> %dx%d", a.screenW, a.screenH,
              render::TierName(a.tier), a.quality.renderScale, bw, bh);

    a.renderer = render::CreateRenderer(render::DefaultBackend());
    if (!a.renderer) return;
    render::NativeWindow nw;
    nw.handle = win;
    if (!a.renderer->Init(nw, bw, bh, true)) {
        core::Log("Renderer init failed");
        a.renderer.reset();
        return;
    }
    a.last = NowSeconds();
}

void StopRenderer(App& a) { a.renderer.reset(); }

void OnCmd(android_app* app, int32_t cmd) {
    auto* a = static_cast<App*>(app->userData);
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            a->hasWindow = true;
            HideSystemUi(app);
            StartRenderer(*a);
            break;
        case APP_CMD_TERM_WINDOW:
            a->hasWindow = false;
            StopRenderer(*a);
            break;
        case APP_CMD_GAINED_FOCUS:
            a->focused = true;
            HideSystemUi(app);
            a->last = NowSeconds();
            break;
        case APP_CMD_LOST_FOCUS:
            a->focused = false;
            for (auto& p : a->pointers) p = Pointer{};
            break;
        default:
            break;
    }
}

Pointer* FindPointer(App& a, int id) {
    for (auto& p : a.pointers)
        if (p.id == id) return &p;
    return nullptr;
}

void PointerDown(App& a, int id, float x, float y) {
    Pointer* slot = nullptr;
    for (auto& p : a.pointers)
        if (p.id < 0) {
            slot = &p;
            break;
        }
    if (!slot) return;
    float jx, jy, fx, fy;
    ButtonCenters(a, jx, jy, fx, fy);
    const float br = 0.11f * a.screenH;  // a little larger than drawn: easy to hit
    *slot = Pointer{};
    slot->id = id;
    slot->x = slot->ox = slot->lx = x;
    slot->y = slot->oy = slot->ly = y;
    if (InCircle(x, y, jx, jy, br))
        slot->role = Role::Jump;
    else if (InCircle(x, y, fx, fy, br))
        slot->role = Role::Fire;
    else if (x < a.screenW * 0.5f)
        slot->role = Role::Stick;
    else
        slot->role = Role::Look;
}

int32_t OnInput(android_app* app, AInputEvent* ev) {
    auto* a = static_cast<App*>(app->userData);
    if (AInputEvent_getType(ev) != AINPUT_EVENT_TYPE_MOTION) return 0;

    const int32_t action = AMotionEvent_getAction(ev);
    const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
    const size_t index = (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;

    switch (masked) {
        case AMOTION_EVENT_ACTION_DOWN:
        case AMOTION_EVENT_ACTION_POINTER_DOWN:
            PointerDown(*a, AMotionEvent_getPointerId(ev, index), AMotionEvent_getX(ev, index),
                        AMotionEvent_getY(ev, index));
            break;
        case AMOTION_EVENT_ACTION_MOVE: {
            const size_t n = AMotionEvent_getPointerCount(ev);
            for (size_t i = 0; i < n; ++i) {
                Pointer* p = FindPointer(*a, AMotionEvent_getPointerId(ev, i));
                if (!p) continue;
                p->x = AMotionEvent_getX(ev, i);
                p->y = AMotionEvent_getY(ev, i);
                if (p->role == Role::Look) {
                    a->lookDx += p->x - p->lx;
                    a->lookDy += p->y - p->ly;
                    p->lx = p->x;
                    p->ly = p->y;
                }
            }
            break;
        }
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_POINTER_UP:
        case AMOTION_EVENT_ACTION_CANCEL: {
            if (masked == AMOTION_EVENT_ACTION_CANCEL) {
                for (auto& p : a->pointers) p = Pointer{};
            } else if (Pointer* p = FindPointer(*a, AMotionEvent_getPointerId(ev, index))) {
                *p = Pointer{};
            }
            break;
        }
        default:
            break;
    }
    return 1;
}

void Simulate(App& a, double dt) {
    float mx = 0, mz = 0;
    bool jump = false, fire = false;
    const float r = 0.17f * a.screenH;
    for (const auto& p : a.pointers) {
        if (p.id < 0) continue;
        if (p.role == Role::Stick) {
            float dx = (p.x - p.ox) / r, dy = (p.y - p.oy) / r;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len > 1.0f) {
                dx /= len;
                dy /= len;
            }
            if (len > 0.08f) {
                mx = dx;
                mz = -dy;
            }
        } else if (p.role == Role::Jump) {
            jump = true;
        } else if (p.role == Role::Fire) {
            fire = true;
        }
    }
    a.jumpHeld = jump;
    a.fireHeld = fire;

    // A full-height swipe turns the view about 130 degrees.
    const float k = 2.3f / a.screenH;
    a.player.Look(a.lookDx * k, -a.lookDy * k);
    a.lookDx = a.lookDy = 0;
    a.player.Step(static_cast<float>(dt), mx, mz, jump);
}

void DrawHud(App& a) {
    render::IRenderer& r = *a.renderer;
    const float sx = static_cast<float>(r.Width()) / a.screenW;  // screen px -> buffer px
    const float sy = static_cast<float>(r.Height()) / a.screenH;
    auto rect = [&](float cx, float cy, float half, float R, float G, float B, float A) {
        r.DrawRect2D((cx - half) * sx, (cy - half) * sy, half * 2 * sx, half * 2 * sy, R, G, B, A);
    };

    // crosshair
    const float cx = a.screenW * 0.5f, cy = a.screenH * 0.5f, u = a.screenH;
    r.DrawRect2D((cx - 0.002f * u) * sx, (cy - 0.020f * u) * sy, 0.004f * u * sx, 0.012f * u * sy, 1, 1, 1, 0.9f);
    r.DrawRect2D((cx - 0.002f * u) * sx, (cy + 0.008f * u) * sy, 0.004f * u * sx, 0.012f * u * sy, 1, 1, 1, 0.9f);
    r.DrawRect2D((cx - 0.020f * u) * sx, (cy - 0.002f * u) * sy, 0.012f * u * sx, 0.004f * u * sy, 1, 1, 1, 0.9f);
    r.DrawRect2D((cx + 0.008f * u) * sx, (cy - 0.002f * u) * sy, 0.012f * u * sx, 0.004f * u * sy, 1, 1, 1, 0.9f);

    // stick: base at its anchor (or a resting spot), knob at the finger
    float bx = 0.20f * u, by = a.screenH - 0.26f * u, kx = bx, ky = by;
    for (const auto& p : a.pointers) {
        if (p.id >= 0 && p.role == Role::Stick) {
            bx = p.ox;
            by = p.oy;
            float dx = p.x - p.ox, dy = p.y - p.oy;
            const float len = std::sqrt(dx * dx + dy * dy), lim = 0.17f * u;
            if (len > lim) {
                dx *= lim / len;
                dy *= lim / len;
            }
            kx = bx + dx;
            ky = by + dy;
        }
    }
    rect(bx, by, 0.17f * u, 1, 1, 1, 0.10f);
    rect(kx, ky, 0.07f * u, 1, 1, 1, 0.35f);

    float jx, jy, fx, fy;
    ButtonCenters(a, jx, jy, fx, fy);
    rect(jx, jy, 0.085f * u, 1, 1, 1, a.jumpHeld ? 0.45f : 0.22f);
    rect(fx, fy, 0.095f * u, 0.95f, 0.25f, 0.2f, a.fireHeld ? 0.70f : 0.40f);
}

void Frame(App& a) {
    const double now = NowSeconds();
    double dt = now - a.last;
    a.last = now;
    dt = std::min(dt, 0.1);
    a.accum += dt;
    while (a.accum >= kTick) {
        Simulate(a, kTick);
        a.accum -= kTick;
    }
    a.spin += dt * 0.8;

    render::IRenderer& r = *a.renderer;
    const render::Mat4 proj = gm::ProjectionH(90.0f, r.Aspect());
    r.BeginFrame(a.player.View(), proj, a.player.Eye());
    game::DrawScene(r, static_cast<float>(a.spin));
    DrawHud(a);
    r.EndFrame();

    ++a.fpsFrames;
    a.fpsTimer += dt;
    if (a.fpsTimer >= 2.0) {
        a.fps = static_cast<float>(a.fpsFrames / a.fpsTimer);
        core::Log("%.1f FPS (%.2f ms)", a.fps, 1000.0f / std::max(a.fps, 0.001f));
        a.fpsTimer = 0;
        a.fpsFrames = 0;
    }
}

}  // namespace

void android_main(android_app* app) {
    App a;
    a.app = app;
    app->userData = &a;
    app->onAppCmd = OnCmd;
    app->onInputEvent = OnInput;

    core::Log("Tactical FPS (Android) starting; content: %zu weapons, %zu modes, %zu maps",
              content::Weapons().size(), content::Modes().size(), content::Maps().size());

    while (true) {
        int events = 0;
        android_poll_source* source = nullptr;
        const bool active = a.hasWindow && a.focused && a.renderer && a.renderer->Ready();
        // Block while idle (background) so the phone does not burn battery.
        while (ALooper_pollOnce(active ? 0 : -1, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(app, source);
            if (app->destroyRequested) {
                StopRenderer(a);
                return;
            }
            if (!(a.hasWindow && a.focused && a.renderer && a.renderer->Ready())) break;
        }
        if (a.hasWindow && a.focused) {
            if (a.renderer && a.renderer->Ready()) {
                Frame(a);
            } else if (a.renderer && !a.renderer->Ready()) {
                // Surface/context lost (e.g. app resumed): rebuild.
                StopRenderer(a);
                StartRenderer(a);
            }
        }
    }
}
