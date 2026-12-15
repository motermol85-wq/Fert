#pragma once
// Test arena (portable). Draws the same blockout the Windows build uses.
#include <cmath>

#include "game/Math.h"
#include "render/IRenderer.h"

namespace game {

constexpr float kArenaHalf = 29.0f;  // playable area is a square of +-29 m

inline void DrawScene(render::IRenderer& r, float spin) {
    auto box = [&](float x, float y, float z, float sx, float sy, float sz, float rotY, render::Float3 c,
                   bool grid = false) {
        r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(sx, sy, sz), gm::RotationY(rotY)), gm::Translation(x, y, z)), c, grid);
    };

    box(0.0f, -0.25f, 0.0f, 120.0f, 0.5f, 120.0f, 0.0f, {0.50f, 0.52f, 0.54f}, true);
    box(0.0f, 1.6f, 0.0f, 1.4f, 1.4f, 1.4f, spin, {0.90f, 0.42f, 0.22f});

    for (int i = 0; i < 12; ++i) {
        const float a = static_cast<float>(i) * 2.0f * gm::kPi / 12.0f;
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

}  // namespace game
