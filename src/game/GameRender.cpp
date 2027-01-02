// Rendering side of Game: sky, level, shadows, light shafts, bots, blood and the first-person weapon with hands.
#include <cstring>
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "game/Font.h"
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

// The level's shadows are baked; what moves gets its own. The closest characters are ray traced per pixel
// (legs, torso and head as boxes), the others use the projected (stencil) shadow.
void Game::SelectOccluders(render::IRenderer& r) {
    rtChosen_.assign(bots_.size(), 0);
    float boxes[12][6];
    int n = 0;
    const int maxBots = !lightmapped_ || !cfg_.shadows ? 0 : (cfg_.rt == 0 ? 0 : (cfg_.rt == 1 ? 2 : 4));
    if (maxBots > 0) {
        const Float3 e = Eye();
        std::vector<std::pair<float, size_t>> near;
        for (size_t i = 0; i < bots_.size(); ++i) {
            const Bot& b = bots_[i];
            const float d = (b.x - e.x) * (b.x - e.x) + (b.z - e.z) * (b.z - e.z);
            if (b.alive && !b.guard && d < 26.0f * 26.0f) near.push_back({d, i});
        }
        std::sort(near.begin(), near.end());
        for (size_t k = 0; k < near.size() && static_cast<int>(k) < maxBots; ++k) {
            const Bot& b = bots_[near[k].second];
            const float h = 1.0f - 0.32f * b.crouchT;
            const float part[3][4] = {{0.15f, 0.12f, 0.0f, 0.88f}, {0.25f, 0.17f, 0.88f, 1.50f}, {0.11f, 0.11f, 1.50f, 1.76f}};
            for (const auto& q : part) {
                const float box[6] = {b.x - q[0], q[2] * h, b.z - q[1], b.x + q[0], q[3] * h, b.z + q[1]};
                std::copy(box, box + 6, boxes[n]);
                ++n;
            }
            rtChosen_[near[k].second] = 1;
        }
    }
    r.SetOccluders(n ? boxes : nullptr, n);
}

void Game::DrawShadows(render::IRenderer& r) {
    if (!cfg_.shadows) return;
    const Float3 e = Eye();
    if (!lightmapped_) {  // no baked light on this backend: project the level too
        int drawn = 0;
        for (const Aabb& a : map_.solids) {
            if (a.y1 - a.y0 < 0.3f || a.y0 >= 3.9f) continue;
            const Float3 c{(a.x0 + a.x1) * 0.5f, (a.y0 + a.y1) * 0.5f, (a.z0 + a.z1) * 0.5f};
            const float rad = 0.5f * std::max({a.x1 - a.x0, a.z1 - a.z0, a.y1 - a.y0}) + 2.5f;
            const float dx = c.x - e.x, dz = c.z - e.z;
            if (dx * dx + dz * dz > (rad + 42.0f) * (rad + 42.0f) || !InView(c, rad)) continue;
            r.DrawBoxBlend(ShadowMatrix(a), {0.01f, 0.015f, 0.03f}, 0.58f, Blend::Shadow);
            if (++drawn >= 60) break;
        }
    }
    for (size_t i = 0; i < bots_.size(); ++i) {
        const Bot& b = bots_[i];
        if (!b.alive || b.guard || (i < rtChosen_.size() && rtChosen_[i])) continue;
        const float dx = b.x - e.x, dz = b.z - e.z;
        if (dx * dx + dz * dz > 40.0f * 40.0f || !InView({b.x, 1.0f, b.z}, 1.5f)) continue;
        if (lightmapped_ && SunAt({b.x, 0.9f, b.z}) < 0.5f) continue;  // already standing in shade
        r.DrawBoxBlend(ShadowMatrix({b.x - 0.24f, 0.0f, b.z - 0.18f, b.x + 0.24f, 1.7f, b.z + 0.18f}), {0.01f, 0.015f, 0.03f}, 0.48f,
                       Blend::Shadow);
    }
}

void Game::DrawWorld(render::IRenderer& r) {
    if (!batches_.empty()) {
        const Mat4 id = gm::Identity();
        for (const StaticBatch& b : batches_) {
            const Float3 cols[3] = {b.color, b.color, b.color};
            r.SetSurface(b.surface, b.lit);
            r.DrawMesh(b.handle, id, cols);
        }
    } else {
        for (const MapBox& m : map_.boxes) {
            if (m.invisible) continue;
            r.SetSurface(m.surface);
            r.DrawBox(BoxWorld(m.b), m.color, m.grid);
        }
    }
    r.SetSurface(render::kSurfPlain);
    DrawVehicles(r);
    DrawPosters(r);

    const Float3 eye = Eye();
    for (const Decal& d : decals_) {
        if (d.life <= 0.0f) continue;
        const float dx = d.pos.x - eye.x, dz = d.pos.z - eye.z;
        if (dx * dx + dz * dz > 50.0f * 50.0f) continue;
        if (d.cut) {  // a knife scratch: a thin dark gouge with a bright edge
            float c[3] = {d.pos.x, d.pos.y, d.pos.z};
            c[d.axis] += d.sign * 0.004f;
            Probe(r, {c[0], c[1] + 0.02f, c[2]});
            const Mat4 spin = d.axis == 0 ? gm::RotationX(d.angle) : d.axis == 1 ? gm::RotationY(d.angle) : gm::RotationZ(d.angle);
            float len[3] = {0.012f, 0.012f, 0.012f};
            len[d.axis == 0 ? 2 : 0] = 0.24f;
            len[d.axis] = 0.008f;
            r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(len[0], len[1], len[2]), spin), gm::Translation(c[0], c[1], c[2])), {0.05f, 0.05f, 0.05f});
            r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(len[0] * 0.7f, len[1] * 0.6f, len[2] * 0.7f), spin),
                              gm::Translation(c[0], c[1] - 0.007f, c[2])), {0.62f, 0.60f, 0.56f});
            continue;
        }
        float s[3] = {0.07f, 0.07f, 0.07f};
        s[d.axis] = 0.012f;
        float c[3] = {d.pos.x, d.pos.y, d.pos.z};
        c[d.axis] += d.sign * 0.006f;
        float n[3] = {c[0], c[1], c[2]};
        n[d.axis] += d.sign * 0.04f;
        Probe(r, {n[0], n[1], n[2]});
        r.DrawBox(gm::Mul(gm::Scaling(s[0], s[1], s[2]), gm::Translation(c[0], c[1], c[2])), {0.06f, 0.06f, 0.06f});
    }

    for (size_t i = 0; i < pickups_.size(); ++i) {
        const Pickup& p = pickups_[i];
        if (!p.present || !p.w.st) continue;
        if (!InView(p.pos, 0.9f)) continue;
        const MeshInfo* mi = static_cast<size_t>(StatsIndex(p.w.st)) < meshes_.size() ? &meshes_[static_cast<size_t>(StatsIndex(p.w.st))] : nullptr;
        // Guns lie flat on their side (ejection port up): centred on the table, or on the ground where they fell.
        Mat4 world = gm::Translation(p.pos.x, p.pos.y, p.pos.z);
        if (mi) {
            const Float3 mid{0.0f, 0.5f * (mi->minY + mi->maxY), 0.5f * (mi->minZ + mi->maxZ)};
            const float yaw = p.dropped ? p.yaw : 0.07f * std::sin(static_cast<float>(i) * 2.3f);
            const Float3 at = p.dropped ? Float3{p.pos.x, p.pos.y - 0.10f + mi->halfW, p.pos.z}
                                        : Float3{p.pos.x, 0.949f + mi->halfW, p.pos.z + 0.3f};  // just above the canvas on the table
            world = gm::Mul(gm::Mul(gm::Mul(gm::Translation(-mid.x, -mid.y, -mid.z), gm::RotationZ(-gm::kPi * 0.5f)), gm::RotationY(yaw)),
                            gm::Translation(at.x, at.y, at.z));
        }
        Probe(r, {p.pos.x, p.pos.y + 0.15f, p.pos.z});
        if (mi && mi->handle >= 0) {
            r.SetSurface(render::kSurfWeapon);
            DrawGun(r, *mi, world);
            r.SetSurface(render::kSurfPlain);
        } else {
            r.DrawBox(gm::Mul(gm::Scaling(0.5f, 0.1f, 0.15f), gm::Translation(p.pos.x, p.pos.y, p.pos.z)), {0.3f, 0.3f, 0.3f});
        }
        if (static_cast<int>(i) == nearby_)
            r.DrawBox(gm::Mul(gm::Scaling(0.12f, 0.12f, 0.12f), gm::Translation(p.pos.x, p.pos.y + 0.40f + 0.03f * std::sin(time_ * 3.0f), p.pos.z)),
                      {1.0f, 0.85f, 0.2f});
    }
}

