#include "game/LevelGeometry.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

namespace game {

namespace {

constexpr int kAtlasW = 2048, kAtlasMaxH = 2048;
constexpr float kPlayX = 41.6f, kPlayZ = 31.6f;  // only the yard itself gets baked light
constexpr float kSameShade = 0.032f;             // colours this close share a mesh (fewer draw calls)
constexpr float kSun[3] = {-0.4397f, 0.8305f, -0.3420f};  // must match the shader

struct Face {
    int box = 0, axis = 0, sign = 1;
    float lo[3], hi[3];  // the face rectangle (lo[axis] == hi[axis])
    int w = 1, h = 1, x = 0, y = 0;
    bool lit = false, onGround = false;
};

struct Occluder {
    float lo[3], hi[3];
};

float Comp(const Aabb& a, int axis, bool high) {
    const float v[6] = {a.x0, a.y0, a.z0, a.x1, a.y1, a.z1};
    return v[axis + (high ? 3 : 0)];
}

bool IsGround(const MapBox& m) { return m.b.y1 <= 0.001f && m.b.x1 - m.b.x0 > 100.0f; }
bool IsMark(const MapBox& m) { return m.b.y1 <= 0.055f && m.b.y0 >= -0.001f; }  // paint, aprons: lie flat on the ground

// Small stuff (rubble, weeds, wire) would only add noise to the bake if it cast shadows.
bool CastsNoShadow(const MapBox& m) {
    if (m.glow || (m.invisible && !m.shades)) return true;
    float d[3] = {m.b.x1 - m.b.x0, m.b.y1 - m.b.y0, m.b.z1 - m.b.z0};
    std::sort(d, d + 3);
    return d[2] < 0.25f || d[1] < 0.05f;
}
bool IsPebble(const MapBox& m) {  // low litter: takes the light of the ground it lies on
    return m.b.y1 < 0.45f && m.b.x1 - m.b.x0 < 0.25f && m.b.z1 - m.b.z0 < 0.25f && m.b.y1 - m.b.y0 < 0.3f;
}

// entry distance of a ray into a box, or -1
inline float Slab(const Occluder& o, const float* p, const float* inv, float maxT) {
    float t0 = 0.0f, t1 = maxT;
    for (int k = 0; k < 3; ++k) {
        float a = (o.lo[k] - p[k]) * inv[k], b = (o.hi[k] - p[k]) * inv[k];
        if (a > b) std::swap(a, b);
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
        if (t0 > t1) return -1.0f;
    }
    return t0;
}

bool Overlaps(const Occluder& o, const float* lo, const float* hi) {
    return o.lo[0] <= hi[0] && o.hi[0] >= lo[0] && o.lo[1] <= hi[1] && o.hi[1] >= lo[1] && o.lo[2] <= hi[2] && o.hi[2] >= lo[2];
}

uint32_t Hash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

struct Baker {
    const Map& map;
    std::vector<Occluder> boxes;
    std::vector<uint8_t>& out;
    int width;

