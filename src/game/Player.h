#pragma once
// Portable first-person player: touch-friendly look, move, jump. Left-handed, +Y up, yaw 0 looks along +Z.
#include <algorithm>
#include <cmath>

#include "game/Math.h"

namespace game {

struct Player {
    float x = 0.0f, z = -20.0f;
    float y = 0.0f;  // feet
    float vy = 0.0f;
    float yaw = 0.0f, pitch = 0.0f;  // radians
    static constexpr float kEye = 1.65f;
    static constexpr float kSpeed = 5.5f;  // m/s
    static constexpr float kGravity = 22.0f;
    static constexpr float kJump = 6.5f;
    static constexpr float kLimit = 28.2f;

    void Look(float dYaw, float dPitch) {
        yaw += dYaw;
        pitch = std::clamp(pitch + dPitch, -1.55f, 1.55f);
        if (yaw > gm::kPi) yaw -= 2.0f * gm::kPi;
        if (yaw < -gm::kPi) yaw += 2.0f * gm::kPi;
    }

    // moveX: strafe right, moveZ: forward, both -1..1.
    void Step(float dt, float moveX, float moveZ, bool jump) {
        const float len = std::sqrt(moveX * moveX + moveZ * moveZ);
        if (len > 1.0f) {
            moveX /= len;
            moveZ /= len;
        }
        const float s = std::sin(yaw), c = std::cos(yaw);
        x += (moveZ * s + moveX * c) * kSpeed * dt;
        z += (moveZ * c - moveX * s) * kSpeed * dt;
        x = std::clamp(x, -kLimit, kLimit);
        z = std::clamp(z, -kLimit, kLimit);

        if (jump && y <= 0.0f) vy = kJump;
        vy -= kGravity * dt;
        y += vy * dt;
        if (y < 0.0f) {
            y = 0.0f;
            vy = 0.0f;
        }
    }

    render::Float3 Eye() const { return {x, y + kEye, z}; }

    render::Float3 Forward() const {
        const float cp = std::cos(pitch);
        return {cp * std::sin(yaw), std::sin(pitch), cp * std::cos(yaw)};
    }

    render::Mat4 View() const { return gm::LookToLH(Eye(), Forward(), {0, 1, 0}); }
};

}  // namespace game
