#include "game/Vehicles.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace game {

namespace {

constexpr float kPi = 3.14159265f;
enum Mat { kPaint = 0, kMetal = 1, kRed = 2, kRubber = 3, kGlass = 4, kLamp = 5, kAmber = 6, kCabinGlass = kVehicleGlass };
// inside the cab (shaded and coloured by the shader)
enum Trim { kLining = 8, kChrome = 9, kNeedle = 10, kPlastic = 11, kDial = 12, kScreen = 13, kStitch = 14, kFabric = 15 };
constexpr int kShut = kVehicleShut;  // the gap between two panels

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
// A negative material leaves a hole. `lining` >= 0 adds an inner skin of that material under the opaque parts.
template <class MakeFn, class MatFn>
void Loft(Mesh& m, std::vector<float> zs, MakeFn make, MatFn mat, int lining = -1) {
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
                if (material < 0) continue;
                m.Quad(pos(i, j), normal(i, j), pos(i + 1, j), normal(i + 1, j), pos(i + 1, j + 1), normal(i + 1, j + 1),
                       pos(i, j + 1), normal(i, j + 1), material);
                if (lining >= 0 && material != kCabinGlass) {
                    const Float3 n00 = normal(i, j), n10 = normal(i + 1, j), n11 = normal(i + 1, j + 1), n01 = normal(i, j + 1);
                    auto in = [&](const Float3& p, const Float3& n) { return Add(p, Times(n, -0.012f)); };
                    m.Quad(in(pos(i, j), n00), Times(n00, -1.0f), in(pos(i + 1, j), n10), Times(n10, -1.0f),
                           in(pos(i + 1, j + 1), n11), Times(n11, -1.0f), in(pos(i, j + 1), n01), Times(n01, -1.0f), lining);
                }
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

// turns everything added since `from` about an axis along x; a positive angle leans the top backwards
void Lean(Mesh& m, size_t from, float y, float z, float angle) {
    const float cs = std::cos(angle), sn = std::sin(angle);
    for (size_t i = from; i < m.v.size(); ++i) {
        render::MeshVertex& p = m.v[i];
        const float dy = p.p[1] - y, dz = p.p[2] - z, ny = p.n[1], nz = p.n[2];
        p.p[1] = y + dy * cs + dz * sn;
        p.p[2] = z + dz * cs - dy * sn;
        p.n[1] = ny * cs + nz * sn;
        p.n[2] = nz * cs - ny * sn;
    }
}

// a ring of bar round `c`, in a plane leaning back by `lean` from upright
void Ring(Mesh& m, const Float3& c, float radius, float bar, float lean, int mat, int steps, int sides) {
    Float3 prev{};
    for (int i = 0; i <= steps; ++i) {
        const float a = 2 * kPi * static_cast<float>(i) / static_cast<float>(steps);
        const Float3 p{c.x + std::cos(a) * radius, c.y + std::sin(a) * radius * std::cos(lean), c.z + std::sin(a) * radius * std::sin(lean)};
        if (i > 0) m.Rod(prev, p, bar, mat, sides);
        prev = p;
    }
}

void Seat(Mesh& m, float x) {
    // cushion with raised side bolsters and a stitched centre panel
    m.Box(Float3{x - 0.215f, 0.47f, -0.16f}, Float3{x + 0.215f, 0.63f, 0.31f}, 0.05f, kFabric);
    for (float s : {-1.0f, 1.0f}) m.Box(x + s * 0.205f, 0.625f, 0.07f, 0.045f, 0.040f, 0.22f, 0.028f, kPlastic);
    m.Box(x, 0.634f, 0.075f, 0.11f, 0.006f, 0.19f, 0.0f, kFabric);
    for (float s : {-1.0f, 1.0f}) m.Box(x + s * 0.12f, 0.640f, 0.075f, 0.004f, 0.003f, 0.19f, 0.0f, kStitch);
    for (float z : {-0.04f, 0.04f, 0.12f, 0.20f}) m.Box(x, 0.6405f, z, 0.105f, 0.0025f, 0.004f, 0.0f, kPlastic);  // quilting
    for (float s : {-1.0f, 1.0f}) m.Rod({x + s * 0.166f, 0.662f, -0.14f}, {x + s * 0.166f, 0.662f, 0.29f}, 0.0045f, kStitch, 4);  // piping
    // back and head restraint, leaning
    const size_t from = m.v.size();
    m.Box(Float3{x - 0.205f, 0.61f, -0.235f}, Float3{x + 0.205f, 1.14f, -0.115f}, 0.05f, kFabric);
    for (float s : {-1.0f, 1.0f}) {
        m.Box(x + s * 0.195f, 0.86f, -0.130f, 0.042f, 0.23f, 0.050f, 0.028f, kPlastic);
        m.Box(x + s * 0.11f, 0.88f, -0.111f, 0.004f, 0.19f, 0.003f, 0.0f, kStitch);
        m.Rod({x + s * 0.06f, 1.12f, -0.175f}, {x + s * 0.06f, 1.21f, -0.175f}, 0.010f, kChrome, 6);
        m.Rod({x + s * 0.155f, 0.66f, -0.108f}, {x + s * 0.155f, 1.10f, -0.108f}, 0.0045f, kStitch, 4);
    }
    for (float y : {0.74f, 0.83f, 0.92f, 1.01f}) m.Box(x, y, -0.113f, 0.140f, 0.005f, 0.0035f, 0.0f, kPlastic);
    m.Box(x, 1.265f, -0.127f, 0.034f, 0.014f, 0.004f, 0.0f, kChrome);  // badge on the head restraint
    m.Box(Float3{x - 0.115f, 1.18f, -0.23f}, Float3{x + 0.115f, 1.34f, -0.13f}, 0.045f, kFabric);
    Lean(m, from, 0.62f, -0.17f, 0.17f);
    // runners and the buckle
    for (float s : {-1.0f, 1.0f}) m.Box(x + s * 0.17f, 0.45f, 0.06f, 0.018f, 0.020f, 0.25f, 0.0f, kChrome);
}

void CarCabin(Mesh& m, const CarShape& c) {
    const float front = c.frontGlass1 - 0.02f, back = c.rearGlass0 + 0.03f;
    auto half = [&](float z) { return c.width(z) - 0.085f; };  // inner face of the doors
    // floor and tunnel, bulkheads
    m.Box(Float3{-0.84f, 0.40f, -0.93f}, Float3{0.84f, 0.44f, front}, 0.0f, kPlastic);
    m.Box(Float3{-0.57f, 0.40f, std::max(back, -1.45f)}, Float3{0.57f, 0.44f, -0.93f}, 0.0f, kPlastic);
    for (float s : {-1.0f, 1.0f}) {
        m.Box(s * 0.39f, 0.447f, 0.33f, 0.22f, 0.006f, 0.24f, 0.0f, kFabric);  // floor mats
        m.Box(Float3{std::min(s * 0.57f, s * 0.86f), 0.40f, -1.40f}, Float3{std::max(s * 0.57f, s * 0.86f), 0.76f, -0.955f}, 0.05f, kPlastic);
    }
    m.Box(Float3{-half(front), 0.40f, front - 0.02f}, Float3{half(front), c.belt(front) - 0.03f, front}, 0.0f, kPlastic);

    // door trim: a moulded card with a cloth insert, armrest, pull and pocket
    constexpr int kParts = 6;
    for (float s : {-1.0f, 1.0f}) {
        const float z0 = -0.95f, z1 = front - 0.02f;
        for (int i = 0; i < kParts; ++i) {
            const float za = z0 + (z1 - z0) * static_cast<float>(i) / kParts, zb = z0 + (z1 - z0) * static_cast<float>(i + 1) / kParts;
            const Float3 n{-s, 0.0f, 0.0f};
            auto at = [&](float z, float y, float in) { return Float3{s * (half(z) - in), y, z}; };
            const float ta = c.belt(za) - 0.022f, tb = c.belt(zb) - 0.022f;
            m.Quad(at(za, 0.41f, 0.0f), n, at(zb, 0.41f, 0.0f), n, at(zb, 0.66f, 0.0f), n, at(za, 0.66f, 0.0f), n, kPlastic);
            m.Quad(at(za, 0.66f, 0.012f), n, at(zb, 0.66f, 0.012f), n, at(zb, 0.82f, 0.012f), n, at(za, 0.82f, 0.012f), n, kFabric);
            m.Quad(at(za, 0.82f, 0.0f), n, at(zb, 0.82f, 0.0f), n, at(zb, tb, 0.0f), n, at(za, ta, 0.0f), n, kPlastic);
        }
        for (float z : {0.20f, -0.68f}) {
            m.Box(s * (half(z) - 0.045f), 0.69f, z, 0.045f, 0.022f, 0.20f, 0.018f, kPlastic);
            m.Box(s * (half(z) - 0.020f), 0.83f, z + 0.15f, 0.016f, 0.012f, 0.050f, 0.008f, kChrome);
            m.Box(s * (half(z) - 0.030f), 0.52f, z, 0.030f, 0.045f, 0.17f, 0.012f, kPlastic);
        }
        // loudspeaker low at the front of the door, a grab handle and a coat hook up by the roof
        m.Rod({s * (half(0.42f) - 0.002f), 0.55f, 0.43f}, {s * (half(0.42f) - 0.016f), 0.55f, 0.43f}, 0.075f, kChrome, 16);
        m.Rod({s * (half(0.42f) - 0.002f), 0.55f, 0.43f}, {s * (half(0.42f) - 0.019f), 0.55f, 0.43f}, 0.062f, kDial, 16);
        for (float r : {0.044f, 0.024f}) {
            const float gx = s * (half(0.42f) - 0.021f);
            m.Box(gx, 0.55f + r * 0.5f, 0.43f, 0.002f, 0.003f, r, 0.0f, kChrome);
            m.Box(gx, 0.55f - r * 0.5f, 0.43f, 0.002f, 0.003f, r, 0.0f, kChrome);
        }
        {
            const float gz = -0.55f, gx = s * (c.width(gz) - 0.27f), gy = c.roof(gz) - 0.06f;
            m.Rod({gx, gy, gz - 0.09f}, {gx, gy, gz + 0.09f}, 0.012f, kPlastic, 6);
            for (float d : {-0.09f, 0.09f}) m.Rod({gx, gy, gz + d}, {gx + s * 0.03f, gy + 0.035f, gz + d}, 0.010f, kPlastic, 5);
        }
        // seat belt from the middle pillar down to the buckle
        const float bx = s * (half(c.pillar) - 0.02f);
        m.Rod({bx, c.belt(c.pillar) + 0.20f, c.pillar + 0.01f}, {s * 0.57f, 0.90f, -0.22f}, 0.011f, kPlastic, 4);
        m.Rod({s * 0.57f, 0.90f, -0.22f}, {s * 0.19f, 0.66f, -0.06f}, 0.011f, kPlastic, 4);
    }

    Seat(m, -0.39f);
    Seat(m, 0.39f);

    // rear bench with two head restraints and a folding armrest
    m.Box(Float3{-0.70f, 0.52f, -1.00f}, Float3{0.70f, 0.72f, -0.56f}, 0.06f, kFabric);
    {
        const size_t from = m.v.size();
        m.Box(Float3{-0.72f, 0.68f, -1.10f}, Float3{0.72f, 1.10f, -0.97f}, 0.05f, kFabric);
        for (float x : {-0.42f, 0.42f}) {
            for (float s : {-1.0f, 1.0f}) m.Rod({x + s * 0.05f, 1.08f, -1.04f}, {x + s * 0.05f, 1.14f, -1.04f}, 0.009f, kChrome, 6);
            m.Box(Float3{x - 0.11f, 1.12f, -1.09f}, Float3{x + 0.11f, 1.23f, -1.00f}, 0.035f, kFabric);
        }
        for (float x : {-0.20f, 0.20f}) m.Box(x, 0.88f, -0.966f, 0.004f, 0.19f, 0.003f, 0.0f, kStitch);
        Lean(m, from, 0.70f, -1.02f, 0.20f);
    }

    // what the owner left behind: a folded jacket and yesterday's paper
    m.Box(Float3{0.22f, 0.715f, -0.90f}, Float3{0.62f, 0.775f, -0.62f}, 0.028f, kLining);
    m.Box(Float3{0.27f, 0.765f, -0.87f}, Float3{0.52f, 0.805f, -0.68f}, 0.018f, kLining);
    m.Box(-0.38f, 0.724f, -0.74f, 0.15f, 0.004f, 0.105f, 0.0f, kStitch);
    for (float z : {-0.80f, -0.755f, -0.71f, -0.68f}) m.Box(-0.38f, 0.7285f, z, 0.12f, 0.0008f, 0.007f, 0.0f, kDial);

    // parcel shelf with loudspeakers (saloon), or the boot with its cover (hatchback)
    const bool hatch = c.cabinRear < -1.8f;
    const float shelfY = c.belt(-1.3f) - 0.045f, shelfEnd = hatch ? -1.72f : back;
    m.Box(Float3{-0.80f, shelfY - 0.03f, shelfEnd}, Float3{0.80f, shelfY, -1.17f}, 0.0f, kPlastic);
    for (float x : {-0.50f, 0.50f}) {
        const float z = 0.5f * (shelfEnd - 1.17f);
        m.Rod({x, shelfY, z}, {x, shelfY + 0.006f, z}, 0.085f, kChrome, 14);
        m.Rod({x, shelfY, z}, {x, shelfY + 0.009f, z}, 0.066f, kDial, 14);
    }
    if (hatch) {
        m.Box(Float3{-0.80f, 0.70f, back}, Float3{0.80f, 0.74f, -1.20f}, 0.0f, kFabric);
        m.Box(0.20f, 0.83f, -1.78f, 0.22f, 0.09f, 0.14f, 0.028f, kNeedle);  // a tool box in the boot
    } else {
        m.Box(Float3{-half(back), 0.40f, back}, Float3{half(back), shelfY, back + 0.02f}, 0.0f, kPlastic);
    }

    // dashboard: padded top, a trim strip, vents and the glove box
    const float dashTop = c.belt(0.60f) - 0.015f, dw = half(0.6f) - 0.004f;
    m.Box(Float3{-dw, dashTop - 0.17f, 0.50f}, Float3{dw, dashTop, front - 0.02f}, 0.05f, kPlastic);
    m.Box(Float3{-dw, dashTop - 0.34f, 0.60f}, Float3{dw, dashTop - 0.15f, front - 0.02f}, 0.03f, kPlastic);
    m.Box(0.0f, dashTop - 0.105f, 0.497f, dw - 0.04f, 0.008f, 0.004f, 0.0f, kChrome);
    for (float x : {-0.70f, -0.13f, 0.13f, 0.70f}) {
        m.Box(x, dashTop - 0.060f, 0.497f, 0.062f, 0.030f, 0.006f, 0.0f, kDial);
        for (float y : {-0.014f, 0.0f, 0.014f}) m.Box(x, dashTop - 0.060f + y, 0.490f, 0.056f, 0.0035f, 0.003f, 0.0f, kChrome);
    }
    m.Box(0.45f, dashTop - 0.20f, 0.555f, 0.17f, 0.004f, 0.046f, 0.0f, kChrome);
    m.Box(0.36f, dashTop - 0.135f, 0.498f, 0.40f, 0.022f, 0.003f, 0.0f, kFabric);  // leather insert before the passenger
    for (float x = -0.02f; x < 0.75f; x += 0.055f) m.Box(x, dashTop - 0.135f, 0.4945f, 0.0025f, 0.016f, 0.001f, 0.0f, kStitch);
    m.Box(0.36f, dashTop - 0.163f, 0.497f, 0.40f, 0.0028f, 0.003f, 0.0f, kScreen);  // a strip of ambient light
    for (float s : {-1.0f, 1.0f}) {
        const float x = s * (dw - 0.085f), y = dashTop - 0.065f;
        m.Rod({x, y, 0.500f}, {x, y, 0.482f}, 0.044f, kChrome, 14);
        m.Rod({x, y, 0.488f}, {x, y, 0.478f}, 0.034f, kDial, 14);
        m.Box(x, y, 0.475f, 0.032f, 0.004f, 0.002f, 0.0f, kChrome);
    }
    // sunglasses lying on top of the dash
    for (float x : {0.34f, 0.44f}) m.Box(x, dashTop + 0.012f, 0.60f, 0.040f, 0.008f, 0.024f, 0.007f, kDial);
    m.Box(0.39f, dashTop + 0.018f, 0.60f, 0.018f, 0.004f, 0.004f, 0.0f, kChrome);
    // instrument hood with two dials in front of the driver
    constexpr float kWheelSide = -0.39f;
    m.Box(Float3{kWheelSide - 0.20f, dashTop - 0.02f, 0.47f}, Float3{kWheelSide + 0.20f, dashTop + 0.075f, 0.62f}, 0.045f, kPlastic);
    for (float s : {-1.0f, 1.0f}) {
        const float x = kWheelSide + s * 0.083f, y = dashTop + 0.022f;
        m.Rod({x, y, 0.472f}, {x, y, 0.462f}, 0.052f, kChrome, 16);
        m.Rod({x, y, 0.470f}, {x, y, 0.458f}, 0.045f, kDial, 16);
        const float a = s < 0.0f ? 2.3f : 1.1f;
        m.Rod({x, y, 0.455f}, {x + std::cos(a) * 0.036f, y + std::sin(a) * 0.036f, 0.455f}, 0.004f, kNeedle, 4);
        for (int k = 0; k < 7; ++k) {  // scale marks
            const float t = -0.6f + 0.72f * static_cast<float>(k);
            m.Box(x + std::cos(t) * 0.034f, y + std::sin(t) * 0.034f, 0.4565f, 0.003f, 0.003f, 0.001f, 0.0f, kStitch);
        }
    }
    m.Box(kWheelSide, dashTop + 0.022f, 0.466f, 0.022f, 0.030f, 0.003f, 0.0f, kScreen);
    // centre screen and the climate knobs under it
    m.Box(0.0f, dashTop + 0.035f, 0.515f, 0.135f, 0.080f, 0.018f, 0.012f, kPlastic);
    m.Box(0.0f, dashTop + 0.038f, 0.496f, 0.120f, 0.064f, 0.003f, 0.0f, kScreen);
    for (float x : {-0.08f, 0.0f, 0.08f}) m.Rod({x, dashTop - 0.15f, 0.50f}, {x, dashTop - 0.15f, 0.47f}, 0.020f, kChrome, 10);
    // steering column, wheel with three spokes, stalks and pedals
    const Float3 hub{kWheelSide, 0.90f, 0.37f};
    Ring(m, hub, 0.172f, 0.022f, 0.42f, kPlastic, 22, 7);
    for (float a : {3.02f, 0.12f, -1.5708f}) {
        const Float3 rim{hub.x + std::cos(a) * 0.168f, hub.y + std::sin(a) * 0.168f * std::cos(0.42f), hub.z + std::sin(a) * 0.168f * std::sin(0.42f)};
        m.Rod(hub, rim, 0.016f, kPlastic, 6);
    }
    m.Box(hub.x, hub.y, hub.z + 0.008f, 0.062f, 0.045f, 0.028f, 0.025f, kPlastic);
    m.Rod({hub.x, hub.y, hub.z - 0.022f}, {hub.x, hub.y, hub.z - 0.032f}, 0.018f, kChrome, 12);
    for (float s : {-1.0f, 1.0f}) {
        for (float d : {0.085f, 0.115f}) m.Box(hub.x + s * d, hub.y + 0.008f, hub.z - 0.018f, 0.009f, 0.009f, 0.004f, 0.002f, kDial);
        m.Box(hub.x + s * 0.105f, hub.y + 0.035f, hub.z + 0.035f, 0.022f, 0.050f, 0.006f, 0.004f, kChrome);
    }
    m.Rod(hub, {kWheelSide, dashTop - 0.20f, 0.60f}, 0.030f, kPlastic, 8);
    for (float s : {-1.0f, 1.0f}) m.Rod({kWheelSide, 0.87f, 0.46f}, {kWheelSide + s * 0.17f, 0.88f, 0.44f}, 0.010f, kPlastic, 5);
    for (float x : {-0.52f, -0.40f, -0.27f}) m.Box(x, 0.53f, front - 0.09f, 0.035f, 0.055f, 0.008f, 0.0f, kChrome);
    // centre console: selector, hand brake, cup holders and an armrest
    m.Box(Float3{-0.12f, 0.42f, -0.46f}, Float3{0.12f, 0.60f, 0.52f}, 0.035f, kPlastic);
    m.Box(Float3{-0.10f, 0.60f, -0.42f}, Float3{0.10f, 0.68f, -0.12f}, 0.035f, kFabric);
    m.Box(0.0f, 0.603f, 0.27f, 0.072f, 0.005f, 0.13f, 0.0f, kChrome);
    m.Rod({0.0f, 0.60f, 0.30f}, {0.0f, 0.74f, 0.27f}, 0.014f, kChrome, 8);
    m.Box(0.0f, 0.765f, 0.265f, 0.030f, 0.032f, 0.032f, 0.025f, kPlastic);
    m.Rod({0.06f, 0.60f, 0.0f}, {0.06f, 0.70f, 0.15f}, 0.015f, kPlastic, 8);
    for (float z : {0.07f, 0.155f}) {
        m.Rod({-0.05f, 0.595f, z}, {-0.05f, 0.608f, z}, 0.038f, kChrome, 12);
        m.Rod({-0.05f, 0.596f, z}, {-0.05f, 0.610f, z}, 0.030f, kDial, 12);
    }
    // a paper coffee cup in the front holder, a phone by the selector and the key with its fob
    m.Rod({-0.05f, 0.60f, 0.07f}, {-0.05f, 0.70f, 0.07f}, 0.030f, kStitch, 12);
    m.Rod({-0.05f, 0.63f, 0.07f}, {-0.05f, 0.672f, 0.07f}, 0.032f, kPlastic, 12);
    m.Rod({-0.05f, 0.70f, 0.07f}, {-0.05f, 0.715f, 0.07f}, 0.033f, kDial, 12);
    m.Box(0.055f, 0.608f, 0.16f, 0.036f, 0.006f, 0.072f, 0.004f, kDial);
    m.Box(0.055f, 0.6148f, 0.16f, 0.031f, 0.001f, 0.064f, 0.0f, kScreen);
    m.Box(0.04f, 0.607f, 0.37f, 0.018f, 0.007f, 0.028f, 0.006f, kDial);
    m.Rod({0.04f, 0.61f, 0.40f}, {0.07f, 0.61f, 0.43f}, 0.004f, kChrome, 4);
    // rear view mirror and sun visors
    const float mz = c.frontGlass0 + 0.09f, top = c.roof(mz) - 0.015f;
    m.Rod({0.0f, top, mz - 0.03f}, {0.0f, top - 0.085f, mz}, 0.008f, kPlastic, 6);
    m.Box(0.0f, top - 0.10f, mz, 0.115f, 0.036f, 0.016f, 0.012f, kPlastic);
    m.Box(0.0f, top - 0.10f, mz - 0.018f, 0.100f, 0.027f, 0.003f, 0.0f, kChrome);
    {   // the little tree on its string
        const float y = top - 0.135f, z = mz - 0.022f;
        m.Rod({0.035f, y, z}, {0.035f, y - 0.055f, z}, 0.0018f, kStitch, 3);
        for (int k = 0; k < 4; ++k) {
            const float t = static_cast<float>(k);
            m.Box(0.035f, y - 0.062f - 0.017f * t, z, 0.012f + 0.007f * t, 0.009f, 0.0022f, 0.0f, kNeedle);
        }
        m.Box(0.035f, y - 0.130f, z, 0.005f, 0.009f, 0.0022f, 0.0f, kStitch);
    }
    m.Box(0.0f, c.roof(-0.25f) - 0.010f, -0.25f, 0.085f, 0.009f, 0.050f, 0.006f, kPlastic);  // dome light
    m.Box(0.0f, c.roof(-0.25f) - 0.021f, -0.25f, 0.060f, 0.003f, 0.032f, 0.0f, kLamp);
    const float vz = c.frontGlass0 - 0.06f;
    for (float x : {-0.34f, 0.34f}) m.Box(x, c.roof(vz) - 0.005f, vz, 0.20f, 0.010f, 0.08f, 0.0f, kLining);
}

void BuildCar(Mesh& m, const CarShape& c) {
    m.splitX = 0.20f;
    constexpr float kWheelZ = 1.36f, kWheelR = 0.34f, kArch = 0.395f, kWheelX = 0.805f;
    auto bottom = [&](float z) {
        float b = std::fabs(z) > 1.95f ? 0.30f + (std::fabs(z) - 1.95f) * 0.55f : 0.30f;
        const float dz = std::fabs(std::fabs(z) - kWheelZ);
        if (dz < kArch) b = std::max(b, kWheelR + std::sqrt(kArch * kArch - dz * dz));
        return b;
    };

    // the side of the body as one smooth surface x = surface(z, y): the wheel arches only cut holes in it
    auto shoulder = [&](float z) { return std::max(0.67f, c.belt(z) - 0.085f); };
    auto crease = [&](float z) { return 0.66f + (shoulder(z) - 0.66f) * 0.55f; };
    auto surface = [&](float z, float y) {
        const Curve profile{{{0.30f, -0.040f}, {0.42f, -0.006f}, {0.66f, 0.002f}, {crease(z), 0.010f}, {shoulder(z), -0.018f}}};
        return c.width(z) + profile(y);
    };

    // lower body
    std::vector<float> zs = Stations(-2.15f, 2.15f, 0.11f, {-2.11f, 2.11f, -2.0f, 2.0f});
    for (float end : {-1.0f, 1.0f})
        for (int i = 0; i <= 18; ++i) zs.push_back(end * kWheelZ - kArch * std::cos(kPi * static_cast<float>(i) / 18.0f));
    const float cabBack = c.rearGlass0 + 0.03f, cabFront = c.frontGlass1 - 0.02f;
    zs.push_back(cabBack);
    zs.push_back(cabFront);
    Loft(
        m, zs,
        [&](float z) {
            const float w = c.width(z), b = bottom(z), belt = c.belt(z);
            const float y6 = shoulder(z), yc = std::max(crease(z), b + 0.012f), top = std::max(y6, yc + 0.012f);
            auto at = [&](float y, bool hard) { return Pt{surface(z, y), y, hard}; };
            Section s;
            s.pts = {{0.0f, 0.30f, true},
                     {0.58f, 0.30f, true},
                     {0.58f, b, true},
                     at(b, true),
                     at(b + (yc - b) * 0.34f, false),
                     at(b + (yc - b) * 0.68f, false),
                     {surface(z, yc), yc, true},
                     {w - 0.018f, top, false},
                     {w - 0.075f, std::max(top + 0.008f, belt - 0.012f), false},
                     {w * 0.55f, std::max(top + 0.012f, belt + 0.022f), false},
                     {0.0f, std::max(top + 0.015f, belt + 0.036f), false}};
            return s;
        },
        [&](size_t j, float z) {
            if (j >= 8 && z > cabBack && z < cabFront) return -1;  // the cab is open under the windows
            return static_cast<int>(j < 3 ? kRubber : kPaint);
        });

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
            if (j == 0) return static_cast<int>(kPaint);  // the waist under the glass
            if (j == 1) {
                if (std::fabs(z - c.pillar) < 0.05f) return static_cast<int>(kPaint);  // body coloured middle pillar
                return static_cast<int>(z > c.side0 && z < c.side1 ? kCabinGlass : kPaint);
            }
            if (j == 2) return static_cast<int>(kPaint);  // roof rail and pillars
            const bool glass = (z > c.rearGlass0 && z < c.rearGlass1) || (z > c.frontGlass0 && z < c.frontGlass1);
            return static_cast<int>(glass ? kCabinGlass : kPaint);
        },
        kLining);

