#pragma once
// Small portable matrix helpers (no DirectXMath). Same conventions as the D3D11 backend:
// row-major storage, row vectors (v * M), left-handed, +Y up, clip depth 0..1.
#include <cmath>

#include "render/IRenderer.h"

namespace gm {

using render::Float3;
using render::Mat4;

constexpr float kPi = 3.14159265358979f;

inline Mat4 Identity() {
    return {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
}

// Row-vector convention: (v * A) * B == v * (A * B), so Mul(A, B) applies A first.
inline Mat4 Mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) s += a.m[i * 4 + k] * b.m[k * 4 + j];
            r.m[i * 4 + j] = s;
        }
    return r;
}

inline Mat4 Scaling(float x, float y, float z) {
    Mat4 r = Identity();
    r.m[0] = x;
    r.m[5] = y;
    r.m[10] = z;
    return r;
}

inline Mat4 Translation(float x, float y, float z) {
    Mat4 r = Identity();
    r.m[12] = x;
    r.m[13] = y;
    r.m[14] = z;
    return r;
}

// Rotation about +Y, same sign convention as XMMatrixRotationY.
inline Mat4 RotationY(float a) {
    const float c = std::cos(a), s = std::sin(a);
    Mat4 r = Identity();
    r.m[0] = c;
    r.m[2] = -s;
    r.m[8] = s;
    r.m[10] = c;
    return r;
}

inline Float3 Sub(Float3 a, Float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline float Dot(Float3 a, Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Float3 Cross(Float3 a, Float3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline Float3 Normalize(Float3 v) {
    const float l = std::sqrt(Dot(v, v));
    return l > 1e-8f ? Float3{v.x / l, v.y / l, v.z / l} : Float3{0, 0, 1};
}

// Equivalent of XMMatrixLookToLH.
inline Mat4 LookToLH(Float3 eye, Float3 dir, Float3 up) {
    const Float3 z = Normalize(dir);
    const Float3 x = Normalize(Cross(up, z));
    const Float3 y = Cross(z, x);
    Mat4 r{{x.x, y.x, z.x, 0, x.y, y.y, z.y, 0, x.z, y.z, z.z, 0, -Dot(x, eye), -Dot(y, eye), -Dot(z, eye), 1}};
    return r;
}

// Equivalent of XMMatrixPerspectiveFovLH (depth 0..1).
inline Mat4 PerspectiveFovLH(float fovY, float aspect, float zn, float zf) {
    const float h = 1.0f / std::tan(fovY * 0.5f);
    const float w = h / aspect;
    const float q = zf / (zf - zn);
    Mat4 r{};
    r.m[0] = w;
    r.m[5] = h;
    r.m[10] = q;
    r.m[11] = 1.0f;
    r.m[14] = -q * zn;
    return r;
}

// Horizontal FOV in degrees, like game::Camera::Projection.
inline Mat4 ProjectionH(float hfovDeg, float aspect) {
    const float h = hfovDeg * kPi / 180.0f;
    const float v = 2.0f * std::atan(std::tan(h * 0.5f) / aspect);
    return PerspectiveFovLH(v, aspect, 0.05f, 500.0f);
}

}  // namespace gm
