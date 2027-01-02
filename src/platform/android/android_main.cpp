// Android entry point (NativeActivity + android_native_app_glue).
// Touch controls: left half = move stick, right half = look, buttons on the right = jump / fire.
#include <cstring>
#include <aaudio/AAudio.h>
#include <dlfcn.h>
#include <android/asset_manager.h>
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
#include <string>
#include <vector>

#include "content/Content.h"
#include "core/Log.h"
#include "game/Audio.h"
#include "game/Game.h"
#include "game/Hud.h"
#include "game/Math.h"
#include "game/Settings.h"
#include "render/Quality.h"
#include "render/RendererFactory.h"

namespace {

double NowSeconds() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

enum class Role { None, Stick, Look, Button };

struct Pointer {
    int id = -1;
    Role role = Role::None;
    float x = 0, y = 0;    // current, screen pixels
    float ox = 0, oy = 0;  // where it went down (stick origin)
    float lx = 0, ly = 0;  // previous (look delta)
    int button = -1;       // game::Btn when role == Button
    bool dragLook = false; // a button finger that also turns the view (fire)
    double downT = 0;      // when it went down
    float travel = 0;      // how far it moved, pixels
};

struct App {
    android_app* app = nullptr;
    std::unique_ptr<render::IRenderer> renderer;
    game::Game game;
    game::Mixer mixer;
    AAudioStream* audio = nullptr;
    std::vector<game::SoundEvent> sounds;
    game::InputState input;
    render::QualityTier tier = render::QualityTier::MobileMid;
    render::QualitySettings quality{};
    bool hasWindow = false;
    bool focused = false;

    float screenW = 1, screenH = 1;  // physical screen in pixels (touch coordinate space)
    Pointer pointers[10];
    bool gesture = false;        // three or more fingers were down: a system gesture, not a button press
    double lastTapT = -10;       // last short tap on the look area (double tap = aim)
    float lastTapX = 0, lastTapY = 0;
    float lookDx = 0, lookDy = 0;  // accumulated this frame, screen pixels

    double last = 0;
    double avgDt = 1.0 / 60.0, debt = 0;  // frame pacing
    double fpsTimer = 0;
    int fpsFrames = 0;
    float fps = 0;

