#pragma once
// Player settings: edited in the pause menu, saved to a small text file by the platform layer.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace game {

struct Settings {
    float sens = 1.0f;     // look sensitivity multiplier
    float fov = 68.0f;     // vertical field of view, degrees
    float volume = 1.0f;   // master volume 0..1
    int quality = 1;       // 0 low (0.60), 1 mid (0.80), 2 high (1.00) render scale
    bool shadows = true;   // blob/projected shadows and light shafts
    bool blood = true;
    bool bodycam = true;   // recording overlay, vignette, extra camera shake
    float shake = 1.0f;    // camera shake / bob strength 0..1.5
    bool toggleAim = false;
    bool showFps = false;
};

constexpr int kSettingRows = 10;

inline const char* SettingName(int row) {
    static const char* n[kSettingRows] = {"SENSITIVITY", "FIELD OF VIEW", "VOLUME", "GRAPHICS", "SHADOWS AND RAYS",
                                          "BLOOD", "BODYCAM LOOK", "CAMERA SHAKE", "AIM MODE", "SHOW FPS"};
    return row >= 0 && row < kSettingRows ? n[row] : "";
}

inline float RenderScaleFor(int quality) {
    static const float s[3] = {0.60f, 0.80f, 1.00f};
    return s[std::clamp(quality, 0, 2)];
}

inline void SettingValue(const Settings& s, int row, char* out, size_t n) {
    switch (row) {
        case 0: std::snprintf(out, n, "%d%%", static_cast<int>(s.sens * 100.0f + 0.5f)); break;
        case 1: std::snprintf(out, n, "%d", static_cast<int>(s.fov + 0.5f)); break;
        case 2: std::snprintf(out, n, "%d%%", static_cast<int>(s.volume * 100.0f + 0.5f)); break;
        case 3: std::snprintf(out, n, "%s", s.quality == 0 ? "LOW" : (s.quality == 1 ? "MEDIUM" : "HIGH")); break;
        case 4: std::snprintf(out, n, "%s", s.shadows ? "ON" : "OFF"); break;
        case 5: std::snprintf(out, n, "%s", s.blood ? "ON" : "OFF"); break;
        case 6: std::snprintf(out, n, "%s", s.bodycam ? "ON" : "OFF"); break;
        case 7: std::snprintf(out, n, "%d%%", static_cast<int>(s.shake * 100.0f + 0.5f)); break;
        case 8: std::snprintf(out, n, "%s", s.toggleAim ? "TOGGLE" : "HOLD"); break;
        case 9: std::snprintf(out, n, "%s", s.showFps ? "ON" : "OFF"); break;
        default: if (n) out[0] = 0;
    }
}

// dir = -1 or +1. Toggles flip on either direction.
inline void AdjustSetting(Settings& s, int row, int dir) {
    const float d = dir < 0 ? -1.0f : 1.0f;
    switch (row) {
        case 0: s.sens = std::clamp(s.sens + d * 0.10f, 0.30f, 2.50f); break;
        case 1: s.fov = std::clamp(s.fov + d * 4.0f, 56.0f, 90.0f); break;
        case 2: s.volume = std::clamp(s.volume + d * 0.10f, 0.0f, 1.0f); break;
        case 3: s.quality = std::clamp(s.quality + dir, 0, 2); break;
        case 4: s.shadows = !s.shadows; break;
        case 5: s.blood = !s.blood; break;
        case 6: s.bodycam = !s.bodycam; break;
        case 7: s.shake = std::clamp(s.shake + d * 0.25f, 0.0f, 1.5f); break;
        case 8: s.toggleAim = !s.toggleAim; break;
        case 9: s.showFps = !s.showFps; break;
        default: break;
    }
}

inline bool SaveSettings(const char* path, const Settings& s) {
    FILE* f = std::fopen(path, "w");
    if (!f) return false;
    std::fprintf(f, "sens=%.3f\nfov=%.1f\nvolume=%.3f\nquality=%d\nshadows=%d\nblood=%d\nbodycam=%d\nshake=%.3f\ntoggleAim=%d\nshowFps=%d\n",
                 s.sens, s.fov, s.volume, s.quality, s.shadows, s.blood, s.bodycam, s.shake, s.toggleAim, s.showFps);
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
        else if (!std::strcmp(k, "fov")) s.fov = fv;
        else if (!std::strcmp(k, "volume")) s.volume = fv;
        else if (!std::strcmp(k, "quality")) s.quality = iv;
        else if (!std::strcmp(k, "shadows")) s.shadows = iv != 0;
        else if (!std::strcmp(k, "blood")) s.blood = iv != 0;
        else if (!std::strcmp(k, "bodycam")) s.bodycam = iv != 0;
        else if (!std::strcmp(k, "shake")) s.shake = fv;
        else if (!std::strcmp(k, "toggleAim")) s.toggleAim = iv != 0;
        else if (!std::strcmp(k, "showFps")) s.showFps = iv != 0;
    }
    std::fclose(f);
    s.sens = std::clamp(s.sens, 0.30f, 2.50f);
    s.fov = std::clamp(s.fov, 56.0f, 90.0f);
    s.volume = std::clamp(s.volume, 0.0f, 1.0f);
    s.quality = std::clamp(s.quality, 0, 2);
    s.shake = std::clamp(s.shake, 0.0f, 1.5f);
    return true;
}

}  // namespace game