namespace {
Float3 Scaled(Float3 v, float k) { return {v.x * k, v.y * k, v.z * k}; }
Float3 Along(Float3 p, Float3 dir, float k) { return {p.x + dir.x * k, p.y + dir.y * k, p.z + dir.z * k}; }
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

// A wound on one face of a body box: a bullet hole, the slit of a stab or a long cut, with blood running from it.
void Game::DrawWound(render::IRenderer& r, const Wound& w, const BotBox& host, const Mat4& place) const {
    const float u[3] = {w.unit.x, w.unit.y, w.unit.z};
    int dom = 0;
    for (int i = 1; i < 3; ++i)
        if (std::fabs(u[i]) > std::fabs(u[dom])) dom = i;
    const float half[3] = {host.half.x, host.half.y, host.half.z};
    const int a = (dom + 1) % 3, c = (dom + 2) % 3;
    const Float3 n = Scaled(host.ax[dom], u[dom] >= 0.0f ? 1.0f : -1.0f);
    const float margin = w.kind == kWoundSlash ? 0.55f : host.shape == render::BoxShape::Cube ? 0.20f : 0.34f;
    const float pa = std::clamp(u[a] * half[a] * 2.0f, -half[a] * (1.0f - margin), half[a] * (1.0f - margin));
    const float pc = std::clamp(u[c] * half[c] * 2.0f, -half[c] * (1.0f - margin), half[c] * (1.0f - margin));
    float onFace[3] = {0, 0, 0};
    onFace[dom] = u[dom] >= 0.0f ? 0.5f : -0.5f;
    onFace[a] = pa / std::max(0.001f, half[a] * 2.0f);
    onFace[c] = pc / std::max(0.001f, half[c] * 2.0f);
    const float narrow = ShapeNarrow(host.shape, onFace);
    const int along = host.shape == render::BoxShape::Taper ? 2 : host.shape == render::BoxShape::Chest ? 1 : -1;
    Float3 at = Along(host.center, n, half[dom] * (dom == along ? 1.0f : narrow));
    at = Along(Along(at, host.ax[a], pa * (a == along ? 1.0f : narrow)), host.ax[c], pc * (c == along ? 1.0f : narrow));

    // "down" as it lies on this face, and "across"
    Float3 down = gm::Sub({0, -1, 0}, Scaled(n, -n.y));
    const float steep = std::sqrt(gm::Dot(down, down));
    down = steep > 0.05f ? Scaled(down, 1.0f / steep) : host.ax[a];
    const Float3 across = gm::Normalize(gm::Cross(n, down));
    auto patch = [&](Float3 centre, Float3 along, float len, float wide, float lift, Float3 col) {
        const Float3 other = gm::Cross(n, along);
        const Float3 p = Along(centre, n, lift);
        const Mat4 m{{along.x * len, along.y * len, along.z * len, 0, other.x * wide, other.y * wide, other.z * wide, 0,
                      n.x * 0.006f, n.y * 0.006f, n.z * 0.006f, 0, p.x, p.y, p.z, 1}};
        r.DrawBox(gm::Mul(m, place), col);
    };
    const Float3 dark{0.13f, 0.004f, 0.008f}, blood{0.34f, 0.012f, 0.014f}, raw{0.62f, 0.12f, 0.12f};
    const float room = half[a] + half[c];
    if (w.kind == kWoundSlash) {
        const Float3 dir = gm::Normalize({across.x * std::cos(w.angle) + down.x * std::sin(w.angle),
                                          across.y * std::cos(w.angle) + down.y * std::sin(w.angle),
                                          across.z * std::cos(w.angle) + down.z * std::sin(w.angle)});
        const float len = std::min(0.20f, room * 0.9f);
        patch(at, dir, len, 0.024f, 0.001f, blood);
        patch(at, dir, len * 0.86f, 0.010f, 0.0025f, raw);
        patch(at, dir, len * 0.60f, 0.004f, 0.004f, dark);
        patch(Along(at, dir, len * 0.56f), dir, len * 0.20f, 0.008f, 0.0015f, blood);
    } else if (w.kind == kWoundStab) {
        const Float3 dir = gm::Normalize(Along(Scaled(down, 1.0f), across, 0.25f));
        patch(at, dir, 0.074f, 0.040f, 0.001f, blood);
        patch(at, dir, 0.058f, 0.015f, 0.0025f, raw);
        patch(at, dir, 0.048f, 0.006f, 0.004f, dark);
    } else {
        const float s = 0.035f + 0.05f * w.size;
        patch(at, across, s, s, 0.001f, blood);
        patch(at, gm::Normalize(Along(across, down, 1.0f)), s * 0.9f, s * 0.9f, 0.0018f, blood);
        patch(at, down, s * 0.34f, s * 0.34f, 0.003f, dark);
    }
    if (steep > 0.05f) {  // runs down the cloth for a few seconds
        const float run = std::clamp((time_ - w.born) * 0.045f, 0.01f, w.kind == kWoundBullet ? 0.16f : 0.22f);
        for (int k = 0; k < (w.kind == kWoundBullet ? 1 : 2); ++k) {
            const float shift = k ? 0.028f : -0.006f;
            const float len = run * (k ? 0.6f : 1.0f);
            const Float3 from = Along(at, across, shift);
            // stop at the lower edge of the face
            const float da = gm::Dot(gm::Sub(from, host.center), host.ax[a]), dc = gm::Dot(gm::Sub(from, host.center), host.ax[c]);
            const float va = gm::Dot(down, host.ax[a]), vc = gm::Dot(down, host.ax[c]);
            float limit = len;
            if (std::fabs(va) > 0.01f) limit = std::min(limit, (half[a] - da * (va > 0 ? 1.0f : -1.0f)) / std::fabs(va));
            if (std::fabs(vc) > 0.01f) limit = std::min(limit, (half[c] - dc * (vc > 0 ? 1.0f : -1.0f)) / std::fabs(vc));
            if (limit > 0.008f) patch(Along(from, down, limit * 0.5f), down, limit, 0.009f, 0.0006f, blood);
        }
    }
}

// Half a head: the jaw and one side of the skull are still on the neck, the other side is gone and the inside
// lies open. Sizes are fractions of the skull box; x runs toward the side that was lost.
void Game::DrawBrokenHead(render::IRenderer& r, const Bot& b, const BotBox& skull, const Mat4& place) const {
    const float side = static_cast<float>(b.headBroke);
    const Float3 half = skull.half;
    auto scaled = [](Float3 v, float k) { return Float3{v.x * k, v.y * k, v.z * k}; };
    auto at = [&](float x, float y, float z) {
        const float lx = x * side * half.x, ly = y * half.y, lz = z * half.z;
        return Float3{skull.center.x + skull.ax[0].x * lx + skull.ax[1].x * ly + skull.ax[2].x * lz,
                      skull.center.y + skull.ax[0].y * lx + skull.ax[1].y * ly + skull.ax[2].y * lz,
                      skull.center.z + skull.ax[0].z * lx + skull.ax[1].z * ly + skull.ax[2].z * lz};
    };
    // a matrix that takes x, y, z to the three given axes and the origin to `o`
    auto frame = [](Float3 x, Float3 y, Float3 z, Float3 o) {
        return Mat4{{x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, o.x, o.y, o.z, 1}};
    };
    auto block = [&](float x0, float x1, float y0, float y1, float z0, float z1, Float3 color) {
        r.DrawBox(gm::Mul(frame(scaled(skull.ax[0], (x1 - x0) * half.x), scaled(skull.ax[1], (y1 - y0) * half.y),
                                scaled(skull.ax[2], (z1 - z0) * half.z), at((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (z0 + z1) * 0.5f)),
                          place),
                  color);
    };
    const Float3 face = skull.color;                                                  // skin, or the balaclava
    const Float3 cover = b.team != 0 ? Float3{0.13f, 0.09f, 0.06f} : skull.color;      // hair under the helmet
    const Float3 skin{0.56f, 0.40f, 0.31f}, meat{0.42f, 0.03f, 0.035f}, torn{0.62f, 0.09f, 0.09f}, deep{0.16f, 0.008f, 0.01f},
        bone{0.86f, 0.82f, 0.70f};

    // what is left: the jaw and cheeks, the far side of the skull, a stub of the back
    block(-1.0f, 1.0f, -1.0f, -0.34f, -1.0f, 1.0f, face);
    block(-1.0f, 0.22f, -0.34f, -0.04f, -1.0f, 1.0f, face);
    block(-1.0f, -0.20f, -0.04f, 0.62f, -1.0f, 0.95f, face);
    block(-1.02f, -0.48f, 0.62f, 0.86f, -0.92f, 0.55f, cover);
    block(-0.20f, 0.55f, -0.04f, 0.34f, -1.0f, -0.55f, cover);
    block(-0.48f, -0.22f, 0.62f, 1.02f, -0.85f, -0.35f, cover);  // jagged points of the broken crown
    block(-0.48f, -0.30f, 0.62f, 0.78f, 0.10f, 0.42f, cover);
    block(-0.20f, 0.02f, -0.04f, 0.24f, 0.55f, 0.92f, face);
    // the one eye that is left, where it was on the whole face
    {
        const int kept = side > 0.0f ? 0 : 1;
        const float ex = -(b.team != 0 ? 0.040f : 0.037f) / half.x, ey = (b.team == 1 ? -0.001f : b.team == 2 ? 0.012f : 0.035f) / half.y;
        const float ez = (b.team != 0 ? 0.107f : 0.113f) / half.z;
        block(ex - 0.27f, ex + 0.27f, ey - 0.15f, ey + 0.15f, 0.92f, 1.03f, skin);
        block(ex - 0.23f, ex + 0.23f, ey + 0.13f, ey + 0.21f, 0.98f, 1.07f, {0.07f, 0.045f, 0.025f});  // brow
        DrawEye(r, at(ex, ey, ez), skull.ax[0], skull.ax[1], skull.ax[2], b.eye[kept], b.team, b.id, place);
    }
    // edge of bone along the break
    for (int i = 0; i < 6; ++i) {
        const float z = -0.82f + static_cast<float>(i) * 0.31f;
        const float tip = 0.62f + 0.07f * static_cast<float>((i * 5 + b.id) % 4);
        block(-0.29f, -0.18f, 0.50f, tip, z, z + 0.17f, bone);
    }
    // what is inside: half a brain in folds, torn flesh over the cut
    block(-0.10f, 0.20f, -0.10f, 0.10f, -0.70f, 0.20f, torn);
    block(0.10f, 0.50f, -0.12f, 0.02f, -0.20f, 0.45f, meat);
    block(0.22f, 0.62f, -0.34f, -0.24f, -0.55f, 0.15f, deep);
    block(0.60f, 0.92f, -0.46f, -0.28f, 0.30f, 0.70f, torn);  // a flap hanging over the edge
    block(0.90f, 1.04f, -0.72f, -0.36f, 0.36f, 0.62f, meat);
    for (int i = 0; i < 4; ++i) {  // splinters standing up out of the wound
        const float x = 0.30f + 0.17f * static_cast<float>(i), z = -0.75f + 0.45f * static_cast<float>((i * 3 + b.id) % 4);
        block(x, x + 0.06f, -0.34f, -0.34f + 0.20f + 0.06f * static_cast<float>(i % 2), z, z + 0.08f, bone);
    }

    // ragged flesh over the two cut faces
    const Float3 colors[3] = {skin, cover, {0.0f, 0.0f, 0.0f}};
    r.SetSurface(render::kSurfGore);
    // what is inside: half a brain, standing open
    if (brainMesh_ >= 0)
        r.DrawMesh(brainMesh_,
                   gm::Mul(frame(scaled(skull.ax[0], side * half.x * 0.46f), scaled(skull.ax[1], half.y * 0.46f),
                                 scaled(skull.ax[2], half.z * 0.80f), at(-0.22f, 0.22f, -0.04f)),
                           place),
                   colors);
    // the floor of the opening
    r.DrawMesh(gashMeshes_[b.id % 3],
               gm::Mul(frame(scaled(skull.ax[0], half.x * 0.78f), scaled(skull.ax[2], half.z * 2.0f), scaled(skull.ax[1], half.y * 0.30f),
                             at(0.61f, -0.36f, 0.0f)),
                       place),
               colors);
    // the face of the half that stayed
    r.DrawMesh(gashMeshes_[(b.id + 1) % 3],
               gm::Mul(frame(scaled(skull.ax[2], half.z * 1.9f), scaled(skull.ax[1], half.y * 0.70f), scaled(skull.ax[0], side * half.x * 0.28f),
                             at(-0.21f, 0.30f, -0.02f)),
                       place),
               colors);
    r.SetSurface(render::kSurfCloth);
}

// One eye, or what is left of it, at `at` on a face whose own axes are given (all bot-local).
void Game::DrawEye(render::IRenderer& r, Float3 at, Float3 right, Float3 up, Float3 fwd, int state, int team, int id, const Mat4& place) const {
    using render::BoxShape;
    auto box = [&](Float3 o, float x, float y, float z, float w, float h, float d, Float3 col, BoxShape shape = BoxShape::Cube) {
        const Float3 c{o.x + right.x * x + up.x * y + fwd.x * z, o.y + right.y * x + up.y * y + fwd.y * z, o.z + right.z * x + up.z * y + fwd.z * z};
        const Mat4 m{{right.x * w, right.y * w, right.z * w, 0, up.x * h, up.y * h, up.z * h, 0, fwd.x * d, fwd.y * d, fwd.z * d, 0, c.x, c.y, c.z, 1}};
        r.DrawShape(shape, gm::Mul(m, place), col);
    };
    const Float3 white{0.94f, 0.95f, 0.93f}, black{0.008f, 0.006f, 0.005f}, deep{0.11f, 0.004f, 0.006f}, meat{0.45f, 0.035f, 0.04f},
        nerve{0.62f, 0.10f, 0.09f};
    const Float3 iris = team == 1 ? Float3{0.10f, 0.22f, 0.34f} : Float3{0.16f, 0.08f, 0.03f};
    if (state == 0) {
        box(at, 0, 0, 0, 0.034f, 0.021f, 0.008f, white, BoxShape::Soft);
        box(at, 0, -0.001f, 0.0040f, 0.015f, 0.017f, 0.004f, iris);
        box(at, 0, -0.001f, 0.0062f, 0.0068f, 0.0085f, 0.002f, black);
        return;
    }
    box(at, 0, 0, -0.001f, 0.040f, 0.027f, 0.008f, meat, BoxShape::Soft);  // the socket, raw at the rim
    box(at, 0, 0, 0.002f, 0.028f, 0.018f, 0.006f, deep, BoxShape::Soft);
    if (state == 3) {  // burst: a few shreds hang out of it
        box(at, -0.008f, -0.020f, 0.004f, 0.005f, 0.022f, 0.004f, nerve);
        box(at, 0.006f, -0.017f, 0.004f, 0.007f, 0.015f, 0.004f, meat);
        box(at, 0.011f, -0.027f, 0.003f, 0.003f, 0.018f, 0.003f, meat);
        box(at, -0.002f, -0.010f, 0.006f, 0.010f, 0.007f, 0.004f, white);  // all that is left of the white
        return;
    }
    if (state == 2) {  // gone: the end of the nerve in an empty socket
        box(at, 0.003f, -0.012f, 0.006f, 0.006f, 0.022f, 0.005f, nerve);
        return;
    }
    // hanging out on the nerve
    Float3 h = EyeHang(fwd);
    const float sway = std::sin(time_ * 5.5f + static_cast<float>(id)) * 0.006f;
    h = {h.x + right.x * sway, h.y + right.y * sway, h.z + right.z * sway};
    const Float3 end{at.x + h.x, at.y + h.y, at.z + h.z};
    r.DrawShape(BoxShape::Cube, gm::Mul(LimbMatrix(at, end, 0.007f, 0.007f, right), place), nerve);
    box(end, 0, 0, 0.004f, 0.031f, 0.031f, 0.031f, white, BoxShape::Round);
    box(end, 0, -0.001f, 0.019f, 0.015f, 0.016f, 0.004f, iris);
    box(end, 0, -0.001f, 0.0212f, 0.007f, 0.008f, 0.002f, black);
    box(end, 0.004f, 0.013f, 0.008f, 0.012f, 0.006f, 0.012f, meat);
    box(at, 0, -0.022f, 0.003f, 0.005f, 0.020f, 0.003f, deep);
}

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
        Probe(r, {b.x, b.alive ? 1.2f : 0.35f, b.z});
        r.SetSurface(render::kSurfCloth);
        const bool broke = b.headBroke != 0 && cfg_.blood && !(b.severed & kCutHead) && gashMeshes_[0] >= 0;
        const BotBox* skull = nullptr;
        int headBox = 0;
        for (const BotBox& bx : rig.boxes) {
            if (b.severed && (b.severed & CutBitOf(bx.seg))) continue;  // that part lies somewhere else now
            if (bx.helmet && b.helmetOff) continue;
            if (bx.seg == kSegHead) {
                const int k = headBox++;
                if (k == 0 && broke) {  // the skull is drawn broken open below
                    skull = &bx;
                    continue;
                }
                // goggles, lens and eye slit sat on the part that is gone; the cover over the mouth stays
                if (skull && gm::Dot(gm::Sub(bx.center, skull->center), skull->ax[1]) > -skull->half.y * 0.2f) continue;
            }
            if (bx.eye && b.eye[(bx.eye - 1) & 1]) continue;  // drawn below, hurt or missing
            r.DrawShape(bx.shape, gm::Mul(bx.world, place), bx.color);
        }
        if (skull) DrawBrokenHead(r, b, *skull, place);
        else if (!(b.severed & kCutHead))
            for (int side = 0; side < 2; ++side)
                if (b.eye[side])
                    if (const BotBox* bx = EyeOf(rig, side)) DrawEye(r, bx->center, bx->ax[0], bx->ax[1], bx->ax[2], b.eye[side], b.team, b.id, place);
        r.SetSurface(render::kSurfPlain);
        if (b.spine) {  // the back laid open: torn muscle, rib stumps, vertebrae and the marrow inside them
            auto piece = [&](float x, float y, float z, float w, float h, float d, Float3 col, float tilt = 0.0f) {
                r.DrawBox(gm::Mul(gm::Mul(gm::Mul(gm::Scaling(w, h, d), gm::RotationZ(tilt)), gm::Translation(x, y, z)), gm::Mul(rig.neck, place)), col);
            };
            const Float3 deep{0.16f, 0.008f, 0.01f}, meat{0.42f, 0.03f, 0.035f}, torn{0.62f, 0.09f, 0.09f}, bone{0.86f, 0.82f, 0.70f},
                disc{0.66f, 0.62f, 0.55f}, marrow{0.86f, 0.55f, 0.34f}, cord{0.93f, 0.80f, 0.62f};
            piece(0.0f, 0.23f, -0.122f, 0.21f, 0.36f, 0.012f, deep);  // the cavity
            for (int k = 0; k < 9; ++k) {  // ragged rim
                const float y = 0.06f + 0.043f * static_cast<float>(k);
                const float j = std::sin(static_cast<float>(k * 7 + b.id * 3));
                piece(-0.115f - 0.014f * j, y, -0.132f, 0.040f + 0.012f * j, 0.050f, 0.024f, k % 2 ? meat : torn, 0.5f * j);
                piece(0.115f + 0.014f * j, y + 0.012f, -0.132f, 0.040f - 0.010f * j, 0.046f, 0.024f, k % 2 ? torn : meat, -0.6f * j);
            }
            for (int k = 0; k < 8; ++k) {  // the spine: body, bony spur, side wings, disc
                const float y = 0.065f + 0.047f * static_cast<float>(k);
                const bool broken = k == 4 || k == 5;  // where the round went through
                if (broken) {
                    piece(-0.021f, y, -0.142f, 0.018f, 0.032f, 0.030f, bone, 0.35f);  // shattered halves
                    piece(0.022f, y + 0.004f, -0.140f, 0.015f, 0.026f, 0.028f, bone, -0.5f);
                    piece(0.0f, y, -0.143f, 0.022f, 0.034f, 0.016f, marrow);
                    piece(0.002f, y + 0.006f, -0.153f, 0.010f, 0.046f, 0.008f, cord, k == 4 ? 0.25f : -0.3f);
                } else {
                    piece(0.0f, y, -0.140f, 0.050f, 0.032f, 0.034f, bone);
                    piece(0.0f, y - 0.006f, -0.166f, 0.014f, 0.018f, 0.026f, bone);
                    piece(-0.036f, y, -0.138f, 0.028f, 0.012f, 0.016f, bone, 0.25f);
                    piece(0.036f, y, -0.138f, 0.028f, 0.012f, 0.016f, bone, -0.25f);
                }
                piece(0.0f, y + 0.023f, -0.138f, 0.036f, 0.012f, 0.026f, disc);
                if (k >= 3 && k != 4 && k != 5) {  // ribs
                    piece(-0.075f, y - 0.004f, -0.130f, 0.060f, 0.011f, 0.012f, bone, 0.22f);
                    piece(0.075f, y - 0.004f, -0.130f, 0.060f, 0.011f, 0.012f, bone, -0.22f);
                }
            }
            piece(-0.05f, 0.045f, -0.145f, 0.016f, 0.085f, 0.012f, meat, 0.15f);  // hanging shreds
            piece(0.06f, 0.035f, -0.145f, 0.013f, 0.100f, 0.012f, torn, -0.2f);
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
                    if (bx.seg == w.seg && !bx.detail && k++ == w.k) {
                        host = &bx;
                        break;
                    }
                if (!host || (skull && host->seg == kSegHead) || (b.severed & CutBitOf(w.seg))) continue;
                DrawWound(r, w, *host, place);
            }
        }

