// Rendering side of Game: sky, level, shadows, light shafts, bots, blood and the first-person weapon with hands.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "game/Game.h"
#include "game/Hud.h"

namespace game {

using render::Blend;
using render::Mat4;

namespace {

constexpr float kDeg = gm::kPi / 180.0f;

float SmoothStep(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

Mat4 BoxWorld(const Aabb& a) {
    return gm::Mul(gm::Scaling(a.x1 - a.x0, a.y1 - a.y0, a.z1 - a.z0),
                   gm::Translation((a.x0 + a.x1) * 0.5f, (a.y0 + a.y1) * 0.5f, (a.z0 + a.z1) * 0.5f));
}

Float3 Lerp3(Float3 a, Float3 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }

// sun direction (towards the sun); must match the shader
const Float3 kSun = {-0.45f / 1.0235f, 0.85f / 1.0235f, -0.35f / 1.0235f};

// Flattens a box onto the ground along the sun direction (its shadow). Row-vector convention.
Mat4 ShadowMatrix(const Aabb& a) {
    const float kx = -kSun.x / kSun.y, kz = -kSun.z / kSun.y;
    Mat4 s{};
    s.m[0] = 1.0f;
    s.m[4] = kx;
    s.m[6] = kz;
    s.m[10] = 1.0f;
    s.m[13] = 0.012f;
    s.m[15] = 1.0f;
    return gm::Mul(BoxWorld(a), s);
}

}  // namespace

void Game::DrawSky(render::IRenderer& r, float W, float H) {
    const float sx = static_cast<float>(r.Width()) / W, sy = static_cast<float>(r.Height()) / H;
    auto rect = [&](float x, float y, float w, float h, float R, float G, float B, float A) {
        r.DrawRect2D(x * sx, y * sy, w * sx, h * sy, R, G, B, A);
    };
    const float vfov = WorldVfov() * kDeg;
    const float focal = (H * 0.5f) / std::tan(vfov * 0.5f);
    const float pitch = pitch_ + punch_ + camPitch_;
    const float horizonY = H * 0.5f + std::tan(pitch) * focal;
    const Float3 zen{0.22f, 0.42f, 0.78f}, hor{0.66f, 0.76f, 0.88f};
    auto skyAt = [&](float y) {
        Float3 c = hor;  // below the horizon: the haze colour the shader fades distant ground into
        if (y < horizonY) {
            const float e = std::atan2(horizonY - y, focal);  // elevation above the horizon
            c = Lerp3(hor, zen, std::pow(std::clamp(e / (70.0f * kDeg), 0.0f, 1.0f), 0.65f));
        }
        return c;
    };
    constexpr int kStrips = 20;
    for (int i = 0; i < kStrips; ++i) {
        const float y0 = H * static_cast<float>(i) / kStrips, y1 = H * static_cast<float>(i + 1) / kStrips + 1.0f;
        const Float3 c0 = skyAt(y0), c1 = skyAt(y1);
        const float q[4][4] = {{c0.x, c0.y, c0.z, 1}, {c0.x, c0.y, c0.z, 1}, {c1.x, c1.y, c1.z, 1}, {c1.x, c1.y, c1.z, 1}};
        r.DrawGradient2D(0, y0 * sy, W * sx, (y1 - y0) * sy, q);
    }

    const Float3 f = ViewDir();
    // clouds: soft shader billboards on a far dome (several layers, slow drift), thin haze near the horizon
    {
        struct Cloud { float az, el, size, tone; };
        static const Cloud kClouds[] = {
            {0.2f, 0.30f, 1.00f, 1.00f}, {0.7f, 0.55f, 0.80f, 0.95f}, {1.2f, 0.22f, 1.25f, 0.92f}, {1.7f, 0.42f, 0.90f, 1.00f},
            {2.2f, 0.28f, 1.10f, 0.88f}, {2.7f, 0.62f, 0.85f, 0.96f}, {3.2f, 0.20f, 1.30f, 0.90f}, {3.7f, 0.46f, 1.00f, 1.00f},
            {4.2f, 0.33f, 1.15f, 0.86f}, {4.7f, 0.58f, 0.80f, 0.97f}, {5.2f, 0.24f, 1.30f, 0.90f}, {5.8f, 0.40f, 0.95f, 1.00f},
            {0.5f, 0.12f, 1.60f, 0.84f}, {2.0f, 0.10f, 1.70f, 0.82f}, {3.4f, 0.11f, 1.60f, 0.84f}, {5.0f, 0.12f, 1.70f, 0.82f},
            {1.0f, 0.85f, 0.90f, 0.92f}, {4.0f, 0.90f, 0.95f, 0.94f}};
        const float dist = 240.0f;
        const Float3 eye_ = CamEye();
        int idx = 0;
        for (const Cloud& c : kClouds) {
            const float az = c.az + time_ * 0.004f * (1.0f + 0.3f * static_cast<float>(idx % 3));
            const Float3 dir{std::sin(az) * std::cos(c.el), std::sin(c.el), std::cos(az) * std::cos(c.el)};
            if (gm::Dot(dir, f) < 0.2f) { ++idx; continue; }
            const float col[4] = {c.tone, c.tone, c.tone * 1.01f, c.el < 0.15f ? 0.55f : 0.92f};
            r.DrawSprite({eye_.x + dir.x * dist, eye_.y + dir.y * dist, eye_.z + dir.z * dist}, 85.0f * c.size, col, static_cast<float>(idx) * 3.7f, 2,
                         render::Blend::Alpha);
            ++idx;
        }
        // sun glow
        if (gm::Dot(kSun, f) > 0.0f) {
            const Float3 sp{eye_.x + kSun.x * dist, eye_.y + kSun.y * dist, eye_.z + kSun.z * dist};
            const float g1[4] = {1.0f, 0.88f, 0.62f, 0.55f}, g2[4] = {1.0f, 0.97f, 0.88f, 1.0f};
            r.DrawSprite(sp, 190.0f, g1, 0.0f, 3, render::Blend::Add);
            r.DrawSprite(sp, 22.0f, g2, 0.0f, 3, render::Blend::Add);
        }
    }
}

// Ray traced shadows: the nearest solids are handed to the pixel shader, which traces the sun ray against them.
// Those solids are skipped by the projected (stencil) shadows so nothing is darkened twice.
void Game::SelectOccluders(render::IRenderer& r) {
    rtChosen_.assign(map_.solids.size(), 0);
    const int maxN = cfg_.rt == 0 || !cfg_.shadows ? 0 : (cfg_.rt == 1 ? 6 : 12);
    if (maxN == 0) {
        r.SetOccluders(nullptr, 0);
        return;
    }
    const Float3 e = Eye();
    struct Cand { float d; size_t i; };
    std::vector<Cand> cand;
    for (size_t i = 0; i < map_.solids.size(); ++i) {
        const Aabb& a = map_.solids[i];
        if (a.y1 - a.y0 < 0.3f || a.y0 >= 3.9f) continue;
        const float cx = std::clamp(e.x, a.x0, a.x1), cz = std::clamp(e.z, a.z0, a.z1);
        const float dx = cx - e.x, dz = cz - e.z;
        const float d = dx * dx + dz * dz;
        if (d < 26.0f * 26.0f) cand.push_back({d, i});
    }
    std::sort(cand.begin(), cand.end(), [](const Cand& a, const Cand& b) { return a.d < b.d; });
    float boxes[12][6];
    int n = 0;
    for (const Cand& c : cand) {
        if (n >= maxN) break;
        const Aabb& a = map_.solids[c.i];
        boxes[n][0] = a.x0; boxes[n][1] = a.y0; boxes[n][2] = a.z0;
        boxes[n][3] = a.x1; boxes[n][4] = a.y1; boxes[n][5] = a.z1;
        rtChosen_[c.i] = 1;
        ++n;
    }
    r.SetOccluders(boxes, n);
}

void Game::DrawShadows(render::IRenderer& r) {
    if (!cfg_.shadows) return;
    const Float3 e = Eye();
    int drawn = 0;
    for (size_t si = 0; si < map_.solids.size(); ++si) {
        const Aabb& a = map_.solids[si];
        if (si < rtChosen_.size() && rtChosen_[si]) continue;
        if (a.y1 - a.y0 < 0.3f || a.y0 >= 3.9f) continue;
        const Float3 c{(a.x0 + a.x1) * 0.5f, (a.y0 + a.y1) * 0.5f, (a.z0 + a.z1) * 0.5f};
        const float rad = 0.5f * std::max({a.x1 - a.x0, a.z1 - a.z0, a.y1 - a.y0}) + 2.5f;
        const float dx = c.x - e.x, dz = c.z - e.z;
        if (dx * dx + dz * dz > (rad + 42.0f) * (rad + 42.0f)) continue;
        if (!InView(c, rad)) continue;
        r.DrawBoxBlend(ShadowMatrix(a), {0.01f, 0.015f, 0.03f}, 0.58f, Blend::Shadow);
        if (++drawn >= 60) break;
    }
    for (const Bot& b : bots_) {
        if (!b.alive) continue;
        const float dx = b.x - e.x, dz = b.z - e.z;
        if (dx * dx + dz * dz > 40.0f * 40.0f || !InView({b.x, 1.0f, b.z}, 1.5f)) continue;
        r.DrawBoxBlend(ShadowMatrix({b.x - 0.28f, 0.0f, b.z - 0.22f, b.x + 0.28f, 1.75f, b.z + 0.22f}), {0.01f, 0.015f, 0.03f}, 0.58f,
                       Blend::Shadow);
    }
}

void Game::DrawWorld(render::IRenderer& r) {
    if (!batches_.empty()) {
        const Mat4 id = gm::Identity();
        for (const StaticBatch& b : batches_) {
            const Float3 cols[3] = {b.color, b.color, b.color};
            r.DrawMesh(b.handle, id, cols, b.grid);
        }
    } else {
        for (const MapBox& m : map_.boxes) r.DrawBox(BoxWorld(m.b), m.color, m.grid);
    }

    const Float3 eye = Eye();
    for (const Decal& d : decals_) {
        if (d.life <= 0.0f) continue;
        const float dx = d.pos.x - eye.x, dz = d.pos.z - eye.z;
        if (dx * dx + dz * dz > 50.0f * 50.0f) continue;
        float s[3] = {0.07f, 0.07f, 0.07f};
        s[d.axis] = 0.012f;
        float c[3] = {d.pos.x, d.pos.y, d.pos.z};
        c[d.axis] += d.sign * 0.006f;
        r.DrawBox(gm::Mul(gm::Scaling(s[0], s[1], s[2]), gm::Translation(c[0], c[1], c[2])), {0.06f, 0.06f, 0.06f});
    }

    for (size_t i = 0; i < pickups_.size(); ++i) {
        const Pickup& p = pickups_[i];
        if (!p.present || !p.w.st) continue;
        if (!InView(p.pos, 0.6f)) continue;
        const float bob = 0.03f * std::sin(time_ * 2.0f + static_cast<float>(i));
        const MeshInfo* mi = static_cast<size_t>(StatsIndex(p.w.st)) < meshes_.size() ? &meshes_[static_cast<size_t>(StatsIndex(p.w.st))] : nullptr;
        const Mat4 world = p.dropped ? gm::Mul(gm::RotationY(p.yaw), gm::Translation(p.pos.x, p.pos.y, p.pos.z))
                                     : gm::Mul(gm::Scaling(1, 1, 1), gm::Translation(p.pos.x, p.pos.y + bob, p.pos.z));
        if (mi && mi->handle >= 0) {
            r.DrawMesh(mi->handle, world, mi->colors);
        } else {
            r.DrawBox(gm::Mul(gm::Scaling(0.5f, 0.1f, 0.15f), gm::Translation(p.pos.x, p.pos.y + bob, p.pos.z)), {0.3f, 0.3f, 0.3f});
        }
        if (static_cast<int>(i) == nearby_)
            r.DrawBox(gm::Mul(gm::Scaling(0.12f, 0.12f, 0.12f), gm::Translation(p.pos.x, p.pos.y + 0.55f + bob, p.pos.z)),
                      {1.0f, 0.85f, 0.2f});
    }
}

namespace {
unsigned CutBitOf(int seg) {
    switch (seg) {
        case kSegHead: return kCutHead;
        case kSegArmUL: case kSegArmFL: return kCutArmL;
        case kSegArmUR: case kSegArmFR: return kCutArmR;
        case kSegThighL: case kSegShinL: return kCutLegL;
        case kSegThighR: case kSegShinR: return kCutLegR;
        default: return 0;
    }
}
}  // namespace

void Game::DrawBots(render::IRenderer& r) {
    const Float3 eye = Eye();
    BotRig rig;
    for (const Bot& b : bots_) {
        if (!b.alive && b.deadT > 8.0f) continue;
        const float dx = b.x - eye.x, dz = b.z - eye.z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        if (dist > 75.0f || !InView({b.x, 0.9f, b.z}, 1.2f)) continue;

        BotRigOf(b, dist > 26.0f, rig);
        const Mat4 place = BotPlace(b);
        for (const BotBox& bx : rig.boxes) {
            if (b.severed && (b.severed & CutBitOf(bx.seg))) continue;  // that part lies somewhere else now
            r.DrawBox(gm::Mul(bx.world, place), bx.color);
        }
        if (b.severed) {  // torn flesh and a bone end where each part was
            for (unsigned bit = 1, i = 0; bit <= kCutLegR; bit <<= 1, ++i) {
                if (!(b.severed & bit)) continue;
                if (bit == kCutHead) {  // the head is gone: torn neck, bone, brain and flesh hanging off what is left of the skull
                    struct Piece { float x, y, z, w, h, d; int c; };
                    static const Piece kRemnant[] = {
                        {0.00f, 0.578f, 0.00f, 0.13f, 0.03f, 0.13f, 0}, {0.00f, 0.600f, -0.02f, 0.045f, 0.06f, 0.045f, 2},
                        {-0.070f, 0.610f, 0.00f, 0.035f, 0.07f, 0.09f, 1}, {0.070f, 0.625f, -0.02f, 0.035f, 0.10f, 0.08f, 2},
                        {0.000f, 0.625f, -0.075f, 0.10f, 0.09f, 0.04f, 1}, {-0.040f, 0.650f, -0.06f, 0.04f, 0.06f, 0.03f, 2},
                        {0.030f, 0.600f, 0.075f, 0.08f, 0.04f, 0.03f, 0}, {0.000f, 0.598f, 0.00f, 0.10f, 0.03f, 0.10f, 3},
                        {-0.050f, 0.635f, 0.05f, 0.03f, 0.06f, 0.03f, 2}, {0.060f, 0.590f, 0.05f, 0.03f, 0.03f, 0.03f, 3},
                        {-0.065f, 0.535f, 0.05f, 0.03f, 0.11f, 0.02f, 0}, {0.070f, 0.545f, -0.05f, 0.025f, 0.10f, 0.03f, 1},
                        {0.000f, 0.455f, 0.00f, 0.23f, 0.025f, 0.19f, 4}, {-0.080f, 0.52f, 0.0f, 0.022f, 0.14f, 0.12f, 4}};
                    static const Float3 kCol[5] = {{0.38f, 0.025f, 0.025f}, {0.58f, 0.10f, 0.09f}, {0.84f, 0.80f, 0.68f}, {0.80f, 0.50f, 0.50f}, {0.30f, 0.02f, 0.02f}};
                    for (const Piece& pc : kRemnant)
                        r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(pc.w, pc.h, pc.d), gm::Translation(pc.x, pc.y, pc.z)), gm::Mul(rig.neck, place)), kCol[pc.c]);
                    continue;
                }
                const float cap = (bit == kCutArmL || bit == kCutArmR) ? 0.10f : 0.15f;
                const float dir = -1.0f;
                const int root = bit == kCutArmL ? kJShL : bit == kCutArmR ? kJShR : bit == kCutLegL ? kJHipL : kJHipR;
                const Float3 s = b.rag.on ? rig.joint[root] : b.stump[i];
                r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(cap, 0.05f, cap), gm::Translation(s.x, s.y, s.z)), place), {0.40f, 0.03f, 0.03f});
                r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(cap * 0.4f, 0.06f, cap * 0.4f), gm::Translation(s.x, s.y + dir * 0.012f, s.z)), place),
                          {0.82f, 0.78f, 0.66f});
            }
        }

        if (cfg_.blood) {
            for (const Wound& w : b.wounds) {
                int k = 0;
                const BotBox* host = nullptr;
                for (const BotBox& bx : rig.boxes)
                    if (bx.seg == w.seg && k++ == w.k) {
                        host = &bx;
                        break;
                    }
                if (!host) continue;
                float u[3] = {w.unit.x, w.unit.y, w.unit.z};
                int dom = 0;
                for (int i = 1; i < 3; ++i)
                    if (std::fabs(u[i]) > std::fabs(u[dom])) dom = i;
                float sz[3];
                for (int i = 0; i < 3; ++i) {
                    sz[i] = w.size;
                    u[i] = std::clamp(u[i], -0.5f + w.size * 0.5f, 0.5f - w.size * 0.5f);
                }
                sz[dom] = 0.05f;
                u[dom] = (w.unit.x * (dom == 0) + w.unit.y * (dom == 1) + w.unit.z * (dom == 2)) >= 0.0f ? 0.5f : -0.5f;
                const Mat4 patch = gm::Mul(gm::Scaling(sz[0], sz[1], sz[2]), gm::Translation(u[0], u[1], u[2]));
                r.DrawBox(gm::Mul(gm::Mul(patch, host->world), place), {0.36f, 0.015f, 0.015f});
            }
        }

        // rifle in the hands
        const int gi = botGunMesh_[b.team & 1];
        const Mat4 gunWorld = gm::Mul(rig.gun, place);
        if (!(b.severed & kCutArmR) && !(!b.alive && b.dropped) && gi >= 0 && static_cast<size_t>(gi) < meshes_.size() && meshes_[static_cast<size_t>(gi)].handle >= 0) {
            const MeshInfo& mi = meshes_[static_cast<size_t>(gi)];
            r.DrawMesh(mi.handle, gunWorld, mi.colors);
            if (b.alive && b.flash > 0.0f) {
                const Float3 tip = gm::TransformPoint(gunWorld, {mi.muzzle.x, mi.muzzle.y, mi.muzzle.z + 0.05f});
                const float k = std::clamp(b.flash / 0.06f, 0.0f, 1.0f);
                const float core[4] = {1.0f, 0.78f, 0.35f, 0.95f * k};
                const float halo[4] = {1.0f, 0.55f, 0.15f, 0.45f * k};
                r.DrawSprite(tip, 0.9f, halo, b.id * 3.0f + b.flash * 50.0f, 1, Blend::Add);
                r.DrawSprite(tip, 0.38f, core, b.id * 1.7f, 1, Blend::Add);
            }
        }
    }
}