    // Lighting of every texel of one face.
    void Bake(const Face& f) const {
        const int a1 = (f.axis + 1) % 3, a2 = (f.axis + 2) % 3;
        const float n[3] = {f.axis == 0 ? static_cast<float>(f.sign) : 0.0f, f.axis == 1 ? static_cast<float>(f.sign) : 0.0f,
                            f.axis == 2 ? static_cast<float>(f.sign) : 0.0f};
        const float ndl = n[0] * kSun[0] + n[1] * kSun[1] + n[2] * kSun[2];
        std::vector<float> sun(static_cast<size_t>(f.w * f.h)), ao(sun.size()), lamp(sun.size());
        std::vector<uint8_t> valid(sun.size(), 1);
        std::vector<int> nearC, sunC, lampC;
        constexpr int kTile = 16;
        for (int ty = 0; ty < f.h; ty += kTile)
            for (int tx = 0; tx < f.w; tx += kTile) {
                const int ex = std::min(f.w, tx + kTile), ey = std::min(f.h, ty + kTile);
                auto texel = [&](int i, int j, float* p) {
                    const float u = f.w > 1 ? static_cast<float>(i) / static_cast<float>(f.w - 1) : 0.5f;
                    const float v = f.h > 1 ? static_cast<float>(j) / static_cast<float>(f.h - 1) : 0.5f;
                    p[f.axis] = f.lo[f.axis] + n[f.axis] * 0.02f;
                    p[a1] = f.lo[a1] + (f.hi[a1] - f.lo[a1]) * (0.002f + 0.996f * u);
                    p[a2] = f.lo[a2] + (f.hi[a2] - f.lo[a2]) * (0.002f + 0.996f * v);
                };
                // boxes that can matter for this tile
                float lo[3], hi[3], c0[3], c1[3];
                texel(tx, ty, c0);
                texel(ex - 1, ey - 1, c1);
                for (int k = 0; k < 3; ++k) {
                    lo[k] = std::min(c0[k], c1[k]);
                    hi[k] = std::max(c0[k], c1[k]);
                }
                const float reach = std::max(0.0f, 7.5f - lo[1]) / kSun[1];
                float slo[3], shi[3], alo[3], ahi[3], llo[3], lhi[3];
                for (int k = 0; k < 3; ++k) {
                    slo[k] = std::min(lo[k], lo[k] + kSun[k] * reach) - 0.3f;
                    shi[k] = std::max(hi[k], hi[k] + kSun[k] * reach) + 0.3f;
                    alo[k] = lo[k] - 1.3f;
                    ahi[k] = hi[k] + 1.3f;
                }
                nearC.clear();
                sunC.clear();
                for (size_t b = 0; b < boxes.size(); ++b) {
                    if (Overlaps(boxes[b], alo, ahi)) nearC.push_back(static_cast<int>(b));
                    if (ndl > 0.0f && Overlaps(boxes[b], slo, shi)) sunC.push_back(static_cast<int>(b));
                }
                std::vector<const Lamp*> lamps;
                for (const Lamp& l : map.lamps) {
                    const float lp[3] = {l.pos.x, l.pos.y, l.pos.z};
                    float d2 = 0;
                    for (int k = 0; k < 3; ++k) {
                        const float d = std::max({lo[k] - lp[k], 0.0f, lp[k] - hi[k]});
                        d2 += d * d;
                    }
                    if (d2 < l.radius * l.radius) lamps.push_back(&l);
                }
                lampC.clear();
                if (!lamps.empty()) {
                    for (int k = 0; k < 3; ++k) {
                        llo[k] = lo[k];
                        lhi[k] = hi[k];
                        for (const Lamp* l : lamps) {
                            const float lp[3] = {l->pos.x, l->pos.y, l->pos.z};
                            llo[k] = std::min(llo[k], lp[k]);
                            lhi[k] = std::max(lhi[k], lp[k]);
                        }
                    }
                    for (size_t b = 0; b < boxes.size(); ++b)
                        if (Overlaps(boxes[b], llo, lhi)) lampC.push_back(static_cast<int>(b));
                }

                for (int j = ty; j < ey; ++j)
                    for (int i = tx; i < ex; ++i) {
                        const size_t t = static_cast<size_t>(j * f.w + i);
                        float p[3];
                        texel(i, j, p);
                        for (int b : nearC) {
                            const Occluder& o = boxes[static_cast<size_t>(b)];
                            if (p[0] > o.lo[0] && p[0] < o.hi[0] && p[1] > o.lo[1] && p[1] < o.hi[1] && p[2] > o.lo[2] && p[2] < o.hi[2]) {
                                valid[t] = 0;  // buried inside another box
                                break;
                            }
                        }
                        const uint32_t h = Hash(static_cast<uint32_t>(f.x + i) * 7919u + static_cast<uint32_t>(f.y + j) * 104729u);

                        // sun: a few rays spread over the sun disc; two agreeing probes skip the rest
                        float s = 0.0f;
                        if (ndl > 0.0f) {
                            static const float jit[5][2] = {{1.0f, 0.3f}, {-1.0f, -0.3f}, {-0.3f, 1.0f}, {0.3f, -1.0f}, {0.0f, 0.0f}};
                            int lit = 0, cast = 0;
                            for (int r = 0; r < 5; ++r) {
                                float d[3] = {kSun[0] + jit[r][0] * 0.020f, kSun[1], kSun[2] + jit[r][1] * 0.020f};
                                float inv[3] = {1.0f / d[0], 1.0f / d[1], 1.0f / d[2]};
                                bool hit = false;
                                for (int b : sunC)
                                    if (Slab(boxes[static_cast<size_t>(b)], p, inv, 30.0f) >= 0.0f) {
                                        hit = true;
                                        break;
                                    }
                                lit += hit ? 0 : 1;
                                ++cast;
                                if (r == 1 && (lit == 0 || lit == 2)) break;
                            }
                            s = static_cast<float>(lit) / static_cast<float>(cast);
                        }
                        sun[t] = s;

                        // ambient occlusion: short rays over the hemisphere, the ground counts too
                        float occ = 0.0f;
                        if (!nearC.empty() || (f.axis != 1 && p[1] < 1.1f)) {
                            constexpr int kRays = 14;
                            constexpr float kMax = 1.2f;
                            const float spin = static_cast<float>(h & 1023u) / 1023.0f * 6.2832f;
                            for (int r = 0; r < kRays; ++r) {
                                const float u1 = (static_cast<float>(r) + 0.5f) / kRays;
                                const float phi = spin + static_cast<float>(r) * 2.39996f;
                                const float rad = std::sqrt(u1), up = std::sqrt(1.0f - u1);
                                float d[3];
                                d[f.axis] = up * static_cast<float>(f.sign);
                                d[a1] = rad * std::cos(phi);
                                d[a2] = rad * std::sin(phi);
                                float inv[3];
                                for (int k = 0; k < 3; ++k) inv[k] = 1.0f / (std::fabs(d[k]) < 1e-5f ? 1e-5f : d[k]);
                                float best = kMax;
                                if (d[1] < -1e-4f) best = std::min(best, std::max(0.0f, -p[1] / d[1]));
                                for (int b : nearC) {
                                    const float th = Slab(boxes[static_cast<size_t>(b)], p, inv, best);
                                    if (th >= 0.0f) best = th;
                                }
                                occ += 1.0f - best / kMax;
                            }
                            occ /= kRays;
                        }
                        ao[t] = std::clamp(1.0f - 1.15f * occ, 0.12f, 1.0f);

                        float light = 0.0f;
                        for (const Lamp* l : lamps) {
                            float d[3] = {l->pos.x - p[0], l->pos.y - p[1], l->pos.z - p[2]};
                            const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                            if (len >= l->radius || len < 0.01f) continue;
                            const float facing = (d[0] * n[0] + d[1] * n[1] + d[2] * n[2]) / len;
                            if (facing <= 0.0f) continue;
                            float inv[3];
                            for (int k = 0; k < 3; ++k) {
                                d[k] /= len;
                                inv[k] = 1.0f / (std::fabs(d[k]) < 1e-5f ? 1e-5f : d[k]);
                            }
                            bool hit = false;
                            for (int b : lampC)
                                if (Slab(boxes[static_cast<size_t>(b)], p, inv, len - 0.12f) >= 0.0f) {
                                    hit = true;
                                    break;
                                }
                            if (hit) continue;
                            const float k = 1.0f - len / l->radius;
                            light += l->power * (0.35f + 0.65f * facing) * k * k;
                        }
                        lamp[t] = std::min(1.0f, light);
                    }
            }

        // buried texels take their neighbours' light, then a small blur hides the sampling noise
        for (int pass = 0; pass < 3; ++pass) {
            std::vector<uint8_t> next = valid;
            for (int j = 0; j < f.h; ++j)
                for (int i = 0; i < f.w; ++i) {
                    const size_t t = static_cast<size_t>(j * f.w + i);
                    if (valid[t]) continue;
                    float s = 0, a = 0, l = 0;
                    int cnt = 0;
                    const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
                    for (int k = 0; k < 4; ++k) {
                        const int x = i + dx[k], y = j + dy[k];
                        if (x < 0 || y < 0 || x >= f.w || y >= f.h || !valid[static_cast<size_t>(y * f.w + x)]) continue;
                        s += sun[static_cast<size_t>(y * f.w + x)];
                        a += ao[static_cast<size_t>(y * f.w + x)];
                        l += lamp[static_cast<size_t>(y * f.w + x)];
                        ++cnt;
                    }
                    if (!cnt) continue;
                    sun[t] = s / static_cast<float>(cnt);
                    ao[t] = a / static_cast<float>(cnt);
                    lamp[t] = l / static_cast<float>(cnt);
                    next[t] = 1;
                }
            valid.swap(next);
        }
        auto blurred = [&](const std::vector<float>& v, int i, int j) {
            float sum = 0, wsum = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int x = std::clamp(i + dx, 0, f.w - 1), y = std::clamp(j + dy, 0, f.h - 1);
                    const float w = (dx == 0 ? 2.0f : 1.0f) * (dy == 0 ? 2.0f : 1.0f);
                    sum += v[static_cast<size_t>(y * f.w + x)] * w;
                    wsum += w;
                }
            return sum / wsum;
        };
        for (int j = 0; j < f.h; ++j)
            for (int i = 0; i < f.w; ++i) {
                uint8_t* px = &out[(static_cast<size_t>(f.y + j) * static_cast<size_t>(width) + static_cast<size_t>(f.x + i)) * 4];
                px[0] = static_cast<uint8_t>(blurred(sun, i, j) * 255.0f + 0.5f);
                px[1] = static_cast<uint8_t>(blurred(ao, i, j) * 255.0f + 0.5f);
                px[2] = static_cast<uint8_t>(blurred(lamp, i, j) * 255.0f + 0.5f);
                px[3] = 255;
            }
    }
};

// A face is never seen when one box covers all of it from outside.
bool Hidden(const Map& m, const Face& f) {
    const int a1 = (f.axis + 1) % 3, a2 = (f.axis + 2) % 3;
    const float probe = f.lo[f.axis] + static_cast<float>(f.sign) * 0.001f;
    for (size_t i = 0; i < m.boxes.size(); ++i) {
        if (static_cast<int>(i) == f.box || m.boxes[i].invisible || m.boxes[i].shape != Shape::Box) continue;
        const Aabb& o = m.boxes[i].b;
        if (probe > Comp(o, f.axis, false) && probe < Comp(o, f.axis, true) && Comp(o, a1, false) <= f.lo[a1] + 1e-4f &&
            Comp(o, a1, true) >= f.hi[a1] - 1e-4f && Comp(o, a2, false) <= f.lo[a2] + 1e-4f && Comp(o, a2, true) >= f.hi[a2] - 1e-4f)
            return true;
    }
    return false;
}

// ---- round things. They are baked like the box around them; every piece of their surface then borrows
// the light of the box face it looks towards.
struct Corner {
    float p[3], n[3];
};

struct ShapeWriter {
    const Face* faces[6] = {};  // +x, -x, +y, -y, +z, -z (missing where the box face is never seen)
    const Face* yard = nullptr;
    LevelBatch& batch;