        // rifle in the hands
        const int gi = b.guard ? -1 : botGunMesh_[b.team & 1];  // the guard is unarmed
        const Mat4 gunWorld = gm::Mul(rig.gun, place);
        if (!(b.severed & kCutArmR) && !(!b.alive && b.dropped) && gi >= 0 && static_cast<size_t>(gi) < meshes_.size() && meshes_[static_cast<size_t>(gi)].handle >= 0) {
            const MeshInfo& mi = meshes_[static_cast<size_t>(gi)];
            r.SetSurface(render::kSurfWeapon);
            DrawGun(r, mi, gunWorld);
            r.SetSurface(render::kSurfPlain);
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
    const Float3 vd = ViewDir();
    const Float3 right = gm::Normalize(gm::Cross({0, 1, 0}, vd)), up = gm::Cross(vd, right);
    if (!drops_.empty()) Probe(r, drops_.back().p);
    for (const BloodDrop& d : drops_) {
        const float dx = d.p.x - eye.x, dz = d.p.z - eye.z;
        if (dx * dx + dz * dz > 40.0f * 40.0f) continue;
        if (d.chunk) {  // torn lumps: two twisted blocks so none of them reads as a cube
            const float a = d.size * 37.0f;
            r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(d.size, d.size * 0.45f, d.size * 1.1f), gm::RotationY(a)), gm::Translation(d.p.x, d.p.y, d.p.z)), d.col);
            r.DrawBox(gm::Mul(gm::Mul(gm::Mul(gm::Scaling(d.size * 0.6f, d.size * 0.6f, d.size * 0.7f), gm::RotationX(a * 1.7f)), gm::RotationZ(a)),
                              gm::Translation(d.p.x + d.size * 0.3f, d.p.y + d.size * 0.15f, d.p.z)), {d.col.x * 0.7f, d.col.y * 0.7f, d.col.z * 0.7f});
            continue;
        }
        const float sp = std::sqrt(d.v.x * d.v.x + d.v.y * d.v.y + d.v.z * d.v.z);
        {  // a glossy droplet, stretched the way it flies
            float ax = d.v.x * right.x + d.v.y * right.y + d.v.z * right.z, ay = d.v.x * up.x + d.v.y * up.y + d.v.z * up.z;
            const float al = std::sqrt(ax * ax + ay * ay);
            if (al > 0.05f) { ax /= al; ay /= al; } else { ax = 0.0f; ay = 1.0f; }
            const float wd = d.size * 0.75f, ln = wd * (1.0f + std::min(3.5f, al * 0.55f));
            const Float3 u{(right.x * ax + up.x * ay) * ln, (right.y * ax + up.y * ay) * ln, (right.z * ax + up.z * ay) * ln};
            const Float3 v{(up.x * ax - right.x * ay) * wd, (up.y * ax - right.y * ay) * wd, (up.z * ax - right.z * ay) * wd};
            const float rgba[4] = {d.col.x * 1.15f, d.col.y, d.col.z, 0.95f};
            if (r.DrawSurfaceSprite(d.p, u, v, rgba, d.size * 500.0f, 8)) continue;
        }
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
        Probe(r, {g.p.x, g.p.y + 0.15f, g.p.z});
        r.SetSurface(render::kSurfPlain);
        for (const GibBox& bx : g.boxes) r.DrawShape(bx.shape, gm::Mul(bx.local, gw), bx.color);
        if (g.hasGun && g.gunMesh >= 0 && static_cast<size_t>(g.gunMesh) < meshes_.size() && meshes_[static_cast<size_t>(g.gunMesh)].handle >= 0) {
            const MeshInfo& mi = meshes_[static_cast<size_t>(g.gunMesh)];
            r.SetSurface(render::kSurfWeapon);
            DrawGun(r, mi, gm::Mul(g.gunLocal, gw));
            r.SetSurface(render::kSurfPlain);
        }
    }
}