void Game::DrawBlood(render::IRenderer& r) {
    const Float3 eye = Eye();
    // splatters on floors and walls
    for (const BloodDecal& d : bloodDecals_) {
        if (d.life <= 0.0f) continue;
        const float dx = d.pos.x - eye.x, dz = d.pos.z - eye.z;
        if (dx * dx + dz * dz > 32.0f * 32.0f || !InView(d.pos, 1.0f)) continue;
        float s[3];
        int t = 0;
        for (int i = 0; i < 3; ++i) s[i] = i == d.axis ? 0.006f : (t++ == 0 ? d.sx : d.sz);
        float c[3] = {d.pos.x, d.pos.y, d.pos.z};
        c[d.axis] += d.sign * (d.axis == 1 ? 0.02f : 0.012f);
        const float age = std::min(1.0f, ((d.grow > 0.0f || d.sx > 0.3f ? 70.0f : 45.0f) - d.life) / 30.0f);  // blood darkens as it dries
        const Float3 col{0.40f - 0.24f * age, 0.020f + 0.008f * age, 0.020f + 0.003f * age};
        const float alpha = 0.92f * std::min(1.0f, d.life / 4.0f);
        {   // round splat with satellite drops, drips down walls, glossy pools (the renderer draws it procedurally)
            const float seed = std::fmod(std::fabs(d.pos.x * 12.9898f + d.pos.z * 78.233f + d.pos.y * 37.7f), 97.0f);
            const float fresh = 1.0f - age;
            const float rgba[4] = {0.50f - 0.30f * age, 0.018f + 0.006f * age, 0.016f + 0.004f * age, alpha};
            (void)fresh;
            Float3 u, v;
            int kind;
            if (d.print) {  // boot print: toe toward the walking direction
                const float sy = std::sin(d.yaw), cy = std::cos(d.yaw);
                u = {cy * d.sx, 0.0f, -sy * d.sx};
                v = {sy * d.sz, 0.0f, cy * d.sz};
                kind = 7;
            } else if (d.smear) {  // a streak along the drag direction
                const float sy = std::sin(d.yaw), cy = std::cos(d.yaw);
                u = {sy * d.sx, 0.0f, cy * d.sx};
                v = {cy * d.sz, 0.0f, -sy * d.sz};
                kind = 6;
            } else if (d.axis == 1) {
                const float ca = std::cos(seed), sa = std::sin(seed);
                const bool pool = std::max(d.sx, d.sz) >= 0.24f;
                const float k = pool ? 0.75f : 1.25f;
                u = {ca * d.sx * k, 0.0f, sa * d.sx * k};
                v = {-sa * d.sz * k, 0.0f, ca * d.sz * k};
                kind = pool ? 6 : 4;
            } else {
                const float k = 1.25f;
                u = d.axis == 0 ? Float3{0.0f, 0.0f, d.sx * k} : Float3{d.sx * k, 0.0f, 0.0f};
                v = {0.0f, d.sz * k * 2.0f, 0.0f};
                kind = 5;
            }
            if (r.DrawSurfaceSprite({c[0], c[1], c[2]}, u, v, rgba, seed, kind)) continue;
        }
        // an irregular blob: two rectangles turned against each other around the surface normal
        const float ang = std::fmod(std::fabs(d.pos.x * 12.9898f + d.pos.z * 78.233f + d.pos.y * 37.7f), 3.14159f);
        auto rot = [&](float a) {
            return d.axis == 0 ? gm::RotationX(a) : d.axis == 1 ? gm::RotationY(a) : gm::RotationZ(a);
        };
        r.DrawBoxBlend(gm::Mul(gm::Mul(gm::Scaling(s[0], s[1], s[2]), rot(ang)), gm::Translation(c[0], c[1], c[2])), col, alpha, Blend::Alpha);
        if (std::max(d.sx, d.sz) > 0.10f) {
            const float k = 0.72f;
            r.DrawBoxBlend(gm::Mul(gm::Mul(gm::Scaling(s[0] * (d.axis == 0 ? 1.0f : k), s[1] * (d.axis == 1 ? 1.0f : k), s[2] * (d.axis == 2 ? 1.0f : k)),
                                           rot(ang + 0.8f)),
                                   gm::Translation(c[0], c[1], c[2])),
                           col, alpha * 0.9f, Blend::Alpha);
        }
    }
    // flying drops, streaked along their velocity; chunks are small lumps
    for (const BloodDrop& d : drops_) {
        const float dx = d.p.x - eye.x, dz = d.p.z - eye.z;
        if (dx * dx + dz * dz > 40.0f * 40.0f) continue;
        if (d.chunk) {
            r.DrawBox(gm::Mul(gm::Scaling(d.size, d.size * 0.7f, d.size * 1.2f), gm::Translation(d.p.x, d.p.y, d.p.z)), d.col);
            continue;
        }
        const float sp = std::sqrt(d.v.x * d.v.x + d.v.y * d.v.y + d.v.z * d.v.z);
        if (sp > 2.0f) {
            const float k = std::min(0.05f, 0.012f * sp) / sp;
            const Float3 tail{d.p.x - d.v.x * k, d.p.y - d.v.y * k, d.p.z - d.v.z * k};
            r.DrawBox(LimbMatrix(tail, d.p, d.size, d.size, {0, 1, 0}), d.col);
        } else {
            r.DrawBox(gm::Mul(gm::Scaling(d.size, d.size * 1.3f, d.size), gm::Translation(d.p.x, d.p.y, d.p.z)), d.col);
        }
    }
}

