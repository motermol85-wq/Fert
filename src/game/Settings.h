#pragma once
// Player settings: edited in the pause / main menu, saved to a small text file by the platform layer.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace game {

struct Settings {
    float sens = 1.0f;       // look sensitivity multiplier
    float adsSens = 0.8f;    // extra multiplier while aiming down sights
    float fov = 68.0f;       // vertical field of view, degrees
    float volume = 1.0f;     // master volume 0..1
    int quality = 1;         // 0 low (0.60), 1 mid (0.80), 2 high (1.00) render scale
    int rt = 1;              // ray traced shadows: 0 off, 1 low (few occluders), 2 high (more occluders + contact occlusion)
    bool shadows = true;     // projected shadows and light shafts
    bool blood = true;       // blood and dismemberment
    int screenBlood = 1;     // blood on the screen: 0 off, 1 short, 2 long
    int bodycam = 2;         // bodycam look: 0 off, 1 light (overlay), 2 full (lens distortion, grain, scanlines)
    float shake = 1.0f;      // camera shake / bob strength 0..1.5
    bool toggleAim = true;   // tap AIM to aim, tap again to stop (works while firing)
    bool toggleCrouch = true;
    float hudScale = 1.0f;   // touch button size
    float brightness = 1.0f;
    bool showFps = false;
};

constexpr int kSettingRows = 16;

inline const char* SettingName(int row) {
    static const char* n[kSettingRows] = {"SENSITIVITY", "AIM SENSITIVITY", "FIELD OF VIEW", "VOLUME", "GRAPHICS", "RAY TRACING", "SHADOWS AND RAYS", "BLOOD AND GORE",
                                          "BLOOD ON SCREEN", "BODYCAM LOOK", "CAMERA SHAKE", "AIM MODE", "CROUCH MODE", "BUTTON SIZE", "BRIGHTNESS", "SHOW FPS"};
    return row >= 0 && row < kSettingRows ? n[row] : "";
}

inline float RenderScaleFor(int quality) {
    static const float s[3] = {0.60f, 0.80f, 1.00f};
    return s[std::clamp(quality, 0, 2)];
}

inline void SettingValue(const Settings& s, int row, char* out, size_t n) {
    auto pct = [&](float v) { std::snprintf(out, n, "%d%%", static_cast<int>(v * 100.0f + 0.5f)); };
    switch (row) {
        case 0: pct(s.sens); break;
        case 1: pct(s.adsSens); break;
        case 2: std::snprintf(out, n, "%d", static_cast<int>(s.fov + 0.5f)); break;
        case 3: pct(s.volume); break;
        case 4: std::snprintf(out, n, "%s", s.quality == 0 ? "LOW" : (s.quality == 1 ? "MEDIUM" : "HIGH")); break;
        case 5: std::snprintf(out, n, "%s", s.rt == 0 ? "OFF" : (s.rt == 1 ? "LOW" : "HIGH")); break;
        case 6: std::snprintf(out, n, "%s", s.shadows ? "ON" : "OFF"); break;
        case 7: std::snprintf(out, n, "%s", s.blood ? "ON" : "OFF"); break;
        case 8: std::snprintf(out, n, "%s", s.screenBlood == 0 ? "OFF" : (s.screenBlood == 1 ? "SHORT" : "LONG")); break;
        case 9: std::snprintf(out, n, "%s", s.bodycam == 0 ? "OFF" : (s.bodycam == 1 ? "LIGHT" : "FULL")); break;
        case 10: pct(s.shake); break;
        case 11: std::snprintf(out, n, "%s", s.toggleAim ? "TOGGLE" : "HOLD"); break;
        case 12: std::snprintf(out, n, "%s", s.toggleCrouch ? "TOGGLE" : "HOLD"); break;
        case 13: pct(s.hudScale); break;
        case 14: pct(s.brightness); break;
        case 15: std::snprintf(out, n, "%s", s.showFps ? "ON" : "OFF"); break;
        default: if (n) out[0] = 0;
    }
}