    std::string settingsPath;
    float dynScale = 1.0f;     // dynamic resolution factor, 0.6..1
    float appliedScale = 0.0f;
    int goodWindows = 0;       // consecutive 2 s windows with a comfortable frame rate
};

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

bool LoadAsset(android_app* app, const std::string& path, std::vector<uint8_t>& out);

aaudio_data_callback_result_t AudioCallback(AAudioStream*, void* user, void* data, int32_t frames) {
    static_cast<game::Mixer*>(user)->Render(static_cast<int16_t*>(data), frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void StartAudio(App& a) {
    if (a.audio) return;
    AAudioStreamBuilder* b = nullptr;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return;
    AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(b, 1);
    AAudioStreamBuilder_setSampleRate(b, game::Mixer::kRate);
    a.mixer.Load([&](const std::string& path, std::vector<uint8_t>& out) { return LoadAsset(a.app, path, out); });
    AAudioStreamBuilder_setDataCallback(b, AudioCallback, &a.mixer);
    AAudioStream* st = nullptr;
    if (AAudioStreamBuilder_openStream(b, &st) == AAUDIO_OK) {
        AAudioStream_requestStart(st);
        a.audio = st;
        core::Log("Audio: %d Hz", AAudioStream_getSampleRate(st));
    } else {
        core::Log("Audio: could not open an output stream");
    }
    AAudioStreamBuilder_delete(b);
}

void StopAudio(App& a) {
    if (!a.audio) return;
    AAudioStream_requestStop(a.audio);
    AAudioStream_close(a.audio);
    a.audio = nullptr;
}

// Ask for the panel's fastest refresh rate: a finished frame then waits at most 8 ms for its turn instead
// of 16, which keeps motion even when the game runs between 30 and 60 frames a second. (Android 11+.)
void RequestFastDisplay(ANativeWindow* win) {
    using Fn = int32_t (*)(ANativeWindow*, float, int8_t);
    void* sym = dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRate");
    if (!sym) {
        if (void* lib = dlopen("libandroid.so", RTLD_NOW)) sym = dlsym(lib, "ANativeWindow_setFrameRate");
    }
    if (sym) reinterpret_cast<Fn>(sym)(win, 120.0f, 0);  // 0: whatever rate suits, not a fixed video rate
}

void StartRenderer(App& a) {
    ANativeWindow* win = a.app->window;
    if (!win) return;
    // Physical size first: after setBuffersGeometry the window reports the (scaled) buffer size.
    a.screenW = static_cast<float>(ANativeWindow_getWidth(win));
    a.screenH = static_cast<float>(ANativeWindow_getHeight(win));
    a.quality = render::GetQualitySettings(a.tier);

    const float scale = game::RenderScaleFor(a.game.Cfg().quality) * a.dynScale;
    a.appliedScale = scale;
    const int bw = std::max(320, static_cast<int>(a.screenW * scale));
    const int bh = std::max(180, static_cast<int>(a.screenH * scale));
    core::Log("Screen %.0fx%.0f, tier %s, render scale %.2f -> %dx%d", a.screenW, a.screenH,
              render::TierName(a.tier), scale, bw, bh);

    a.renderer = render::CreateRenderer(render::DefaultBackend());
    if (!a.renderer) return;
    render::NativeWindow nw;
    nw.handle = win;
    RequestFastDisplay(win);
    if (!a.renderer->Init(nw, bw, bh, true)) {
        core::Log("Renderer init failed");
        a.renderer.reset();
        return;
    }
    a.game.AttachRenderer(*a.renderer, [&a](const std::string& p, std::vector<uint8_t>& out) {
        return LoadAsset(a.app, p, out);
    });
    a.last = NowSeconds();
}

void StopRenderer(App& a) { a.renderer.reset(); }

bool LoadAsset(android_app* app, const std::string& path, std::vector<uint8_t>& out) {
    AAsset* asset = AAssetManager_open(app->activity->assetManager, path.c_str(), AASSET_MODE_BUFFER);
    if (!asset) {
        core::Log("asset missing: %s", path.c_str());
        return false;
    }
    const off_t len = AAsset_getLength(asset);
    out.resize(static_cast<size_t>(len));
    const int n = AAsset_read(asset, out.data(), static_cast<size_t>(len));
    AAsset_close(asset);
    return n == len;
}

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
            StartAudio(*a);
            HideSystemUi(app);
            a->last = NowSeconds();
            break;
        case APP_CMD_LOST_FOCUS:
            // Only stop the clock here: a screenshot or a system overlay takes the focus for a moment,
            // and the game should simply carry on afterwards.
            a->focused = false;
            StopAudio(*a);
            for (auto& p : a->pointers) p = Pointer{};
            break;
        case APP_CMD_PAUSE:
            if (!a->game.Paused()) a->input.pauseEdge = true;  // pause when the app goes to the background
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

void PressButton(App& a, game::Btn b) {
    using game::Btn;
    switch (b) {
        case Btn::Fire: a.input.fireEdge = true; break;
        case Btn::Reload: a.input.reloadEdge = true; break;
        case Btn::Use: a.input.useEdge = true; break;
        case Btn::Slot0: a.input.selectEdge = 0; break;
        case Btn::Slot1: a.input.selectEdge = 1; break;
        case Btn::Slot2: a.input.selectEdge = 2; break;
        case Btn::Buy: a.input.buyEdge = true; break;
        case Btn::Aim: a.input.aimEdge = true; break;
        case Btn::Crouch: a.input.crouchEdge = true; break;
        case Btn::Grenade: a.input.grenadeEdge = true; break;
        case Btn::Fly: a.input.flyEdge = true; break;
        case Btn::Inspect: a.input.inspectEdge = true; break;
        case Btn::Pause: a.input.pauseEdge = true; break;
        default: break;
    }
}

void PointerDown(App& a, int id, float x, float y) {
    Pointer* slot = nullptr;
    for (auto& p : a.pointers)
        if (p.id < 0) {
            slot = &p;
            break;
        }
    if (!slot) return;
    *slot = Pointer{};
    slot->id = id;
    slot->downT = NowSeconds();
    int fingers = 0;
    for (const auto& p : a.pointers) fingers += p.id >= 0 ? 1 : 0;
    if (fingers >= 3) a.gesture = true;  // a three finger screenshot swipe is not a tap on pause
    slot->x = slot->ox = slot->lx = x;
    slot->y = slot->oy = slot->ly = y;

    if (a.game.AnyMenuOpen()) {  // buy / pause / settings screens take every touch
        a.input.tap = true;
        a.input.tapX = x;
        a.input.tapY = y;
        *slot = Pointer{};
        return;
    }

    const auto buttons = game::HudButtons(a.screenW, a.screenH, a.game.Cfg().hudScale);
    for (const auto& b : buttons) {
        if (b.id == game::Btn::Use && !a.game.NearbyPickup()) continue;
        if (b.id == game::Btn::Drag && !a.game.NearbyCorpse()) continue;
        if (game::HitButton(b, x, y, 1.15f)) {
            slot->role = Role::Button;
            slot->button = static_cast<int>(b.id);
            slot->dragLook = (b.id == game::Btn::Fire);
            if (b.id != game::Btn::Pause) PressButton(a, b.id);  // pause waits for the finger to lift
            return;
        }
    }
    slot->role = x < a.screenW * 0.45f ? Role::Stick : Role::Look;
    if (slot->role == Role::Look) {  // double tap on the right side = aim
        const double now = slot->downT;
        const float dx = x - a.lastTapX, dy = y - a.lastTapY;
        if (now - a.lastTapT < 0.30 && dx * dx + dy * dy < 0.12f * a.screenH * 0.12f * a.screenH) {
            a.input.aimEdge = true;
            a.lastTapT = -10;
        }
    }
}

int32_t OnInput(android_app* app, AInputEvent* ev) {
    auto* a = static_cast<App*>(app->userData);
    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_KEY) {
        if (AKeyEvent_getKeyCode(ev) == AKEYCODE_BACK) {
            if (AKeyEvent_getAction(ev) == AKEY_EVENT_ACTION_UP) a->input.pauseEdge = true;
            return 1;
        }
        return 0;
    }
    if (AInputEvent_getType(ev) != AINPUT_EVENT_TYPE_MOTION) return 0;

    const int32_t action = AMotionEvent_getAction(ev);
    const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
    const size_t index = (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;

    switch (masked) {
        case AMOTION_EVENT_ACTION_DOWN:
            a->gesture = false;
            [[fallthrough]];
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
                p->travel += std::fabs(p->x - p->lx) + std::fabs(p->y - p->ly);
                if (p->role == Role::Look || (p->role == Role::Button && p->dragLook)) {
                    a->lookDx += p->x - p->lx;
                    a->lookDy += p->y - p->ly;
                }
                p->lx = p->x;
                p->ly = p->y;
            }
            break;
        }
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_POINTER_UP:
        case AMOTION_EVENT_ACTION_CANCEL: {
            if (masked == AMOTION_EVENT_ACTION_CANCEL) {
                for (auto& p : a->pointers) p = Pointer{};
            } else if (Pointer* p = FindPointer(*a, AMotionEvent_getPointerId(ev, index))) {
                if (p->role == Role::Button && p->button == static_cast<int>(game::Btn::Pause) && !a->gesture &&
                    p->travel < 0.06f * a->screenH)
                    a->input.pauseEdge = true;
                if (p->role == Role::Look && p->travel < 0.03f * a->screenH && NowSeconds() - p->downT < 0.25) {
                    a->lastTapT = NowSeconds();
                    a->lastTapX = p->x;
                    a->lastTapY = p->y;
                }
                *p = Pointer{};
            }
            break;
        }
        default:
            break;
    }
    return 1;
}

// Turns the current finger positions into move / hold state for the game.
void GatherHeldInput(App& a) {
    a.input.moveX = a.input.moveZ = 0;
    a.input.fireHeld = a.input.jumpHeld = a.input.aimHeld = a.input.crouchHeld = a.input.dragHeld = false;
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
                a.input.moveX = dx;
                a.input.moveZ = -dy;
            }
        } else if (p.role == Role::Button) {
            if (p.button == static_cast<int>(game::Btn::Fire)) a.input.fireHeld = true;
            if (p.button == static_cast<int>(game::Btn::Jump)) a.input.jumpHeld = true;
            if (p.button == static_cast<int>(game::Btn::Aim)) a.input.aimHeld = true;
            if (p.button == static_cast<int>(game::Btn::Crouch)) a.input.crouchHeld = true;
            if (p.button == static_cast<int>(game::Btn::Drag)) a.input.dragHeld = true;
        }
    }
}