    void Quad(const Corner (&c)[4], int face = -1) {
        float avg[3] = {0, 0, 0};
        for (const Corner& k : c)
            for (int i = 0; i < 3; ++i) avg[i] += k.n[i];
        const Face* f = face >= 0 ? faces[face] : nullptr;
        if (!f) {  // the face the piece looks at most, among those that exist
            float best = 0.0f;
            for (int side = 0; side < 6; ++side) {
                const float d = avg[side / 2] * (side % 2 == 0 ? 1.0f : -1.0f);
                if (faces[side] && d > best) {
                    best = d;
                    f = faces[side];
                }
            }
        }
        const uint32_t base = static_cast<uint32_t>(batch.vertices.size());
        for (const Corner& k : c) {
            render::MeshVertex mv{};
            for (int i = 0; i < 3; ++i) {
                mv.p[i] = k.p[i];
                mv.n[i] = k.n[i];
            }
            int tu = 0, tv = 0;
            if (f && f->lit) {
                const int a1 = (f->axis + 1) % 3, a2 = (f->axis + 2) % 3;
                const float u = std::clamp((k.p[a1] - f->lo[a1]) / std::max(1e-4f, f->hi[a1] - f->lo[a1]), 0.0f, 1.0f);
                const float v = std::clamp((k.p[a2] - f->lo[a2]) / std::max(1e-4f, f->hi[a2] - f->lo[a2]), 0.0f, 1.0f);
                tu = f->x + static_cast<int>(u * static_cast<float>(f->w - 1) + 0.5f);
                tv = f->y + static_cast<int>(v * static_cast<float>(f->h - 1) + 0.5f);
            } else if (f && f->onGround && yard && yard->lit) {
                const float s = std::clamp((k.p[2] - yard->lo[2]) / (yard->hi[2] - yard->lo[2]), 0.0f, 1.0f);
                const float t = std::clamp((k.p[0] - yard->lo[0]) / (yard->hi[0] - yard->lo[0]), 0.0f, 1.0f);
                tu = yard->x + static_cast<int>(s * static_cast<float>(yard->w - 1) + 0.5f);
                tv = yard->y + static_cast<int>(t * static_cast<float>(yard->h - 1) + 0.5f);
            }
            mv.mat = static_cast<float>(tu + 2048 * tv);
            batch.vertices.push_back(mv);
        }
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) batch.indices.push_back(base + i);
    }