void Game::DrawVehicles(render::IRenderer& r) const {
    for (const Vehicle& v : map_.vehicles) {
        const Float3 eye = Eye();
        const float dx = v.pos.x - eye.x, dz = v.pos.z - eye.z;
        const bool truck = v.kind == VehicleKind::Truck;
        if (dx * dx + dz * dz > 75.0f * 75.0f || !InView({v.pos.x, 1.2f, v.pos.z}, truck ? 3.8f : 2.6f)) continue;
        const int mesh = vehicleMeshes_[static_cast<int>(v.kind)];
        const Mat4 world = gm::Mul(gm::RotationY(v.yaw), gm::Translation(v.pos.x, v.pos.y, v.pos.z));
        if (mesh < 0) {  // renderer without mesh support
            r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(1.8f, 1.1f, truck ? 6.0f : 4.0f), gm::Translation(0.0f, 0.8f, 0.0f)), world), v.paint);
            continue;
        }
        // light taken above the roof, where its own shadow blocks do not reach
        Probe(r, {v.pos.x, truck ? 3.4f : 2.7f, v.pos.z});
        r.SetSurface(render::kSurfCar);
        const Float3 cols[3] = {v.paint, {0.56f, 0.57f, 0.58f}, {0.45f, 0.01f, 0.008f}};
        r.DrawMesh(mesh, world, cols);
    }
    r.SetSurface(render::kSurfPlain);
}

// window panes go on last, over the cab and whatever can be seen through it
void Game::DrawVehicleGlass(render::IRenderer& r) const {
    for (const Vehicle& v : map_.vehicles) {
        const int mesh = vehicleGlass_[static_cast<int>(v.kind)];
        const Float3 eye = Eye();
        const float dx = v.pos.x - eye.x, dz = v.pos.z - eye.z;
        const bool truck = v.kind == VehicleKind::Truck;
        if (mesh < 0 || dx * dx + dz * dz > 75.0f * 75.0f || !InView({v.pos.x, 1.2f, v.pos.z}, truck ? 3.8f : 2.6f)) continue;
        Probe(r, {v.pos.x, truck ? 3.4f : 2.7f, v.pos.z});
        r.SetSurface(render::kSurfCar);
        const Float3 cols[3] = {v.paint, {0.56f, 0.57f, 0.58f}, {0.45f, 0.01f, 0.008f}};
        r.DrawMeshGlass(mesh, gm::Mul(gm::RotationY(v.yaw), gm::Translation(v.pos.x, v.pos.y, v.pos.z)), cols);
    }
    r.SetSurface(render::kSurfPlain);
}

void Game::DrawPosters(render::IRenderer& r) const {
    for (size_t i = 0; i < posterMeshes_.size(); ++i) {
        const Poster& p = map_.posters[i];
        const Float3 mid{p.pos.x, p.pos.y - p.h * 0.5f, p.pos.z};
        const Float3 eye = Eye();
        const float dx = mid.x - eye.x, dz = mid.z - eye.z;
        if (dx * dx + dz * dz > 45.0f * 45.0f || !InView(mid, 1.0f)) continue;
        const float fx = std::sin(p.yaw), fz = std::cos(p.yaw);
        Probe(r, {mid.x + fx * 0.25f, mid.y, mid.z + fz * 0.25f});
        r.SetSurface(p.loose ? render::kSurfPaper : render::kSurfPaint);
        const Mat4 world = gm::Mul(gm::RotationY(p.yaw), gm::Translation(p.pos.x, p.pos.y, p.pos.z));
        const Float3 cols[3] = {p.paper, p.ink, p.accent};
        if (posterMeshes_[i] < 0) {  // renderer without mesh support: a plain sheet
            r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(p.w, p.h, 0.01f), gm::Translation(0.0f, -p.h * 0.5f, 0.006f)), world), p.paper);
            continue;
        }
        // every sheet catches the wind at its own moment
        if (p.loose) r.SetFlutter(0.075f, time_ + p.pos.x * 1.7f + p.pos.z * 0.9f, p.h, p.w * 0.5f);
        r.DrawMesh(posterMeshes_[i], world, cols);
        r.SetFlutter(0.0f, 0.0f, 1.0f, 1.0f);
    }
    r.SetSurface(render::kSurfPlain);
}

void Game::DrawGun(render::IRenderer& r, const MeshInfo& mi, const Mat4& world) const {
    const Float3 eye = CamEye();
    const float dx = world.m[12] - eye.x, dy = world.m[13] - eye.y, dz = world.m[14] - eye.z;
    if (mi.low >= 0 && dx * dx + dy * dy + dz * dz > 2.5f * 2.5f) {
        r.DrawMesh(mi.low, world, mi.colors);
        return;
    }
    r.DrawMesh(mi.handle, world, mi.colors);
    for (int h : mi.part)
        if (h >= 0) r.DrawMesh(h, world, mi.colors);
}