    // shut lines of the bonnet (and of the boot lid on a saloon), following the panels
    auto deck = [&](float z, float x) {
        const float w = c.width(z), belt = c.belt(z);
        const float y6 = std::max(shoulder(z), std::max(crease(z), bottom(z) + 0.012f) + 0.012f);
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
                if (i > 0) m.Rod(prev, p, 0.003f, kShut, 4);
                prev = p;
            }
        }
        Float3 prev{};
        for (int i = 0; i <= 12; ++i) {
            const Float3 p = deck(zFar, edge(zFar) * (static_cast<float>(i) / 6.0f - 1.0f));
            if (i > 0) m.Rod(prev, p, 0.003f, kShut, 4);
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
        m.Box(side * 0.905f, 0.345f, 0.0f, 0.018f, 0.050f, 0.93f, 0.014f, kPaint);
        m.Box(side * 0.925f, 0.372f, 0.0f, 0.003f, 0.007f, 0.90f, 0.0f, kMetal);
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
            const float low = std::max(0.40f, bottom(z) + 0.03f), up = c.belt(z) - 0.02f;
            Float3 prev{};
            for (int i = 0; i <= 7; ++i) {
                const float y = low + (up - low) * static_cast<float>(i) / 7.0f;
                const float x = y <= shoulder(z) ? surface(z, y) : c.width(z) - 0.018f - 0.057f * Clamp01((y - shoulder(z)) / (up - shoulder(z) + 0.01f));
                const Float3 p{side * (x + 0.001f), y, z};
                if (i > 0) m.Rod(prev, p, 0.0026f, kShut, 4);
                prev = p;
            }
        }
        for (float z : {c.pillar + 0.16f, c.side0 + 0.38f})
            m.Box(side * (c.width(z) + 0.004f), c.belt(z) - 0.14f, z, 0.016f, 0.018f, 0.075f, 0.012f, kMetal);
        // wheel arch trim: a thin band lying flush on the body around each opening
        for (float end : {-1.0f, 1.0f}) {
            constexpr int kSteps = 18;
            Float3 in[kSteps + 1], out[kSteps + 1];
            for (int i = 0; i <= kSteps; ++i) {
                const float a = kPi * static_cast<float>(i) / kSteps, cs = std::cos(a), sn = std::sin(a);
                for (int k = 0; k < 2; ++k) {
                    const float r = k ? kArch + 0.030f : kArch - 0.004f;
                    const float z = end * kWheelZ - cs * r, y = std::max(0.30f, kWheelR + sn * r);
                    (k ? out : in)[i] = Float3{side * (surface(z, y) + 0.004f), y, z};
                }
            }
            const Float3 n{side, 0.0f, 0.0f};
            for (int i = 0; i < kSteps; ++i) m.Quad(in[i], n, out[i], n, out[i + 1], n, in[i + 1], n, kRubber);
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
    m.splitX = 0.0f;
    CarCabin(m, c);
    // everything so far is bodywork and cab: round its ends, then put the (round) wheels on
    Bow(m.v);
    for (float side : {-1.0f, 1.0f})
        for (float end : {-1.0f, 1.0f}) m.Wheel(side * kWheelX, kWheelR, end * kWheelZ, kWheelR, 0.115f, side, true);
}