    void Round(const MapBox& m) {
        const float lo[3] = {m.b.x0, m.b.y0, m.b.z0}, hi[3] = {m.b.x1, m.b.y1, m.b.z1};
        const int A = m.axis, B = (A + 1) % 3, C = (A + 2) % 3;
        const float cb = 0.5f * (lo[B] + hi[B]), cc = 0.5f * (lo[C] + hi[C]);
        const float rb = 0.5f * (hi[B] - lo[B]), rc = 0.5f * (hi[C] - lo[C]), r = std::max(rb, rc);
        const float len = hi[A] - lo[A];
        const float bevel = std::min({m.bevel, 0.45f * std::min(rb, rc), 0.45f * len});
        const int seg = std::clamp(static_cast<int>(4.5f + r * 28.0f), 6, 24);
        const bool grounded = A == 1 && lo[1] <= 0.001f;
        auto at = [&](float scale, float a, float angle, float nr, float na) {
            const float k = scale * (1.0f + (m.taper - 1.0f) * (a - lo[A]) / std::max(1e-4f, len));
            const float cs = std::cos(angle), sn = std::sin(angle);
            Corner c{};
            c.p[A] = a;
            c.p[B] = cb + rb * k * cs;
            c.p[C] = cc + rc * k * sn;
            const float slope = na + (nr > 0.5f ? (1.0f - m.taper) * r / std::max(1e-4f, len) : 0.0f);
            const float l = std::sqrt(nr * nr + slope * slope);
            c.n[A] = slope / l;
            c.n[B] = nr * cs / l;
            c.n[C] = nr * sn / l;
            return c;
        };
        struct Ring {
            float scale, a, nr, na;
        };
        const float rim = 1.0f - bevel / std::max(1e-4f, std::min(rb, rc));
        std::vector<Ring> rings;
        if (!grounded && bevel > 0.0f) rings.push_back({rim, lo[A], 0.5f, -0.87f});
        rings.push_back({1.0f, lo[A] + (grounded ? 0.0f : bevel), 1.0f, 0.0f});
        rings.push_back({1.0f, hi[A] - bevel, 1.0f, 0.0f});
        if (bevel > 0.0f) rings.push_back({rim, hi[A], 0.5f, 0.87f});
        for (int i = 0; i < seg; ++i) {
            const float t0 = 6.2831853f * static_cast<float>(i) / static_cast<float>(seg);
            const float t1 = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(seg);
            for (size_t k = 0; k + 1 < rings.size(); ++k) {
                const Ring &p = rings[k], &q = rings[k + 1];
                const Corner c[4] = {at(p.scale, p.a, t0, p.nr, p.na), at(p.scale, p.a, t1, p.nr, p.na), at(q.scale, q.a, t1, q.nr, q.na),
                                     at(q.scale, q.a, t0, q.nr, q.na)};
                Quad(c);
            }
            for (int end = 0; end < 2; ++end) {  // the caps, or the rings and inner wall of a tube
                if (m.hole < 0.0f || (end == 0 && grounded)) continue;
                const float a = end ? hi[A] : lo[A], na = end ? 1.0f : -1.0f;
                const float inner = m.hole;
                const Corner c[4] = {at(inner, a, t0, 0.0f, na), at(rim, a, t0, 0.0f, na), at(rim, a, t1, 0.0f, na),
                                     at(inner, a, t1, 0.0f, na)};
                Quad(c, A * 2 + (end ? 0 : 1));
            }
            if (m.hole > 0.0f) {
                Corner c[4] = {at(m.hole, lo[A], t0, 1.0f, 0.0f), at(m.hole, lo[A], t1, 1.0f, 0.0f), at(m.hole, hi[A], t1, 1.0f, 0.0f),
                               at(m.hole, hi[A], t0, 1.0f, 0.0f)};
                for (Corner& k : c) {  // looks towards the axis, and gets little light in there
                    k.n[B] = -k.n[B];
                    k.n[C] = -k.n[C];
                }
                Quad(c);
            }
        }
    }