namespace {

// Looking the weapon over: keyframes of where its middle sits in front of the eyes and how it is turned.
struct InspectPose {
    Float3 at;                                   // view space
    float yaw = 0, pitch = 0, roll = 0, blend = 0;  // blend: 0 = in the usual hold, 1 = at `at`
};

InspectPose InspectAt(bool knife, float t) {
    struct Key {
        float t;
        InspectPose p;
    };
    static const Key gun[] = {
        {0.00f, {{0.05f, -0.10f, 0.52f}, 0.00f, 0.00f, 0.00f, 0.0f}},
        {0.13f, {{0.02f, -0.075f, 0.52f}, -1.22f, -0.08f, -0.22f, 1.0f}},  // the left side, muzzle turned across
        {0.34f, {{0.01f, -0.070f, 0.50f}, -1.06f, -0.16f, -0.52f, 1.0f}},
        {0.52f, {{0.01f, -0.080f, 0.55f}, 0.98f, -0.08f, 0.50f, 1.0f}},    // turned over: the ejection side
        {0.70f, {{0.02f, -0.075f, 0.53f}, 1.16f, -0.14f, 0.30f, 1.0f}},
        {0.83f, {{0.07f, -0.085f, 0.49f}, -0.22f, -0.30f, -0.55f, 0.8f}},  // tipped up to check the magazine
        {0.93f, {{0.08f, -0.095f, 0.49f}, -0.18f, -0.24f, -0.45f, 0.7f}},
        {1.00f, {{0.08f, -0.11f, 0.50f}, 0.00f, 0.00f, 0.00f, 0.0f}},
    };
    static const Key blade[] = {
        {0.00f, {{0.12f, -0.10f, 0.42f}, 0.00f, 0.00f, 0.00f, 0.0f}},
        {0.14f, {{0.02f, -0.050f, 0.40f}, -0.95f, -0.42f, 0.05f, 1.0f}},  // the flat of the blade
        {0.34f, {{0.01f, -0.045f, 0.39f}, -0.80f, -0.55f, 0.22f, 1.0f}},
        {0.48f, {{0.08f, -0.060f, 0.42f}, -0.10f, -0.15f, 0.00f, 0.8f}},  // twirl
        {0.64f, {{0.07f, -0.060f, 0.42f}, 0.05f, -0.15f, 0.00f, 0.8f}},
        {0.74f, {{0.00f, -0.050f, 0.40f}, 1.35f, -0.35f, -0.05f, 1.0f}},  // the other face
        {0.88f, {{0.01f, -0.048f, 0.40f}, 1.20f, -0.50f, -0.25f, 1.0f}},
        {1.00f, {{0.12f, -0.10f, 0.42f}, 0.00f, 0.00f, 0.00f, 0.0f}},
    };
    const Key* k = knife ? blade : gun;
    const int n = knife ? static_cast<int>(sizeof(blade) / sizeof(blade[0])) : static_cast<int>(sizeof(gun) / sizeof(gun[0]));
    t = std::clamp(t, 0.0f, 1.0f);
    int i = 0;
    while (i < n - 2 && t > k[i + 1].t) ++i;
    const float u = SmoothStep(std::clamp((t - k[i].t) / (k[i + 1].t - k[i].t), 0.0f, 1.0f));
    const InspectPose &a = k[i].p, &b = k[i + 1].p;
    auto mix = [u](float x, float y) { return x + (y - x) * u; };
    return {{mix(a.at.x, b.at.x), mix(a.at.y, b.at.y), mix(a.at.z, b.at.z)}, mix(a.yaw, b.yaw), mix(a.pitch, b.pitch), mix(a.roll, b.roll),
            mix(a.blend, b.blend)};
}

// The knife hand during a move: offset and turn from the idle hold.
struct KnifePose {
    Float3 p{0, 0, 0};
    float pitch = 0, yaw = 0, roll = 0;
};

KnifePose KnifeAt(int kind, float t) {
    struct Key {
        float t;
        KnifePose k;
    };
    static const Key kSlash[] = {{0.00f, {}},
                                 {0.20f, {{0.09f, 0.085f, -0.02f}, -0.45f, 0.80f, -0.80f}},
                                 {0.40f, {{-0.12f, 0.030f, 0.10f}, 0.05f, -0.45f, -0.85f}},
                                 {0.58f, {{-0.23f, -0.060f, 0.04f}, 0.35f, -0.95f, -0.75f}},
                                 {1.00f, {}}};
    static const Key kBack[] = {{0.00f, {}},
                                {0.20f, {{-0.20f, 0.070f, 0.00f}, -0.40f, -0.80f, 0.90f}},
                                {0.40f, {{-0.07f, 0.040f, 0.10f}, -0.05f, 0.05f, 0.95f}},
                                {0.58f, {{0.08f, -0.030f, 0.05f}, 0.25f, 0.85f, 0.80f}},
                                {1.00f, {}}};
    static const Key kStab[] = {{0.00f, {}},
                                {0.26f, {{0.03f, 0.030f, -0.10f}, -0.10f, 0.40f, -0.50f}},
                                {0.42f, {{-0.09f, 0.045f, 0.15f}, 0.10f, 0.18f, -0.60f}},
                                {0.64f, {{-0.09f, 0.040f, 0.14f}, 0.14f, 0.16f, -0.55f}},
                                {1.00f, {}}};
    if (kind < 0) return {};
    const Key* keys = kind == 0 ? kSlash : kind == 1 ? kBack : kStab;
    for (int i = 0; i < 4; ++i) {
        if (t > keys[i + 1].t) continue;
        float u = std::clamp((t - keys[i].t) / (keys[i + 1].t - keys[i].t), 0.0f, 1.0f);
        // the cut itself (second span) is fast and linear, the rest eases
        u = i == 1 ? u * (0.6f + 0.4f * u) : u * u * (3.0f - 2.0f * u);
        const KnifePose &a = keys[i].k, &b = keys[i + 1].k;
        return {{a.p.x + (b.p.x - a.p.x) * u, a.p.y + (b.p.y - a.p.y) * u, a.p.z + (b.p.z - a.p.z) * u},
                a.pitch + (b.pitch - a.pitch) * u, a.yaw + (b.yaw - a.yaw) * u, a.roll + (b.roll - a.roll) * u};
    }
    return {};
}

}  // namespace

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

    const Float3 hip = st.slot == 1 ? Float3{0.11f, -0.125f, 0.42f} : (st.slot == 2 ? Float3{0.15f, -0.135f, 0.42f} : Float3{0.14f, -0.15f, 0.51f});
    const Float3 lift{0.0f, reloading_ ? 0.035f : 0.0f, 0.0f};  // the gun comes up into view to be worked on
    const Float3 sight{0.0f, -mi.sightY, (st.slot == 1 ? 0.34f : 0.30f) - mi.sightZ};
    const Float3 off = Lerp3(hip, sight, ads);

    const float bobDamp = 1.0f - 0.8f * ads;
    const float bobX = std::sin(bobPhase_) * 0.013f * speedFrac_ * bobDamp * shake * (1.0f + 0.6f * spr);
    const float bobY = (0.5f - 0.5f * std::cos(2.0f * bobPhase_)) * 0.014f * speedFrac_ * bobDamp * shake * (1.0f + 0.6f * spr);
    const float breathe = std::sin(time_ * 1.3f) * 0.0035f * (1.0f - 0.7f * ads) * (1.0f + 0.25f * cfg_.bodycam);

    const float progress = reloading_ && st.reload > 0.0f ? 1.0f - reloadT_ / st.reload : 0.0f;
    const float reloadDip = reloading_ ? std::sin(gm::kPi * std::clamp(progress, 0.0f, 1.0f)) : 0.0f;
    const float raise = SmoothStep(switchAnim_);

    float pitchTilt = -kickAnim_ * 0.07f * (1.0f - 0.4f * ads) + reloadDip * 0.22f + spr * 0.50f;
    float yawTilt = -0.03f * (1.0f - ads) + reloadDip * 0.20f + spr * 0.60f;
    float rollTilt = swayRoll_ + spr * 0.18f;
    float fwd = -kickAnim_ * 0.05f * (1.0f - 0.4f * ads) - kickZ_ * 0.035f;
    float down = -reloadDip * 0.05f - spr * 0.10f;
    float side = 0.0f;
    // drawing a gun: it swings up from below, goes a little past its place and comes back
    const float drawT = !st.melee && switchAnim_ > 0.0f ? 1.0f - switchAnim_ : -1.0f;
    if (drawT >= 0.0f) {
        const float x = std::clamp((drawT - 0.34f) / 0.30f, 0.0f, 1.0f);
        const float low = 1.0f - SmoothStep(std::clamp(drawT / 0.46f, 0.0f, 1.0f)) - 0.11f * std::sin(gm::kPi * x);  // 1 = still down
        const bool small = st.slot == 1;
        down -= low * (small ? 0.22f : 0.28f);
        side += low * (small ? 0.03f : 0.09f);
        pitchTilt += low * (small ? -1.10f : 0.55f);  // a pistol snaps up muzzle first, a long gun butt first
        yawTilt += low * (small ? 0.10f : 0.55f);
        rollTilt += low * (small ? -0.70f : 0.90f);
    }
    Float3 knifeOff{0, 0, 0};
    float spin = 0.0f;  // the flip of the blade while it is being drawn
    if (st.melee) {
        pitchTilt += raise * 0.6f;
        down -= raise * 0.30f;
        // idle: the point a little up and in towards the middle of the view
        pitchTilt += -0.18f;
        yawTilt += -0.38f;
        rollTilt += -0.25f;
        KnifePose pose = KnifeAt(meleeAnim_ > 0.0f ? meleeKind_ : -1, 1.0f - meleeAnim_);
        knifeOff = pose.p;
        pitchTilt += pose.pitch;
        yawTilt += pose.yaw;
        rollTilt += pose.roll;
        if (switchAnim_ > 0.0f) {  // draw: swung up from the hip, flipped once end over end, settling with a small overshoot
            const float t = 1.0f - switchAnim_;
            const float up = SmoothStep(std::clamp(t / 0.45f, 0.0f, 1.0f));
            const float flip = SmoothStep(std::clamp((t - 0.18f) / 0.56f, 0.0f, 1.0f));
            spin = flip < 1.0f ? flip * 2.0f * gm::kPi : 0.0f;
            const float settle = t > 0.72f ? std::sin((t - 0.72f) / 0.28f * gm::kPi) : 0.0f;
            // the common raise/lower of switching is replaced by this path
            down += raise * 0.30f - (1.0f - up) * 0.26f + std::sin(gm::kPi * flip) * 0.035f + settle * 0.014f;
            pitchTilt += -raise * 0.6f + settle * -0.10f;
            rollTilt += (1.0f - up) * 1.5f;
            knifeOff.x += (1.0f - up) * 0.10f;
        }
    }
    // ---- moving parts: where the magazine, slide / bolt, pump and both hands are right now ----
    auto seg = [](float t, float a, float b) { return SmoothStep(std::clamp((t - a) / (b - a), 0.0f, 1.0f)); };
    auto hump = [](float t, float a, float b) { return t <= a || t >= b ? 0.0f : std::sin(gm::kPi * (t - a) / (b - a)); };
    const bool bolt = std::strcmp(st.id, "longbow") == 0 || std::strcmp(st.id, "osprey") == 0;
    const bool pump = std::strcmp(st.id, "breaker_pump") == 0;
    const bool hasMag = mi.part[0] >= 0 && st.pellets <= 1;
    const bool topMag = hasMag && mi.magPos.y > mi.muzzle.y + 0.02f;
    const float interval = 60.0f / static_cast<float>(std::max(1, st.rpm));
    const float shotPhase = fireCd_ > 0.0f ? std::clamp(1.0f - fireCd_ / interval, 0.0f, 1.0f) : 1.0f;

    Float3 magOff{0, 0, 0};
    float slide = 0.0f, pumpZ = 0.0f;
    float toMag = 0.0f, toRack = 0.0f, shell = 0.0f, boltHand = 0.0f;
    const float p = progress;
    if (!st.melee && !bolt && !pump) slide = std::sin(gm::kPi * std::clamp(1.0f - kickAnim_, 0.0f, 1.0f)) * (kickAnim_ > 0.0f ? 0.045f : 0.0f);
    if (st.slot == 1 && w.ammo == 0 && !reloading_) slide = 0.045f;  // slide locked back on an empty pistol
    if (reloading_) {
        if (hasMag) {
            toMag = seg(p, 0.02f, 0.16f) * (1.0f - seg(p, 0.66f, 0.76f));
            const float out = seg(p, 0.18f, 0.36f) * (1.0f - seg(p, 0.44f, 0.62f));
            // a magazine that lies on top of the gun is lifted off it instead of dropping out
            magOff = topMag ? Float3{-0.09f * out, 0.085f * out, -0.05f * out} : Float3{-0.05f * out, -0.34f * out, -0.06f * out};
            pitchTilt -= 0.16f * hump(p, 0.60f, 0.70f);  // the slap that seats the magazine
            pitchTilt += 0.10f * hump(p, 0.17f, 0.31f);  // a flick that throws the old one out
            rollTilt -= 0.16f * hump(p, 0.43f, 0.58f);   // turned to meet the new one
            if (!reloadEmpty_) pitchTilt -= 0.08f * hump(p, 0.80f, 0.96f);  // and a last settling toss
            rollTilt += 0.38f * seg(p, 0.0f, 0.15f) * (1.0f - seg(p, 0.66f, 0.80f));
            if (reloadEmpty_) {
                toRack = seg(p, 0.70f, 0.78f) * (1.0f - seg(p, 0.92f, 1.0f));
                slide = std::max(st.slot == 1 && p < 0.84f ? 0.045f : 0.0f, 0.065f * hump(p, 0.78f, 0.90f));
            }
        } else {  // shells pushed in one at a time
            toMag = seg(p, 0.0f, 0.12f) * (1.0f - seg(p, 0.86f, 0.98f));
            shell = std::max(0.0f, std::sin(p * gm::kPi * 8.0f)) * toMag;
            rollTilt += 0.42f * toMag;
        }
    } else if (drawT >= 0.0f && sinceShot_ >= interval) {  // the end of the draw: a round is chambered
        if (bolt) {
            boltHand = seg(drawT, 0.40f, 0.52f) * (1.0f - seg(drawT, 0.84f, 0.96f));
            slide = 0.095f * seg(drawT, 0.54f, 0.65f) * (1.0f - seg(drawT, 0.70f, 0.82f));
            rollTilt += 0.28f * hump(drawT, 0.30f, 0.96f) - 0.16f * boltHand;
        } else if (pump) {
            pumpZ = -0.085f * hump(drawT, 0.50f, 0.84f);
            pitchTilt -= 0.14f * hump(drawT, 0.50f, 0.86f);
            rollTilt += 0.30f * hump(drawT, 0.35f, 0.96f);
        } else {
            toRack = seg(drawT, 0.32f, 0.50f) * (1.0f - seg(drawT, 0.76f, 0.94f));
            slide = std::max(slide, (st.slot == 1 ? 0.045f : 0.065f) * hump(drawT, 0.52f, 0.76f));
            rollTilt += (st.slot == 1 ? -0.24f : 0.34f) * hump(drawT, 0.30f, 0.94f);
            pitchTilt -= 0.10f * hump(drawT, 0.70f, 0.84f);  // the bolt slams home
        }
    } else if (bolt && shotPhase < 1.0f && w.ammo > 0) {
        boltHand = seg(shotPhase, 0.10f, 0.24f) * (1.0f - seg(shotPhase, 0.82f, 0.96f));
        slide = 0.095f * seg(shotPhase, 0.28f, 0.48f) * (1.0f - seg(shotPhase, 0.58f, 0.78f));
        rollTilt -= 0.16f * boltHand;
    } else if (pump && shotPhase < 1.0f) {
        pumpZ = -0.085f * hump(shotPhase, 0.22f, 0.82f);
        pitchTilt -= 0.07f * hump(shotPhase, 0.22f, 0.82f);
    }

    // ---- inspect: the weapon is turned over in front of the eyes ----
    InspectPose look;
    const float lookT = inspectW_ > 0.0f ? inspectT_ / InspectTime(st) : 0.0f;
    if (inspectW_ > 0.0f) look = InspectAt(st.melee, lookT);
    const float lookW = inspectW_ * look.blend;
    if (inspectW_ > 0.0f) {
        auto turn = [](float angle) { return std::remainder(angle, 2.0f * gm::kPi); };  // shortest way back when cancelled
        if (st.melee) {
            spin = turn(4.0f * gm::kPi * seg(lookT, 0.38f, 0.66f)) * inspectW_;
        } else if (st.slot == 1) {  // a pistol is twirled on the trigger finger between its two sides
            spin = turn(2.0f * gm::kPi * seg(lookT, 0.37f, 0.54f)) * inspectW_;
        }
        if (hasMag) {  // the magazine is pulled out a little, looked at and pushed back
            const float out = hump(lookT, 0.80f, 0.97f) * inspectW_;
            magOff = topMag ? Float3{-0.03f * out, 0.055f * out, 0.0f} : Float3{-0.01f * out, -0.085f * out, -0.015f * out};
            toMag = seg(lookT, 0.74f, 0.83f) * (1.0f - seg(lookT, 0.93f, 0.99f)) * inspectW_;
        }
    }

    pitchTilt -= jitY_ * 1.6f;
    yawTilt += jitX_ * 1.6f;
    const Mat4 rest = gm::Mul(gm::Mul(gm::Mul(gm::RotationZ(rollTilt), gm::RotationX(pitchTilt)), gm::RotationY(yawTilt)),
                              gm::Translation(off.x + side + knifeOff.x + bobX + swayX_ + jitX_,
                                              off.y + knifeOff.y + lift.y + bobY + down + swayY_ + breathe + jitY_ * 0.5f,
                                              off.z + knifeOff.z + fwd + (st.slot == 1 ? 0.07f * toRack : 0.0f)));  // room to rack
    Mat4 local = rest;
    if (inspectW_ > 0.0f) {  // turned about its own middle, which is carried to where it can be seen
        const Float3 mid{0.0f, st.melee ? 0.0f : mi.sightY * 0.3f, st.melee ? 0.06f : (mi.minZ + mi.maxZ) * 0.5f};
        const Float3 now = gm::TransformPoint(rest, mid);
        const float reach = st.slot == 1 ? 0.80f : 1.0f;  // small things are held closer
        const Float3 to = Lerp3(now, {look.at.x, look.at.y, look.at.z * reach}, lookW);
        const Mat4 turned = gm::Mul(gm::Mul(gm::RotationZ(look.roll * inspectW_), gm::RotationX(look.pitch * inspectW_)),
                                    gm::RotationY(look.yaw * inspectW_));
        local = gm::Mul(gm::Mul(gm::Mul(gm::Mul(gm::Translation(-mid.x, -mid.y, -mid.z), turned), gm::Translation(mid.x, mid.y, mid.z)), rest),
                        gm::Translation(to.x - now.x, to.y - now.y, to.z - now.z));
    }
    // points that stay where they are in front of the eyes while the gun turns (elbows, a hand let go)
    const Mat4 unturn = inspectW_ > 0.0f ? gm::InverseRigid(local) : gm::Identity();
    const Mat4 hold = inspectW_ > 0.0f ? gm::Mul(rest, unturn) : gm::Identity();
    const Float3 viewDir = ViewDir();
    const Float3 rightV = gm::Normalize(gm::Cross({0, 1, 0}, viewDir));
    const Float3 upV = gm::Cross(viewDir, rightV);
    const Float3 upRoll{upV.x * std::cos(camRoll_) + rightV.x * std::sin(camRoll_), upV.y * std::cos(camRoll_) + rightV.y * std::sin(camRoll_),
                        upV.z * std::cos(camRoll_) + rightV.z * std::sin(camRoll_)};
    const Mat4 world = gm::Mul(local, gm::CameraToWorld(CamEye(), viewDir, upRoll));
    r.SetProbe(camSun_, AmbientAt(Eye()) * 1.05f);
    r.SetSurface(render::kSurfWeapon);
    // the weapon alone turns while it is flipped: a knife about its grip, a pistol about its trigger guard
    const Float3 hub = st.melee ? Float3{0.0f, 0.0f, -0.04f} : Float3{0.0f, -0.012f, 0.028f};
    const Mat4 gunWorld = spin != 0.0f ? gm::Mul(gm::Mul(gm::Mul(gm::Translation(-hub.x, -hub.y, -hub.z), gm::RotationX(spin)),
                                                        gm::Translation(hub.x, hub.y, hub.z)), world)
                                       : world;
    r.DrawMesh(mi.handle, gunWorld, mi.colors);
    ejectWorld_ = gm::TransformPoint(gunWorld, {mi.ejector.x - 0.008f, mi.ejector.y, mi.ejector.z});
    ejectSeen_ = true;
    auto part = [&](int k, Float3 o) {
        if (mi.part[k] >= 0) r.DrawMesh(mi.part[k], gm::Mul(gm::Translation(o.x, o.y, o.z), gunWorld), mi.colors);
    };
    part(0, magOff);
    part(1, {0.0f, 0.0f, -slide});
    part(2, {0.0f, 0.0f, pumpZ});
    r.SetSurface(render::kSurfCloth);

    // ---- hands: palms, jointed fingers, sleeves ----
    const Float3 sleeve{0.21f, 0.23f, 0.16f}, cuff{0.12f, 0.13f, 0.09f}, glove{0.33f, 0.26f, 0.17f}, pad{0.13f, 0.11f, 0.09f};  // coyote gloves
    auto box = [&](Float3 c, Float3 s, Float3 col) {
        r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(s.x, s.y, s.z), gm::Translation(c.x, c.y, c.z)), world), col);
    };
    auto limb = [&](Float3 p0, Float3 p1, float wd, float dp, Float3 col) {
        r.DrawBox(gm::Mul(LimbMatrix(p0, p1, wd, dp, {0, 1, 0}), world), col);
    };
    auto finger = [&](Float3 a, Float3 b, Float3 c, Float3 d, float wd) {  // three phalanges and a knuckle pad
        limb(a, b, wd, wd, glove);
        limb(b, c, wd * 0.93f, wd * 0.93f, glove);
        limb(c, d, wd * 0.84f, wd * 0.84f, glove);
        box(b, {wd * 1.08f, wd * 1.08f, wd * 1.08f}, pad);
    };
    auto arm = [&](Float3 wrist, Float3 elbow) {
        const Float3 d = gm::Sub(elbow, wrist);
        auto at = [&](float k) { return Float3{wrist.x + d.x * k, wrist.y + d.y * k, wrist.z + d.z * k}; };
        limb(wrist, at(0.10f), 0.062f, 0.052f, glove);
        limb(at(0.09f), at(0.17f), 0.078f, 0.068f, cuff);
        limb(at(0.16f), at(0.55f), 0.082f, 0.074f, sleeve);
        limb(at(0.53f), at(1.0f), 0.100f, 0.092f, sleeve);
    };
    if (st.melee) {
        // fist around the handle: palm on the right, fingers curled under and round, thumb along the spine
        const float open = std::fabs(std::sin(spin * 0.5f));  // the fingers loosen to let it turn
        box({0.024f, -0.004f, -0.060f}, {0.022f, 0.052f, 0.086f}, glove);
        for (int k = 0; k < 4; ++k) {
            const float z = -0.026f - 0.0205f * static_cast<float>(k);
            finger({0.026f, -0.020f, z}, {0.012f, -0.038f - 0.010f * open, z}, {-0.014f - 0.008f * open, -0.032f - 0.012f * open, z},
                   {-0.022f - 0.012f * open, -0.006f - 0.022f * open, z}, 0.0185f);
        }
        finger({0.018f, 0.014f, -0.088f}, {0.010f, 0.031f + 0.012f * open, -0.060f}, {-0.002f, 0.032f + 0.016f * open, -0.034f},
               {-0.009f, 0.027f + 0.018f * open, -0.016f}, 0.021f);
        arm({0.022f, -0.014f, -0.100f}, gm::TransformPoint(hold, {0.17f, -0.31f, -0.46f}));
        // blood on the blade after it has been used
        if (cfg_.blood && knifeBlood_ > 0.0f) {
            auto smear = [&](float y, float z, float h, float len, Float3 col) {
                for (float x : {-0.0028f, 0.0028f})
                    r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(0.0006f, h, len), gm::Translation(x, y, z)), gunWorld), col);
            };
            r.SetSurface(render::kSurfPlain);
            const int marks = static_cast<int>(knifeBlood_ * 11.0f);
            for (int k = 0; k < marks; ++k) {
                const float q = static_cast<float>(k);
                const float z = 0.205f - 0.016f * q + 0.006f * std::sin(q * 7.3f);
                const float y = -0.006f + 0.010f * std::sin(q * 4.1f);
                smear(y, z, 0.006f + 0.006f * std::fabs(std::sin(q * 2.3f)), 0.018f + 0.012f * std::fabs(std::sin(q * 5.7f)),
                      k % 3 ? Float3{0.34f, 0.010f, 0.012f} : Float3{0.20f, 0.004f, 0.008f});
            }
            smear(-0.0175f, 0.11f, 0.0045f, 0.19f * knifeBlood_, {0.42f, 0.015f, 0.015f});  // along the edge
            r.SetSurface(render::kSurfCloth);
        }
    } else {
        // right hand: on the grip, or working the bolt
        const Float3 bk{-0.010f * boltHand, 0.0f, 0.0f};
        auto rh = [&](float x, float y, float z) {  // blend each point of the hand toward the bolt handle
            const Float3 at{x + bk.x + boltHand * 0.048f, y + boltHand * 0.078f, z + boltHand * (0.012f - slide)};
            return at;
        };
        box(rh(0.027f, -0.035f, -0.022f), {0.030f, 0.080f, 0.052f}, glove);                        // palm
        box(rh(0.004f, -0.018f, -0.050f), {0.052f, 0.040f, 0.030f}, glove);                        // web of the thumb
        finger(rh(0.030f, -0.012f, -0.008f), rh(0.026f, -0.022f, 0.030f), rh(0.012f, -0.028f, 0.046f), rh(-0.004f, -0.030f, 0.040f), 0.017f);  // trigger finger
        for (int k = 0; k < 3; ++k) {
            const float y = -0.044f - 0.0195f * static_cast<float>(k);
            const float back = 0.006f * static_cast<float>(k);
            finger(rh(0.029f, y, -0.008f - back), rh(0.020f, y - 0.002f, 0.017f - back), rh(-0.010f, y - 0.004f, 0.019f - back),
                   rh(-0.022f, y - 0.005f, -0.002f - back), 0.0182f);
        }
        finger(rh(0.010f, -0.006f, -0.046f), rh(-0.020f, 0.000f, -0.028f), rh(-0.025f, 0.000f, 0.000f), rh(-0.022f, -0.002f, 0.024f), 0.021f);  // thumb
        arm(rh(0.018f, -0.050f, -0.048f), gm::TransformPoint(hold, {0.13f + 0.02f * boltHand, -0.27f, -0.50f}));

        // left hand: under the handguard (cupping the grip for pistols), travels for reload and pump
        const bool pistol = st.slot == 1;
        const Float3 home = pistol ? Float3{-0.012f, -0.062f, -0.006f} : Float3{0.0f, mi.foreBottom - 0.016f, mi.foreZ + pumpZ};
        const Float3 magAt{mi.magPos.x + magOff.x, mi.magPos.y + (topMag ? 0.028f : -0.055f) + magOff.y, mi.magPos.z + magOff.z};
        const Float3 port = hasMag ? magAt : Float3{-0.005f, -0.050f + 0.030f * shell, 0.07f};
        const Float3 rack{-0.035f, 0.070f, (pistol ? -0.030f : 0.070f) - slide};
        Float3 lh = Lerp3(home, port, toMag);
        lh = Lerp3(lh, rack, toRack);
        const float away = std::max(toMag, toRack);
        // while the gun is turned over, the left hand lets go and waits below until the magazine check
        const float leave = lookW * (1.0f - seg(lookT, 0.72f, 0.80f));
        if (leave > 0.0f) lh = Lerp3(lh, gm::TransformPoint(unturn, {-0.26f, -0.44f, 0.42f}), leave);
        auto L = [&](float x, float y, float z) { return Float3{lh.x + x, lh.y + y, lh.z + z}; };
        if (pistol && away < 0.3f) {  // two handed hold: fingers wrapped over the right hand
            box(L(-0.022f, 0.004f, -0.010f), {0.030f, 0.072f, 0.055f}, glove);
            for (int k = 0; k < 4; ++k) {
                const float y = 0.028f - 0.019f * static_cast<float>(k);
                finger(L(-0.022f, y, 0.010f), L(-0.006f, y - 0.002f, 0.040f), L(0.022f, y - 0.004f, 0.038f), L(0.040f, y - 0.006f, 0.018f), 0.0178f);
            }
            finger(L(-0.020f, 0.040f, -0.030f), L(-0.022f, 0.052f, -0.004f), L(-0.021f, 0.056f, 0.022f), L(-0.020f, 0.058f, 0.042f), 0.020f);
        } else {
            box(L(-0.004f, -0.004f, 0.0f), {0.056f, 0.030f, 0.086f}, glove);  // palm
            for (int k = 0; k < 4; ++k) {
                const float z = -0.032f + 0.021f * static_cast<float>(k);
                finger(L(0.014f, -0.006f, z), L(0.040f, 0.006f, z), L(0.043f, 0.030f, z), L(0.033f, 0.046f, z), 0.0188f);
            }
            finger(L(-0.026f, 0.000f, -0.028f), L(-0.040f, 0.022f, -0.006f), L(-0.038f, 0.036f, 0.020f), L(-0.032f, 0.042f, 0.040f), 0.021f);
        }
        // reaching over the gun for a top magazine, the elbow stays down
        Float3 elbow = topMag ? Lerp3(L(-0.19f, -0.25f, -0.52f), {-0.34f, -0.30f, -0.42f}, away) : L(-0.19f, -0.25f, -0.52f);
        if (pistol) elbow = Lerp3(elbow, L(-0.20f, -0.42f, -0.10f), toRack);  // from below, not past the lens
        arm(L(-0.030f, -0.020f, -0.040f), gm::TransformPoint(hold, elbow));
        if (reloading_ && !hasMag && shell > 0.1f) box(L(0.006f, 0.030f, 0.010f), {0.022f, 0.022f, 0.062f}, {0.55f, 0.10f, 0.08f});  // a shell
    }

    r.SetSurface(render::kSurfPlain);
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

