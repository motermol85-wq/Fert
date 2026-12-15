#include "render/Quality.h"

#include <iterator>

namespace render {

namespace {

// Mobile tiers assume a tile-based GPU: no full-screen post passes, ASTC textures,
// MSAA only on the top tier (cheap on tilers), dynamic resolution to hold the frame rate.
//
// tier, mobile, scale, dynRes, fps, shadowSize, cascades, msaa, ssao, bloom, hdr,
// maxTex, particles, decals, drawDist, charLodBias, drawCalls, triangles
constexpr QualitySettings kTable[kQualityTierCount] = {
    {QualityTier::MobileLow, true, 0.65f, true, 30, 0, 0, 1, false, false, false, 512, 150, 24, 60, 1, 150, 60000},
    {QualityTier::MobileMid, true, 0.80f, true, 60, 1024, 1, 1, false, false, false, 1024, 300, 48, 90, 1, 250, 100000},
    {QualityTier::MobileHigh, true, 0.90f, true, 60, 2048, 2, 4, false, true, true, 2048, 600, 96, 120, 0, 350, 180000},
    {QualityTier::Low, false, 1.00f, false, 0, 1024, 1, 1, false, false, false, 1024, 400, 64, 100, 1, 400, 300000},
    {QualityTier::Medium, false, 1.00f, false, 0, 2048, 2, 2, true, true, true, 2048, 800, 128, 150, 0, 800, 700000},
    {QualityTier::High, false, 1.00f, false, 0, 2048, 3, 4, true, true, true, 4096, 1500, 256, 200, 0, 1500, 1500000},
    {QualityTier::Ultra, false, 1.00f, false, 0, 4096, 4, 8, true, true, true, 4096, 3000, 512, 300, 0, 3000, 3000000},
};

constexpr const char* kNames[kQualityTierCount] = {"mobile_low", "mobile_mid", "mobile_high", "low",
                                                    "medium",     "high",       "ultra"};

}  // namespace

QualitySettings GetQualitySettings(QualityTier tier) { return kTable[static_cast<size_t>(tier)]; }

const char* TierName(QualityTier tier) { return kNames[static_cast<size_t>(tier)]; }

bool ParseTier(std::string_view name, QualityTier& out) {
    for (size_t i = 0; i < std::size(kNames); ++i) {
        if (name == kNames[i]) {
            out = static_cast<QualityTier>(i);
            return true;
        }
    }
    return false;
}

}  // namespace render