    void Soft(const MapBox& m) {
        const float lo[3] = {m.b.x0, m.b.y0, m.b.z0}, hi[3] = {m.b.x1, m.b.y1, m.b.z1};
        const float r = std::min({m.bevel, 0.48f * (hi[0] - lo[0]), 0.48f * (hi[1] - lo[1]), 0.48f * (hi[2] - lo[2])});
        for (int side = 0; side < 6; ++side) {
            const int A = side / 2, B = (A + 1) % 3, C = (A + 2) % 3;
            const bool up = side % 2 == 0;
            if (A == 1 && !up && (lo[1] <= 0.001f || m.hole > 0.0f)) continue;
            auto at = [&](float pb, float pc) {
                float p[3], q[3], d[3], l = 0.0f;
                p[A] = up ? hi[A] : lo[A];
                p[B] = pb;
                p[C] = pc;
                for (int k = 0; k < 3; ++k) {
                    q[k] = std::clamp(p[k], lo[k] + r, hi[k] - r);
                    d[k] = p[k] - q[k];
                    l += d[k] * d[k];
                }
                l = std::sqrt(l);
                Corner c{};
                for (int k = 0; k < 3; ++k) {
                    c.n[k] = d[k] / l;
                    c.p[k] = q[k] + c.n[k] * r;
                }
                return c;
            };
            const float u[4] = {lo[B], lo[B] + r, hi[B] - r, hi[B]}, v[4] = {lo[C], lo[C] + r, hi[C] - r, hi[C]};
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) {
                    const Corner c[4] = {at(u[i], v[j]), at(u[i + 1], v[j]), at(u[i + 1], v[j + 1]), at(u[i], v[j + 1])};
                    Quad(c, side);
                }
        }
    }

    void Barrier(const MapBox& m) {
        const float lo[3] = {m.b.x0, m.b.y0, m.b.z0}, hi[3] = {m.b.x1, m.b.y1, m.b.z1};
        const int L = hi[0] - lo[0] >= hi[2] - lo[2] ? 0 : 2, W = 2 - L;
        const float mid = 0.5f * (lo[W] + hi[W]), half = 0.5f * (hi[W] - lo[W]), h = hi[1] - lo[1];
        // share of the half width, share of the height: kerb, slope, stem, rounded crown
        const float prof[6][2] = {{1.0f, 0.0f}, {1.0f, 0.07f}, {0.60f, 0.30f}, {0.43f, 0.93f}, {0.33f, 1.0f}, {0.0f, 1.0f}};
        auto at = [&](int i, float side, float along, float nw, float ny) {
            Corner c{};
            c.p[L] = along;
            c.p[W] = mid + side * prof[i][0] * half;
            c.p[1] = lo[1] + prof[i][1] * h;
            c.n[W] = side * nw;
            c.n[1] = ny;
            return c;
        };
        for (float side : {-1.0f, 1.0f})
            for (int i = 0; i < 5; ++i) {
                const float dw = (prof[i + 1][0] - prof[i][0]) * half, dy = (prof[i + 1][1] - prof[i][1]) * h;
                const float l = std::max(1e-4f, std::sqrt(dw * dw + dy * dy));
                const float nw = dy / l, ny = -dw / l;
                const Corner c[4] = {at(i, side, lo[L], nw, ny), at(i, side, hi[L], nw, ny), at(i + 1, side, hi[L], nw, ny),
                                     at(i + 1, side, lo[L], nw, ny)};
                Quad(c);
                for (int end = 0; end < 2; ++end) {  // the two ends, sliced level with the profile points
                    Corner e[4] = {at(i, side, end ? hi[L] : lo[L], 0, 0), at(i + 1, side, end ? hi[L] : lo[L], 0, 0),
                                   at(i + 1, 0.0f, end ? hi[L] : lo[L], 0, 0), at(i, 0.0f, end ? hi[L] : lo[L], 0, 0)};
                    for (Corner& k : e) k.n[L] = end ? 1.0f : -1.0f;
                    Quad(e, L * 2 + (end ? 0 : 1));
                }
            }
    }
};

