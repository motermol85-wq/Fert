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

const Look kLooks[3] = {
    // terrorist: sand shirt, dark vest, black balaclava, light scarf
    {{0.34f, 0.30f, 0.20f}, {0.22f, 0.20f, 0.16f}, {0.17f, 0.15f, 0.12f}, {0.22f, 0.19f, 0.13f}, {0.07f, 0.07f, 0.08f},
     {0.62f, 0.46f, 0.36f}, {0.10f, 0.08f, 0.06f}, {0.08f, 0.08f, 0.08f}, {0.66f, 0.62f, 0.52f}, false},
    // special forces: navy fatigues, plate carrier, helmet and goggles
    {{0.14f, 0.17f, 0.24f}, {0.12f, 0.14f, 0.20f}, {0.10f, 0.11f, 0.14f}, {0.13f, 0.15f, 0.12f}, {0.17f, 0.20f, 0.23f},
     {0.55f, 0.42f, 0.34f}, {0.06f, 0.06f, 0.07f}, {0.06f, 0.06f, 0.07f}, {0.20f, 0.42f, 0.52f}, true},
    // security guard: pale blue shirt, dark trousers, black cap, no armour
    {{0.43f, 0.54f, 0.68f}, {0.08f, 0.09f, 0.13f}, {0.43f, 0.54f, 0.68f}, {0.07f, 0.07f, 0.08f}, {0.05f, 0.06f, 0.10f},
     {0.64f, 0.47f, 0.37f}, {0.04f, 0.04f, 0.045f}, {0.64f, 0.47f, 0.37f}, {0.07f, 0.09f, 0.18f}, false},
};

using render::BoxShape;