// ---------------------------------------------------------------- truck (cab towards +z)

// A curved band over a wheel between the radii r0..r1 and from x0 to x1 (both mirrored by `side`),
// leaving out `gap` of a half turn at each end.
void Fender(Mesh& m, float side, float x0, float x1, float hubY, float hubZ, float r0, float r1, float gap) {
    constexpr int kSteps = 16;
    auto at = [&](int i, float x, float r) {
        const float a = kPi * (gap + (1.0f - 2.0f * gap) * static_cast<float>(i) / kSteps);
        return Float3{side * x, hubY + std::sin(a) * r, hubZ - std::cos(a) * r};
    };
    auto dir = [&](int i) {
        const float a = kPi * (gap + (1.0f - 2.0f * gap) * static_cast<float>(i) / kSteps);
        return Float3{0.0f, std::sin(a), -std::cos(a)};
    };
    const Float3 outX{side, 0.0f, 0.0f}, inX{-side, 0.0f, 0.0f};
    for (int i = 0; i < kSteps; ++i) {
        const Float3 n = dir(i), o = dir(i + 1), p = Times(n, -1.0f), q = Times(o, -1.0f);
        m.Quad(at(i, x0, r1), n, at(i, x1, r1), n, at(i + 1, x1, r1), o, at(i + 1, x0, r1), o, kRubber);  // top
        m.Quad(at(i, x0, r0), p, at(i, x1, r0), p, at(i + 1, x1, r0), q, at(i + 1, x0, r0), q, kRubber);  // underside
        m.Quad(at(i, x1, r0), outX, at(i, x1, r1), outX, at(i + 1, x1, r1), outX, at(i + 1, x1, r0), outX, kRubber);
        m.Quad(at(i, x0, r0), inX, at(i, x0, r1), inX, at(i + 1, x0, r1), inX, at(i + 1, x0, r0), inX, kRubber);
    }
    for (int i : {0, kSteps}) {
        const Float3 d = dir(i);
        const Float3 n = i == 0 ? Float3{0.0f, d.z, -d.y} : Float3{0.0f, -d.z, d.y};
        m.Quad(at(i, x0, r0), n, at(i, x1, r0), n, at(i, x1, r1), n, at(i, x0, r1), n, kRubber);
    }
}