bool Pack(std::vector<Face>& faces, std::vector<size_t>& order, float density, int& height) {
    for (size_t i : order) {
        Face& f = faces[i];
        const int a1 = (f.axis + 1) % 3, a2 = (f.axis + 2) % 3;
        f.w = std::clamp(static_cast<int>(std::ceil((f.hi[a1] - f.lo[a1]) * density)) + 1, 2, kAtlasW - 2);
        f.h = std::clamp(static_cast<int>(std::ceil((f.hi[a2] - f.lo[a2]) * density)) + 1, 2, kAtlasW - 2);
    }
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return faces[a].h > faces[b].h; });
    int x = 2, y = 0, row = 0;  // texel (0,0) stays fully lit for everything that is not baked
    for (size_t i : order) {
        Face& f = faces[i];
        if (x + f.w > kAtlasW) {
            y += row;
            x = 0;
            row = 0;
        }
        row = std::max(row, f.h);
        if (y + row > kAtlasMaxH) return false;
        f.x = x;
        f.y = y;
        x += f.w;
    }
    height = std::max(4, (y + row + 3) / 4 * 4);
    return true;
}

}  // namespace

std::vector<Aabb> SunBlockers(const Map& m) {
    std::vector<Aabb> out;
    for (const MapBox& mb : m.boxes) {
        if (IsGround(mb) || IsMark(mb) || CastsNoShadow(mb)) continue;
        if (std::fabs(mb.b.x0) > kPlayX + 8.0f || std::fabs(mb.b.z0) > kPlayZ + 8.0f) continue;  // the town outside
        out.push_back(mb.b);
    }
    return out;
}