// dir = -1 or +1. Toggles flip on either direction.
inline void AdjustSetting(Settings& s, int row, int dir) {
    const float d = dir < 0 ? -1.0f : 1.0f;
    switch (row) {
        case 0: s.sens = std::clamp(s.sens + d * 0.10f, 0.30f, 2.50f); break;
        case 1: s.adsSens = std::clamp(s.adsSens + d * 0.10f, 0.30f, 1.50f); break;
        case 2: s.fov = std::clamp(s.fov + d * 4.0f, 56.0f, 90.0f); break;
        case 3: s.volume = std::clamp(s.volume + d * 0.10f, 0.0f, 1.0f); break;
        case 4: s.quality = std::clamp(s.quality + dir, 0, 2); break;
        case 5: s.rt = std::clamp(s.rt + dir, 0, 2); break;
        case 6: s.shadows = !s.shadows; break;
        case 7: s.blood = !s.blood; break;
        case 8: s.screenBlood = std::clamp(s.screenBlood + dir, 0, 2); break;
        case 9: s.bodycam = std::clamp(s.bodycam + dir, 0, 2); break;
        case 10: s.shake = std::clamp(s.shake + d * 0.25f, 0.0f, 1.5f); break;
        case 11: s.toggleAim = !s.toggleAim; break;
        case 12: s.toggleCrouch = !s.toggleCrouch; break;
        case 13: s.hudScale = std::clamp(s.hudScale + d * 0.10f, 0.70f, 1.40f); break;
        case 14: s.brightness = std::clamp(s.brightness + d * 0.10f, 0.70f, 1.40f); break;
        case 15: s.showFps = !s.showFps; break;
        default: break;
    }
}

inline bool SaveSettings(const char* path, const Settings& s) {
    FILE* f = std::fopen(path, "w");
    if (!f) return false;
    std::fprintf(f,
                 "sens=%.3f\nadsSens=%.3f\nfov=%.1f\nvolume=%.3f\nquality=%d\nrt=%d\nshadows=%d\nblood=%d\nscreenBlood=%d\nbodycam=%d\nshake=%.3f\n"
                 "toggleAim=%d\ntoggleCrouch=%d\nhudScale=%.3f\nbrightness=%.3f\nshowFps=%d\n",
                 s.sens, s.adsSens, s.fov, s.volume, s.quality, s.rt, s.shadows, s.blood, s.screenBlood, s.bodycam, s.shake, s.toggleAim,
                 s.toggleCrouch, s.hudScale, s.brightness, s.showFps);
    std::fclose(f);
    return true;
}

inline bool LoadSettings(const char* path, Settings& s) {
    FILE* f = std::fopen(path, "r");
    if (!f) return false;
    char line[96];
    while (std::fgets(line, sizeof(line), f)) {
        char* eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char* k = line;
        const char* v = eq + 1;
        const float fv = static_cast<float>(std::atof(v));
        const int iv = std::atoi(v);
        if (!std::strcmp(k, "sens")) s.sens = fv;
        else if (!std::strcmp(k, "adsSens")) s.adsSens = fv;
        else if (!std::strcmp(k, "fov")) s.fov = fv;
        else if (!std::strcmp(k, "volume")) s.volume = fv;
        else if (!std::strcmp(k, "quality")) s.quality = iv;
        else if (!std::strcmp(k, "rt")) s.rt = iv;
        else if (!std::strcmp(k, "shadows")) s.shadows = iv != 0;
        else if (!std::strcmp(k, "blood")) s.blood = iv != 0;
        else if (!std::strcmp(k, "screenBlood")) s.screenBlood = iv;
        else if (!std::strcmp(k, "bodycam")) s.bodycam = iv;
        else if (!std::strcmp(k, "shake")) s.shake = fv;
        else if (!std::strcmp(k, "toggleAim")) s.toggleAim = iv != 0;
        else if (!std::strcmp(k, "toggleCrouch")) s.toggleCrouch = iv != 0;
        else if (!std::strcmp(k, "hudScale")) s.hudScale = fv;
        else if (!std::strcmp(k, "brightness")) s.brightness = fv;
        else if (!std::strcmp(k, "showFps")) s.showFps = iv != 0;
    }
    std::fclose(f);
    s.sens = std::clamp(s.sens, 0.30f, 2.50f);
    s.adsSens = std::clamp(s.adsSens, 0.30f, 1.50f);
    s.fov = std::clamp(s.fov, 56.0f, 90.0f);
    s.volume = std::clamp(s.volume, 0.0f, 1.0f);
    s.quality = std::clamp(s.quality, 0, 2);
    s.rt = std::clamp(s.rt, 0, 2);
    s.screenBlood = std::clamp(s.screenBlood, 0, 2);
    s.bodycam = std::clamp(s.bodycam, 0, 2);
    s.shake = std::clamp(s.shake, 0.0f, 1.5f);
    s.hudScale = std::clamp(s.hudScale, 0.70f, 1.40f);
    s.brightness = std::clamp(s.brightness, 0.70f, 1.40f);
    return true;
}

}  // namespace game
