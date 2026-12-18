#pragma once
// Axis-aligned box collision, rays and player movement. Portable, no allocations.
#include <algorithm>
#include <cmath>
#include <vector>

#include "game/Math.h"

namespace game {

using render::Float3;

struct Aabb {
    float x0, y0, z0, x1, y1, z1;
};

struct RayHit {
    float t = 0;
    int axis = 1;      // axis of the surface normal (0 x, 1 y, 2 z)
    float sign = 1.0f;  // direction of the normal along that axis
};

// Slab test. Returns false when the ray starts inside the box (such hits are ignored).
inline bool RayAabb(Float3 o, Float3 d, const Aabb& b, float maxT, RayHit& out) {
    float tmin = 0.0f, tmax = maxT;
    int axis = -1;
    float sgn = 1.0f;
    const float oo[3] = {o.x, o.y, o.z}, dd[3] = {d.x, d.y, d.z};
    const float lo[3] = {b.x0, b.y0, b.z0}, hi[3] = {b.x1, b.y1, b.z1};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(dd[i]) < 1e-8f) {
            if (oo[i] < lo[i] || oo[i] > hi[i]) return false;
            continue;
        }
        const float inv = 1.0f / dd[i];
        float t1 = (lo[i] - oo[i]) * inv, t2 = (hi[i] - oo[i]) * inv;
        float s = -1.0f;
        if (t1 > t2) {
            std::swap(t1, t2);
            s = 1.0f;
        }
        if (t1 > tmin) {
            tmin = t1;
            axis = i;
            sgn = s;
        }
        tmax = std::min(tmax, t2);
        if (tmin > tmax) return false;
    }
    if (axis < 0) return false;
    out.t = tmin;
    out.axis = axis;
    out.sign = sgn;
    return true;
}

constexpr float kRadius = 0.32f;
constexpr float kHeight = 1.75f;
constexpr float kEyeHeight = 1.62f;
constexpr float kStep = 0.45f;      // highest ledge walked up without jumping
constexpr float kGravity = 22.0f;
constexpr float kJumpSpeed = 7.0f;  // about 1.1 m jump height

struct Body {
    float x = 0, y = 0, z = 0;  // feet
    float vy = 0;
    bool onGround = true;
};

inline bool Blocked(const std::vector<Aabb>& solids, float px, float py, float pz) {
    for (const Aabb& b : solids) {
        if (b.y1 <= py + kStep) continue;       // low enough to step onto
        if (b.y0 >= py + kHeight) continue;     // overhead
        const float cx = std::clamp(px, b.x0, b.x1), cz = std::clamp(pz, b.z0, b.z1);
        const float dx = px - cx, dz = pz - cz;
        if (dx * dx + dz * dz < kRadius * kRadius) return true;
    }
    return false;
}

inline float GroundAt(const std::vector<Aabb>& solids, float px, float py, float pz) {
    float g = 0.0f;
    for (const Aabb& b : solids) {
        if (b.y1 > py + kStep) continue;
        if (px < b.x0 - 0.15f || px > b.x1 + 0.15f || pz < b.z0 - 0.15f || pz > b.z1 + 0.15f) continue;
        g = std::max(g, b.y1);
    }
    return g;
}

// Moves by a world-space velocity (m/s) with the same collision rules as the player. A blocked axis zeroes
// that velocity component so the body slides along walls.
inline void MoveBody(Body& b, const std::vector<Aabb>& solids, float dt, float& vx, float& vz, bool jump) {
    const float dx = vx * dt, dz = vz * dt;
    if (!Blocked(solids, b.x + dx, b.y, b.z)) b.x += dx;
    else vx = 0.0f;
    if (!Blocked(solids, b.x, b.y, b.z + dz)) b.z += dz;
    else vz = 0.0f;

    if (jump && b.onGround) {
        b.vy = kJumpSpeed;
        b.onGround = false;
    }
    b.vy -= kGravity * dt;
    b.y += b.vy * dt;
    const float g = GroundAt(solids, b.x, b.y, b.z);
    if (b.y <= g) {
        b.y = g;
        if (b.vy < 0.0f) b.vy = 0.0f;
        b.onGround = true;
    } else {
        b.onGround = false;
    }
}

// moveX: strafe right, moveZ: forward (-1..1). speed in m/s.
inline void StepBody(Body& b, const std::vector<Aabb>& solids, float dt, float yaw, float moveX, float moveZ, bool jump,
                     float speed) {
    const float len = std::sqrt(moveX * moveX + moveZ * moveZ);
    if (len > 1.0f) {
        moveX /= len;
        moveZ /= len;
    }
    const float s = std::sin(yaw), c = std::cos(yaw);
    float vx = (moveZ * s + moveX * c) * speed;
    float vz = (moveZ * c - moveX * s) * speed;
    MoveBody(b, solids, dt, vx, vz, jump);
}

// True when nothing solid lies between the two points.
inline bool LineOfSight(const std::vector<Aabb>& solids, Float3 a, Float3 b) {
    const Float3 d = gm::Sub(b, a);
    const float dist = std::sqrt(gm::Dot(d, d));
    if (dist < 1e-4f) return true;
    const Float3 dir{d.x / dist, d.y / dist, d.z / dist};
    RayHit h;
    for (const Aabb& box : solids)
        if (RayAabb(a, dir, box, dist - 0.05f, h)) return false;
    return true;
}

}  // namespace game
