// Verlet ragdoll for dead bots: joints as point masses, bones as sticks, collision with the floor and map boxes.
#include <algorithm>
#include <cmath>

#include "game/BotModel.h"

namespace game {
namespace {

Float3 Add(Float3 a, Float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 Mulf(Float3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Len(Float3 a) { return std::sqrt(gm::Dot(a, a)); }

// rigid = 1: the stick keeps its length; rigid = 0: only a minimum distance (stops joints folding through).
struct Stick { int a, b; int rigid; float frac; };
const Stick kSticks[] = {
    // trunk
    {kJPelvis, kJChest, 1, 1}, {kJChest, kJShL, 1, 1}, {kJChest, kJShR, 1, 1}, {kJShL, kJShR, 1, 1}, {kJPelvis, kJShL, 1, 1},
    {kJPelvis, kJShR, 1, 1}, {kJPelvis, kJHipL, 1, 1}, {kJPelvis, kJHipR, 1, 1}, {kJHipL, kJHipR, 1, 1}, {kJChest, kJHipL, 1, 1},
    {kJChest, kJHipR, 1, 1}, {kJChest, kJHead, 1, 1},
    // limbs
    {kJShL, kJElL, 1, 1}, {kJElL, kJHaL, 1, 1}, {kJShR, kJElR, 1, 1}, {kJElR, kJHaR, 1, 1}, {kJHipL, kJKnL, 1, 1},
    {kJKnL, kJAnL, 1, 1}, {kJHipR, kJKnR, 1, 1}, {kJKnR, kJAnR, 1, 1},
    // joint limits
    {kJPelvis, kJHead, 0, 0.88f}, {kJShL, kJHead, 0, 0.8f}, {kJShR, kJHead, 0, 0.8f}, {kJShL, kJHaL, 0, 0.45f},
    {kJShR, kJHaR, 0, 0.45f}, {kJHipL, kJAnL, 0, 0.45f}, {kJHipR, kJAnR, 0, 0.45f}, {kJChest, kJKnL, 0, 0.55f},
    {kJChest, kJKnR, 0, 0.55f}, {kJKnL, kJKnR, 0, 0.7f}, {kJAnL, kJAnR, 0, 0.6f}, {kJChest, kJElL, 0, 0.8f},
    {kJChest, kJElR, 0, 0.8f},
};
constexpr int kStickCount = static_cast<int>(sizeof(kSticks) / sizeof(kSticks[0]));
static_assert(kStickCount <= 40, "Ragdoll::len is too small");

const float kJointRadius[kJointCount] = {0.13f, 0.14f, 0.12f, 0.08f, 0.08f, 0.06f, 0.06f, 0.05f, 0.05f, 0.09f, 0.09f, 0.08f, 0.08f, 0.07f, 0.07f};
const float kJointMass[kJointCount] = {4.0f, 4.0f, 2.0f, 2.0f, 2.0f, 1.0f, 1.0f, 0.6f, 0.6f, 2.5f, 2.5f, 1.5f, 1.5f, 1.0f, 1.0f};

void Collide(Float3& p, Float3& q, float r, const std::vector<Aabb>& solids) {
    bool touch = false;
    if (p.y < r) {
        p.y = r;
        touch = true;
    }
    for (const Aabb& b : solids) {
        if (p.x <= b.x0 - r || p.x >= b.x1 + r || p.y <= b.y0 - r || p.y >= b.y1 + r || p.z <= b.z0 - r || p.z >= b.z1 + r) continue;
        // push out through the nearest face
        const float d[6] = {p.x - (b.x0 - r), (b.x1 + r) - p.x, p.y - (b.y0 - r), (b.y1 + r) - p.y, p.z - (b.z0 - r), (b.z1 + r) - p.z};
        int k = 3;
        for (int i = 0; i < 6; ++i)
            if (i != 2 && d[i] < d[k]) k = i;
        if (k == 0) p.x = b.x0 - r;
        if (k == 1) p.x = b.x1 + r;
        if (k == 3) p.y = b.y1 + r;
        if (k == 4) p.z = b.z0 - r;
        if (k == 5) p.z = b.z1 + r;
        touch = true;
    }
    if (touch) {  // friction: lose most of the sliding speed
        q.x += (p.x - q.x) * 0.35f;
        q.z += (p.z - q.z) * 0.35f;
        q.y += (p.y - q.y) * 0.5f;
    }
}

// Orthonormal frame from an origin, a primary axis (kept exact) and a hint for the second one.
Mat4 Frame(Float3 o, Float3 main, Float3 hint, Float3 alt) {
    const Float3 y = Len(main) > 1e-5f ? gm::Normalize(main) : Float3{0, 1, 0};
    if (std::fabs(gm::Dot(y, hint)) > 0.92f) hint = alt;
    const Float3 x = gm::Normalize(gm::Sub(hint, Mulf(y, gm::Dot(hint, y))));
    const Float3 z = gm::Cross(x, y);
    Mat4 m = gm::Translation(o.x, o.y, o.z);
    m.m[0] = x.x; m.m[1] = x.y; m.m[2] = x.z;
    m.m[4] = y.x; m.m[5] = y.y; m.m[6] = y.z;
    m.m[8] = z.x; m.m[9] = z.y; m.m[10] = z.z;
    return m;
}

void BoneFrames(const Float3* j, Mat4* f) {
    const Float3 up = gm::Sub(j[kJChest], j[kJPelvis]);
    const Float3 right = gm::Normalize(gm::Sub(j[kJShR], j[kJShL]));
    const Float3 hips = gm::Normalize(gm::Sub(j[kJHipR], j[kJHipL]));
    const Float3 fwd = gm::Normalize(gm::Cross(right, up));
    f[kBoneTorso] = Frame(j[kJPelvis], up, right, fwd);
    f[kBonePelvis] = Frame(j[kJPelvis], up, hips, fwd);
    f[kBoneHead] = Frame(j[kJChest], gm::Sub(j[kJHead], j[kJChest]), right, fwd);
    const int limb[8][3] = {{kBoneUaL, kJShL, kJElL}, {kBoneFaL, kJElL, kJHaL}, {kBoneUaR, kJShR, kJElR}, {kBoneFaR, kJElR, kJHaR},
                            {kBoneThL, kJHipL, kJKnL}, {kBoneShinL, kJKnL, kJAnL}, {kBoneThR, kJHipR, kJKnR}, {kBoneShinR, kJKnR, kJAnR}};
    for (const auto& l : limb) f[l[0]] = Frame(j[l[1]], gm::Sub(j[l[2]], j[l[1]]), right, fwd);
}

// Inverse of a rigid (rotation + translation) row-vector matrix.
Mat4 RigidInverse(const Mat4& m) {
    Mat4 r = gm::Translation(0, 0, 0);
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k) r.m[i * 4 + k] = m.m[k * 4 + i];
    for (int k = 0; k < 3; ++k) r.m[12 + k] = -(m.m[12] * r.m[k] + m.m[13] * r.m[4 + k] + m.m[14] * r.m[8 + k]);
    return r;
}

}  // namespace

void StartRagdoll(Ragdoll& r, const BotRig& rig, const Mat4& place) {
    for (int i = 0; i < kJointCount; ++i) r.p[i] = r.q[i] = r.prev[i] = gm::TransformPoint(place, rig.joint[i]);
    r.acc = 0;
    for (int i = 0; i < kStickCount; ++i) r.len[i] = Len(gm::Sub(r.p[kSticks[i].b], r.p[kSticks[i].a])) * kSticks[i].frac;
    r.still = 0;
    r.on = true;
}

void PushRagdoll(Ragdoll& r, Float3 at, Float3 vel, float dt) {
    for (int i = 0; i < kJointCount; ++i) {
        const float d = Len(gm::Sub(r.p[i], at));
        const float k = 0.25f + 1.1f * std::max(0.0f, 1.0f - d / 0.7f);
        r.q[i] = gm::Sub(r.q[i], Mulf(vel, k * dt));
    }
    r.still = 0;
}

void StepRagdoll(Ragdoll& r, const std::vector<Aabb>& solids, float dt) {
    if (!r.on) return;
    for (int i = 0; i < kJointCount; ++i) r.prev[i] = r.p[i];
    if (r.still > 1.0f) return;
    float moved = 0;
    Float3 start[kJointCount];
    for (int i = 0; i < kJointCount; ++i) {
        start[i] = r.p[i];
        Float3 v = Mulf(gm::Sub(r.p[i], r.q[i]), 0.985f);
        const float sp = Len(v);
        if (sp > 0.25f) v = Mulf(v, 0.25f / sp);  // never fast enough to tunnel through a wall
        r.q[i] = r.p[i];
        r.p[i] = Add(r.p[i], v);
        r.p[i].y -= 9.8f * dt * dt;
    }
    for (int it = 0; it < 8; ++it) {
        for (int s = 0; s < kStickCount; ++s) {
            const Stick& st = kSticks[s];
            const Float3 d = gm::Sub(r.p[st.b], r.p[st.a]);
            const float len = Len(d);
            if (len < 1e-5f || (!st.rigid && len >= r.len[s])) continue;
            const float ia = 1.0f / kJointMass[st.a], ib = 1.0f / kJointMass[st.b];
            const float k = (len - r.len[s]) / len / (ia + ib);
            r.p[st.a] = Add(r.p[st.a], Mulf(d, k * ia));
            r.p[st.b] = gm::Sub(r.p[st.b], Mulf(d, k * ib));
        }
        if (it % 2 == 1)
            for (int i = 0; i < kJointCount; ++i) Collide(r.p[i], r.q[i], kJointRadius[i], solids);
    }
    for (int i = 0; i < kJointCount; ++i) moved = std::max(moved, Len(gm::Sub(r.p[i], start[i])));
    r.still = moved < 0.004f ? r.still + dt : 0.0f;
}

void ApplyRagdoll(const Ragdoll& r, const Mat4& place, BotRig& rig) {
    const Mat4 toLocal = RigidInverse(place);
    Float3 now[kJointCount];
    const float t = std::clamp(r.acc * 64.0f, 0.0f, 1.0f);
    for (int i = 0; i < kJointCount; ++i) now[i] = gm::TransformPoint(toLocal, Add(r.prev[i], Mulf(gm::Sub(r.p[i], r.prev[i]), t)));
    Mat4 ref[kBoneCount], cur[kBoneCount], delta[kBoneCount];
    BoneFrames(rig.joint, ref);
    BoneFrames(now, cur);
    for (int i = 0; i < kBoneCount; ++i) delta[i] = gm::Mul(RigidInverse(ref[i]), cur[i]);
    for (BotBox& b : rig.boxes) {
        const Mat4& d = delta[b.bone];
        b.world = gm::Mul(b.world, d);
        const Float3 tip[3] = {Add(b.center, b.ax[0]), Add(b.center, b.ax[1]), Add(b.center, b.ax[2])};
        b.center = gm::TransformPoint(d, b.center);
        for (int k = 0; k < 3; ++k) b.ax[k] = gm::Sub(gm::TransformPoint(d, tip[k]), b.center);
    }
    rig.gun = gm::Mul(rig.gun, delta[kBoneFaR]);
    rig.neck = gm::Mul(rig.neck, delta[kBoneTorso]);
    for (int i = 0; i < kJointCount; ++i) rig.joint[i] = now[i];
}

}  // namespace game
