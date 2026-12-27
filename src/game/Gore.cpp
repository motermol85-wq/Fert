#include "game/Gore.h"

#include <cmath>

#include "game/Math.h"

namespace game {

namespace {

using render::Float3;

struct Mesh {
    std::vector<render::MeshVertex>& v;
    std::vector<uint32_t>& i;
    uint32_t seed;

    float Rand() {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return static_cast<float>(seed & 0xffffu) / 65535.0f;
    }
    float Jit(float a) { return (Rand() * 2.0f - 1.0f) * a; }

    // one flat facet; its normal is turned to the side `out` points to
    void Tri(Float3 a, Float3 b, Float3 c, int mat, Float3 out) {
        Float3 n = gm::Cross(gm::Sub(b, a), gm::Sub(c, a));
        if (gm::Dot(n, n) < 1e-10f) return;
        n = gm::Normalize(n);
        if (gm::Dot(n, out) < 0.0f) n = {-n.x, -n.y, -n.z};
        const uint32_t at = static_cast<uint32_t>(v.size());
        for (const Float3& p : {a, b, c})
            v.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, static_cast<float>(mat)});
        i.insert(i.end(), {at, at + 1, at + 2});
    }
};

// point on the border of the face, t in [0, 1), going around the square
Float3 Border(float t, float scale, float z) {
    t = (t - std::floor(t)) * 4.0f;
    const int side = static_cast<int>(t);
    const float u = t - static_cast<float>(side) - 0.5f;
    float x = 0, y = 0;
    switch (side) {
        case 0: x = u; y = 0.5f; break;
        case 1: x = 0.5f; y = -u; break;
        case 2: x = -u; y = -0.5f; break;
        default: x = -0.5f; y = u; break;
    }
    // corners pulled in a little, as on a skull
    const float round = 1.0f - 0.10f * (4.0f * u * u) * (4.0f * u * u);
    return {x * scale * round, y * scale * round, z};
}

}  // namespace

void BuildHeadGash(uint32_t seed, std::vector<render::MeshVertex>& verts, std::vector<uint32_t>& indices) {
    verts.clear();
    indices.clear();
    Mesh m{verts, indices, seed * 2654435761u + 0x9e3779b9u};

    auto fleshColour = [&]() {
        const float k = m.Rand();
        return k < 0.34f ? kGoreMeat : k < 0.68f ? kGoreFlesh : k < 0.84f ? kGorePale : k < 0.93f ? kGoreClot : kGoreDeep;
    };

    // the floor of the wound, so that nothing shows through
    for (int k = 0; k < 16; ++k)
        m.Tri({0, 0, 0.02f}, Border(k / 16.0f, 1.0f, 0.02f), Border((k + 1) / 16.0f, 1.0f, 0.02f), kGoreDeep, {0, 0, 1});

    // lumps of flesh: a low faceted mound with a hole where the round went in
    constexpr int kSeg = 11;
    const float radius[4] = {0.0f, 0.17f, 0.34f, 0.49f};
    const float height[4] = {0.28f, 1.00f, 0.92f, 0.30f};
    Float3 ring[4][kSeg];
    const float ox = m.Jit(0.10f), oy = m.Jit(0.10f);
    for (int r = 0; r < 4; ++r)
        for (int s = 0; s < kSeg; ++s) {
            const float a = (s + (r % 2) * 0.5f + m.Jit(0.28f)) * 2.0f * gm::kPi / kSeg;
            const float rr = radius[r] * (1.0f + m.Jit(0.18f));
            const float shift = 1.0f - static_cast<float>(r) / 3.0f;
            ring[r][s] = {std::cos(a) * rr + ox * shift, std::sin(a) * rr + oy * shift, height[r] + (r ? m.Jit(0.36f) : 0.0f)};
        }
    const Float3 up{0, 0, 1};
    for (int s = 0; s < kSeg; ++s) {
        const int n = (s + 1) % kSeg;
        m.Tri(ring[0][0], ring[1][s], ring[1][n], s % 3 ? kGoreClot : kGoreDeep, up);
        for (int r = 1; r < 3; ++r) {
            m.Tri(ring[r][s], ring[r + 1][s], ring[r][n], fleshColour(), up);
            m.Tri(ring[r][n], ring[r + 1][s], ring[r + 1][n], fleshColour(), up);
        }
    }

    // what is left of the shell around it: jagged walls, skin outside, raw inside, black along the tear
    constexpr int kRim = 20;
    float top[kRim];
    for (int k = 0; k < kRim; ++k) top[k] = k % 2 ? 0.45f + 0.35f * m.Rand() : 0.80f + 0.45f * m.Rand();
    for (int k = 0; k < kRim; ++k) {
        const float t0 = (k + 0.0f) / kRim, t1 = (k + 1.0f) / kRim;
        const float h0 = top[k], h1 = top[(k + 1) % kRim];
        const Float3 a = Border(t0, 1.02f, -0.05f), b = Border(t1, 1.02f, -0.05f);
        const Float3 c = Border(t1, 1.01f, h1), d = Border(t0, 1.01f, h0);
        const Float3 out = gm::Normalize({a.x + b.x, a.y + b.y, 0.0f});
        const Float3 in{-out.x, -out.y, 0.25f};
        const int cover = (k / 3 + static_cast<int>(seed)) % 4 == 0 ? kGoreSkin : kGoreCover;
        m.Tri(a, b, c, cover, out);
        m.Tri(a, c, d, cover, out);
        const Float3 ai = Border(t0, 0.90f, 0.0f), bi = Border(t1, 0.90f, 0.0f);
        const Float3 ci = Border(t1, 0.93f, h1 * 0.93f), di = Border(t0, 0.93f, h0 * 0.93f);
        m.Tri(ai, bi, ci, k % 3 ? kGoreMeat : kGoreClot, in);
        m.Tri(ai, ci, di, k % 2 ? kGoreClot : kGoreMeat, in);
        // the torn edge itself
        m.Tri(d, c, ci, kGoreDeep, up);
        m.Tri(d, ci, di, kGoreClot, up);
    }

    // splinters of skull standing out of the rim
    for (int k = 0; k < 7; ++k) {
        const float t = (k + m.Rand() * 0.7f) / 7.0f;
        const Float3 base = Border(t, 0.86f, 0.55f + m.Rand() * 0.3f);
        const float len = 0.10f + 0.12f * m.Rand();
        const Float3 tip{base.x * (0.82f + m.Rand() * 0.4f), base.y * (0.82f + m.Rand() * 0.4f), base.z + len * 2.2f};
        const Float3 s0{base.x - base.y * 0.12f, base.y + base.x * 0.12f, base.z};
        const Float3 s1{base.x + base.y * 0.12f, base.y - base.x * 0.12f, base.z};
        const Float3 s2{base.x * 0.82f, base.y * 0.82f, base.z};
        const Float3 out{base.x, base.y, 0.6f};
        m.Tri(s0, s1, tip, kGoreBone, out);
        m.Tri(s1, s2, tip, kGoreBone, {-base.y, base.x, 0.4f});
        m.Tri(s2, s0, tip, kGorePale, {-base.x, -base.y, 0.4f});
    }

    // flaps of scalp bent outwards
    for (int k = 0; k < 4; ++k) {
        const float t = (k + 0.15f + m.Rand() * 0.6f) / 4.0f;
        const Float3 a = Border(t - 0.045f, 1.02f, 0.75f), b = Border(t + 0.045f, 1.02f, 0.75f);
        const Float3 mid = Border(t, 1.0f, 0.0f);
        const float reach = 1.28f + 0.3f * m.Rand();
        const Float3 tip{mid.x * reach, mid.y * reach, 0.35f + 0.6f * m.Rand()};
        const Float3 out{mid.x, mid.y, 0.5f};
        m.Tri(a, b, tip, k % 2 ? kGoreCover : kGoreSkin, out);
        m.Tri({a.x * 0.97f, a.y * 0.97f, a.z}, {b.x * 0.97f, b.y * 0.97f, b.z}, {tip.x * 0.97f, tip.y * 0.97f, tip.z - 0.06f},
              kGoreMeat, {-mid.x, -mid.y, 0.5f});
    }
}

