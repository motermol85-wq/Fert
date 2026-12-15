#pragma once
// Graphics quality tiers shared by every renderer backend (D3D11 on PC, Vulkan on Android).
// Platform independent.
#include <cstdint>
#include <string_view>

namespace render {

enum class QualityTier : uint8_t { MobileLow, MobileMid, MobileHigh, Low, Medium, High, Ultra };
constexpr int kQualityTierCount = 7;

struct QualitySettings {
    QualityTier tier;
    bool mobile;
    float renderScale;       // 3D resolution relative to the screen
    bool dynamicResolution;  // scale is lowered automatically to hold targetFps
    int targetFps;           // 0 = unlimited
    int shadowMapSize;       // 0 = blob shadows only
    int shadowCascades;
    int msaaSamples;
    bool ssao;
    bool bloom;
    bool hdr;
    int maxTextureSize;
    int maxParticles;
    int maxDecals;
    int drawDistance;        // metres
    int characterLodBias;    // added to the LOD index of player models
    int maxDrawCalls;        // per-frame budget
    int maxTriangles;        // visible triangles per-frame budget
};

QualitySettings GetQualitySettings(QualityTier tier);
const char* TierName(QualityTier tier);
bool ParseTier(std::string_view name, QualityTier& out);  // "mobile_low" ... "ultra"

}  // namespace render