// Camera settings of the frame: exposure, the muzzle flash light and the body camera processing.
// The player as the security cameras see him.
void Game::DrawSelfFigure(render::IRenderer& r) {
    if (!alive_ || fly_ || !InView({body_.x, body_.y + 0.9f, body_.z}, 1.2f)) return;
    BotPoseIn in;
    in.team = 1;
    in.speed = speedMs_;
    in.phase = bobPhase_;
    in.aim = 1.0f;
    in.crouch = crouchT_;
    BotRig rig;
    BuildBot(in, rig);
    const Mat4 place = gm::Mul(gm::RotationY(yaw_), gm::Translation(body_.x, body_.y, body_.z));
    Probe(r, {body_.x, body_.y + 1.2f, body_.z});
    r.SetSurface(render::kSurfCloth);
    for (const BotBox& bx : rig.boxes) r.DrawShape(bx.shape, gm::Mul(bx.world, place), bx.color);
    const WeaponStats* st = slots_[cur_].st;
    const int gi = st ? StatsIndex(st) : -1;
    if (gi >= 0 && static_cast<size_t>(gi) < meshes_.size() && meshes_[static_cast<size_t>(gi)].handle >= 0) {
        r.SetSurface(render::kSurfWeapon);
        DrawGun(r, meshes_[static_cast<size_t>(gi)], gm::Mul(rig.gun, place));
    }
    r.SetSurface(render::kSurfPlain);
}