void BuildTruck(Mesh& m) {
    // lower cab, cut out around the front wheels
    constexpr float kFrontZ = 2.42f, kHubY = 0.50f, kOpening = 0.575f;
    auto cabBottom = [&](float z) {
        const float dz = std::fabs(z - kFrontZ), low = 0.78f;
        return dz < kOpening ? std::max(low, kHubY + std::sqrt(kOpening * kOpening - dz * dz)) : low;
    };
    const Curve cabWidth{{{1.20f, 1.085f}, {1.27f, 1.145f}, {1.35f, 1.16f}, {2.99f, 1.16f}, {3.07f, 1.145f}, {3.14f, 1.075f}}};
    {
        std::vector<float> zs = Stations(1.20f, 3.14f, 0.12f, {1.27f, 1.35f, 2.99f, 3.07f});
        for (int i = 0; i <= 18; ++i) zs.push_back(kFrontZ - kOpening * std::cos(kPi * static_cast<float>(i) / 18.0f));
        Loft(
            m, zs,
            [&](float z) {
                const float w = cabWidth(z), b = cabBottom(z);
                Section s;
                s.pts = {{0.0f, 0.78f, true},   {0.84f, 0.78f, true},      {0.84f, b, true},          {w - 0.012f, b, true},
                         {w, b + 0.04f, false}, {w, 1.40f, false},         {w - 0.035f, 1.47f, false}, {w - 0.11f, 1.50f, false},
                         {0.0f, 1.50f, false}};
                return s;
            },
            [](size_t j, float z) {
                if (j == 7 && z > 1.30f && z < 3.0f) return static_cast<int>(kPlastic);  // the floor of the cab above
                return static_cast<int>(j < 3 ? kRubber : kPaint);
            });
    }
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
            if (j == 1) return static_cast<int>(z > 2.05f && z < 2.80f ? kCabinGlass : kPaint);
            if (j == 2) return static_cast<int>(kPaint);
            return static_cast<int>(z > 2.80f ? kCabinGlass : kPaint);
        },
        kLining);
    // inside: back wall, dashboard, a big wheel, two seats and the gear lever
    m.Box(Float3{-1.06f, 1.50f, 1.24f}, Float3{1.06f, 2.20f, 1.27f}, 0.0f, kPlastic);
    m.Box(Float3{-1.08f, 1.50f, 2.82f}, Float3{1.08f, 1.66f, 3.00f}, 0.05f, kPlastic);
    m.Box(-0.55f, 1.68f, 2.84f, 0.22f, 0.05f, 0.07f, 0.045f, kPlastic);
    m.Box(0.02f, 1.70f, 2.83f, 0.16f, 0.085f, 0.02f, 0.012f, kScreen);
    Ring(m, {-0.55f, 1.70f, 2.66f}, 0.24f, 0.024f, 0.75f, kPlastic, 22, 7);
    for (float a : {0.0f, kPi, -1.5708f})
        m.Rod({-0.55f, 1.70f, 2.66f},
              {-0.55f + std::cos(a) * 0.235f, 1.70f + std::sin(a) * 0.235f * std::cos(0.75f), 2.66f + std::sin(a) * 0.235f * std::sin(0.75f)},
              0.018f, kPlastic, 6);
    m.Rod({-0.55f, 1.70f, 2.66f}, {-0.55f, 1.52f, 2.86f}, 0.04f, kPlastic, 8);
    for (float x : {-0.55f, 0.55f}) {
        m.Box(Float3{x - 0.27f, 1.50f, 1.85f}, Float3{x + 0.27f, 1.62f, 2.35f}, 0.05f, kFabric);
        m.Box(Float3{x - 0.26f, 1.55f, 1.72f}, Float3{x + 0.26f, 2.00f, 1.88f}, 0.07f, kFabric);
        for (float s : {-1.0f, 1.0f}) m.Box(x + s * 0.24f, 1.77f, 1.87f, 0.05f, 0.20f, 0.05f, 0.028f, kPlastic);
        m.Box(Float3{x - 0.13f, 2.02f, 1.73f}, Float3{x + 0.13f, 2.16f, 1.84f}, 0.05f, kFabric);
    }
    m.Rod({0.05f, 1.50f, 2.50f}, {0.05f, 1.82f, 2.46f}, 0.016f, kChrome, 8);
    m.Box(0.05f, 1.84f, 2.46f, 0.035f, 0.035f, 0.035f, 0.028f, kPlastic);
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
        // wheels and fenders
        for (float z : {kFrontZ, -1.55f, -2.62f}) m.Wheel(side * 1.035f, kHubY, z, 0.50f, 0.165f, side);
        // front: a slim trim around the opening, standing only a little proud of the cab
        Fender(m, side, 1.10f, 1.185f, kHubY, kFrontZ, kOpening - 0.012f, kOpening + 0.040f, 0.16f);
        // rear: smooth mudguards tucked under the cargo body
        for (float z : {-1.55f, -2.62f}) Fender(m, side, 0.88f, 1.215f, kHubY, z, 0.525f, 0.552f, 0.19f);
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

void SplitVehicleGlass(std::vector<render::MeshVertex>& vertices, std::vector<uint32_t>& indices,
                       std::vector<render::MeshVertex>& glassVertices, std::vector<uint32_t>& glassIndices) {
    glassVertices.clear();
    glassIndices.clear();
    std::vector<uint32_t> opaque;
    std::vector<int> moved(vertices.size(), -1), kept(vertices.size(), -1);
    std::vector<render::MeshVertex> rest;
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        const bool glass = static_cast<int>(vertices[indices[i]].mat) == kVehicleGlass;
        for (size_t k = 0; k < 3; ++k) {
            const uint32_t from = indices[i + k];
            std::vector<int>& map = glass ? moved : kept;
            std::vector<render::MeshVertex>& out = glass ? glassVertices : rest;
            if (map[from] < 0) {
                map[from] = static_cast<int>(out.size());
                out.push_back(vertices[from]);
            }
            (glass ? glassIndices : opaque).push_back(static_cast<uint32_t>(map[from]));
        }
    }
    vertices.swap(rest);
    indices.swap(opaque);
}

}  // namespace game