void ApplyRenderScale(App& a) {
    if (!a.renderer) return;
    const float scale = game::RenderScaleFor(a.game.Cfg().quality) * a.dynScale;
    if (a.appliedScale > 0.0f && std::fabs(scale - a.appliedScale) / a.appliedScale < 0.08f) return;
    a.appliedScale = scale;
    a.renderer->Resize(std::max(320, static_cast<int>(a.screenW * scale)),
                       std::max(180, static_cast<int>(a.screenH * scale)));
    core::Log("Render scale %.2f", scale);
}

void Frame(App& a) {
    const double now = NowSeconds();
    double dt = std::min(now - a.last, 0.1);
    a.last = now;

    GatherHeldInput(a);
    a.mixer.SetVolume(a.game.Cfg().volume);
    a.game.SetFps(a.fps);
    // A full-height swipe turns the view about 130 degrees.
    const float k = 2.3f / a.screenH;
    a.game.Look(a.lookDx * k, -a.lookDy * k);
    a.lookDx = a.lookDy = 0;

    // The measured frame time jitters by a millisecond or two around the screen's refresh rate, which
    // shows as uneven motion: use the running average while the rate is steady, and pay the difference
    // back gently so game time stays true.
    a.avgDt += (dt - a.avgDt) * 0.08;
    double step = std::fabs(dt - a.avgDt) < 0.35 * a.avgDt ? a.avgDt : dt;
    a.debt += dt - step;
    step += a.debt * 0.1;
    a.debt *= 0.9;
    step = std::clamp(step, 0.0, 0.1);
    // One simulation step per displayed frame (more when a frame runs long), so everything moves evenly
    // on 60, 90 and 120 Hz screens alike.
    if (step > 1e-4) {
        const int n = std::max(1, static_cast<int>(std::ceil(step * 50.0 - 0.01)));
        for (int i = 0; i < n; ++i) a.game.Update(static_cast<float>(step / n), a.input);
    }

    a.game.Render(*a.renderer, a.screenW, a.screenH);

    if (a.game.SettingsDirty()) {
        game::SaveSettings(a.settingsPath.c_str(), a.game.Cfg());
        a.game.ClearSettingsDirty();
        a.goodWindows = 0;
        ApplyRenderScale(a);  // the quality row may have changed
    }
    if (a.game.QuitRequested()) ANativeActivity_finish(a.app->activity);

    a.sounds.clear();
    a.game.DrainSounds(a.sounds);
    for (const game::SoundEvent& e : a.sounds) a.mixer.Play(e.id, e.gain);

    ++a.fpsFrames;
    a.fpsTimer += dt;
    if (a.fpsTimer >= 1.0) {
        a.fps = static_cast<float>(a.fpsFrames / a.fpsTimer);
        core::Log("%.1f FPS (%.2f ms)", a.fps, 1000.0f / std::max(a.fps, 0.001f));
        a.fpsTimer = 0;
        a.fpsFrames = 0;
        // Dynamic resolution: drop quickly when slow, climb back slowly when there is headroom.
        if (!a.game.Paused()) {
            if (a.fps < 48.0f && a.dynScale > 0.61f) {
                a.dynScale = std::max(0.6f, a.dynScale - 0.1f);
                a.goodWindows = 0;
                ApplyRenderScale(a);
            } else if (a.fps >= 58.0f && a.dynScale < 0.99f) {
                if (++a.goodWindows >= 4) {  // at least ~4 s of headroom
                    a.dynScale = std::min(1.0f, a.dynScale + 0.1f);
                    a.goodWindows = 0;
                    ApplyRenderScale(a);
                }
            } else {
                a.goodWindows = 0;
            }
        }
    }
}

}  // namespace