// Renders what one of the security cameras sees into the booth monitor. Only while you are close enough to watch
// it, and only every fourth frame (a CCTV picture is choppy anyway), so that it costs little.
void Game::RenderCctv(render::IRenderer& r) {
    if (!map_.guard.on || map_.cameras.empty()) return;
    const GuardPost& g = map_.guard;
    const Float3 e = Eye();
    const float dx = g.screen.x - e.x, dz = g.screen.z - e.z;
    if (dx * dx + dz * dz > 11.0f * 11.0f || e.z > g.screen.z || !InView(g.screen, 0.6f)) return;
    // nothing to gain from a picture behind a wall: the middle or an edge of the screen has to be visible
    bool seen = false;
    for (float k : {0.0f, -0.9f, 0.9f})
        seen = seen || LineOfSight(map_.solids, e, {g.screen.x + g.screenR.x * k, g.screen.y, g.screen.z - 0.06f});
    if (!seen) return;
    const int cam = static_cast<int>(time_ / 4.5f) % static_cast<int>(map_.cameras.size());
    if (cctvWait_ > 0 && cam == cctvShown_) {
        --cctvWait_;
        return;
    }
    const SecurityCamera& c = map_.cameras[static_cast<size_t>(cam)];
    const Float3 dir = gm::Normalize(gm::Sub(c.look, c.pos));
    const Float3 right = gm::Normalize(gm::Cross({0, 1, 0}, dir));
    const Float3 up = gm::Cross(dir, right);
    const float aspect = 16.0f / 9.0f;

    cctv_ = true;
    cctvEye_ = c.pos;
    cctvDir_ = dir;
    r.SetBrightness(cfg_.brightness * 1.15f);
    r.SetFlashLight({}, {}, 0.0f);
    r.SetOccluders(nullptr, 0);
    if (r.BeginScreen(384, 216, gm::LookToLH(c.pos, dir, up), gm::ProjectionV(kCctvFov, aspect, 0.1f, 200.0f), c.pos)) {
        DrawWorld(r);
        DrawBots(r);
        DrawSelfFigure(r);
        if (r.HasSkyDome()) {
            const float tanY = std::tan(kCctvFov * kDeg * 0.5f);
            r.DrawSkyDome(dir, right, up, tanY * aspect, tanY, time_);
        }
        DrawVehicleGlass(r);
        DrawGibs(r);
        DrawBlood(r);
        DrawGrenades(r);
        DrawPuffs(r);
        r.EndScreen();
        cctvShown_ = cam;
        cctvWait_ = 3;
    }
    cctv_ = false;
}