float SunVisibility(const std::vector<Aabb>& blockers, const Float3& p) {
    const float from[3] = {p.x, p.y, p.z};
    const float inv[3] = {1.0f / kSun[0], 1.0f / kSun[1], 1.0f / kSun[2]};
    for (const Aabb& a : blockers) {
        const Occluder o{{a.x0, a.y0, a.z0}, {a.x1, a.y1, a.z1}};
        if (Slab(o, from, inv, 40.0f) >= 0.0f) return 0.0f;
    }
    return 1.0f;
}

LevelGeometry BuildLevelGeometry(const Map& m, float density) {
    LevelGeometry g;

    // ---- which faces exist, and which of them are baked
    std::vector<Face> faces;
    int ground = -1;
    for (size_t bi = 0; bi < m.boxes.size(); ++bi) {
        const MapBox& mb = m.boxes[bi];
        if (mb.invisible) continue;
        const bool isGround = IsGround(mb), mark = !isGround && IsMark(mb);
        for (int side = 0; side < 6; ++side) {
            Face f;
            f.box = static_cast<int>(bi);
            f.axis = side / 2;
            f.sign = side % 2 == 0 ? 1 : -1;
            if ((isGround || mark) && !(f.axis == 1 && f.sign > 0)) continue;
            if (f.axis == 1 && f.sign < 0 && mb.b.y0 <= 0.001f) continue;  // bottoms resting on the ground
            for (int k = 0; k < 3; ++k) {
                f.lo[k] = Comp(mb.b, k, false);
                f.hi[k] = Comp(mb.b, k, true);
            }
            f.lo[f.axis] = f.hi[f.axis] = f.sign > 0 ? f.hi[f.axis] : f.lo[f.axis];
            if (isGround) {  // the yard is baked; the land around it is plain
                ground = static_cast<int>(faces.size());
                const float X = kPlayX, Z = kPlayZ;
                const float rect[5][4] = {{-X, -Z, X, Z}, {f.lo[0], f.lo[2], f.hi[0], -Z}, {f.lo[0], Z, f.hi[0], f.hi[2]},
                                          {f.lo[0], -Z, -X, Z}, {X, -Z, f.hi[0], Z}};
                for (int r = 0; r < 5; ++r) {
                    Face q = f;
                    q.lo[0] = rect[r][0];
                    q.lo[2] = rect[r][1];
                    q.hi[0] = rect[r][2];
                    q.hi[2] = rect[r][3];
                    q.lit = r == 0;
                    faces.push_back(q);
                }
                continue;
            }
            if (Hidden(m, f)) continue;
            const float cx = 0.5f * (f.lo[0] + f.hi[0]), cz = 0.5f * (f.lo[2] + f.hi[2]);
            const bool inside = std::fabs(cx) <= kPlayX && std::fabs(cz) <= kPlayZ;
            const bool low = mark || IsPebble(mb);
            f.onGround = low && inside;
            f.lit = !low && inside;
            faces.push_back(f);
        }
    }

    // ---- atlas layout
    std::vector<size_t> order;
    for (size_t i = 0; i < faces.size(); ++i)
        if (faces[i].lit) order.push_back(i);
    int height = 4;
    for (int attempt = 0; attempt < 12 && !Pack(faces, order, density, height); ++attempt) density *= 0.85f;
    g.width = kAtlasW;
    g.height = height;
    g.lightmap.assign(static_cast<size_t>(g.width) * static_cast<size_t>(g.height) * 4, 0);
    for (int i = 0; i < 2; ++i) {  // the "not baked" texel: full sun, no occlusion, no lamps
        uint8_t* px = &g.lightmap[static_cast<size_t>(i) * 4];
        px[0] = px[1] = 255;
        px[3] = 255;
    }

    // ---- bake, on all cores
    Baker baker{m, {}, g.lightmap, g.width};
    for (const MapBox& mb : m.boxes) {
        if (IsGround(mb) || IsMark(mb) || CastsNoShadow(mb)) continue;
        baker.boxes.push_back({{mb.b.x0, mb.b.y0, mb.b.z0}, {mb.b.x1, mb.b.y1, mb.b.z1}});
    }
    std::atomic<size_t> next{0};
    auto work = [&]() {
        for (size_t k = next.fetch_add(1); k < order.size(); k = next.fetch_add(1)) baker.Bake(faces[order[k]]);
    };
    const unsigned cores = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    std::vector<std::thread> pool;
    for (unsigned i = 1; i < cores; ++i) pool.emplace_back(work);
    work();
    for (std::thread& t : pool) t.join();

    // ---- merge into one mesh per colour and surface
    const Face* yard = ground >= 0 ? &faces[static_cast<size_t>(ground)] : nullptr;
    auto batchFor = [&](const MapBox& mb) {
        for (LevelBatch& b : g.batches)
            if (b.surface == mb.surface && b.vertices.size() < 60000 && std::fabs(b.color.x - mb.color.x) < kSameShade &&
                std::fabs(b.color.y - mb.color.y) < kSameShade && std::fabs(b.color.z - mb.color.z) < kSameShade)
                return &b;
        g.batches.push_back({mb.color, mb.surface, {}, {}});
        return &g.batches.back();
    };
    for (size_t i = 0; i < faces.size();) {  // the shaped boxes: their faces only lend their light
        const size_t first = i;
        const int box = faces[i].box;
        while (i < faces.size() && faces[i].box == box) ++i;
        const MapBox& mb = m.boxes[static_cast<size_t>(box)];
        if (mb.shape == Shape::Box) continue;
        ShapeWriter w{{}, yard, *batchFor(mb)};
        for (size_t k = first; k < i; ++k) w.faces[faces[k].axis * 2 + (faces[k].sign > 0 ? 0 : 1)] = &faces[k];
        if (mb.shape == Shape::Round)
            w.Round(mb);
        else if (mb.shape == Shape::Soft)
            w.Soft(mb);
        else
            w.Barrier(mb);
    }
    for (const Face& f : faces) {
        const MapBox& mb = m.boxes[static_cast<size_t>(f.box)];
        if (mb.shape != Shape::Box) continue;
        LevelBatch* batch = batchFor(mb);
        const int a1 = (f.axis + 1) % 3, a2 = (f.axis + 2) % 3;
        const uint32_t base = static_cast<uint32_t>(batch->vertices.size());
        for (int c = 0; c < 4; ++c) {
            const bool u = c == 1 || c == 2, v = c >= 2;
            render::MeshVertex mv{};
            mv.p[f.axis] = f.lo[f.axis];
            mv.p[a1] = u ? f.hi[a1] : f.lo[a1];
            mv.p[a2] = v ? f.hi[a2] : f.lo[a2];
            mv.n[f.axis] = static_cast<float>(f.sign);
            int tu = 0, tv = 0;
            if (f.lit) {
                tu = f.x + (u ? f.w - 1 : 0);
                tv = f.y + (v ? f.h - 1 : 0);
            } else if (f.onGround && yard && yard->lit) {  // paint shares the light of the ground under it
                const int ya1 = 2, ya2 = 0;  // axis 1: a1 = z, a2 = x
                const float s = std::clamp((mv.p[ya1] - yard->lo[ya1]) / (yard->hi[ya1] - yard->lo[ya1]), 0.0f, 1.0f);
                const float t = std::clamp((mv.p[ya2] - yard->lo[ya2]) / (yard->hi[ya2] - yard->lo[ya2]), 0.0f, 1.0f);
                tu = yard->x + static_cast<int>(s * static_cast<float>(yard->w - 1) + 0.5f);
                tv = yard->y + static_cast<int>(t * static_cast<float>(yard->h - 1) + 0.5f);
            }
            mv.mat = static_cast<float>(tu + 2048 * tv);
            batch->vertices.push_back(mv);
        }
        const uint32_t q[6] = {0, 1, 2, 0, 2, 3};
        for (uint32_t i : q) batch->indices.push_back(base + i);
    }
    return g;
}

}  // namespace game
