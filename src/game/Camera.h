#pragma once
#include <DirectXMath.h>
#include <cmath>

namespace game {

// First-person camera. Left-handed, +Y up, yaw 0 looks along +Z.
struct Camera {
    float yaw = 0.0f;    // radians
    float pitch = 0.0f;  // radians

    // Mouse look. 1.0 sensitivity = 0.022 degrees per mouse count.
    void Look(float dxCounts, float dyCounts, float sensitivity) {
        const float k = DirectX::XMConvertToRadians(0.022f) * sensitivity;
        yaw += dxCounts * k;
        pitch -= dyCounts * k;
        constexpr float kMaxPitch = DirectX::XMConvertToRadians(89.0f);
        if (pitch > kMaxPitch) pitch = kMaxPitch;
        if (pitch < -kMaxPitch) pitch = -kMaxPitch;
        if (yaw > DirectX::XM_PI) yaw -= DirectX::XM_2PI;
        if (yaw < -DirectX::XM_PI) yaw += DirectX::XM_2PI;
    }

    DirectX::XMVECTOR Forward() const {
        const float cp = std::cos(pitch);
        return DirectX::XMVectorSet(cp * std::sin(yaw), std::sin(pitch), cp * std::cos(yaw), 0.0f);
    }

    DirectX::XMMATRIX View(DirectX::FXMVECTOR eye) const {
        return DirectX::XMMatrixLookToLH(eye, Forward(), DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    }

    // hfovDeg is the horizontal FOV; the vertical FOV follows from the aspect ratio.
    static DirectX::XMMATRIX Projection(float hfovDeg, float aspect) {
        const float h = DirectX::XMConvertToRadians(hfovDeg);
        const float v = 2.0f * std::atan(std::tan(h * 0.5f) / aspect);
        return DirectX::XMMatrixPerspectiveFovLH(v, aspect, 0.05f, 500.0f);
    }
};

}  // namespace game
