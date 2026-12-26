#include "game/BotModel.h"

#include <algorithm>
#include <cmath>

namespace game {

namespace {

Float3 Add(Float3 a, Float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 Mulf(Float3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Len(Float3 a) { return std::sqrt(gm::Dot(a, a)); }
Float3 Lerp(Float3 a, Float3 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }
float Smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Look {
    Float3 shirt, pants, vest, gear, headgear, skin, boots, glove, accent;
    bool helmet;
};

const Look kLooks[2] = {
    // terrorist: sand shirt, dark vest, black balaclava, light scarf
    {{0.34f, 0.30f, 0.20f}, {0.22f, 0.20f, 0.16f}, {0.17f, 0.15f, 0.12f}, {0.22f, 0.19f, 0.13f}, {0.07f, 0.07f, 0.08f},
     {0.62f, 0.46f, 0.36f}, {0.10f, 0.08f, 0.06f}, {0.08f, 0.08f, 0.08f}, {0.66f, 0.62f, 0.52f}, false},
    // special forces: navy fatigues, plate carrier, helmet and goggles
    {{0.14f, 0.17f, 0.24f}, {0.12f, 0.14f, 0.20f}, {0.10f, 0.11f, 0.14f}, {0.13f, 0.15f, 0.12f}, {0.17f, 0.20f, 0.23f},
     {0.55f, 0.42f, 0.34f}, {0.06f, 0.06f, 0.07f}, {0.06f, 0.06f, 0.07f}, {0.20f, 0.42f, 0.52f}, true},
};

struct Builder {
    BotRig& rig;
    int bone = kBonePelvis;
    // Rigid frame `f` (rotation + translation). Box centred at `c` (frame space) with size `s`.
    void Box(const Mat4& f, Float3 c, Float3 s, Float3 color, int seg) {
        BotBox b;
        b.world = gm::Mul(gm::Mul(gm::Scaling(s.x, s.y, s.z), gm::Translation(c.x, c.y, c.z)), f);
        b.color = color;
        b.seg = seg;
        b.bone = bone;
        b.center = gm::TransformPoint(f, c);
        b.ax[0] = gm::Normalize({f.m[0], f.m[1], f.m[2]});
        b.ax[1] = gm::Normalize({f.m[4], f.m[5], f.m[6]});
        b.ax[2] = gm::Normalize({f.m[8], f.m[9], f.m[10]});
        b.half = Mulf(s, 0.5f);
        rig.boxes.push_back(b);
    }
    // Box between two points (limb segment). Width across x, depth across y of the limb frame.
    void Limb(Float3 p0, Float3 p1, float w, float d, Float3 hint, Float3 color, int seg) {
        const Float3 dv = gm::Sub(p1, p0);
        const float len = Len(dv);
        if (len < 1e-4f) return;
        Float3 dir = Mulf(dv, 1.0f / len);
        if (std::fabs(gm::Dot(dir, hint)) > 0.95f) hint = {1, 0, 0};
        const Mat4 f = gm::CameraToWorld(p0, dir, hint);
        Box(f, {0, 0, len * 0.5f}, {w, d, len + 0.02f}, color, seg);
    }
};

// Two-bone IK: elbow/knee position for a chain s -> t with bone lengths l1, l2; the bend points toward `pole`.
Float3 Ik2(Float3 s, Float3& t, float l1, float l2, Float3 pole) {
    Float3 d = gm::Sub(t, s);
    float dist = Len(d);
    if (dist < 1e-4f) return s;
    const Float3 dir = Mulf(d, 1.0f / dist);
    dist = std::clamp(dist, std::fabs(l1 - l2) + 0.01f, l1 + l2 - 0.002f);
    t = Add(s, Mulf(dir, dist));
    const float a = (l1 * l1 - l2 * l2 + dist * dist) / (2.0f * dist);
    const float h = std::sqrt(std::max(0.0f, l1 * l1 - a * a));
    Float3 pp = gm::Sub(pole, Mulf(dir, gm::Dot(pole, dir)));
    pp = gm::Normalize(pp);
    return Add(Add(s, Mulf(dir, a)), Mulf(pp, h));
}

Float3 FootPos(float phase, float side, float amp, float lift) {
    float t = phase / (2.0f * gm::kPi);
    t -= std::floor(t);
    float z, y = 0.0f;
    if (t < 0.6f) {
        z = amp * (1.0f - 2.0f * (t / 0.6f));
    } else {
        const float u = (t - 0.6f) / 0.4f;
        z = -amp + 2.0f * amp * Smooth(u);
        y = lift * std::sin(gm::kPi * u);
    }
    return {side * 0.105f, y, z};
}

}  // namespace

void BuildBot(const BotPoseIn& in, BotRig& rig) {
    rig.boxes.clear();
    Builder B{rig};
    const Look& L = kLooks[in.team & 1];
    const float death = std::clamp(in.death, 0.0f, 1.0f);
    const float dd = in.deathDir >= 0.0f ? 1.0f : -1.0f;
    const float dA = Smooth(death / 0.40f);               // knees give way
    const float dB = Smooth((death - 0.25f) / 0.75f);     // the body topples and goes slack
    const float sp = death > 0.0f ? 0.0f : std::clamp(in.speed / 2.4f, 0.0f, 1.2f);  // 0 standing .. 1 patrol pace
    const float amp = sp * 0.30f;
    const float lift = 0.05f + 0.07f * sp;

    // ---- pelvis and legs ----
    const float bob = sp * 0.035f * std::fabs(std::sin(in.phase));
    const float sitK = death > 0.0f ? std::clamp(in.sit, 0.0f, 1.0f) : 0.0f;
    const float hipEnd = (dd > 0.0f ? 0.135f : 0.245f) * (1.0f - sitK) + 0.13f * sitK;
    const float crouch = death > 0.0f ? 0.0f : std::clamp(in.crouch, 0.0f, 1.0f);
    const float hipY = 0.965f - bob - 0.465f * dA - (0.50f - hipEnd) * dB - 0.40f * Smooth(crouch);
    const Mat4 pelvisF = gm::Translation(0, hipY, 0);
    B.Box(pelvisF, {0, 0.02f, 0}, {0.34f, 0.20f, 0.22f}, L.pants, kSegPelvis);
    B.Box(pelvisF, {0, 0.10f, 0}, {0.36f, 0.06f, 0.24f}, {0.15f, 0.11f, 0.08f}, kSegGear);  // belt
    for (int side = -1; side <= 1; side += 2) {
        const float s = static_cast<float>(side);
        const int thigh = side < 0 ? kSegThighL : kSegThighR, shin = side < 0 ? kSegShinL : kSegShinR;
        const Float3 hip{s * 0.10f, hipY - 0.04f, 0};
        const float ph = in.phase + (side < 0 ? 0.0f : gm::kPi);
        Float3 foot = FootPos(ph, s, amp, lift);
        if (death > 0.0f) {  // feet stay planted while the knees buckle, then slide out and splay as the body drops
            const float rest = side < 0 ? 0.72f : 0.48f;
            const Float3 endLie{s * (side < 0 ? 0.17f : 0.24f), 0.07f, -dd * rest};
            const Float3 endSit{s * (side < 0 ? 0.20f : 0.30f), 0.07f, side < 0 ? 0.52f : 0.70f};  // legs sprawled out in front
            const Float3 endFoot = Lerp(endLie, endSit, sitK);
            foot = Lerp({s * 0.105f, 0.0f, 0.0f}, endFoot, dB);
            foot.z += in.writhe * 0.12f * std::sin(in.writhePhase * 1.6f + s * 1.7f);
            foot.y += in.writhe * 0.06f * std::fabs(std::sin(in.writhePhase * 1.1f + s));
        }
        Float3 ankle = Add(foot, {0, 0.085f, -0.01f});
        const Float3 poleEnd = Lerp({s * 0.5f, 1.0f, 0.0f}, {s * 0.12f, 1.0f, 0.15f}, sitK);  // knees up when sitting
        const Float3 pole = death > 0.0f ? Lerp({0, 0.25f, 1.0f}, poleEnd, dB) : Float3{0, 0.25f, 1.0f};
        const Float3 knee = Ik2(hip, ankle, 0.43f, 0.43f, pole);
        rig.joint[side < 0 ? kJHipL : kJHipR] = hip;
        rig.joint[side < 0 ? kJKnL : kJKnR] = knee;
        rig.joint[side < 0 ? kJAnL : kJAnR] = ankle;
        B.bone = side < 0 ? kBoneThL : kBoneThR;
        B.Limb(hip, knee, 0.155f, 0.165f, {1, 0, 0}, L.pants, thigh);
        B.bone = side < 0 ? kBoneShinL : kBoneShinR;
        B.Limb(knee, ankle, 0.125f, 0.130f, {1, 0, 0}, L.pants, shin);
        if (!in.lod) {
            B.Box(gm::Translation(ankle.x, ankle.y, ankle.z), {0, -0.03f, 0.05f}, {0.125f, 0.12f, 0.30f}, L.boots, shin);
            B.Box(gm::Translation(knee.x, knee.y, knee.z), {0, 0, 0.07f}, {0.13f, 0.12f, 0.06f}, L.gear, kSegGear);  // knee pad
        } else {
            B.Box(gm::Translation(ankle.x, ankle.y, ankle.z), {0, -0.03f, 0.05f}, {0.125f, 0.12f, 0.30f}, L.boots, shin);
        }
    }

    // ---- torso ----
    B.bone = kBoneTorso;
    float lean = 0.05f + 0.05f * sp + 0.07f * in.aim - 0.35f * in.flinch;
    if (death > 0.0f) {
        const float leanLie = dd * (0.30f * dA + 1.20f * dB);
        const float leanSit = 0.22f * dA * (1.0f - dB) - 0.12f * dB;  // folds forward as the knees go, then slumps back onto the wall
        lean = lean * (1.0f - dA) + leanLie * (1.0f - sitK) + leanSit * sitK;
    }
    if (death > 0.0f) lean += in.writhe * 0.07f * std::sin(in.writhePhase * 0.9f);
    lean += 0.30f * Smooth(crouch);
    if (in.grab == 4) lean += 0.40f * in.grabAmt;
    if (in.grab == 1) lean += 0.18f * in.grabAmt;
    const Mat4 T = gm::Mul(gm::RotationX(lean), gm::Translation(0, hipY + 0.09f, 0));
    B.Box(T, {0, 0.22f, 0}, {0.40f, 0.44f, 0.24f}, L.shirt, kSegTorso);
    B.Box(T, {0, 0.26f, 0.135f}, {0.34f, 0.34f, 0.055f}, L.vest, kSegTorso);   // front plate
    if (!in.backOpen) B.Box(T, {0, 0.26f, -0.135f}, {0.34f, 0.34f, 0.055f}, L.vest, kSegTorso);  // back plate
    B.Box(T, {0, 0.405f, 0}, {0.46f, 0.06f, 0.26f}, L.vest, kSegTorso);        // shoulder yoke
    if (!in.lod) {
        for (int k = -1; k <= 1; ++k)
            B.Box(T, {0.10f * static_cast<float>(k), 0.06f, 0.18f}, {0.08f, 0.11f, 0.05f}, L.gear, kSegTorso);  // mag pouches
        if (!in.backOpen) B.Box(T, {0, 0.22f, -0.26f}, {0.28f, 0.34f, 0.14f}, L.gear, kSegGear);                                   // backpack
    }

    // ---- head ----
    B.bone = kBoneTorso;
    const float headX = (dd * 0.35f * (1.0f - sitK) + 0.75f * sitK) * dB;  // sitting: chin drops onto the chest
    const float headZ = (0.35f * dd * (1.0f - sitK) + 0.30f * sitK) * dB;
    const Mat4 H = gm::Mul(gm::Mul(gm::RotationX(headX), gm::Mul(gm::RotationZ(headZ), gm::Translation(0, 0.64f, 0.015f))), T);
    B.Box(T, {0, 0.50f, 0.0f}, {0.125f, 0.15f, 0.125f}, L.skin, kSegTorso);  // neck: stays on the body when the head goes
    B.Box(T, {0, 0.445f, 0.0f}, {0.21f, 0.03f, 0.17f}, L.accent, kSegTorso);   // collar
    B.bone = kBoneHead;
    rig.joint[kJPelvis] = {0, hipY, 0};
    rig.joint[kJChest] = gm::TransformPoint(T, {0, 0.42f, 0});
    rig.joint[kJHead] = gm::TransformPoint(H, {0, 0, 0});
    if (L.helmet) {
        B.Box(H, {0, 0, 0}, {0.19f, 0.23f, 0.21f}, L.skin, kSegHead);
        B.Box(H, {0, 0.095f, 0}, {0.24f, 0.12f, 0.27f}, L.headgear, kSegHead);        // helmet shell
        B.Box(H, {0, 0.03f, 0.105f}, {0.20f, 0.065f, 0.03f}, {0.05f, 0.05f, 0.06f}, kSegHead);  // goggles
        B.Box(H, {0, 0.03f, 0.122f}, {0.17f, 0.04f, 0.01f}, L.accent, kSegHead);      // lens
        B.Box(H, {0, -0.07f, 0.105f}, {0.17f, 0.08f, 0.03f}, L.vest, kSegHead);       // lower face cover
    } else {
        B.Box(H, {0, 0, 0}, {0.19f, 0.23f, 0.21f}, L.headgear, kSegHead);             // balaclava
        B.Box(H, {0, 0.035f, 0.107f}, {0.15f, 0.045f, 0.015f}, L.skin, kSegHead);     // eye slit
    }

    // ---- weapon and arms ----
    // gun frame: lerp between low ready (across the chest, muzzle down) and shouldered
    const float a = Smooth(in.aim);
    const Float3 gunLow{0.10f, 0.10f, 0.26f}, gunHigh{0.135f, 0.31f, 0.30f};
    const Float3 gp = Lerp(gunLow, gunHigh, a);
    const float pitch = 0.95f * (1.0f - a);
    const float yawG = -0.10f;
    Mat4 G = gm::Mul(gm::Mul(gm::RotationX(pitch), gm::RotationY(yawG)), gm::Mul(gm::Translation(gp.x, gp.y, gp.z), T));
    // limp arms: grip lets go, the rifle drops and the hands end up on the ground
    const float wd = std::max(Smooth((death - 0.12f) / 0.55f), Smooth(in.grabAmt * 1.4f));
    Float3 limpR{0.34f, 0.06f, 0.0f}, limpL{-0.40f, 0.06f, 0.0f};
    if (death > 0.0f || in.grabAmt > 0.0f) {
        const Float3 shR = gm::TransformPoint(T, {0.255f, 0.42f, 0});
        const Float3 shL = gm::TransformPoint(T, {-0.255f, 0.42f, 0});
        limpR = {shR.x + 0.30f, 0.06f, shR.z + dd * 0.30f};
        limpL = {shL.x - 0.34f, 0.06f, shL.z + dd * 0.12f - 0.10f};
        if (sitK > 0.0f) {  // hands rest on the floor beside the hips
            limpR = Lerp(limpR, {0.34f, 0.06f, 0.34f}, sitK);
            limpL = Lerp(limpL, {-0.34f, 0.06f, 0.18f}, sitK);
        }
        const Mat4 Gd = gm::Mul(gm::RotationY(0.9f + (dd < 0.0f ? 2.2f : 0.0f)), gm::Translation(limpR.x + 0.05f, 0.05f, limpR.z));
        Mat4 Gm = G;
        for (int i = 0; i < 16; ++i) Gm.m[i] = G.m[i] + (Gd.m[i] - G.m[i]) * wd;
        // renormalise the rotation part after the blend
        Float3 ax = gm::Normalize({Gm.m[0], Gm.m[1], Gm.m[2]});
        Float3 az = gm::Normalize({Gm.m[8], Gm.m[9], Gm.m[10]});
        Float3 ay = gm::Normalize(gm::Cross(az, ax));
        az = gm::Normalize(gm::Cross(ax, ay));
        Gm.m[0] = ax.x; Gm.m[1] = ax.y; Gm.m[2] = ax.z;
        Gm.m[4] = ay.x; Gm.m[5] = ay.y; Gm.m[6] = ay.z;
        Gm.m[8] = az.x; Gm.m[9] = az.y; Gm.m[10] = az.z;
        G = Gm;
    }
    rig.gun = G;
    rig.neck = T;

    Float3 rHand = gm::TransformPoint(G, {0.0f, -0.02f, 0.0f});
    Float3 lHand = gm::TransformPoint(G, {-0.01f, -0.035f, 0.25f});
    if (death > 0.0f) {
        const float w = in.writhe;
        const float ph = in.writhePhase;
        limpR.x += w * 0.18f * std::sin(ph * 1.7f);
        limpR.z += w * 0.22f * std::sin(ph * 1.3f + 1.0f);
        limpR.y += w * 0.12f * std::fabs(std::sin(ph * 1.5f));
        limpL.x -= w * 0.18f * std::sin(ph * 1.4f + 2.0f);
        limpL.z += w * 0.22f * std::sin(ph * 1.9f);
        limpL.y += w * 0.12f * std::fabs(std::sin(ph * 1.1f + 1.0f));
        rHand = Lerp(rHand, limpR, wd);
        lHand = Lerp(lHand, limpL, wd);
    }
    if (in.grab != 0 && in.grabAmt > 0.0f) {  // hands go to the wound
        const float ga = Smooth(in.grabAmt);
        const float gs = static_cast<float>(in.grabSide);
        Float3 tr = rHand, tl = lHand;
        if (in.grab == 1) {  // neck: both hands clamp the throat
            tr = gm::TransformPoint(T, {0.045f, 0.50f, 0.095f});
            tl = gm::TransformPoint(T, {-0.045f, 0.52f, 0.095f});
        } else if (in.grab == 2) {  // arm: the other hand squeezes the wounded upper arm, the hurt arm hangs
            const Float3 wound = gm::TransformPoint(T, {gs * 0.30f, 0.26f, 0.02f});
            const Float3 hang = gm::TransformPoint(T, {gs * 0.30f, -0.10f, 0.04f});
            (gs > 0 ? tr : tl) = hang;
            (gs > 0 ? tl : tr) = wound;
        } else if (in.grab == 3) {  // leg: both hands on the thigh
            tr = Add(Float3{gs * 0.13f, hipY - 0.16f, 0.12f}, {0.03f, 0, 0});
            tl = Add(Float3{gs * 0.13f, hipY - 0.10f, 0.12f}, {-0.03f, 0, 0});
        } else {  // belly
            tr = gm::TransformPoint(T, {0.07f, 0.12f, 0.19f});
            tl = gm::TransformPoint(T, {-0.07f, 0.10f, 0.19f});
        }
        rHand = Lerp(rHand, tr, ga);
        lHand = Lerp(lHand, tl, ga);
    }
    for (int side = -1; side <= 1; side += 2) {
        const float s = static_cast<float>(side);
        const Float3 shoulder = gm::TransformPoint(T, {s * 0.255f, 0.42f, 0});
        Float3 hand = side < 0 ? lHand : rHand;
        const Float3 pole{s * 0.6f, -1.0f, -0.2f};
        const Float3 elbow = Ik2(shoulder, hand, 0.28f, 0.27f, pole);
        const int up = side < 0 ? kSegArmUL : kSegArmUR, fo = side < 0 ? kSegArmFL : kSegArmFR;
        rig.joint[side < 0 ? kJShL : kJShR] = shoulder;
        rig.joint[side < 0 ? kJElL : kJElR] = elbow;
        rig.joint[side < 0 ? kJHaL : kJHaR] = hand;
        B.bone = side < 0 ? kBoneUaL : kBoneUaR;
        B.Limb(shoulder, elbow, 0.105f, 0.105f, {0, 1, 0}, L.shirt, up);
        B.bone = side < 0 ? kBoneFaL : kBoneFaR;
        B.Limb(elbow, hand, 0.095f, 0.095f, {0, 1, 0}, L.shirt, fo);
        if (!in.lod) B.Box(gm::Translation(hand.x, hand.y, hand.z), {0, 0, 0.0f}, {0.09f, 0.09f, 0.10f}, L.glove, fo);
    }
}

Mat4 LimbMatrix(Float3 p0, Float3 p1, float w, float d, Float3 hint) {
    const Float3 dv = gm::Sub(p1, p0);
    const float len = Len(dv);
    if (len < 1e-5f) return gm::Scaling(0, 0, 0);
    const Float3 dir = Mulf(dv, 1.0f / len);
    if (std::fabs(gm::Dot(dir, hint)) > 0.95f) hint = {1, 0, 0};
    const Mat4 f = gm::CameraToWorld(p0, dir, hint);
    return gm::Mul(gm::Mul(gm::Scaling(w, d, len + 0.02f), gm::Translation(0, 0, len * 0.5f)), f);
}

bool CastOnBot(const BotRig& rig, Float3 origin, Float3 dir, int& boxIndex, Float3& unit) {
    float best = 1.5f;
    int bi = -1;
    for (size_t i = 0; i < rig.boxes.size(); ++i) {
        const BotBox& b = rig.boxes[i];
        if (b.seg == kSegGear) continue;
        const Float3 rel = gm::Sub(origin, b.center);
        const float half[3] = {b.half.x, b.half.y, b.half.z};
        float lo = 0.0f, hi = best;
        for (int a = 0; a < 3 && lo <= hi; ++a) {  // slabs, in the box's own frame
            const float o = gm::Dot(rel, b.ax[a]), d = gm::Dot(dir, b.ax[a]);
            if (std::fabs(d) < 1e-6f) {
                if (std::fabs(o) > half[a]) hi = -1.0f;
                continue;
            }
            const float t0 = (-half[a] - o) / d, t1 = (half[a] - o) / d;
            lo = std::max(lo, std::min(t0, t1));
            hi = std::min(hi, std::max(t0, t1));
        }
        if (lo <= hi && lo < best) {
            best = lo;
            bi = static_cast<int>(i);
        }
    }
    if (bi < 0) return false;
    const BotBox& b = rig.boxes[static_cast<size_t>(bi)];
    const Float3 d = gm::Sub(Add(origin, Mulf(dir, best)), b.center);
    boxIndex = bi;
    unit = {gm::Dot(d, b.ax[0]) / (b.half.x * 2.0f), gm::Dot(d, b.ax[1]) / (b.half.y * 2.0f), gm::Dot(d, b.ax[2]) / (b.half.z * 2.0f)};
    return true;
}

bool LocateOnBot(const BotRig& rig, Float3 p, int& boxIndex, Float3& unit) {
    float best = 1e9f;
    int bi = -1;
    Float3 bu{};
    for (size_t i = 0; i < rig.boxes.size(); ++i) {
        const BotBox& b = rig.boxes[i];
        if (b.seg == kSegGear) continue;
        const Float3 d = gm::Sub(p, b.center);
        const Float3 u{gm::Dot(d, b.ax[0]) / (b.half.x * 2.0f), gm::Dot(d, b.ax[1]) / (b.half.y * 2.0f),
                       gm::Dot(d, b.ax[2]) / (b.half.z * 2.0f)};
        const float m = std::max({std::fabs(u.x), std::fabs(u.y), std::fabs(u.z)});
        if (m < best) {
            best = m;
            bi = static_cast<int>(i);
            bu = u;
        }
    }
    if (bi < 0 || best > 1.2f) return false;
    boxIndex = bi;
    unit = bu;
    return true;
}

}  // namespace game