void BuildHalfBrain(std::vector<render::MeshVertex>& verts, std::vector<uint32_t>& indices) {
    verts.clear();
    indices.clear();
    Mesh m{verts, indices, 1u};
    constexpr int kRings = 12, kSeg = 28;
    Float3 p[kRings + 1][kSeg];
    float ridge[kRings + 1][kSeg];
    for (int r = 0; r <= kRings; ++r)
        for (int s = 0; s < kSeg; ++s) {
            const float a = static_cast<float>(r) / kRings * gm::kPi * 0.62f;  // past the middle, so it tucks in underneath
            const float b = static_cast<float>(s) * 2.0f * gm::kPi / kSeg;
            const Float3 d{std::cos(a), std::sin(a) * std::cos(b), std::sin(a) * std::sin(b)};
            const float v = std::sin(8.0f * d.y + 2.4f * std::sin(5.0f * d.z + 2.0f * d.x)) * std::cos(6.0f * d.z + 1.8f * std::sin(4.0f * d.y));
            ridge[r][s] = std::sqrt(std::fabs(v));
            const float k = 0.82f + 0.20f * ridge[r][s];
            p[r][s] = {d.x * k, d.y * k, d.z * k};
        }
    auto colour = [](float v) { return v < 0.34f ? kGoreClot : v < 0.52f ? kGoreMeat : v < 0.78f ? kGoreFlesh : kGorePale; };
    for (int r = 0; r < kRings; ++r)
        for (int s = 0; s < kSeg; ++s) {
            const int n = (s + 1) % kSeg;
            const float a = (ridge[r][s] + ridge[r + 1][s] + ridge[r][n]) / 3.0f;
            const float b = (ridge[r][n] + ridge[r + 1][s] + ridge[r + 1][n]) / 3.0f;
            m.Tri(p[r][s], p[r + 1][s], p[r][n], colour(a), p[r + 1][s]);
            m.Tri(p[r][n], p[r + 1][s], p[r + 1][n], colour(b), p[r + 1][n]);
        }
}

}  // namespace game
