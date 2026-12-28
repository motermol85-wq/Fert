#include "game/Vehicles.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace game {

namespace {

constexpr float kPi = 3.14159265f;
enum Mat { kPaint = 0, kMetal = 1, kRed = 2, kRubber = 3, kGlass = 4, kLamp = 5, kAmber = 6, kCabinGlass = 7 };

Float3 Sub(const Float3& a, const Float3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 Add(const Float3& a, const Float3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 Times(const Float3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(const Float3& a, const Float3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 Cross(const Float3& a, const Float3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Float3 Unit(const Float3& a) {
    const float l = std::sqrt(Dot(a, a));
    return l > 1e-8f ? Times(a, 1.0f / l) : Float3{0.0f, 1.0f, 0.0f};
}
float Clamp01(float v) { return std::min(1.0f, std::max(0.0f, v)); }

struct Mesh {
    std::vector<render::MeshVertex>& v;
    std::vector<uint32_t>& idx;
    float splitX = 0.0f;  // wide boxes are cut across so that they can bend with a rounded nose

    void Tri(const Float3& a, const Float3& na, const Float3& b, const Float3& nb, const Float3& c, const Float3& nc, int mat) {
        const Float3 g = Cross(Sub(b, a), Sub(c, a));
        if (Dot(g, g) < 1e-12f) return;
        const uint32_t base = static_cast<uint32_t>(v.size());
        const float m = static_cast<float>(mat);
        v.push_back({{a.x, a.y, a.z}, {na.x, na.y, na.z}, m});
        v.push_back({{b.x, b.y, b.z}, {nb.x, nb.y, nb.z}, m});
        v.push_back({{c.x, c.y, c.z}, {nc.x, nc.y, nc.z}, m});
        for (uint32_t k = 0; k < 3; ++k) idx.push_back(base + k);
    }
    void Quad(const Float3& a, const Float3& na, const Float3& b, const Float3& nb, const Float3& c, const Float3& nc,
              const Float3& d, const Float3& nd, int mat) {
        Tri(a, na, b, nb, c, nc, mat);
        Tri(a, na, c, nc, d, nd, mat);
    }

    // a box with rounded edges: the surface lies `r` away from the box shrunk by r
    void Box(Float3 lo, Float3 hi, float r, int mat) {
        const float size[3] = {hi.x - lo.x, hi.y - lo.y, hi.z - lo.z};
        r = std::min(r, 0.499f * std::min({size[0], size[1], size[2]}));
        const float l[3] = {lo.x, lo.y, lo.z}, h[3] = {hi.x, hi.y, hi.z};
        for (int axis = 0; axis < 3; ++axis) {
            const int a1 = (axis + 1) % 3, a2 = (axis + 2) % 3;
            // grid lines: the two rounded bands and the flat middle
            auto lines = [&](int a) {
                std::vector<float> out;
                if (r < 0.004f) return std::vector<float>{l[a], h[a]};
                if (r > 0.028f) {
                    for (float t : {0.0f, 0.5f, 1.0f}) out.push_back(l[a] + r * t);
                    for (float t : {1.0f, 0.5f, 0.0f}) out.push_back(h[a] - r * t);
                } else {  // a small chamfer needs one step
                    out = {l[a], l[a] + r, h[a] - r, h[a]};
                }
                if (a == 0 && splitX > 0.0f) {
                    std::vector<float> fine;
                    for (size_t i = 0; i + 1 < out.size(); ++i) {
                        const float gap = out[i + 1] - out[i];
                        const int cuts = std::max(1, static_cast<int>(std::ceil(gap / splitX)));
                        for (int c = 0; c < cuts; ++c) fine.push_back(out[i] + gap * static_cast<float>(c) / static_cast<float>(cuts));
                    }
                    fine.push_back(out.back());
                    return fine;
                }
                return out;
            };
            const std::vector<float> u = lines(a1), w = lines(a2);
            for (int side = 0; side < 2; ++side) {
                auto point = [&](float pu, float pw, Float3& pos, Float3& nrm) {
                    float p[3], q[3], n[3];
                    p[axis] = side ? h[axis] : l[axis];
                    p[a1] = pu;
                    p[a2] = pw;
                    for (int k = 0; k < 3; ++k) q[k] = std::min(std::max(p[k], l[k] + r), h[k] - r);
                    for (int k = 0; k < 3; ++k) n[k] = p[k] - q[k];
                    Float3 d{n[0], n[1], n[2]};
                    if (Dot(d, d) < 1e-10f) {
                        float f[3] = {0, 0, 0};
                        f[axis] = side ? 1.0f : -1.0f;
                        d = {f[0], f[1], f[2]};
                    }
                    nrm = Unit(d);
                    pos = r < 0.004f ? Float3{p[0], p[1], p[2]} : Add({q[0], q[1], q[2]}, Times(nrm, r));
                    if (r < 0.004f) {
                        float f[3] = {0, 0, 0};
                        f[axis] = side ? 1.0f : -1.0f;
                        nrm = {f[0], f[1], f[2]};
                    }
                };
                for (size_t i = 0; i + 1 < u.size(); ++i)
                    for (size_t j = 0; j + 1 < w.size(); ++j) {
                        Float3 p[4], n[4];
                        point(u[i], w[j], p[0], n[0]);
                        point(u[i + 1], w[j], p[1], n[1]);
                        point(u[i + 1], w[j + 1], p[2], n[2]);
                        point(u[i], w[j + 1], p[3], n[3]);
                        Quad(p[0], n[0], p[1], n[1], p[2], n[2], p[3], n[3], mat);
                    }
            }
        }
    }
    void Box(float cx, float cy, float cz, float hx, float hy, float hz, float r, int mat) {
        Box(Float3{cx - hx, cy - hy, cz - hz}, Float3{cx + hx, cy + hy, cz + hz}, r, mat);
    }

    // round bar from a to b
    void Rod(const Float3& a, const Float3& b, float radius, int mat, int sides = 10) {
        const Float3 d = Unit(Sub(b, a));
        const Float3 side = Unit(Cross(d, std::fabs(d.y) > 0.9f ? Float3{1, 0, 0} : Float3{0, 1, 0}));
        const Float3 other = Cross(d, side);
        for (int i = 0; i < sides; ++i) {
            const float t0 = 2 * kPi * static_cast<float>(i) / static_cast<float>(sides);
            const float t1 = 2 * kPi * static_cast<float>(i + 1) / static_cast<float>(sides);
            const Float3 n0 = Add(Times(side, std::cos(t0)), Times(other, std::sin(t0)));
            const Float3 n1 = Add(Times(side, std::cos(t1)), Times(other, std::sin(t1)));
            const Float3 a0 = Add(a, Times(n0, radius)), a1 = Add(a, Times(n1, radius));
            const Float3 b0 = Add(b, Times(n0, radius)), b1 = Add(b, Times(n1, radius));
            Quad(a0, n0, b0, n0, b1, n1, a1, n1, mat);
            Tri(a, Times(d, -1.0f), a0, Times(d, -1.0f), a1, Times(d, -1.0f), mat);
            Tri(b, d, b0, d, b1, d, mat);
        }
    }

    // turned around an axis parallel to x: profile of (radius, offset along x), outwards = sign
    void Lathe(const Float3& c, const std::vector<std::pair<float, float>>& prof, float sign, int mat, int seg = 24) {
        for (size_t k = 0; k + 1 < prof.size(); ++k) {
            const float r0 = prof[k].first, a0 = prof[k].second, r1 = prof[k + 1].first, a1 = prof[k + 1].second;
            float nr = a1 - a0, na = r0 - r1;  // normal in (radial, axial)
            const float len = std::hypot(nr, na);
            if (len < 1e-6f) continue;
            nr /= len;
            na /= len;
            for (int i = 0; i < seg; ++i) {
                const float t0 = 2 * kPi * static_cast<float>(i) / static_cast<float>(seg);
                const float t1 = 2 * kPi * static_cast<float>(i + 1) / static_cast<float>(seg);
                auto pos = [&](float r, float a, float t) {
                    return Float3{c.x + sign * a, c.y + r * std::sin(t), c.z + r * std::cos(t)};
                };
                auto nrm = [&](float t) { return Unit({sign * na, nr * std::sin(t), nr * std::cos(t)}); };
                Quad(pos(r0, a0, t0), nrm(t0), pos(r0, a0, t1), nrm(t1), pos(r1, a1, t1), nrm(t1), pos(r1, a1, t0), nrm(t0), mat);
            }
        }
    }

    // tyre, rim, spokes and hub; `sign` = which side of the vehicle (+1 / -1 in x)
    void Wheel(float x, float y, float z, float R, float half, float sign, bool alloy = false) {
        const Float3 c{x, y, z};
        const float k = R;
        Lathe(c, {{0.64f * k, -half}, {0.90f * k, -half * 1.08f}, {0.98f * k, -half * 0.82f}, {k, -half * 0.55f},
                  {0.975f * k, -half * 0.5f}, {k, -half * 0.45f}, {k, -half * 0.05f}, {0.975f * k, 0.0f}, {k, half * 0.05f},
                  {k, half * 0.45f}, {0.975f * k, half * 0.5f}, {k, half * 0.55f}, {0.98f * k, half * 0.82f},
                  {0.90f * k, half * 1.08f}, {0.66f * k, half}},
              sign, kRubber, 22);
        Lathe(c, {{0.66f * k, half}, {0.64f * k, half * 1.04f}, {0.59f * k, half * 0.92f}, {0.56f * k, half * 0.45f}}, sign, kMetal, 22);
        Lathe(c, {{0.56f * k, half * 0.45f}, {0.0f, half * 0.40f}}, sign, kRubber, 22);  // shadowed well behind the spokes
        if (alloy) {
            // ventilated brake disc and a red caliper, seen between the spokes
            Lathe(c, {{0.44f * k, half * 0.50f}, {0.43f * k, half * 0.58f}, {0.14f * k, half * 0.60f}}, sign, kMetal, 22);
            Box(x + sign * half * 0.62f, y + 0.22f * k, z - 0.30f * k, half * 0.14f, 0.15f * k, 0.09f * k, 0.02f, kRed);
            Lathe(c, {{0.595f * k, half * 1.0f}, {0.555f * k, half * 1.02f}, {0.53f * k, half * 0.80f}}, sign, kMetal, 22);  // rim lip
            for (int s = 0; s < 5; ++s) {
                const float t = 2 * kPi * static_cast<float>(s) / 5.0f + 0.3f;
                for (float d : {-0.13f, 0.13f}) {  // twin spokes
                    Rod({x + sign * half * 0.86f, y + 0.15f * k * std::sin(t + d * 1.8f), z + 0.15f * k * std::cos(t + d * 1.8f)},
                        {x + sign * half * 0.88f, y + 0.56f * k * std::sin(t + d * 0.9f), z + 0.56f * k * std::cos(t + d * 0.9f)},
                        0.038f * k, kMetal, 6);
                }
                const float n = t + 0.63f;  // wheel nuts
                Rod({x + sign * half * 1.0f, y + 0.12f * k * std::sin(n), z + 0.12f * k * std::cos(n)},
                    {x + sign * half * 1.16f, y + 0.12f * k * std::sin(n), z + 0.12f * k * std::cos(n)}, 0.022f * k, kRubber, 6);
            }
        } else {
            for (int s = 0; s < 5; ++s) {
                const float t = 2 * kPi * static_cast<float>(s) / 5.0f + 0.3f;
                const float cs = std::cos(t), sn = std::sin(t);
                Rod({x + sign * half * 0.78f, y + 0.12f * k * sn, z + 0.12f * k * cs},
                    {x + sign * half * 0.82f, y + 0.58f * k * sn, z + 0.58f * k * cs}, 0.065f * k, kMetal, 6);
            }
        }
        Lathe(c, {{0.19f * k, half * 0.45f}, {0.18f * k, half * 0.98f}, {0.09f * k, half * 1.12f}, {0.0f, half * 1.14f}}, sign, kMetal, 16);
        Lathe(c, {{0.64f * k, -half}, {0.0f, -half * 0.9f}}, sign, kRubber, 16);  // closed on the inside
    }
};

// ---------------------------------------------------------------- lofted bodywork

struct Curve {
    std::vector<std::pair<float, float>> p;  // (z, value), z ascending
    float operator()(float z) const {
        if (z <= p.front().first) return p.front().second;
        for (size_t i = 1; i < p.size(); ++i)
            if (z <= p[i].first) {
                const float t = (z - p[i - 1].first) / (p[i].first - p[i - 1].first);
                return p[i - 1].second + (p[i].second - p[i - 1].second) * t;
            }
        return p.back().second;
    }
};

struct Pt {
    float x, y;
    bool hard;  // a crease: do not smooth across this point
};
struct Section {
    std::vector<Pt> pts;  // half outline on the +x side, from the middle bottom to the middle top
};

// Skins the sections at stations `zs`, mirrored to both sides. `mat(segment, zMiddle)` picks materials.
template <class MakeFn, class MatFn>
void Loft(Mesh& m, std::vector<float> zs, MakeFn make, MatFn mat) {
    std::sort(zs.begin(), zs.end());
    zs.erase(std::unique(zs.begin(), zs.end(), [](float a, float b) { return std::fabs(a - b) < 0.004f; }), zs.end());
    std::vector<Section> s;
    for (float z : zs) s.push_back(make(z));
    const size_t ns = zs.size(), np = s[0].pts.size();
    for (float mirror : {1.0f, -1.0f})
        for (size_t j = 0; j + 1 < np; ++j) {
            auto pos = [&](size_t i, size_t q) { return Float3{mirror * s[i].pts[q].x, s[i].pts[q].y, zs[i]}; };
            auto dir = [&](size_t i, size_t q) {  // direction of segment q in the outline
                const Pt &a = s[i].pts[q], &b = s[i].pts[q + 1];
                const float l = std::hypot(b.x - a.x, b.y - a.y);
                return l > 1e-5f ? Float3{(b.x - a.x) / l, (b.y - a.y) / l, 0.0f} : Float3{0, 0, 0};
            };
            auto normal = [&](size_t i, size_t q) {  // at point q, seen from segment j
                Float3 across = dir(i, j);
                if (!s[i].pts[q].hard) {
                    if (q == j && j > 0) across = Add(across, dir(i, j - 1));
                    if (q == j + 1 && j + 2 < np) across = Add(across, dir(i, j + 1));
                }
                const size_t a = i > 0 ? i - 1 : i, b = i + 1 < ns ? i + 1 : i;
                const Float3 along = Sub(Float3{s[b].pts[q].x, s[b].pts[q].y, zs[b]}, Float3{s[a].pts[q].x, s[a].pts[q].y, zs[a]});
                // outline runs bottom to top on +x, so along x across points outwards
                Float3 n = Unit(Cross(across, along));
                if (q == np - 1) n.x = 0.0f;
                n = Unit(n);
                n.x *= mirror;
                return n;
            };
            for (size_t i = 0; i + 1 < ns; ++i) {
                const int material = mat(j, 0.5f * (zs[i] + zs[i + 1]));
                m.Quad(pos(i, j), normal(i, j), pos(i + 1, j), normal(i + 1, j), pos(i + 1, j + 1), normal(i + 1, j + 1),
                       pos(i, j + 1), normal(i, j + 1), material);
            }
        }
    // the two ends
    for (int end = 0; end < 2; ++end) {
        const size_t i = end ? ns - 1 : 0;
        const Float3 n{0.0f, 0.0f, end ? 1.0f : -1.0f};
        float cy = 0.0f;
        for (const Pt& p : s[i].pts) cy += p.y;
        cy /= static_cast<float>(np);
        const Float3 c{0.0f, cy, zs[i]};
        for (size_t j = 0; j + 1 < np; ++j)
            for (float mirror : {1.0f, -1.0f}) {
                const Float3 a{mirror * s[i].pts[j].x, s[i].pts[j].y, zs[i]}, b{mirror * s[i].pts[j + 1].x, s[i].pts[j + 1].y, zs[i]};
                constexpr int kRings = 3;
                for (int k = 0; k < kRings; ++k) {
                    const float t0 = static_cast<float>(k) / kRings, t1 = static_cast<float>(k + 1) / kRings;
                    auto at = [&](const Float3& e, float t) { return Add(c, Times(Sub(e, c), t)); };
                    if (k == 0)
                        m.Tri(c, n, at(a, t1), n, at(b, t1), n, kPaint);
                    else
                        m.Quad(at(a, t0), n, at(a, t1), n, at(b, t1), n, at(b, t0), n, kPaint);
                }
            }
    }
}

std::vector<float> Stations(float z0, float z1, float step, std::initializer_list<float> extra) {
    std::vector<float> z;
    const int n = std::max(1, static_cast<int>(std::ceil((z1 - z0) / step)));
    for (int i = 0; i <= n; ++i) z.push_back(z0 + (z1 - z0) * static_cast<float>(i) / static_cast<float>(n));
    for (float e : extra)
        if (e > z0 && e < z1) z.push_back(e);
    return z;
}

// ---------------------------------------------------------------- cars

struct CarShape {
    Curve belt, width, roof;
    float cabinRear, cabinFront;            // where the greenhouse starts and ends
    float rearGlass0, rearGlass1;           // slope of the back window
    float frontGlass0, frontGlass1;         // slope of the windscreen
    float side0, side1;                     // side windows
    float pillar;                           // B pillar position
    float roofTop;
};

// Rounds the nose and tail in plan view: the corners are drawn back and every detail on them bends along.
void Bow(std::vector<render::MeshVertex>& v) {
    constexpr float kStart = 1.74f, kLength = 0.42f, kDepth = 0.19f, kHalf = 0.945f;
    for (render::MeshVertex& p : v) {
        const float az = std::fabs(p.p[2]);
        if (az <= kStart) continue;
        const float side = p.p[2] > 0.0f ? 1.0f : -1.0f;
        const float t = std::min(1.0f, (az - kStart) / kLength), f = t * t * (3.0f - 2.0f * t);
        const float slope = t < 1.0f ? 6.0f * t * (1.0f - t) / kLength : 0.0f;
        const float u = p.p[0] / kHalf;
        const float gx = side * kDepth * 2.0f * p.p[0] / (kHalf * kHalf) * f, gz = kDepth * u * u * slope;
        p.p[2] -= side * kDepth * u * u * f;
        const float nz = p.n[2] / std::max(0.3f, 1.0f - gz);
        const Float3 n = Unit({p.n[0] + gx * nz, p.n[1], nz});
        p.n[0] = n.x;
        p.n[1] = n.y;
        p.n[2] = n.z;
    }
}

void BuildCar(Mesh& m, const CarShape& c) {
    m.splitX = 0.20f;
    constexpr float kWheelZ = 1.36f, kWheelR = 0.34f, kArch = 0.43f;
    auto bottom = [&](float z) {
        float b = std::fabs(z) > 1.95f ? 0.30f + (std::fabs(z) - 1.95f) * 0.55f : 0.30f;
        const float dz = std::fabs(std::fabs(z) - kWheelZ);
        if (dz < kArch) b = std::max(b, kWheelR + std::sqrt(kArch * kArch - dz * dz));
        return b;
    };

    // lower body
    std::vector<float> zs = Stations(-2.15f, 2.15f, 0.11f, {-2.11f, 2.11f, -2.0f, 2.0f});
    for (float side : {-1.0f, 1.0f})
        for (int i = 0; i <= 14; ++i) zs.push_back(side * kWheelZ - kArch * std::cos(kPi * static_cast<float>(i) / 14.0f));
    Loft(
        m, zs,
        [&](float z) {
            const float w = c.width(z), b = bottom(z), belt = c.belt(z);
            const float y4 = b + 0.075f, y5 = std::max(y4 + 0.015f, 0.66f), y6 = std::max(y5 + 0.01f, belt - 0.085f);
            Section s;
            s.pts = {{0.0f, 0.30f, true},           {0.58f, 0.30f, true},       {0.58f, b, true},
                     {w - 0.045f, b, true},         {w - 0.004f, y4, false},    {w + 0.006f, y5, false},
                     {w + 0.022f, y5 + (y6 - y5) * 0.55f, true},                {w - 0.018f, y6, false},       {w - 0.075f, std::max(y6 + 0.008f, belt - 0.012f), false},
                     {w * 0.55f, std::max(y6 + 0.012f, belt + 0.022f), false}, {0.0f, std::max(y6 + 0.015f, belt + 0.036f), false}};
            return s;
        },
        [](size_t j, float) { return j < 3 ? kRubber : (j == 3 ? kRubber : kPaint); });

    // greenhouse
    auto height = [&](float z) { return Clamp01((c.roof(z) - c.belt(z)) / std::max(0.05f, c.roofTop - c.belt(z))); };
    Loft(
        m,
        Stations(c.cabinRear, c.cabinFront, 0.11f,
                 {c.rearGlass0, c.rearGlass1, c.frontGlass0, c.frontGlass1, c.side0, c.side1, c.pillar - 0.05f, c.pillar + 0.05f}),
        [&](float z) {
            const float w = c.width(z), belt = c.belt(z), t = height(z), roof = std::max(c.roof(z), belt + 0.02f);
            const float base = w - 0.085f, top = base + (w - 0.255f - base) * t;
            Section s;
            s.pts = {{base + 0.012f, belt - 0.015f, true},
                     {base - 0.012f, belt + 0.035f, true},
                     {top + 0.012f, std::max(belt + 0.04f, roof - 0.075f), true},
                     {top - 0.065f, std::max(belt + 0.045f, roof - 0.008f), false},
                     {top * 0.55f, std::max(belt + 0.048f, roof + 0.022f), false},
                     {0.0f, std::max(belt + 0.05f, roof + 0.030f), false}};
            return s;
        },
        [&](size_t j, float z) {
            if (j == 0) return static_cast<int>(z > c.side0 - 0.08f && z < c.side1 + 0.08f ? kRubber : kPaint);  // window seal
            if (j == 1) {
                if (std::fabs(z - c.pillar) < 0.05f) return static_cast<int>(kRubber);
                return static_cast<int>(z > c.side0 && z < c.side1 ? kCabinGlass : kPaint);
            }
            if (j == 2) return static_cast<int>(kPaint);  // roof rail and pillars
            const bool glass = (z > c.rearGlass0 && z < c.rearGlass1) || (z > c.frontGlass0 && z < c.frontGlass1);
            return static_cast<int>(glass ? kCabinGlass : kPaint);
        });

    // shut lines of the bonnet (and of the boot lid on a saloon), following the panels
    auto deck = [&](float z, float x) {
        const float w = c.width(z), belt = c.belt(z);
        const float y5 = std::max(bottom(z) + 0.09f, 0.66f), y6 = std::max(y5 + 0.01f, belt - 0.085f);
        const float ya = std::max(y6 + 0.008f, belt - 0.012f), yb = std::max(y6 + 0.012f, belt + 0.022f);
        const float yc = std::max(y6 + 0.015f, belt + 0.036f), xa = w - 0.075f, xb = w * 0.55f, ax = std::fabs(x);
        const float y = ax > xb ? yb + (ya - yb) * Clamp01((ax - xb) / (xa - xb)) : yc + (yb - yc) * (ax / xb);
        return Float3{x, y + 0.002f, z};
    };
    auto seam = [&](float z0, float z1) {  // two along the sides and one across the far end
        const float zFar = std::fabs(z1) > std::fabs(z0) ? z1 : z0;
        auto edge = [&](float z) { return std::min(c.width(z) - 0.13f, 0.76f); };
        for (float side : {-1.0f, 1.0f}) {
            Float3 prev{};
            for (int i = 0; i <= 8; ++i) {
                const float z = z0 + (z1 - z0) * static_cast<float>(i) / 8.0f;
                const Float3 p = deck(z, side * edge(z));
                if (i > 0) m.Rod(prev, p, 0.0055f, kRubber, 4);
                prev = p;
            }
        }
        Float3 prev{};
        for (int i = 0; i <= 12; ++i) {
            const Float3 p = deck(zFar, edge(zFar) * (static_cast<float>(i) / 6.0f - 1.0f));
            if (i > 0) m.Rod(prev, p, 0.0055f, kRubber, 4);
            prev = p;
        }
    };
    seam(c.cabinFront + 0.04f, 2.05f);
    if (c.cabinRear > -1.8f) seam(-2.08f, c.cabinRear - 0.04f);

    // windscreen wipers, parked along the foot of the glass
    auto screen = [&](float x, float z) {
        const float belt = c.belt(z), t = Clamp01((c.roof(z) - belt) / std::max(0.05f, c.roofTop - belt));
        const float base = c.width(z) - 0.085f, top = base + (c.width(z) - 0.255f - base) * t;
        const float roof = std::max(c.roof(z), belt + 0.02f);
        const float u = Clamp01(std::fabs(x) / std::max(0.1f, top - 0.065f));
        const float mid = std::max(belt + 0.05f, roof + 0.030f), rim = std::max(belt + 0.045f, roof - 0.008f);
        return Float3{x, mid + (rim - mid) * u * u + 0.012f, z};
    };
    for (float x0 : {0.50f, -0.02f}) {
        const float z = c.frontGlass1 - 0.06f;
        const Float3 pivot = screen(x0, z + 0.04f), elbow = screen(x0 - 0.20f, z - 0.01f), tip = screen(x0 - 0.52f, z - 0.05f);
        m.Rod(pivot, elbow, 0.010f, kRubber, 6);
        m.Rod(elbow, tip, 0.008f, kRubber, 6);
        m.Rod(screen(x0 - 0.06f, z - 0.015f), screen(x0 - 0.50f, z - 0.075f), 0.009f, kRubber, 4);  // the blade
    }

    for (float side : {-1.0f, 1.0f}) {
        // chrome surround of the side windows
        {
            Float3 lowPrev{}, highPrev{};
            constexpr int kSteps = 12;
            for (int i = 0; i <= kSteps; ++i) {
                const float z = c.side0 + (c.side1 - c.side0) * static_cast<float>(i) / kSteps;
                const float w = c.width(z), belt = c.belt(z), roof = std::max(c.roof(z), belt + 0.02f);
                const float t = Clamp01((c.roof(z) - belt) / std::max(0.05f, c.roofTop - belt));
                const float base = w - 0.085f, top = base + (w - 0.255f - base) * t;
                const Float3 low{side * (base - 0.006f), belt + 0.035f, z};
                const Float3 high{side * (top + 0.016f), std::max(belt + 0.04f, roof - 0.075f), z};
                if (i > 0) {
                    m.Rod(lowPrev, low, 0.011f, kMetal, 6);
                    m.Rod(highPrev, high, 0.009f, kMetal, 6);
                }
                lowPrev = low;
                highPrev = high;
            }
        }
        // sill cladding between the wheels, fuel flap, side repeater
        m.Box(side * 0.935f, 0.345f, 0.0f, 0.022f, 0.050f, 0.90f, 0.018f, kRubber);
        if (side > 0.0f) {  // fuel flap: a painted disc in a dark seam
            m.Rod({c.width(-1.55f) - 0.02f, 0.80f, -1.55f}, {c.width(-1.55f) + 0.019f, 0.80f, -1.55f}, 0.064f, kRubber, 14);
            m.Rod({c.width(-1.55f) - 0.02f, 0.80f, -1.55f}, {c.width(-1.55f) + 0.023f, 0.80f, -1.55f}, 0.054f, kPaint, 14);
        }
        m.Box(side * (c.width(1.82f) + 0.012f), 0.70f, 1.82f, 0.010f, 0.016f, 0.045f, 0.006f, kAmber);
        // mirrors
        const float mz = c.cabinFront - 0.20f, my = c.belt(mz) + 0.08f, mw = c.width(mz);
        m.Rod({side * (mw - 0.10f), my - 0.05f, mz + 0.02f}, {side * (mw + 0.07f), my, mz}, 0.018f, kRubber, 6);
        m.Box(side * (mw + 0.11f), my + 0.01f, mz, 0.075f, 0.06f, 0.045f, 0.035f, kPaint);
        m.Box(side * (mw + 0.11f), my + 0.01f, mz - 0.047f, 0.060f, 0.045f, 0.004f, 0.0f, kGlass);
        // door seams and handles
        for (float z : {c.side1 - 0.02f, c.pillar, c.side0 + 0.22f}) {
            const float w = c.width(z), up = c.belt(z) - 0.02f;
            m.Box(side * (w + 0.004f), 0.5f * (0.40f + up), z, 0.010f, 0.5f * (up - 0.40f), 0.004f, 0.0f, kRubber);
        }
        for (float z : {c.pillar + 0.16f, c.side0 + 0.38f})
            m.Box(side * (c.width(z) + 0.004f), c.belt(z) - 0.14f, z, 0.016f, 0.018f, 0.075f, 0.012f, kMetal);
        // wheel arch lips
        for (float end : {-1.0f, 1.0f}) {
            Float3 prev{};
            for (int i = 0; i <= 12; ++i) {
                const float a = kPi * static_cast<float>(i) / 12.0f;
                const float z = end * kWheelZ - std::cos(a) * (kArch + 0.008f);
                const Float3 p{side * (c.width(z) - 0.018f), std::max(0.30f, kWheelR + std::sin(a) * (kArch + 0.008f)), z};
                if (i > 0) m.Rod(prev, p, 0.022f, kRubber, 6);
                prev = p;
            }
        }
        // headlamps: chrome bezel, dark housing, two projectors and a daytime running strip
        m.Box(side * 0.485f, 0.600f, 2.132f, 0.178f, 0.068f, 0.022f, 0.030f, kMetal);
        m.Box(side * 0.485f, 0.598f, 2.143f, 0.164f, 0.055f, 0.020f, 0.024f, kRubber);
        for (float x : {0.425f, 0.545f}) {
            m.Rod({side * x, 0.590f, 2.150f}, {side * x, 0.590f, 2.170f}, 0.040f, kMetal, 14);
            m.Rod({side * x, 0.590f, 2.160f}, {side * x, 0.590f, 2.178f}, 0.028f, kLamp, 14);
        }
        m.Box(side * 0.485f, 0.646f, 2.162f, 0.140f, 0.007f, 0.006f, 0.003f, kLamp);
        m.Box(side * 0.680f, 0.585f, 2.128f, 0.028f, 0.052f, 0.026f, 0.015f, kAmber);
        // fog lamps in the lower bumper
        m.Rod({side * 0.56f, 0.395f, 2.165f}, {side * 0.56f, 0.395f, 2.192f}, 0.045f, kMetal, 14);
        m.Rod({side * 0.56f, 0.395f, 2.180f}, {side * 0.56f, 0.395f, 2.200f}, 0.032f, kLamp, 14);
        // tail lamps: red lens, white reversing strip, chrome divider
        const float ty = c.belt(-2.12f) - 0.12f;
        m.Box(side * 0.565f, ty, -2.148f, 0.195f, 0.072f, 0.026f, 0.024f, kRed);
        m.Box(side * 0.535f, ty - 0.030f, -2.168f, 0.085f, 0.018f, 0.008f, 0.004f, kLamp);
        m.Box(side * 0.565f, ty + 0.006f, -2.172f, 0.180f, 0.004f, 0.004f, 0.0f, kMetal);
        // exhaust tips
        m.Rod({side * 0.52f, 0.34f, -2.05f}, {side * 0.52f, 0.34f, -2.215f}, 0.048f, kMetal, 16);
        m.Rod({side * 0.52f, 0.34f, -2.10f}, {side * 0.52f, 0.34f, -2.218f}, 0.033f, kRubber, 16);
    }
    // front: chrome-framed grille with slats and a badge, body-coloured bumpers with a lower intake and splitter
    m.Box(0.0f, 0.595f, 2.140f, 0.292f, 0.076f, 0.016f, 0.012f, kMetal);
    m.Box(0.0f, 0.595f, 2.150f, 0.272f, 0.062f, 0.012f, 0.008f, kRubber);
    for (float y : {0.556f, 0.576f, 0.614f, 0.634f}) m.Box(0.0f, y, 2.163f, 0.255f, 0.0045f, 0.004f, 0.0f, kMetal);
    m.Rod({0.0f, 0.595f, 2.15f}, {0.0f, 0.595f, 2.172f}, 0.040f, kMetal, 18);
    m.Rod({0.0f, 0.595f, 2.16f}, {0.0f, 0.595f, 2.176f}, 0.026f, kRed, 18);
    m.Box(0.0f, 0.43f, 2.10f, 0.71f, 0.095f, 0.085f, 0.06f, kPaint);
    m.Box(0.0f, 0.378f, 2.182f, 0.40f, 0.042f, 0.006f, 0.004f, kRubber);
    for (float x = -0.32f; x <= 0.321f; x += 0.08f) m.Box(x, 0.378f, 2.190f, 0.004f, 0.036f, 0.002f, 0.0f, kMetal);
    m.Box(0.0f, 0.322f, 2.11f, 0.70f, 0.017f, 0.095f, 0.012f, kRubber);
    m.Box(0.0f, 0.43f, -2.10f, 0.79f, 0.095f, 0.085f, 0.06f, kPaint);
    m.Box(0.0f, 0.345f, -2.150f, 0.68f, 0.040f, 0.045f, 0.015f, kRubber);
    // high brake light, roof antenna, boot seam
    m.Box(0.0f, c.roof(c.rearGlass1) - 0.012f, c.rearGlass1 - 0.015f, 0.13f, 0.014f, 0.022f, 0.008f, kRed);
    m.Rod({0.0f, c.roof(c.rearGlass1 + 0.15f) + 0.020f, c.rearGlass1 + 0.15f}, {0.0f, c.roofTop + 0.11f, c.rearGlass1 - 0.02f}, 0.011f, kRubber, 6);
    // everything so far is bodywork: round its ends, then put the (round) wheels on
    Bow(m.v);
    m.splitX = 0.0f;
    for (float side : {-1.0f, 1.0f})
        for (float end : {-1.0f, 1.0f}) m.Wheel(side * 0.82f, kWheelR, end * kWheelZ, kWheelR, 0.115f, side, true);
}

// ---------------------------------------------------------------- truck (cab towards +z)

void BuildTruck(Mesh& m) {
    // lower cab
    m.Box(Float3{-1.16f, 0.78f, 1.20f}, Float3{1.16f, 1.50f, 3.14f}, 0.13f, kPaint);
    // upper cab with a raked windscreen
    Curve roof{{{1.22f, 2.28f}, {1.40f, 2.36f}, {2.55f, 2.34f}, {2.78f, 2.24f}, {3.10f, 1.52f}}};
    Loft(
        m, Stations(1.22f, 3.10f, 0.12f, {1.95f, 2.05f, 2.70f, 2.80f}),
        [&](float z) {
            const float top = roof(z), t = Clamp01((top - 1.48f) / 0.86f);
            const float base = 1.13f, w = base - 0.10f * t;
            Section s;
            s.pts = {{base, 1.46f, true},
                     {base - 0.02f, 1.56f, true},
                     {w, std::max(1.565f, top - 0.16f), true},
                     {w - 0.10f, std::max(1.57f, top - 0.02f), false},
                     {0.55f, std::max(1.575f, top + 0.02f), false},
                     {0.0f, std::max(1.58f, top + 0.03f), false}};
            return s;
        },
        [](size_t j, float z) {
            if (j == 0) return static_cast<int>(kPaint);
            if (j == 1) return static_cast<int>(z > 2.05f && z < 2.80f ? kGlass : kPaint);
            if (j == 2) return static_cast<int>(kPaint);
            return static_cast<int>(z > 2.80f ? kGlass : kPaint);
        });
    // face of the cab
    m.Box(0.0f, 1.12f, 3.145f, 0.62f, 0.22f, 0.02f, 0.015f, kRubber);
    for (int i = 0; i < 5; ++i) m.Box(0.0f, 0.96f + 0.08f * static_cast<float>(i), 3.170f, 0.58f, 0.013f, 0.008f, 0.0f, kMetal);
    m.Box(0.0f, 0.68f, 3.10f, 1.20f, 0.13f, 0.15f, 0.07f, kRubber);
    for (float side : {-1.0f, 1.0f}) {
        m.Box(side * 0.89f, 0.99f, 3.145f, 0.17f, 0.085f, 0.022f, 0.03f, kLamp);
        m.Box(side * 0.89f, 1.15f, 3.145f, 0.17f, 0.040f, 0.020f, 0.018f, kAmber);
        // mirrors on long arms, door seam, handle, step
        m.Rod({side * 1.08f, 2.00f, 2.85f}, {side * 1.34f, 1.96f, 2.98f}, 0.022f, kRubber, 6);
        m.Rod({side * 1.10f, 1.55f, 2.92f}, {side * 1.34f, 1.62f, 2.98f}, 0.022f, kRubber, 6);
        m.Box(side * 1.37f, 1.79f, 2.98f, 0.055f, 0.23f, 0.09f, 0.04f, kRubber);
        for (float z : {1.98f, 2.86f}) m.Box(side * 1.158f, 1.14f, z, 0.008f, 0.34f, 0.006f, 0.0f, kRubber);
        m.Box(side * 1.175f, 1.36f, 2.14f, 0.015f, 0.022f, 0.09f, 0.012f, kMetal);
        m.Box(side * 1.14f, 0.62f, 1.75f, 0.10f, 0.035f, 0.30f, 0.02f, kMetal);
        // wheels and mudguards
        for (float z : {2.42f, -1.55f, -2.62f}) {
            m.Wheel(side * 1.05f, 0.50f, z, 0.50f, 0.17f, side);
            Float3 prev{};
            for (int i = 1; i <= 9; ++i) {
                const float a = kPi * static_cast<float>(i) / 10.0f;
                const Float3 p{side * 1.14f, 0.50f + std::sin(a) * 0.58f, z - std::cos(a) * 0.58f};
                if (i > 1) m.Box(Float3{p.x - 0.14f, std::min(p.y, prev.y) - 0.018f, std::min(p.z, prev.z) - 0.018f},
                                 Float3{p.x + 0.14f, std::max(p.y, prev.y) + 0.018f, std::max(p.z, prev.z) + 0.018f}, 0.018f, kRubber);
                prev = p;
            }
        }
        m.Box(side * 1.02f, 0.93f, -3.16f, 0.20f, 0.07f, 0.02f, 0.015f, kRed);
    }
    // chassis, tank, exhaust stack
    for (float side : {-1.0f, 1.0f}) m.Box(side * 0.55f, 0.72f, -0.95f, 0.09f, 0.12f, 2.25f, 0.02f, kRubber);
    m.Rod({-0.98f, 0.66f, -0.45f}, {-0.98f, 0.66f, 0.95f}, 0.30f, kMetal, 20);
    for (float z : {-0.25f, 0.75f}) m.Rod({-0.98f, 0.66f, z - 0.03f}, {-0.98f, 0.66f, z + 0.03f}, 0.315f, kRubber, 20);
    m.Box(0.98f, 0.66f, 0.30f, 0.28f, 0.24f, 0.55f, 0.06f, kRubber);
    m.Rod({0.95f, 0.75f, 1.12f}, {0.95f, 2.75f, 1.12f}, 0.085f, kMetal, 14);
    // cargo body: ribbed panels in bright paint, framed doors at the back
    m.Box(Float3{-1.27f, 1.06f, -3.14f}, Float3{1.27f, 2.98f, 1.02f}, 0.05f, kMetal);
    for (float side : {-1.0f, 1.0f}) {
        for (float z = -2.80f; z < 0.9f; z += 0.36f) m.Box(side * 1.28f, 2.02f, z, 0.022f, 0.86f, 0.050f, 0.018f, kMetal);
        for (float y : {1.11f, 2.93f}) m.Box(side * 1.29f, y, -1.06f, 0.025f, 0.055f, 2.08f, 0.015f, kPaint);
        for (float z : {-3.10f, 0.98f}) m.Box(side * 1.27f, 2.02f, z, 0.040f, 0.96f, 0.045f, 0.015f, kPaint);
        for (float x : {0.30f, 0.90f}) {
            m.Rod({side * x, 1.12f, -3.17f}, {side * x, 2.92f, -3.17f}, 0.022f, kRubber, 6);
            m.Box(side * x, 1.60f, -3.19f, 0.09f, 0.025f, 0.012f, 0.006f, kRubber);
        }
    }
    m.Box(0.0f, 2.02f, -3.145f, 0.008f, 0.93f, 0.006f, 0.0f, kRubber);
    m.Box(0.0f, 0.62f, -3.12f, 1.18f, 0.055f, 0.045f, 0.02f, kRubber);  // underrun bar
}

// ---------------------------------------------------------------- forklift (forks towards +z)

void BuildForklift(Mesh& m) {
    m.Box(Float3{-0.62f, 0.22f, -1.14f}, Float3{0.62f, 1.18f, -0.62f}, 0.20f, kPaint);  // counterweight
    m.Box(Float3{-0.56f, 0.26f, -0.70f}, Float3{0.56f, 0.86f, 0.58f}, 0.09f, kPaint);
    m.Box(Float3{-0.50f, 0.82f, -0.66f}, Float3{0.50f, 0.98f, -0.06f}, 0.06f, kPaint);  // engine cover
    m.Box(Float3{-0.54f, 0.84f, 0.34f}, Float3{0.54f, 1.12f, 0.60f}, 0.07f, kPaint);    // dash
    for (float x : {-0.40f, -0.20f, 0.0f, 0.20f, 0.40f}) m.Box(x, 0.70f, -1.145f, 0.035f, 0.20f, 0.008f, 0.0f, kRubber);
    // seat, steering wheel, levers
    m.Box(0.0f, 1.04f, -0.34f, 0.21f, 0.055f, 0.20f, 0.05f, kRubber);
    m.Box(0.0f, 1.30f, -0.56f, 0.21f, 0.24f, 0.055f, 0.05f, kRubber);
    m.Rod({0.0f, 1.00f, 0.40f}, {0.0f, 1.36f, 0.16f}, 0.028f, kRubber, 8);
    {
        Float3 prev{};
        for (int i = 0; i <= 16; ++i) {
            const float a = 2 * kPi * static_cast<float>(i) / 16.0f;
            const Float3 p{std::cos(a) * 0.17f, 1.36f + std::sin(a) * 0.09f, 0.16f + std::sin(a) * 0.14f};
            if (i > 0) m.Rod(prev, p, 0.020f, kRubber, 6);
            prev = p;
        }
    }
    for (float x : {0.30f, 0.40f}) {
        m.Rod({x, 1.08f, 0.40f}, {x, 1.30f, 0.30f}, 0.014f, kMetal, 6);
        m.Box(x, 1.31f, 0.295f, 0.028f, 0.028f, 0.028f, 0.026f, kRubber);
    }
    // overhead guard
    for (float x : {-0.52f, 0.52f}) {
        m.Rod({x, 0.85f, 0.52f}, {x * 0.96f, 2.12f, 0.36f}, 0.035f, kRubber);
        m.Rod({x, 0.95f, -0.66f}, {x * 0.96f, 2.12f, -0.62f}, 0.035f, kRubber);
        m.Rod({x * 0.96f, 2.12f, -0.66f}, {x * 0.96f, 2.12f, 0.40f}, 0.035f, kRubber);
    }
    for (float z : {-0.62f, -0.36f, -0.12f, 0.12f, 0.36f}) m.Rod({-0.50f, 2.12f, z}, {0.50f, 2.12f, z}, 0.022f, kRubber, 6);
    m.Box(-0.30f, 2.19f, -0.50f, 0.055f, 0.055f, 0.055f, 0.05f, kAmber);  // beacon
    // mast, lift cylinder, chains, carriage and forks
    for (float x : {-0.40f, 0.40f}) {
        m.Box(x, 1.28f, 1.03f, 0.045f, 1.18f, 0.050f, 0.012f, kRubber);
        m.Box(x * 0.72f, 1.34f, 1.05f, 0.028f, 1.14f, 0.030f, 0.008f, kMetal);
        m.Rod({x * 0.52f, 0.65f, 1.08f}, {x * 0.52f, 2.20f, 1.08f}, 0.010f, kRubber, 6);
    }
    for (float y : {0.20f, 1.55f, 2.42f}) m.Box(0.0f, y, 1.03f, 0.43f, 0.045f, 0.040f, 0.012f, kRubber);
    m.Rod({0.0f, 0.20f, 0.96f}, {0.0f, 1.60f, 0.96f}, 0.055f, kRubber, 12);
    m.Rod({0.0f, 1.55f, 0.96f}, {0.0f, 2.40f, 0.96f}, 0.032f, kMetal, 12);
    for (float y : {0.34f, 0.78f}) m.Box(0.0f, y, 1.12f, 0.52f, 0.055f, 0.030f, 0.012f, kRubber);
    for (float x : {-0.30f, 0.30f}) {
        m.Box(x, 0.50f, 1.17f, 0.060f, 0.45f, 0.032f, 0.012f, kRubber);
        m.Box(Float3{x - 0.06f, 0.05f, 1.14f}, Float3{x + 0.06f, 0.11f, 2.25f}, 0.022f, kRubber);
    }
    for (float side : {-1.0f, 1.0f}) {
        m.Wheel(side * 0.60f, 0.33f, 0.62f, 0.33f, 0.12f, side);
        m.Wheel(side * 0.54f, 0.25f, -0.76f, 0.25f, 0.10f, side);
        m.Box(side * 0.55f, 0.72f, 0.62f, 0.17f, 0.030f, 0.34f, 0.025f, kPaint);  // front mudguard
        m.Box(side * 0.38f, 1.15f, 0.60f, 0.070f, 0.050f, 0.025f, 0.02f, kLamp);
        m.Box(side * 0.48f, 1.00f, -1.140f, 0.060f, 0.045f, 0.015f, 0.012f, kRed);
    }
}

// merges identical corners (the renderer takes 16 bit indices)
void Weld(std::vector<render::MeshVertex>& vertices, std::vector<uint32_t>& indices) {
    std::map<std::array<int, 7>, uint32_t> seen;
    std::vector<render::MeshVertex> out;
    for (uint32_t& i : indices) {
        const render::MeshVertex& v = vertices[i];
        const std::array<int, 7> key{static_cast<int>(std::lround(v.p[0] * 2000.0f)), static_cast<int>(std::lround(v.p[1] * 2000.0f)),
                                     static_cast<int>(std::lround(v.p[2] * 2000.0f)), static_cast<int>(std::lround(v.n[0] * 40.0f)),
                                     static_cast<int>(std::lround(v.n[1] * 40.0f)), static_cast<int>(std::lround(v.n[2] * 40.0f)),
                                     static_cast<int>(v.mat)};
        const auto found = seen.emplace(key, static_cast<uint32_t>(out.size()));
        if (found.second) out.push_back(v);
        i = found.first->second;
    }
    vertices.swap(out);
}

}  // namespace

void BuildVehicle(VehicleKind kind, std::vector<render::MeshVertex>& vertices, std::vector<uint32_t>& indices) {
    vertices.clear();
    indices.clear();
    Mesh m{vertices, indices};
    const Curve width{{{-2.15f, 0.80f}, {-2.07f, 0.87f}, {-1.90f, 0.915f}, {-1.3f, 0.945f}, {1.2f, 0.945f}, {1.80f, 0.905f},
                       {2.02f, 0.855f}, {2.15f, 0.72f}}};
    switch (kind) {
        case VehicleKind::Sedan: {
            const CarShape c{{{{-2.15f, 0.86f}, {-2.06f, 0.95f}, {-1.45f, 0.99f}, {0.88f, 0.93f}, {1.30f, 0.885f}, {1.90f, 0.80f},
                               {2.08f, 0.73f}, {2.15f, 0.66f}}},
                             width,
                             {{{-1.52f, 0.99f}, {-1.22f, 1.24f}, {-0.90f, 1.41f}, {-0.45f, 1.47f}, {0.05f, 1.45f}, {0.25f, 1.40f},
                               {0.90f, 0.93f}}},
                             -1.52f, 0.90f, -1.40f, -0.92f, 0.20f, 0.85f, -1.12f, 0.66f, -0.30f, 1.47f};
            BuildCar(m, c);
            break;
        }
        case VehicleKind::Hatchback: {
            const CarShape c{{{{-2.15f, 0.96f}, {-2.06f, 1.02f}, {-1.45f, 1.01f}, {0.90f, 0.94f}, {1.35f, 0.89f}, {1.92f, 0.79f},
                               {2.08f, 0.72f}, {2.15f, 0.66f}}},
                             width,
                             {{{-2.08f, 1.02f}, {-1.82f, 1.32f}, {-1.55f, 1.47f}, {-1.15f, 1.54f}, {-0.45f, 1.55f}, {0.15f, 1.49f},
                               {0.30f, 1.43f}, {0.95f, 0.94f}}},
                             -2.08f, 0.95f, -2.02f, -1.56f, 0.22f, 0.90f, -1.40f, 0.70f, -0.35f, 1.55f};
            BuildCar(m, c);
            break;
        }
        case VehicleKind::Truck: BuildTruck(m); break;
        case VehicleKind::Forklift: BuildForklift(m); break;
    }
    Weld(vertices, indices);
}

}  // namespace game