void Game::DrawGibs(render::IRenderer& r) {
    const Float3 eye = Eye();
    for (const Gib& g : gibs_) {
        const float dx = g.p.x - eye.x, dz = g.p.z - eye.z;
        if (dx * dx + dz * dz > 60.0f * 60.0f || !InView(g.p, 1.0f)) continue;
        const float s = g.life > 15.2f ? std::max(0.0f, (16.0f - g.life) / 0.8f) : 1.0f;
        const Mat4 gw = gm::Mul(gm::Mul(gm::Scaling(s, s, s), g.rot), gm::Translation(g.p.x, g.p.y, g.p.z));
        for (const GibBox& bx : g.boxes) r.DrawBox(gm::Mul(bx.local, gw), bx.color);
        if (g.hasGun && g.gunMesh >= 0 && static_cast<size_t>(g.gunMesh) < meshes_.size() && meshes_[static_cast<size_t>(g.gunMesh)].handle >= 0) {
            const MeshInfo& mi = meshes_[static_cast<size_t>(g.gunMesh)];
            r.DrawMesh(mi.handle, gm::Mul(g.gunLocal, gw), mi.colors);
        }
    }
}

void Game::DrawViewmodel(render::IRenderer& r) {
    const WeaponInstance& w = slots_[cur_];
    if (!w.st) return;
    const size_t idx = static_cast<size_t>(StatsIndex(w.st));
    if (idx >= meshes_.size() || meshes_[idx].handle < 0) return;
    const MeshInfo& mi = meshes_[idx];
    const WeaponStats& st = *w.st;
    if (scoped_ > 0.85f) return;  // looking through the scope: no weapon on screen

    const float ads = SmoothStep(adsT_);
    const float spr = SmoothStep(sprintT_);
    const float shake = cfg_.shake;

    const Float3 hip = st.slot == 1 ? Float3{0.15f, -0.16f, 0.36f} : (st.slot == 2 ? Float3{0.19f, -0.20f, 0.42f} : Float3{0.17f, -0.19f, 0.38f});
    const Float3 sight{0.0f, -mi.sightY, (st.slot == 1 ? 0.34f : 0.30f) - mi.sightZ};
    const Float3 off = Lerp3(hip, sight, ads);

    const float bobDamp = 1.0f - 0.8f * ads;
    const float bobX = std::sin(bobPhase_) * 0.013f * speedFrac_ * bobDamp * shake * (1.0f + 0.6f * spr);
    const float bobY = (0.5f - 0.5f * std::cos(2.0f * bobPhase_)) * 0.014f * speedFrac_ * bobDamp * shake * (1.0f + 0.6f * spr);
    const float breathe = std::sin(time_ * 1.3f) * 0.0035f * (1.0f - 0.7f * ads) * (1.0f + 0.25f * cfg_.bodycam);

    const float progress = reloading_ && st.reload > 0.0f ? 1.0f - reloadT_ / st.reload : 0.0f;
    const float reloadDip = reloading_ ? std::sin(gm::kPi * std::clamp(progress, 0.0f, 1.0f)) : 0.0f;
    const float raise = SmoothStep(switchAnim_);

    float pitchTilt = -kickAnim_ * 0.07f * (1.0f - 0.4f * ads) + reloadDip * 0.55f + raise * 0.6f + spr * 0.50f;
    float yawTilt = -0.03f * (1.0f - ads) + reloadDip * 0.25f + spr * 0.60f;
    float rollTilt = swayRoll_ + spr * 0.18f;
    float fwd = -kickAnim_ * 0.05f * (1.0f - 0.4f * ads) - kickZ_ * 0.035f;
    float down = -reloadDip * 0.16f - raise * 0.30f - spr * 0.10f;
    if (st.melee && meleeAnim_ > 0.0f) {
        const float t = 1.0f - meleeAnim_;
        pitchTilt += -std::sin(gm::kPi * t) * 1.1f;
        rollTilt += std::sin(gm::kPi * t) * 0.6f;
        fwd += std::sin(gm::kPi * t) * 0.18f;
    }
    pitchTilt -= jitY_ * 1.6f;
    yawTilt += jitX_ * 1.6f;
    const Mat4 local = gm::Mul(gm::Mul(gm::Mul(gm::RotationZ(rollTilt), gm::RotationX(pitchTilt)), gm::RotationY(yawTilt)),
                               gm::Translation(off.x + bobX + swayX_ + jitX_, off.y + bobY + down + swayY_ + breathe + jitY_ * 0.5f, off.z + fwd));
    const Float3 viewDir = ViewDir();
    const Float3 rightV = gm::Normalize(gm::Cross({0, 1, 0}, viewDir));
    const Float3 upV = gm::Cross(viewDir, rightV);
    const Float3 upRoll{upV.x * std::cos(camRoll_) + rightV.x * std::sin(camRoll_), upV.y * std::cos(camRoll_) + rightV.y * std::sin(camRoll_),
                        upV.z * std::cos(camRoll_) + rightV.z * std::sin(camRoll_)};
    const Mat4 world = gm::Mul(local, gm::CameraToWorld(CamEye(), viewDir, upRoll));
    r.DrawMesh(mi.handle, world, mi.colors);

    // ---- hands and sleeves, parented to the weapon ----
    const Float3 sleeve{0.13f, 0.14f, 0.12f}, glove{0.06f, 0.06f, 0.07f};
    auto box = [&](Float3 c, Float3 s, Float3 col) {
        r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(s.x, s.y, s.z), gm::Translation(c.x, c.y, c.z)), world), col);
    };
    auto limb = [&](Float3 p0, Float3 p1, float wd, float dp, Float3 col) {
        r.DrawBox(gm::Mul(LimbMatrix(p0, p1, wd, dp, {0, 1, 0}), world), col);
    };
    // right hand on the grip
    box({0.0f, -0.012f, 0.0f}, {0.080f, 0.090f, 0.075f}, glove);
    box({0.040f, -0.025f, 0.012f}, {0.030f, 0.070f, 0.070f}, glove);   // fingers wrapped around the grip
    box({-0.042f, 0.000f, 0.015f}, {0.026f, 0.030f, 0.060f}, glove);   // thumb
    limb({0.0f, -0.03f, -0.03f}, {0.11f, -0.26f, -0.50f}, 0.085f, 0.075f, sleeve);
    if (!st.melee) {
        Float3 lh;
        if (st.slot == 1) lh = {-0.040f, -0.065f, 0.010f};  // pistol: two-handed grip
        else lh = {-0.004f, mi.foreBottom - 0.020f, mi.foreZ};
        const float bump = reloading_ ? std::pow(std::sin(gm::kPi * std::clamp(progress, 0.0f, 1.0f)), 0.7f) : 0.0f;
        lh.x += -0.03f * bump;
        lh.y += -0.14f * bump;
        lh.z += -0.17f * bump;
        if (st.slot == 1) {
            box({lh.x, lh.y, lh.z}, {0.070f, 0.080f, 0.075f}, glove);
            box({lh.x + 0.038f, lh.y + 0.004f, lh.z + 0.040f}, {0.030f, 0.060f, 0.070f}, glove);
        } else {
            box({lh.x, lh.y, lh.z}, {0.088f, 0.050f, 0.095f}, glove);                          // palm under the handguard
            box({lh.x + 0.046f, lh.y + 0.030f, lh.z}, {0.026f, 0.075f, 0.085f}, glove);        // fingers up the side
            box({lh.x - 0.046f, lh.y + 0.030f, lh.z + 0.005f}, {0.028f, 0.045f, 0.060f}, glove);  // thumb
        }
        limb({lh.x, lh.y - 0.01f, lh.z - 0.06f}, {lh.x - 0.17f, lh.y - 0.24f, lh.z - 0.56f}, 0.085f, 0.075f, sleeve);
        if (reloading_ && progress > 0.30f && progress < 0.70f)  // the fresh magazine in the left hand
            box({lh.x, lh.y + 0.075f, lh.z}, {0.034f, 0.130f, 0.070f}, {0.10f, 0.10f, 0.11f});
    }

    if (flash_ > 0.0f && !st.melee) {
        const Float3 tip = gm::TransformPoint(world, {mi.muzzle.x, mi.muzzle.y, mi.muzzle.z + 0.04f});
        muzzleWorld_ = tip;
        const float k = std::clamp(flash_ / 0.06f, 0.0f, 1.0f);
        const float s = (0.10f + 0.08f * Rand()) * (0.6f + 0.4f * k);
        const float core[4] = {1.0f, 0.78f, 0.35f, 0.95f * k};
        const float halo[4] = {1.0f, 0.55f, 0.15f, 0.40f * k};
        r.DrawSprite(tip, s * 3.2f, halo, Rand() * 9.0f, 1, Blend::Add);
        r.DrawSprite(tip, s, core, Rand() * 9.0f, 1, Blend::Add);
        // flame jet along the barrel with a couple of side petals
        const Float3 jet = gm::TransformPoint(world, {mi.muzzle.x, mi.muzzle.y, mi.muzzle.z + 0.04f + 0.09f * (0.7f + Rand() * 0.6f)});
        r.DrawSprite(jet, s * 0.75f, core, Rand() * 9.0f, 1, Blend::Add);
        const float spike = 0.12f + 0.10f * Rand();
        r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(0.012f, 0.012f, spike), gm::RotationZ(Rand() * 3.0f)),
                          gm::Mul(gm::Translation(mi.muzzle.x, mi.muzzle.y, mi.muzzle.z + 0.04f + spike * 0.5f), world)),
                  {1.0f, 0.92f, 0.6f});
    }
}