struct Builder {
    BotRig& rig;
    bool far = false;  // far away: the trim is left out
    int bone = kBonePelvis;
    // Rigid frame `f` (rotation + translation). Box centred at `c` (frame space) with size `s`.
    void Box(const Mat4& f, Float3 c, Float3 s, Float3 color, int seg, BoxShape shape = BoxShape::Cube) {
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
        b.shape = shape;
        rig.boxes.push_back(b);
    }
    // A piece of trim: stitched on, strapped on, or a part of the face. `helmet`: lost with the helmet.
    void Trim(const Mat4& f, Float3 c, Float3 s, Float3 color, int seg, BoxShape shape = BoxShape::Cube, bool helmet = false, int eye = 0) {
        if (far) return;
        Box(f, c, s, color, seg, shape);
        rig.boxes.back().detail = true;
        rig.boxes.back().helmet = helmet;
        rig.boxes.back().eye = eye;
    }
    // Box between two points (limb segment). Width across x, depth across y of the limb frame.
    bool Limb(Float3 p0, Float3 p1, float w, float d, Float3 hint, Float3 color, int seg, BoxShape shape = BoxShape::Taper) {
        const Float3 dv = gm::Sub(p1, p0);
        const float len = Len(dv);
        if (len < 1e-4f) return false;
        Float3 dir = Mulf(dv, 1.0f / len);
        if (std::fabs(gm::Dot(dir, hint)) > 0.95f) hint = {1, 0, 0};
        const Mat4 f = gm::CameraToWorld(p0, dir, hint);
        Box(f, {0, 0, len * 0.5f}, {w, d, len + 0.02f}, color, seg, shape);
        return true;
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

// Where one foot is in the cycle: forward / back of the hip, off the ground, and how the boot is tipped (toe down +).
struct Foot {
    float z = 0, y = 0, pitch = 0;
};

Foot FootAt(float phase, const Gait& g, float move) {
    float t = phase / (2.0f * gm::kPi);
    t -= std::floor(t);
    Foot f;
    if (t < g.stance) {  // planted: lands on the heel, rolls over the sole, pushes off the toes
        const float u = t / g.stance;
        const float off = Smooth((u - 0.62f) / 0.38f);
        f.z = g.amp * (1.0f - 2.0f * u);
        f.y = 0.075f * off * move;
        f.pitch = (-0.28f * Smooth((0.18f - u) / 0.18f) + 0.55f * off) * move;
    } else {  // swinging through
        const float u = (t - g.stance) / (1.0f - g.stance);
        f.z = -g.amp + 2.0f * g.amp * Smooth(u);
        f.y = (0.075f * (1.0f - u) + g.lift * std::sin(gm::kPi * u)) * move;
        f.pitch = (0.55f * (1.0f - Smooth(u * 1.6f)) - 0.28f * Smooth((u - 0.6f) / 0.4f)) * move;
    }
    return f;
}

}  // namespace

Gait GaitOf(float speed, float crouch) {
    Gait g;
    const float sp = std::max(speed, 0.0f);
    const float move = std::clamp(sp / 0.6f, 0.0f, 1.0f);
    g.run = Smooth((sp - 2.7f) / 1.3f);
    g.stance = 0.60f - 0.22f * g.run;
    g.amp = std::min(0.13f + 0.095f * sp, 0.38f) * move * (1.0f - 0.3f * std::clamp(crouch, 0.0f, 1.0f));
    g.lift = 0.05f + 0.015f * std::min(sp, 5.0f) + 0.13f * g.run;
    g.rate = g.stance * sp / (2.0f * std::max(g.amp, 0.08f));
    return g;
}

float ShapeNarrow(render::BoxShape shape, const float u[3]) {
    if (shape == render::BoxShape::Taper) return 0.93f - 0.22f * u[2];
    if (shape == render::BoxShape::Chest) return 0.92f + 0.16f * u[1];
    return 1.0f;
}

const BotBox* EyeOf(const BotRig& rig, int side) {
    for (const BotBox& b : rig.boxes)
        if (b.eye == side + 1) return &b;
    return nullptr;
}

Float3 EyeHang(Float3 f) {
    const float into = std::min(0.0f, -f.y);  // the part of gravity that points into the face
    const Float3 d = gm::Normalize({-f.x * into + f.x * 0.35f, -1.0f - f.y * into + f.y * 0.35f, -f.z * into + f.z * 0.35f});
    return Mulf(d, 0.056f);
}

void BuildBot(const BotPoseIn& in, BotRig& rig) {
    rig.boxes.clear();
    Builder B{rig, in.lod};
    const Look& L = kLooks[std::clamp(in.team, 0, 2)];
    const bool guard = in.team == 2;
    auto shade = [](Float3 c, float k) { return Float3{c.x * k, c.y * k, c.z * k}; };
    const Float3 leather{0.15f, 0.11f, 0.08f}, black{0.045f, 0.045f, 0.05f}, metal{0.38f, 0.38f, 0.36f};
    const float death = std::clamp(in.death, 0.0f, 1.0f);
    const float dd = in.deathDir >= 0.0f ? 1.0f : -1.0f;
    const float dA = Smooth(death / 0.40f);               // knees give way
    const float dB = Smooth((death - 0.25f) / 0.75f);     // the body topples and goes slack
    const float crouch = death > 0.0f ? 0.0f : std::clamp(in.crouch, 0.0f, 1.0f);
    const float speed = death > 0.0f ? 0.0f : in.speed;
    const float move = std::clamp(speed / 0.6f, 0.0f, 1.0f);
    const Gait gait = GaitOf(speed, crouch);
    const float chairK = Smooth(in.chair), kneelK = Smooth(in.kneel), upK = Smooth(in.hands);
    float cyc = in.phase / (2.0f * gm::kPi);
    cyc -= std::floor(cyc);
    const Foot feet[2] = {FootAt(in.phase, gait, move), FootAt(in.phase + gm::kPi, gait, move)};

    // ---- pelvis and legs ----
    // walking is highest over the planted foot, running is lowest there
    const float bob = (0.016f * (1.0f - gait.run) - 0.040f * gait.run) * move * std::cos(4.0f * gm::kPi * (cyc - gait.stance * 0.5f));
    const float sitK = death > 0.0f ? std::clamp(in.sit, 0.0f, 1.0f) : 0.0f;
    const float hipEnd = (dd > 0.0f ? 0.135f : 0.245f) * (1.0f - sitK) + 0.13f * sitK;
    float hipY = 0.960f + bob - 0.465f * dA - (0.50f - hipEnd) * dB - 0.40f * Smooth(crouch);
    if (move > 0.0f)
        for (const Foot& f : feet) {  // the hips come down as far as a foot on the ground needs
            const float reach = 0.125f + f.y + std::sqrt(std::max(0.01f, 0.855f * 0.855f - f.z * f.z));
            const float onGround = Smooth(1.0f - (f.y - 0.075f) / 0.05f) * (f.y < 0.14f ? 1.0f : 0.0f);
            if (reach < hipY) hipY += (reach - hipY) * onGround;
        }
    hipY += (0.56f - hipY) * chairK;
    hipY += (0.545f - hipY) * kneelK;
    const float sway = -0.022f * (1.0f - gait.run) * move * std::cos(2.0f * gm::kPi * (cyc - gait.stance * 0.5f));
    const float twist = 0.10f * move * std::cos(2.0f * gm::kPi * cyc);  // the hip of the leading leg swings forward
    const Mat4 pelvisF = gm::Mul(gm::RotationY(twist), gm::Translation(sway, hipY, 0));
    B.Box(pelvisF, {0, 0.02f, 0}, {0.33f, 0.20f, 0.22f}, L.pants, kSegPelvis, BoxShape::Soft);
    B.Trim(pelvisF, {0, 0.10f, 0}, {0.355f, 0.055f, 0.237f}, leather, kSegGear, BoxShape::Soft);  // belt
    B.Trim(pelvisF, {0, 0.10f, 0.121f}, {0.052f, 0.038f, 0.008f}, metal, kSegGear);              // buckle
    if (guard) {  // a key ring and a torch on the belt
        B.Trim(pelvisF, {-0.150f, 0.045f, 0.095f}, {0.030f, 0.085f, 0.030f}, metal, kSegGear);
        B.Trim(pelvisF, {0.165f, 0.035f, 0.030f}, {0.045f, 0.150f, 0.045f}, black, kSegGear, BoxShape::Round);
    } else {
        for (float x : {-0.125f, 0.125f}) B.Trim(pelvisF, {x, 0.065f, 0.112f}, {0.064f, 0.092f, 0.045f}, L.gear, kSegGear, BoxShape::Soft);
        B.Trim(pelvisF, {0.06f, 0.07f, -0.128f}, {0.11f, 0.095f, 0.055f}, L.gear, kSegGear, BoxShape::Soft);  // canteen pouch
    }
    for (int side = -1; side <= 1; side += 2) {
        const float s = static_cast<float>(side);
        const int thigh = side < 0 ? kSegThighL : kSegThighR, shin = side < 0 ? kSegShinL : kSegShinR;
        const Float3 hip = gm::TransformPoint(pelvisF, {s * 0.10f, -0.04f, 0});
        Foot step = feet[side < 0 ? 0 : 1];
        Float3 foot{s * 0.105f, step.y, step.z};
        if (death > 0.0f) {  // feet stay planted while the knees buckle, then slide out and splay as the body drops
            const float rest = side < 0 ? 0.72f : 0.48f;
            const Float3 endLie{s * (side < 0 ? 0.17f : 0.24f), 0.07f, -dd * rest};
            const Float3 endSit{s * (side < 0 ? 0.20f : 0.30f), 0.07f, side < 0 ? 0.52f : 0.70f};  // legs sprawled out in front
            const Float3 endFoot = Lerp(endLie, endSit, sitK);
            foot = Lerp({s * 0.105f, 0.0f, 0.0f}, endFoot, dB);
            foot.z += in.writhe * 0.12f * std::sin(in.writhePhase * 1.6f + s * 1.7f);
            foot.y += in.writhe * 0.06f * std::fabs(std::sin(in.writhePhase * 1.1f + s));
        }
        foot = Lerp(foot, {s * 0.125f, 0.0f, 0.43f}, chairK);   // feet under the desk
        foot = Lerp(foot, {s * 0.12f, 0.045f, -0.39f}, kneelK);  // shins flat behind the knees
        Float3 ankle = Add(foot, {0, 0.085f, -0.01f});
        const Float3 poleEnd = Lerp({s * 0.5f, 1.0f, 0.0f}, {s * 0.12f, 1.0f, 0.15f}, sitK);  // knees up when sitting
        Float3 pole = death > 0.0f ? Lerp({0, 0.25f, 1.0f}, poleEnd, dB) : Float3{0, 0.25f, 1.0f};
        pole = Lerp(pole, {0.0f, 1.0f, 0.6f}, chairK);
        pole = Lerp(pole, {0.0f, -0.4f, 1.0f}, kneelK);
        const Float3 knee = Ik2(hip, ankle, 0.43f, 0.43f, pole);
        rig.joint[side < 0 ? kJHipL : kJHipR] = hip;
        rig.joint[side < 0 ? kJKnL : kJKnR] = knee;
        rig.joint[side < 0 ? kJAnL : kJAnR] = ankle;
        const Mat4 kneeF = gm::Translation(knee.x, knee.y, knee.z);
        B.bone = side < 0 ? kBoneThL : kBoneThR;
        B.Limb(hip, knee, 0.165f, 0.175f, {1, 0, 0}, L.pants, thigh);
        const Float3 mid = Lerp(hip, knee, 0.55f);
        B.Trim(gm::Translation(mid.x, mid.y, mid.z), {s * 0.072f, 0, 0.0f}, {0.035f, 0.13f, 0.095f}, shade(L.pants, 0.88f), thigh, BoxShape::Soft);
        B.Trim(gm::Translation(mid.x, mid.y, mid.z), {s * 0.090f, 0.052f, 0.0f}, {0.012f, 0.030f, 0.100f}, shade(L.pants, 0.70f), thigh);
        if (in.team == 1 && side > 0) {  // drop-leg holster with the pistol in it
            const Float3 h = Lerp(hip, knee, 0.34f);
            B.Trim(gm::Translation(h.x, h.y, h.z), {0.098f, -0.01f, 0.01f}, {0.045f, 0.155f, 0.085f}, black, thigh, BoxShape::Soft);
            B.Trim(gm::Translation(h.x, h.y, h.z), {0.104f, 0.082f, -0.012f}, {0.028f, 0.055f, 0.040f}, shade(black, 2.0f), thigh, BoxShape::Soft);
            B.Trim(gm::Translation(h.x, h.y, h.z), {0.0f, 0.055f, 0.0f}, {0.195f, 0.028f, 0.190f}, black, thigh, BoxShape::Soft);
        }
        B.bone = side < 0 ? kBoneShinL : kBoneShinR;
        B.Limb(knee, ankle, 0.140f, 0.148f, {1, 0, 0}, L.pants, shin);
        if (!guard) {  // knee pads
            B.Trim(kneeF, {0, -0.005f, 0.070f}, {0.125f, 0.125f, 0.062f}, L.gear, shin, BoxShape::Soft);
            B.Trim(kneeF, {0, -0.005f, 0.102f}, {0.085f, 0.075f, 0.016f}, shade(L.gear, 0.70f), shin, BoxShape::Soft);
        }
        // boot, tipped with the step
        const Mat4 bootF = gm::Mul(gm::RotationX(death > 0.0f ? 0.0f : step.pitch * (1.0f - chairK) * (1.0f - kneelK) + 2.62f * kneelK), gm::Translation(ankle.x, ankle.y, ankle.z));
        B.Box(bootF, {0, -0.028f, 0.040f}, {0.125f, 0.108f, 0.245f}, L.boots, shin, BoxShape::Soft);
        B.Trim(bootF, {0, 0.030f, -0.002f}, {0.145f, 0.070f, 0.150f}, shade(L.pants, 0.80f), shin, BoxShape::Soft);  // trouser cuff
        B.Trim(bootF, {0, -0.048f, 0.150f}, {0.118f, 0.068f, 0.075f}, shade(L.boots, 1.25f), shin, BoxShape::Soft);  // toe cap
        B.Trim(bootF, {0, -0.077f, 0.053f}, {0.134f, 0.022f, 0.280f}, black, shin);                                  // sole
        for (int k = 0; k < 3; ++k)  // laces
            B.Trim(bootF, {0, 0.028f, 0.076f + 0.026f * static_cast<float>(k)}, {0.062f, 0.008f, 0.010f},
                   shade(L.gear, 1.3f), shin);
    }

    // ---- torso ----
    B.bone = kBoneTorso;
    float lean = 0.05f + 0.05f * std::min(speed / 2.4f, 1.2f) + 0.17f * gait.run * move + 0.07f * in.aim - 0.35f * in.flinch;
    if (death > 0.0f) {
        const float leanLie = dd * (0.30f * dA + 1.20f * dB);
        const float leanSit = 0.22f * dA * (1.0f - dB) - 0.12f * dB;  // folds forward as the knees go, then slumps back onto the wall
        lean = lean * (1.0f - dA) + leanLie * (1.0f - sitK) + leanSit * sitK;
    }
    if (death > 0.0f) lean += in.writhe * 0.07f * std::sin(in.writhePhase * 0.9f);
    lean += 0.30f * Smooth(crouch);
    if (in.grab == 4) lean += 0.40f * in.grabAmt;
    if (in.grab == 1) lean += 0.18f * in.grabAmt;
    lean += (0.14f - lean) * chairK;
    // on his knees he bows and rises again as he begs
    lean += (0.08f + 0.20f * std::max(0.0f, std::sin(in.plead * 1.7f)) - lean) * kneelK;
    const Mat4 T = gm::Mul(gm::Mul(gm::RotationX(lean), gm::RotationY(-0.7f * twist)), gm::Translation(sway * 0.6f, hipY + 0.09f, 0));
    B.Box(T, {0, 0.095f, 0}, {0.345f, 0.21f, 0.225f}, L.shirt, kSegTorso, BoxShape::Soft);   // stomach
    B.Box(T, {0, 0.300f, 0}, {0.435f, 0.29f, 0.255f}, L.shirt, kSegTorso, BoxShape::Chest);  // chest
    B.Box(T, {0, 0.50f, 0.0f}, {0.122f, 0.155f, 0.122f}, L.skin, kSegTorso, BoxShape::Soft);  // neck: stays on the body when the head goes
    B.Box(T, {0, 0.448f, 0.0f}, {0.205f, 0.034f, 0.170f}, L.accent, kSegTorso, BoxShape::Soft);  // collar
    if (guard) {
        const Float3 gold{0.80f, 0.62f, 0.22f}, tie{0.06f, 0.07f, 0.14f};
        B.Trim(T, {0, 0.335f, 0.130f}, {0.044f, 0.190f, 0.010f}, tie, kSegTorso);
        B.Trim(T, {0, 0.440f, 0.118f}, {0.052f, 0.034f, 0.016f}, tie, kSegTorso, BoxShape::Soft);
        B.Trim(T, {-0.110f, 0.355f, 0.130f}, {0.052f, 0.062f, 0.008f}, gold, kSegTorso, BoxShape::Taper);  // badge
        B.Trim(T, {0.105f, 0.362f, 0.130f}, {0.088f, 0.026f, 0.006f}, {0.86f, 0.87f, 0.90f}, kSegTorso);    // name tag
        for (float x : {-0.112f, 0.112f}) {
            B.Trim(T, {x, 0.292f, 0.129f}, {0.108f, 0.012f, 0.008f}, shade(L.shirt, 0.72f), kSegTorso);       // pocket flaps
            B.Trim(T, {x * 1.35f, 0.446f, 0.0f}, {0.085f, 0.014f, 0.130f}, tie, kSegTorso, BoxShape::Soft);  // epaulettes
        }
        for (int k = 0; k < 4; ++k)  // buttons below the tie
            B.Trim(T, {0.030f, 0.045f + 0.058f * static_cast<float>(k), 0.115f}, {0.011f, 0.011f, 0.006f}, shade(L.shirt, 0.55f), kSegTorso);
    } else {
        B.Box(T, {0, 0.255f, 0.128f}, {0.325f, 0.31f, 0.062f}, L.vest, kSegTorso, BoxShape::Soft);  // front plate
        B.Box(T, {0, 0.408f, 0}, {0.445f, 0.068f, 0.250f}, L.vest, kSegTorso, BoxShape::Soft);      // shoulder yoke
        if (!in.backOpen) B.Box(T, {0, 0.26f, -0.132f}, {0.325f, 0.33f, 0.056f}, L.vest, kSegTorso, BoxShape::Soft);  // back plate
        B.Trim(T, {0, 0.165f, 0}, {0.410f, 0.085f, 0.236f}, shade(L.vest, 0.80f), kSegTorso, BoxShape::Soft);  // cummerbund
        for (float x : {-0.112f, 0.112f}) {
            B.Trim(T, {x, 0.447f, 0.004f}, {0.066f, 0.024f, 0.262f}, shade(L.vest, 0.75f), kSegTorso, BoxShape::Soft);  // shoulder straps
            B.Trim(T, {x, 0.385f, 0.162f}, {0.040f, 0.030f, 0.012f}, black, kSegTorso);                                 // their buckles
        }
        for (int k = -1; k <= 1; ++k) {  // magazine pouches with flaps
            const float x = 0.098f * static_cast<float>(k);
            B.Trim(T, {x, 0.135f, 0.180f}, {0.084f, 0.118f, 0.050f}, L.gear, kSegTorso, BoxShape::Soft);
            B.Trim(T, {x, 0.188f, 0.186f}, {0.088f, 0.032f, 0.056f}, shade(L.gear, 0.72f), kSegTorso, BoxShape::Soft);
            B.Trim(T, {x, 0.174f, 0.216f}, {0.018f, 0.018f, 0.006f}, black, kSegTorso);
        }
        B.Trim(T, {-0.105f, 0.325f, 0.175f}, {0.060f, 0.095f, 0.036f}, black, kSegTorso, BoxShape::Soft);  // radio
        B.Trim(T, {-0.127f, 0.430f, 0.170f}, {0.008f, 0.135f, 0.008f}, black, kSegTorso);                  // its antenna
        B.Trim(T, {0.085f, 0.335f, 0.162f}, {0.090f, 0.050f, 0.010f}, L.accent, kSegTorso);               // patch
        if (in.team == 0) {  // scarf knotted at the throat
            B.Trim(T, {0, 0.468f, 0.004f}, {0.175f, 0.055f, 0.170f}, shade(L.accent, 0.92f), kSegTorso, BoxShape::Soft);
            B.Trim(T, {0.038f, 0.425f, 0.128f}, {0.066f, 0.085f, 0.022f}, shade(L.accent, 0.82f), kSegTorso, BoxShape::Taper);
        }
        if (!in.backOpen) {  // backpack
            B.Trim(T, {0, 0.225f, -0.230f}, {0.275f, 0.320f, 0.135f}, L.gear, kSegGear, BoxShape::Soft);
            B.Trim(T, {0, 0.390f, -0.232f}, {0.288f, 0.075f, 0.148f}, shade(L.gear, 0.78f), kSegGear, BoxShape::Soft);
            B.Trim(T, {0, 0.165f, -0.302f}, {0.190f, 0.150f, 0.040f}, shade(L.gear, 0.88f), kSegGear, BoxShape::Soft);
            for (float x : {-0.160f, 0.160f}) B.Trim(T, {x, 0.170f, -0.222f}, {0.055f, 0.140f, 0.090f}, shade(L.gear, 0.90f), kSegGear, BoxShape::Soft);
        }

    }

    // ---- head ----
    const float headX = (dd * 0.35f * (1.0f - sitK) + 0.75f * sitK) * dB;  // sitting: chin drops onto the chest
    const float headZ = (0.35f * dd * (1.0f - sitK) + 0.30f * sitK) * dB;
    // begging: the chin comes up to look at you, and he shakes his head
    const float shake = (0.10f + 0.14f * in.talk) * std::sin(in.plead * 8.0f) * kneelK;
    const float nod = (-0.20f - 0.10f * std::sin(in.plead * 1.7f)) * kneelK;
    const Mat4 H = gm::Mul(gm::Mul(gm::Mul(gm::RotationX(headX + nod), gm::RotationY(0.7f * twist + shake)),
                                   gm::Mul(gm::RotationZ(headZ), gm::Translation(0, 0.64f, 0.015f))),
                           T);
    B.bone = kBoneHead;
    rig.joint[kJPelvis] = {sway, hipY, 0};
    rig.joint[kJChest] = gm::TransformPoint(T, {0, 0.42f, 0});
    rig.joint[kJHead] = gm::TransformPoint(H, {0, 0, 0});
    // the face: brows, the whites of the eyes, iris and pupil
    auto eyes = [&](float y, float z, float apart) {
        for (int side = 0; side < 2; ++side) {
            const float x = (side ? 1.0f : -1.0f) * apart;
            B.Trim(H, {x, y, z}, {0.034f, 0.021f, 0.008f}, {0.94f, 0.95f, 0.93f}, kSegHead, BoxShape::Soft, false, side + 1);
            B.Trim(H, {x * 0.95f, y - 0.001f, z + 0.0040f}, {0.015f, 0.017f, 0.004f},
                   in.team == 1 ? Float3{0.10f, 0.22f, 0.34f} : Float3{0.16f, 0.08f, 0.03f}, kSegHead, BoxShape::Cube, false, side + 3);
            B.Trim(H, {x * 0.95f, y - 0.001f, z + 0.0062f}, {0.0068f, 0.0085f, 0.002f}, {0.008f, 0.006f, 0.005f}, kSegHead, BoxShape::Cube, false,
                   side + 3);
            B.Trim(H, {x * 1.04f, y + 0.0185f, z - 0.001f}, {0.043f, 0.0095f, 0.009f}, {0.07f, 0.045f, 0.025f}, kSegHead);  // brow
        }
    };
    if (guard) {
        const Float3 hair{0.11f, 0.075f, 0.045f};
        B.Box(H, {0, 0, 0}, {0.19f, 0.23f, 0.21f}, L.skin, kSegHead, BoxShape::Soft);
        B.Box(H, {0, 0.095f, -0.004f}, {0.204f, 0.075f, 0.226f}, L.headgear, kSegHead, BoxShape::Soft);  // cap
        rig.boxes.back().helmet = true;
        B.Trim(H, {0, 0.076f, 0.136f}, {0.165f, 0.016f, 0.082f}, L.headgear, kSegHead, BoxShape::Soft, true);  // its peak
        B.Trim(H, {0, 0.097f, 0.112f}, {0.038f, 0.034f, 0.010f}, {0.80f, 0.62f, 0.22f}, kSegHead, BoxShape::Taper, true);
        B.Trim(H, {0, 0.020f, -0.096f}, {0.180f, 0.115f, 0.032f}, hair, kSegHead, BoxShape::Soft);
        for (float x : {-0.094f, 0.094f}) {
            B.Trim(H, {x, 0.040f, -0.030f}, {0.014f, 0.062f, 0.130f}, hair, kSegHead, BoxShape::Soft);
            B.Trim(H, {x * 1.04f, -0.004f, 0.002f}, {0.022f, 0.055f, 0.038f}, shade(L.skin, 0.92f), kSegHead, BoxShape::Soft);  // ears
        }
        eyes(0.012f, 0.1055f, 0.040f);
        B.Trim(H, {0, -0.020f, 0.110f}, {0.030f, 0.048f, 0.032f}, shade(L.skin, 1.04f), kSegHead, BoxShape::Soft);  // nose
        const float open = std::clamp(in.talk, 0.0f, 1.0f);
        B.Trim(H, {0, -0.060f - 0.012f * open, 0.106f}, {0.058f, 0.010f + 0.028f * open, 0.006f}, {0.16f, 0.04f, 0.04f}, kSegHead);  // mouth
        B.Trim(H, {0, -0.044f, 0.107f}, {0.080f, 0.013f, 0.008f}, hair, kSegHead);                                                  // moustache
    } else if (L.helmet) {
        B.Box(H, {0, 0, 0}, {0.19f, 0.23f, 0.21f}, L.skin, kSegHead, BoxShape::Soft);
        B.Box(H, {0, 0.092f, 0}, {0.245f, 0.122f, 0.275f}, L.headgear, kSegHead, BoxShape::Soft);  // helmet shell
        rig.boxes.back().helmet = true;
        B.Trim(H, {0, 0.152f, -0.006f}, {0.195f, 0.046f, 0.220f}, L.headgear, kSegHead, BoxShape::Soft, true);  // crown
        B.Trim(H, {0, 0.033f, 0}, {0.252f, 0.018f, 0.282f}, shade(L.headgear, 0.65f), kSegHead, BoxShape::Soft, true);  // rim
        for (float x : {-0.125f, 0.125f}) B.Trim(H, {x, 0.068f, -0.012f}, {0.014f, 0.028f, 0.140f}, black, kSegHead, BoxShape::Cube, true);  // rails
        // goggles pushed up onto the helmet
        B.Trim(H, {0, 0.083f, 0}, {0.251f, 0.016f, 0.281f}, black, kSegHead, BoxShape::Soft, true);
        B.Trim(H, {0, 0.084f, 0.140f}, {0.190f, 0.052f, 0.030f}, black, kSegHead, BoxShape::Soft, true);
        for (float x : {-0.046f, 0.046f}) B.Trim(H, {x, 0.084f, 0.155f}, {0.072f, 0.034f, 0.008f}, L.accent, kSegHead, BoxShape::Soft, true);
        B.Trim(H, {0, 0.135f, 0.136f}, {0.050f, 0.032f, 0.020f}, black, kSegHead, BoxShape::Cube, true);  // night-vision mount
        for (float x : {-0.108f, 0.108f}) {
            B.Trim(H, {x, -0.004f, -0.006f}, {0.036f, 0.090f, 0.078f}, shade(L.gear, 0.85f), kSegHead, BoxShape::Soft, true);  // ear defenders
            B.Trim(H, {x * 0.90f, -0.075f, 0.030f}, {0.008f, 0.095f, 0.022f}, black, kSegHead, BoxShape::Cube, true);        // chin strap
        }
        eyes(-0.001f, 0.1055f, 0.040f);
        B.Trim(H, {0, -0.020f, 0.108f}, {0.028f, 0.044f, 0.030f}, shade(L.skin, 1.04f), kSegHead, BoxShape::Soft);     // nose
        B.Trim(H, {0, -0.074f, 0.098f}, {0.172f, 0.078f, 0.034f}, shade(L.headgear, 1.25f), kSegHead, BoxShape::Soft);     // lower face cover
        B.Trim(H, {0, -0.062f, 0.116f}, {0.150f, 0.008f, 0.004f}, shade(L.headgear, 0.7f), kSegHead);
    } else {
        B.Box(H, {0, 0, 0}, {0.19f, 0.23f, 0.21f}, L.headgear, kSegHead, BoxShape::Soft);          // balaclava
        B.Box(H, {0, 0.036f, 0.103f}, {0.150f, 0.054f, 0.018f}, L.skin, kSegHead, BoxShape::Soft);  // eye slit
        eyes(0.035f, 0.1115f, 0.037f);
        B.Trim(H, {0, 0.004f, 0.108f}, {0.034f, 0.052f, 0.026f}, shade(L.headgear, 1.25f), kSegHead, BoxShape::Soft);  // nose under the cloth
        B.Trim(H, {0, -0.048f, 0.105f}, {0.066f, 0.010f, 0.006f}, shade(L.headgear, 0.45f), kSegHead);               // mouth
        B.Trim(H, {0, -0.092f, 0.082f}, {0.125f, 0.052f, 0.052f}, L.headgear, kSegHead, BoxShape::Soft);             // chin
        for (float x : {-0.096f, 0.096f}) B.Trim(H, {x, 0.008f, -0.004f}, {0.022f, 0.052f, 0.042f}, shade(L.headgear, 1.2f), kSegHead, BoxShape::Soft);
        B.Trim(H, {0, 0.078f, 0}, {0.196f, 0.012f, 0.216f}, shade(L.headgear, 1.6f), kSegHead, BoxShape::Soft);  // seam of the knit
    }

    // ---- weapon and arms ----
    // gun frame: lerp between low ready (across the chest, muzzle down) and shouldered
    const float a = Smooth(in.aim);
    const Float3 gunLow{0.10f, 0.10f, 0.26f}, gunHigh{0.135f, 0.31f, 0.30f};
    Float3 gp = Lerp(gunLow, gunHigh, a);
    const float swing = move * (1.0f - 0.6f * a);  // the rifle rides with the steps
    gp.x += 0.010f * swing * std::sin(2.0f * gm::kPi * cyc);
    gp.y += 0.014f * swing * std::sin(4.0f * gm::kPi * cyc);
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
    if (guard) {  // no rifle: arms at the sides, on the keyboard, or up in the air
        const float arm = 0.20f * move * std::sin(2.0f * gm::kPi * cyc);
        rHand = {0.315f, hipY - 0.01f, 0.03f - arm};
        lHand = {-0.315f, hipY - 0.01f, 0.03f + arm};
        const float type = 0.008f * std::sin(in.plead * 13.0f);
        rHand = Lerp(rHand, {0.22f, 0.825f + type, 0.55f}, chairK);
        lHand = Lerp(lHand, {-0.08f, 0.825f - type, 0.52f}, chairK);
        const float tr = 0.012f * std::sin(in.plead * 31.0f), wave = 0.030f * in.talk * std::sin(in.plead * 5.0f);
        rHand = Lerp(rHand, gm::TransformPoint(T, {0.335f + wave, 0.665f + tr, 0.085f}), upK);
        lHand = Lerp(lHand, gm::TransformPoint(T, {-0.335f + wave, 0.665f - tr, 0.085f}), upK);
    }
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
        const Float3 pole = Lerp({s * 0.6f, -1.0f, -0.2f}, {s * 1.0f, -0.6f, 0.1f}, upK);
        const Float3 elbow = Ik2(shoulder, hand, 0.28f, 0.27f, pole);
        const int up = side < 0 ? kSegArmUL : kSegArmUR, fo = side < 0 ? kSegArmFL : kSegArmFR;
        rig.joint[side < 0 ? kJShL : kJShR] = shoulder;
        rig.joint[side < 0 ? kJElL : kJElR] = elbow;
        rig.joint[side < 0 ? kJHaL : kJHaR] = hand;
        B.bone = side < 0 ? kBoneUaL : kBoneUaR;
        B.Limb(shoulder, elbow, 0.118f, 0.118f, {0, 1, 0}, L.shirt, up);
        const Float3 cap = Lerp(shoulder, elbow, 0.06f), arm = Lerp(shoulder, elbow, 0.42f);
        B.Trim(gm::Translation(cap.x, cap.y, cap.z), {0, 0, 0}, {0.128f, 0.120f, 0.136f}, L.shirt, up, BoxShape::Round);
        B.Trim(gm::Translation(arm.x, arm.y, arm.z), {s * 0.056f, 0, 0}, {0.014f, 0.062f, 0.062f}, L.accent, up, BoxShape::Soft);  // team badge
        B.bone = side < 0 ? kBoneFaL : kBoneFaR;
        B.Limb(elbow, hand, 0.103f, 0.103f, {0, 1, 0}, L.shirt, fo);
        if (!guard)
            B.Trim(gm::Translation(elbow.x, elbow.y, elbow.z), {0, -0.006f, -0.014f}, {0.108f, 0.100f, 0.100f}, L.gear, fo, BoxShape::Soft);
        const Float3 along = gm::Sub(hand, elbow);
        const float reach = Len(along);
        if (reach > 1e-3f) {
            Float3 dir = Mulf(along, 1.0f / reach);
            const Mat4 F = gm::CameraToWorld(hand, dir, std::fabs(dir.y) > 0.95f ? Float3{1, 0, 0} : Float3{0, 1, 0});
            B.Trim(F, {0, 0, -0.062f}, {0.092f, 0.092f, 0.030f}, shade(L.shirt, 0.70f), fo, BoxShape::Soft);     // cuff
            if (guard && in.hands > 0.5f) {  // open hands, palms forward, fingers spread
                const Mat4 P = gm::CameraToWorld(hand, dir, {0, 0, 1});
                B.Trim(P, {0, 0, 0.012f}, {0.080f, 0.030f, 0.078f}, L.skin, fo, BoxShape::Soft);
                for (int k = 0; k < 4; ++k) {
                    const float x = -0.030f + 0.020f * static_cast<float>(k);
                    const float len = k == 0 || k == 3 ? 0.056f : 0.070f;
                    B.Trim(P, {x * 1.15f, 0, 0.050f + len * 0.5f}, {0.017f, 0.022f, len}, L.skin, fo, BoxShape::Soft);
                }
                B.Trim(P, {-s * 0.052f, 0.004f, 0.026f}, {0.024f, 0.022f, 0.056f}, L.skin, fo, BoxShape::Soft);  // thumb
                continue;
            }
            B.Trim(F, {0, 0, 0.008f}, {0.082f, 0.090f, 0.096f}, L.glove, fo, BoxShape::Soft);                  // fist
            B.Trim(F, {0, -0.006f, 0.050f}, {0.078f, 0.066f, 0.026f}, shade(L.glove, 1.7f), fo, BoxShape::Soft);  // knuckles
            B.Trim(F, {-s * 0.044f, 0.020f, 0.012f}, {0.030f, 0.032f, 0.062f}, L.glove, fo, BoxShape::Soft);    // thumb
        }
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
        if (b.seg == kSegGear || b.detail) continue;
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
        if (b.seg == kSegGear || b.detail) continue;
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