void android_main(android_app* app) {
    App a;
    a.app = app;
    app->userData = &a;
    app->onAppCmd = OnCmd;
    app->onInputEvent = OnInput;

    if (app->activity && app->activity->internalDataPath) {
        a.settingsPath = std::string(app->activity->internalDataPath) + "/settings.cfg";
        game::LoadSettings(a.settingsPath.c_str(), a.game.Cfg());
    }
    a.game.OpenMainMenu();

    core::Log("Tactical FPS (Android) starting; content: %zu weapons, %zu modes, %zu maps",
              content::Weapons().size(), content::Modes().size(), content::Maps().size());

    auto isActive = [&]() { return a.hasWindow && a.focused && a.renderer && a.renderer->Ready(); };

    while (true) {
        // Surface/context lost while we still have a window (e.g. app resumed): rebuild.
        if (a.hasWindow && a.focused && a.renderer && !a.renderer->Ready()) {
            StopRenderer(a);
            StartRenderer(a);
        }

        // Drain pending events. While rendering do not wait; while idle (background) block so the
        // phone does not burn battery. The timeout is re-evaluated on every iteration.
        int events = 0;
        android_poll_source* source = nullptr;
        while (ALooper_pollOnce(isActive() ? 0 : -1, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(app, source);
            if (app->destroyRequested) {
                StopAudio(a);
                StopRenderer(a);
                return;
            }
        }

        if (isActive()) Frame(a);
    }
}