void Game::Render(render::IRenderer& r, float W, float H) {
    screenW_ = W;
    screenH_ = H;
    const float aspect = r.Aspect();

    float regs[2][4] = {};
    const int nreg = static_cast<int>(std::min<size_t>(2, map_.interiors.size()));
    for (int i = 0; i < nreg; ++i)
        for (int k = 0; k < 4; ++k) regs[i][k] = map_.interiors[static_cast<size_t>(i)][static_cast<size_t>(k)];
    r.SetInteriors(regs, nreg);
    r.SetBrightness(cfg_.brightness);
    SelectOccluders(r);

    const Float3 eye = CamEye();
    const Float3 dir = ViewDir();
    const Float3 rightV = gm::Normalize(gm::Cross({0, 1, 0}, dir));
    const Float3 upV = gm::Cross(dir, rightV);
    const Float3 upRoll{upV.x * std::cos(camRoll_) + rightV.x * std::sin(camRoll_), upV.y * std::cos(camRoll_) + rightV.y * std::sin(camRoll_),
                        upV.z * std::cos(camRoll_) + rightV.z * std::sin(camRoll_)};
    const Mat4 view = gm::LookToLH(eye, dir, upRoll);
    const float vfov = WorldVfov();
    r.BeginFrame(view, gm::ProjectionV(vfov, aspect, 0.05f, 300.0f), eye);
    DrawSky(r, W, H);
    DrawWorld(r);
    DrawBots(r);

    // translucent things last: shadows, blood, light shafts
    DrawShadows(r);
    DrawGibs(r);
    DrawBlood(r);
    DrawSupplies(r);
    DrawGrenades(r);
    DrawCasings(r);
    DrawPuffs(r);
    if (cfg_.shadows) {
        const Float3 sunDir = gm::Normalize({-kSun.x, -kSun.y, -kSun.z});
        int n = 0;
        for (const Shaft& s : map_.shafts) {
            const float len = s.top.y / -sunDir.y;
            const Float3 c{s.top.x + sunDir.x * len * 0.5f, s.top.y + sunDir.y * len * 0.5f, s.top.z + sunDir.z * len * 0.5f};
            if (!InView(c, len)) continue;
            const Float3 ax = {1, 0, 0};
            const Float3 ay = gm::Normalize(gm::Cross(sunDir, ax));
            for (int layer = 0; layer < 2; ++layer) {
                const float wd = s.width * (layer == 0 ? 1.0f : 0.45f);
                Mat4 m{};
                m.m[0] = ax.x * s.sheetLen;
                m.m[1] = ax.y * s.sheetLen;
                m.m[2] = ax.z * s.sheetLen;
                m.m[4] = ay.x * wd;
                m.m[5] = ay.y * wd;
                m.m[6] = ay.z * wd;
                m.m[8] = sunDir.x * len;
                m.m[9] = sunDir.y * len;
                m.m[10] = sunDir.z * len;
                m.m[12] = c.x;
                m.m[13] = c.y;
                m.m[14] = c.z;
                m.m[15] = 1.0f;
                const float flick = 0.85f + 0.15f * std::sin(time_ * 0.6f + static_cast<float>(n));
                r.DrawBoxBlend(m, {1.0f, 0.88f, 0.62f}, (layer == 0 ? 0.035f : 0.05f) * flick, Blend::Add);
            }
            // dust drifting in the beam
            const float dx0 = c.x - eye.x, dz0 = c.z - eye.z;
            if (dx0 * dx0 + dz0 * dz0 < 30.0f * 30.0f) {
                for (int i = 0; i < 10; ++i) {
                    const float seed = static_cast<float>(i * 7 + n * 31);
                    const float t = std::fmod(seed * 0.173f + time_ * (0.02f + 0.005f * static_cast<float>(i % 3)), 1.0f);
                    const float lx = (std::fmod(seed * 0.618f, 1.0f) - 0.5f) * s.sheetLen * 0.8f;
                    const Float3 p{s.top.x + sunDir.x * len * t + lx + 0.15f * std::sin(time_ * 0.7f + seed),
                                   s.top.y + sunDir.y * len * t, s.top.z + sunDir.z * len * t + 0.1f * std::cos(time_ * 0.5f + seed)};
                    r.DrawBoxBlend(gm::Mul(gm::Scaling(0.025f, 0.025f, 0.025f), gm::Translation(p.x, p.y, p.z)), {1.0f, 0.95f, 0.8f}, 0.45f,
                                   Blend::Add);
                }
            }
            ++n;
        }
    }

    if (alive_) {
        r.ClearDepth();  // the weapon never clips into walls
        r.SetCamera(view, gm::ProjectionV(56.0f, aspect, 0.02f, 10.0f), eye);
        if (screen_ < 3) {
            r.SetOccluders(nullptr, 0);
            DrawViewmodel(r);
        }
    }
    DrawHud(r, *this, W, H);
    r.EndFrame();
}

}  // namespace game