// The booth monitor: the camera picture (or a dark screen), the camera's name and the blinking REC light.
void Game::DrawMonitor(render::IRenderer& r) {
    if (!map_.guard.on) return;
    const GuardPost& g = map_.guard;
    const Float3 e = Eye();
    const float dx = g.screen.x - e.x, dz = g.screen.z - e.z;
    if (dx * dx + dz * dz > 30.0f * 30.0f || !InView(g.screen, 0.6f)) return;
    r.SetSurface(render::kSurfGlow);
    if (!r.DrawScreen(g.screen, g.screenR, g.screenU, time_))
        r.DrawBox(gm::Mul(gm::Scaling(g.screenR.x * 2.0f, g.screenU.y * 2.0f, 0.004f), gm::Translation(g.screen.x, g.screen.y, g.screen.z)),
                  {0.05f, 0.08f, 0.09f});
    r.SetSurface(render::kSurfGlow);
    constexpr float px = 0.0046f;
    const float z = g.screen.z - 0.003f, top = g.screen.y + g.screenU.y - 0.016f;
    float x = g.screen.x - g.screenR.x + 0.016f;
    const char* label = cctvShown_ >= 0 ? map_.cameras[static_cast<size_t>(cctvShown_)].label : "НЕТ СИГНАЛА";
    for (const char* p = label; *p; p += Utf8Len(static_cast<unsigned char>(*p)), x += 6.0f * px) {
        const char* rows = Utf8Rows(p);
        if (!rows) continue;
        for (int row = 0; row < 7; ++row)
            for (int col = 0; col < 5;) {
                if (rows[row * 5 + col] != '1') {
                    ++col;
                    continue;
                }
                int end = col;
                while (end < 5 && rows[row * 5 + end] == '1') ++end;
                const float w = static_cast<float>(end - col) * px;
                r.DrawBox(gm::Mul(gm::Scaling(w, px, 0.001f), gm::Translation(x + static_cast<float>(col) * px + w * 0.5f,
                                                                                top - (static_cast<float>(row) + 0.5f) * px, z)),
                          {0.92f, 0.95f, 0.92f});
                col = end;
            }
    }
    if (std::fmod(time_, 1.2f) < 0.75f)
        r.DrawBox(gm::Mul(gm::Scaling(0.022f, 0.022f, 0.001f),
                          gm::Translation(g.screen.x + g.screenR.x - 0.030f, top - 3.5f * px, z)), {1.0f, 0.12f, 0.08f});
    r.SetSurface(render::kSurfPlain);
}

void Game::SetupView(render::IRenderer& r) {
    const int cam = cfg_.bodycam;
    // auto exposure: the camera opens up indoors and takes a moment to settle again outside
    r.SetBrightness(cfg_.brightness * (1.0f + (cam > 0 ? 0.20f : 0.10f) * camRoofed_));
    r.SetBakedShadows(cfg_.shadows);

    Float3 pos{}, col{};
    float radius = 0.0f;
    const WeaponStats* st = slots_[cur_].st;
    if (flash_ > 0.0f && st && !st->melee && screen_ < 3) {  // the shot lights up the surroundings
        const Float3 e = CamEye(), f = ViewDir();
        pos = {e.x + f.x * 0.9f, e.y + f.y * 0.9f - 0.1f, e.z + f.z * 0.9f};
        const float k = std::clamp(flash_ / 0.06f, 0.0f, 1.0f) * 2.4f;
        col = {k, 0.62f * k, 0.28f * k};
        radius = 7.5f;
    }
    if (blastFlash_ > 0.05f) {
        pos = blastPos_;
        col = {7.0f * blastFlash_, 3.8f * blastFlash_, 1.5f * blastFlash_};
        radius = 17.0f;
    }
    r.SetFlashLight(pos, col, radius);

    render::PostFx fx;
    fx.enabled = cam > 0;
    if (fx.enabled) {
        const bool full = cam >= 2;
        fx.sceneScale = full ? 0.85f : 0.92f;
        fx.time = time_;
        // the wide lens flattens out while aiming down the sights
        fx.distortion = (full ? 0.17f : 0.07f) * (scoped_ > 0.85f ? 0.0f : 1.0f - 0.6f * SmoothStep(adsT_));
        fx.chroma = full ? 0.0060f : 0.0025f;
        fx.grain = full ? 0.075f : 0.035f;
        fx.vignette = full ? 0.50f : 0.28f;
        fx.scan = full ? 0.055f : 0.0f;
        fx.bloom = full ? 0.75f : 0.45f;
        if (cfg_.quality == 0) fx.bloom = 0.0f;  // weak phones: skip the mip chain
        float hurt = std::clamp(hurt_ / 0.6f, 0.0f, 1.0f);
        if (hp_ < 30 && alive_ && std::fmod(time_, 2.3f) < 0.3f) hurt = std::max(hurt, 0.5f);
        if (!alive_) hurt = std::max(hurt, 1.0f - deadT_);
        fx.hurt = full ? hurt : hurt * 0.4f;
        if (full && screen_ == 0) {  // rolling shutter and motion blur while the camera swings
            fx.skew = std::clamp(-turnX_ * 0.0055f, -0.030f, 0.030f);
            fx.motionX = std::clamp(turnX_ * 0.0095f, -0.028f, 0.028f);
            fx.motionY = std::clamp(turnY_ * 0.0095f, -0.028f, 0.028f);
        }
    }
    postActive_ = r.SetPostFx(fx) && fx.enabled;
}

void Game::Render(render::IRenderer& r, float W, float H) {
    screenW_ = W;
    screenH_ = H;
    const float aspect = r.Aspect();

    RenderCctv(r);  // into its own texture, before the main picture starts
    SetupView(r);
    SelectOccluders(r);

    const Float3 eye = CamEye();
    const Float3 dir = ViewDir();
    const Float3 rightV = gm::Normalize(gm::Cross({0, 1, 0}, dir));
    const Float3 upV = gm::Cross(dir, rightV);
    const Float3 upRoll{upV.x * std::cos(camRoll_) + rightV.x * std::sin(camRoll_), upV.y * std::cos(camRoll_) + rightV.y * std::sin(camRoll_),
                        upV.z * std::cos(camRoll_) + rightV.z * std::sin(camRoll_)};
    const Mat4 view = gm::LookToLH(eye, dir, upRoll);
    const float vfov = WorldVfov();
    const bool dome = r.HasSkyDome();
    r.BeginFrame(view, gm::ProjectionV(vfov, aspect, 0.05f, 300.0f), eye);
    if (!dome) DrawSky(r, W, H);
    DrawWorld(r);
    DrawMonitor(r);
    DrawBots(r);
    if (dome) {  // only the pixels the world left empty
        const float tanY = std::tan(vfov * kDeg * 0.5f);
        r.DrawSkyDome(dir, gm::Normalize(gm::Cross(upRoll, dir)), upRoll, tanY * aspect, tanY, time_);
    }

    // translucent things last: windows, shadows, blood, light shafts
    DrawVehicleGlass(r);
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
    r.EndScene();  // the body camera only processes the world, the HUD stays crisp
    DrawHud(r, *this, W, H);
    r.EndFrame();
}

}  // namespace game
