// Grenades, explosions, soft sprite particles (smoke / fire), supplies on the map and ejected brass.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string_view>

#include "game/Game.h"

namespace game {

using render::Blend;
using render::Mat4;

namespace {

float SmoothStep(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

bool InsideSolid(const std::vector<Aabb>& solids, Float3 p, float pad) {
    for (const Aabb& b : solids)
        if (p.x > b.x0 - pad && p.x < b.x1 + pad && p.y > b.y0 - pad && p.y < b.y1 + pad && p.z > b.z0 - pad && p.z < b.z1 + pad) return true;
    return false;
}

// Highest surface below a point (floor, crate tops, platforms).
float FloorBelow(const std::vector<Aabb>& solids, Float3 p) {
    float g = 0.0f;
    for (const Aabb& b : solids) {
        if (b.y1 > p.y + 0.15f) continue;
        if (p.x < b.x0 || p.x > b.x1 || p.z < b.z0 || p.z > b.z1) continue;
        g = std::max(g, b.y1);
    }
    return g;
}

}  // namespace

// ------------------------------------------------------------------ sprites

void Game::AddPuff(Float3 p, Float3 v, float life, float s0, float s1, float alpha, Float3 col, int kind, bool add, float drag, float buoy,
                   float grav) {
    if (puffs_.size() >= 260) puffs_.erase(puffs_.begin());
    Puff f;
    f.p = p;
    f.v = v;
    f.life = f.maxLife = life;
    f.s0 = s0;
    f.s1 = s1;
    f.alpha = alpha;
    f.seed = Rand() * 40.0f;
    f.drag = drag;
    f.buoy = buoy;
    f.grav = grav;
    f.col[0] = col.x;
    f.col[1] = col.y;
    f.col[2] = col.z;
    f.kind = kind;
    f.add = add;
    puffs_.push_back(f);
}

void Game::UpdatePuffs(float dt) {
    for (size_t i = 0; i < puffs_.size();) {
        Puff& f = puffs_[i];
        f.life -= dt;
        if (f.life <= 0.0f) {
            puffs_[i] = puffs_.back();
            puffs_.pop_back();
            continue;
        }
        const float k = std::exp(-f.drag * dt);
        f.v = {f.v.x * k, f.v.y * k + (f.buoy - f.grav) * dt, f.v.z * k};
        f.p = {f.p.x + f.v.x * dt, f.p.y + f.v.y * dt, f.p.z + f.v.z * dt};
        if (f.grav > 0.0f && f.p.y < 0.03f) {  // sparks die on the floor
            f.p.y = 0.03f;
            f.v = {f.v.x * 0.5f, std::fabs(f.v.y) * 0.3f, f.v.z * 0.5f};
        }
        ++i;
    }
    // smoke wisp from the muzzle of the player's gun
    if (muzzleSmoke_) {
        muzzleSmoke_ = false;
        for (int i = 0; i < 2; ++i)
            AddPuff({muzzleWorld_.x + (Rand() - 0.5f) * 0.03f, muzzleWorld_.y, muzzleWorld_.z + (Rand() - 0.5f) * 0.03f},
                    {(Rand() - 0.5f) * 0.4f, 0.25f + Rand() * 0.3f, (Rand() - 0.5f) * 0.4f}, 0.9f + Rand() * 0.6f, 0.04f, 0.28f, 0.16f,
                    {0.75f, 0.75f, 0.78f}, 0, false, 1.5f, 0.15f, 0.0f);
    }
}

void Game::DrawPuffs(render::IRenderer& r) {
    if (puffs_.empty()) return;
    const Float3 e = Eye();
    struct Item { float d; size_t i; };
    std::vector<Item> sorted;
    sorted.reserve(puffs_.size());
    for (size_t i = 0; i < puffs_.size(); ++i) {
        const Puff& f = puffs_[i];
        const float dx = f.p.x - e.x, dy = f.p.y - e.y, dz = f.p.z - e.z;
        sorted.push_back({dx * dx + dy * dy + dz * dz, i});
    }
    std::sort(sorted.begin(), sorted.end(), [&](const Item& a, const Item& b) {
        const bool aa = puffs_[a.i].add, ba = puffs_[b.i].add;
        if (aa != ba) return !aa;       // alpha sprites first, then the additive glow
        return a.d > b.d;               // far to near
    });
    for (const Item& it : sorted) {
        const Puff& f = puffs_[it.i];
        const float t = 1.0f - f.life / f.maxLife;
        const float size = f.s0 + (f.s1 - f.s0) * std::sqrt(t);
        float a;
        float col[4];
        if (f.kind == 0) {
            a = f.alpha * std::min(1.0f, t * 6.0f) * std::pow(1.0f - t, 0.75f);
            col[0] = f.col[0]; col[1] = f.col[1]; col[2] = f.col[2];
        } else {
            a = f.alpha * std::min(1.0f, t * 10.0f) * (1.0f - t) * (1.0f - 0.3f * t);
            const float cool = t;  // fire cools from yellow to deep red
            col[0] = f.col[0];
            col[1] = f.col[1] * (1.0f - 0.55f * cool);
            col[2] = f.col[2] * (1.0f - 0.8f * cool);
        }
        col[3] = a;
        r.DrawSprite(f.p, size, col, f.seed, f.kind, f.add ? Blend::Add : Blend::Alpha);
    }
}

// The gun of a dead bot clatters to the floor next to the body and can be picked up.
void Game::DropWeapon(Bot& b) {
    if (b.guard) {  // unarmed
        b.dropped = true;
        speechT_ = 0.0f;
        return;
    }
    if (b.dropped) return;
    b.dropped = true;
    const WeaponStats* sp = FindWeaponStats((b.team & 1) ? "eagle_4" : "kodiak_7");
    if (!sp) return;
    const WeaponStats& st = *sp;
    Pickup p;
    const float fx = std::sin(b.yaw), fz = std::cos(b.yaw);
    const float side = (b.id & 1) ? 0.45f : -0.45f;
    p.pos = {b.x + fx * 0.35f * b.fallDir + fz * side, 0.0f, b.z + fz * 0.35f * b.fallDir - fx * side};
    p.pos.y = FloorBelow(map_.solids, {p.pos.x, 1.0f, p.pos.z}) + 0.10f;
    p.w = {&st, std::max(1, st.mag / 2 + static_cast<int>(Rand() * static_cast<float>(st.mag / 2))), st.mag};
    p.home = p.w;
    p.dropped = true;
    p.life = 45.0f;
    p.yaw = b.yaw + (Rand() - 0.5f) * 2.0f;
    Emit(Snd::Casing, 0.5f);
    for (Pickup& q : pickups_)
        if (q.dropped && !q.present) {
            q = p;
            return;
        }
    pickups_.push_back(p);
}

// Ray against the boxes of a body lying on the ground (their real, posed shape, not the standing hit boxes).
bool Game::CorpseRay(const Bot& b, Float3 o, Float3 d, float maxT, float& tOut, int& part) const {
    BotRig rig;
    BotRigOf(b, false, rig);
    const float c = std::cos(b.yaw), s = std::sin(b.yaw);
    const float ox = o.x - b.x, oz = o.z - b.z;
    const Float3 lo{ox * c - oz * s, o.y, ox * s + oz * c};
    const Float3 ld{d.x * c - d.z * s, d.y, d.x * s + d.z * c};
    bool hit = false;
    for (const BotBox& bx : rig.boxes) {
        if (bx.wound) continue;
        const unsigned cutBit = static_cast<unsigned>(b.severed);
        if (cutBit) {
            int seg = bx.seg, bit = 0;
            switch (seg) {
                case kSegHead: bit = kCutHead; break;
                case kSegArmUL: case kSegArmFL: bit = kCutArmL; break;
                case kSegArmUR: case kSegArmFR: bit = kCutArmR; break;
                case kSegThighL: case kSegShinL: bit = kCutLegL; break;
                case kSegThighR: case kSegShinR: bit = kCutLegR; break;
                default: break;
            }
            if (bit && (cutBit & static_cast<unsigned>(bit))) continue;
        }
        float tmin = 0.0f, tmax = maxT;
        const Float3 rel{bx.center.x - lo.x, bx.center.y - lo.y, bx.center.z - lo.z};
        bool ok = true;
        for (int k = 0; k < 3 && ok; ++k) {
            const float e = gm::Dot(bx.ax[k], rel), f = gm::Dot(bx.ax[k], ld);
            const float h = (k == 0 ? bx.half.x : k == 1 ? bx.half.y : bx.half.z);
            if (std::fabs(f) < 1e-6f) {
                if (-e > h || -e < -h) ok = false;
            } else {
                float t1 = (e - h) / f, t2 = (e + h) / f;
                if (t1 > t2) std::swap(t1, t2);
                tmin = std::max(tmin, t1);
                tmax = std::min(tmax, t2);
                if (tmin > tmax) ok = false;
            }
        }
        if (ok && tmin < tOut + (hit ? 0.0f : 1e9f) && tmin <= maxT) {
            if (!hit || tmin < tOut) {
                tOut = tmin;
                hit = true;
                switch (bx.seg) {
                    case kSegHead: part = 3; break;
                    case kSegArmUL: case kSegArmFL: part = 4; break;
                    case kSegArmUR: case kSegArmFR: part = 5; break;
                    case kSegThighL: case kSegShinL: part = 0; break;
                    case kSegThighR: case kSegShinR: part = 1; break;
                    default: part = 2; break;
                }
            }
        }
    }
    return hit;
}

// Soft dark-red mist: sprays of blood read as a fluid cloud instead of a handful of cubes.
void Game::BloodPuffs(Float3 p, Float3 dir, int count, float scale) {
    if (!cfg_.blood) return;
    for (int i = 0; i < count; ++i) {
        const float sp = (1.5f + Rand() * 3.5f) * scale;
        const float g = 0.80f + 0.4f * Rand();
        AddPuff(p, {dir.x * sp + (Rand() - 0.5f) * 1.6f, dir.y * sp + (Rand() - 0.3f) * 1.4f + 0.3f, dir.z * sp + (Rand() - 0.5f) * 1.6f},
                0.35f + Rand() * 0.45f, 0.08f * scale, (0.22f + 0.2f * Rand()) * scale, 0.55f, {0.34f * g, 0.012f, 0.012f}, 0, false, 3.2f, -0.2f, 3.0f);
    }
}

// ------------------------------------------------------------------ grenades

void Game::ThrowGrenade() {
    if (!alive_ || grenadeCount_ <= 0 || throwCd_ > 0.0f) return;
    --grenadeCount_;
    throwCd_ = 0.8f;
    Grenade g;
    const Float3 vd = ViewDir();
    const Float3 e = Eye();
    g.p = {e.x + vd.x * 0.5f, e.y - 0.12f + vd.y * 0.5f, e.z + vd.z * 0.5f};
    g.v = {vd.x * 15.0f, vd.y * 15.0f + 3.0f, vd.z * 15.0f};
    g.fuse = 2.3f;
    g.spin = 0.0f;
    thrown_.push_back(g);
    Emit(Snd::Pin, 0.9f);
    Emit(Snd::Knife, 0.7f);
    meleeAnim_ = 0.6f;
}

void Game::UpdateGrenades(float dt) {
    throwCd_ = std::max(0.0f, throwCd_ - dt);
    for (size_t i = 0; i < thrown_.size();) {
        Grenade& g = thrown_[i];
        g.fuse -= dt;
        g.spin += dt * 9.0f;
        g.v.y -= 20.0f * dt;
        Float3 n{g.p.x + g.v.x * dt, g.p.y, g.p.z};
        if (InsideSolid(map_.solids, n, 0.06f)) g.v.x *= -0.45f; else g.p.x = n.x;
        n = {g.p.x, g.p.y, g.p.z + g.v.z * dt};
        if (InsideSolid(map_.solids, n, 0.06f)) g.v.z *= -0.45f; else g.p.z = n.z;
        n = {g.p.x, g.p.y + g.v.y * dt, g.p.z};
        const float fl = FloorBelow(map_.solids, {g.p.x, g.p.y + 0.1f, g.p.z}) + 0.06f;
        if (n.y < fl) {
            g.p.y = fl;
            if (g.v.y < -1.5f) Emit(Snd::Casing, 0.5f);  // metallic clink
            g.v.y = std::fabs(g.v.y) > 1.5f ? -g.v.y * 0.38f : 0.0f;
            g.v.x *= 0.7f;
            g.v.z *= 0.7f;
        } else if (InsideSolid(map_.solids, n, 0.06f)) {
            g.v.y = -std::fabs(g.v.y) * 0.3f;  // bumped a ceiling
        } else {
            g.p.y = n.y;
        }
        if (g.p.y <= fl + 0.001f) {  // rolling friction
            const float k = std::exp(-2.5f * dt);
            g.v.x *= k;
            g.v.z *= k;
        }
        if (g.fuse <= 0.0f) {
            const Float3 pos{g.p.x, g.p.y + 0.15f, g.p.z};
            thrown_[i] = thrown_.back();
            thrown_.pop_back();
            Explode(pos);
            continue;
        }
        ++i;
    }
}

void Game::KillByBlast(Bot& b, Float3 dir, float power) {
    b.alive = false;
    b.hp = 0;
    b.deadT = 0;
    b.fall = 0;
    b.speed = 0;
    b.state = kBotNormal;
    b.grab = 0;
    b.grabAmt = 0;
    b.fallDir = Rand() < 0.5f ? 1.0f : -1.0f;
    b.writheT = Rand() < 0.5f ? 2.0f + Rand() * 3.0f : 0.0f;
    b.writhePhase = Rand() * 6.0f;
    b.moanT = 0.2f;
    b.bled = false;
    ++kills_;
    money_ += 300;
    lastKill_ = true;
    hitMarker_ = 0.35f;
    StartBotRagdoll(b, {dir.x * (2.0f + 6.0f * power), 2.0f + 3.0f * power, dir.z * (2.0f + 6.0f * power)}, {b.x, 0.9f, b.z});
    unsigned cut = 0;
    if (Rand() < 0.2f + 0.6f * power) cut |= kCutLegL;
    if (Rand() < 0.2f + 0.6f * power) cut |= kCutLegR;
    if (Rand() < 0.3f + 0.6f * power) cut |= kCutArmL;
    if (Rand() < 0.3f + 0.6f * power) cut |= kCutArmR;
    if (Rand() < 0.1f + 0.5f * power) cut |= kCutHead;
    if (cut) Sever(b, cut, dir, 4.0f + 6.0f * power, (cut & kCutHead) && Rand() < 0.5f);
    SpawnBlood({b.x, 1.0f, b.z}, dir, 30, 5.0f, 1.8f);
    AddBloodDecal({b.x, 0.0f, b.z}, 1, 1.0f, 0.5f, true);
    if (Rand() < 0.8f) Emit(PickCry(1), VoiceGain(b));
    char buf[48];
    std::snprintf(buf, sizeof(buf), "BOT %d BLOWN UP +$300", b.id);
    PushFeed(buf);
}

void Game::Explode(Float3 c) {
    const Float3 e = Eye();
    const float pd = std::sqrt((c.x - e.x) * (c.x - e.x) + (c.y - e.y) * (c.y - e.y) + (c.z - e.z) * (c.z - e.z));
    Emit(Snd::Boom, std::clamp(1.25f - pd / 50.0f, 0.3f, 1.0f));
    trauma_ = std::min(1.0f, trauma_ + 1.1f * std::clamp(1.0f - pd / 24.0f, 0.0f, 1.0f));
    blastFlash_ = std::max(blastFlash_, std::clamp(1.2f - pd / 14.0f, 0.0f, 1.0f));
    blastPos_ = {c.x, c.y + 0.6f, c.z};
    MakeNoise({c.x, 0.0f, c.z}, 60.0f);

    // the blast hurts the player...
    if (alive_ && !fly_ && pd < 8.0f && LineOfSight(map_.solids, c, {e.x, e.y - 0.2f, e.z})) {
        const float f = 1.0f - pd / 8.0f;
        float rel = std::atan2(c.x - body_.x, c.z - body_.z) - yaw_;
        while (rel > gm::kPi) rel -= 2.0f * gm::kPi;
        while (rel < -gm::kPi) rel += 2.0f * gm::kPi;
        DamagePlayer(8 + static_cast<int>(100.0f * std::pow(f, 1.3f)), rel);
    }
    // ... and the bots
    for (Bot& b : bots_) {
        if (!b.alive) continue;
        const float dx = b.x - c.x, dz = b.z - c.z;
        const float d = std::sqrt(dx * dx + dz * dz + (1.0f - c.y) * (1.0f - c.y));
        if (d > 10.0f) continue;
        if (!LineOfSight(map_.solids, c, {b.x, 1.0f, b.z})) continue;
        const float f = 1.0f - d / 10.0f;
        const int dmg = 20 + static_cast<int>(170.0f * f * f);
        const float inv = 1.0f / std::max(0.01f, std::sqrt(dx * dx + dz * dz));
        const Float3 dir{dx * inv, 0.4f, dz * inv};
        b.hp -= dmg;
        b.alert = 6.0f;
        if (b.hp <= 0) {
            KillByBlast(b, dir, std::clamp(f * 1.6f, 0.0f, 1.0f));
        } else {
            BotStep(b, std::atan2(dx, dz), 0.8f * f);
            b.state = kBotNormal;
            StartClutch(b, Rand() < 0.5f ? 0 : 2, false);
            b.hitFlash = 0.15f;
            SpawnBlood({b.x, 1.1f, b.z}, dir, 16, 3.5f, 1.2f);
            AddWound(b, {b.x, 1.1f, b.z}, 0.0f, dir);
        }
    }
    // gibs and loose debris get shoved too
    for (Gib& g : gibs_) {
        const float dx = g.p.x - c.x, dz = g.p.z - c.z;
        const float d = std::sqrt(dx * dx + dz * dz) + 0.3f;
        if (d < 8.0f) {
            g.v.x += dx / d * 9.0f * (1.0f - d / 8.0f);
            g.v.z += dz / d * 9.0f * (1.0f - d / 8.0f);
            g.v.y += 5.0f * (1.0f - d / 8.0f);
            g.settled = false;
        }
    }

    // ---- visuals ----
    // white-hot flash
    AddPuff(c, {0, 0, 0}, 0.16f, 4.0f, 7.5f, 1.0f, {1.0f, 0.85f, 0.55f}, 1, true, 0, 0, 0);
    // fireball: expanding orange blobs that cool as they rise
    for (int i = 0; i < 18; ++i) {
        const float a = Rand() * 6.2832f, el = Rand() * 1.1f;
        const float sp = 3.0f + Rand() * 7.0f;
        AddPuff({c.x + (Rand() - 0.5f) * 0.6f, c.y + 0.2f, c.z + (Rand() - 0.5f) * 0.6f},
                {std::cos(a) * std::cos(el) * sp, std::sin(el) * sp * 0.9f + 1.0f, std::sin(a) * std::cos(el) * sp}, 0.45f + Rand() * 0.45f,
                1.0f, 2.6f + Rand() * 1.4f, 0.85f, {1.0f, 0.58f + 0.2f * Rand(), 0.16f}, 1, true, 3.2f, 1.2f, 0.0f);
    }
    // churning black-grey smoke column and a dust ring
    for (int i = 0; i < 30; ++i) {
        const float a = Rand() * 6.2832f, sp = 0.5f + Rand() * 4.0f;
        const float g = 0.10f + 0.12f * Rand();
        AddPuff({c.x + (Rand() - 0.5f) * 0.8f, c.y + 0.3f + Rand() * 1.2f, c.z + (Rand() - 0.5f) * 0.8f},
                {std::cos(a) * sp, 1.2f + Rand() * 3.6f, std::sin(a) * sp}, 6.0f + Rand() * 5.0f, 1.3f, 4.2f + Rand() * 2.4f, 0.72f,
                {g, g * 0.97f, g * 0.93f}, 0, false, 1.4f, 0.55f, 0.0f);
    }
    for (int i = 0; i < 14; ++i) {
        const float a = Rand() * 6.2832f, sp = 3.0f + Rand() * 4.0f;
        AddPuff({c.x, std::max(0.2f, c.y - 0.2f), c.z}, {std::cos(a) * sp, 0.3f + Rand() * 0.8f, std::sin(a) * sp}, 2.0f + Rand() * 1.5f, 0.9f,
                2.8f, 0.36f, {0.50f, 0.44f, 0.36f}, 0, false, 2.2f, 0.1f, 0.0f);
    }
    // sparks
    for (int i = 0; i < 32; ++i) {
        const float a = Rand() * 6.2832f, el = Rand() * 1.4f, sp = 5.0f + Rand() * 11.0f;
        AddPuff(c, {std::cos(a) * std::cos(el) * sp, std::sin(el) * sp, std::sin(a) * std::cos(el) * sp}, 0.5f + Rand() * 0.8f, 0.10f, 0.03f,
                1.0f, {1.0f, 0.75f, 0.35f}, 1, true, 0.6f, 0.0f, 14.0f);
    }
    // embers burn on the ground for a couple of seconds
    for (int i = 0; i < 8; ++i)
        AddPuff({c.x + (Rand() - 0.5f) * 2.5f, 0.15f, c.z + (Rand() - 0.5f) * 2.5f}, {0, 0.3f, 0}, 1.5f + Rand() * 1.8f, 0.45f, 0.9f, 0.55f,
                {1.0f, 0.5f, 0.12f}, 1, true, 1.0f, 0.5f, 0.0f);
    // dirt thrown up and scorch marks around the ground zero
    if (c.y < 1.0f)
        for (int i = 0; i < 10; ++i) {
            const float a = Rand() * 6.2832f, rr = 0.4f + Rand() * 2.4f;
            AddDecal({c.x + std::cos(a) * rr, 0.0f, c.z + std::sin(a) * rr}, 1, 1.0f);
        }
    SpawnChunks({c.x, 0.3f, c.z}, {0, 1, 0}, 8, false);
}

// ------------------------------------------------------------------ supplies

void Game::InitSupplies() {
    supplies_.clear();
    const float med[3][2] = {{-12.5f, -18.5f}, {12.5f, -18.5f}, {0.5f, 9.8f}};
    const float gre[3][2] = {{-24.0f, 1.5f}, {24.0f, 1.5f}, {0.0f, -9.2f}};
    for (const auto& s : med) supplies_.push_back({{s[0], 0.0f, s[1]}, 0, true, 0.0f});
    for (const auto& s : gre) supplies_.push_back({{s[0], 0.0f, s[1]}, 1, true, 0.0f});
    for (Supply& s : supplies_) s.pos.y = FloorBelow(map_.solids, {s.pos.x, 3.0f, s.pos.z});
    grenadeCount_ = 3;
    thrown_.clear();
}

void Game::UpdateSupplies(float dt) {
    for (Supply& s : supplies_) {
        if (!s.present) {
            if ((s.respawn -= dt) <= 0.0f) s.present = true;
            continue;
        }
        if (!alive_) continue;
        const float dx = s.pos.x - body_.x, dz = s.pos.z - body_.z;
        if (dx * dx + dz * dz > 1.1f * 1.1f || std::fabs(s.pos.y - body_.y) > 1.5f) continue;
        if (s.kind == 0) {
            if (hp_ >= 100) continue;
            hp_ = std::min(100, hp_ + 60);
            bleed_ = 0.0f;
            PushFeed("MEDKIT +60 HP");
        } else {
            if (grenadeCount_ >= 6) continue;
            grenadeCount_ = std::min(6, grenadeCount_ + 1);
            PushFeed("GRENADE +1");
        }
        s.present = false;
        s.respawn = 25.0f;
        Emit(Snd::Pickup);
    }
}

void Game::DrawSupplies(render::IRenderer& r) {
    auto box = [&](Float3 c, Float3 s, Float3 col, float rotY) {
        r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(s.x, s.y, s.z), gm::RotationY(rotY)), gm::Translation(c.x, c.y, c.z)), col);
    };
    for (const Supply& s : supplies_) {
        if (!s.present) continue;
        const float bob = 0.08f + 0.04f * std::sin(time_ * 2.0f + s.pos.x);
        const float rot = time_ * 0.9f;
        const Float3 p{s.pos.x, s.pos.y + 0.35f + bob, s.pos.z};
        Probe(r, p);
        r.SetSurface(render::kSurfPaint);
        if (s.kind == 0) {
            box(p, {0.46f, 0.30f, 0.20f}, {0.92f, 0.92f, 0.90f}, rot);
            box({p.x, p.y, p.z}, {0.30f, 0.09f, 0.21f}, {0.85f, 0.08f, 0.08f}, rot);
            box({p.x, p.y, p.z}, {0.09f, 0.22f, 0.21f}, {0.85f, 0.08f, 0.08f}, rot);
            box({p.x, p.y + 0.17f, p.z}, {0.16f, 0.04f, 0.06f}, {0.30f, 0.30f, 0.30f}, rot);  // handle
        } else {
            box(p, {0.50f, 0.28f, 0.30f}, {0.22f, 0.27f, 0.15f}, rot);
            box({p.x, p.y, p.z}, {0.52f, 0.05f, 0.32f}, {0.85f, 0.72f, 0.15f}, rot);
            box({p.x, p.y + 0.17f, p.z}, {0.12f, 0.06f, 0.10f}, {0.25f, 0.25f, 0.25f}, rot);
        }
        // faint glow so the supplies read from afar
        const float col[4] = {s.kind == 0 ? 0.9f : 0.9f, s.kind == 0 ? 0.25f : 0.75f, s.kind == 0 ? 0.25f : 0.2f, 0.16f};
        r.DrawSprite({p.x, p.y, p.z}, 0.75f, col, 1.0f, 1, Blend::Add);
    }
    r.SetSurface(render::kSurfPlain);
}

void Game::DrawGrenades(render::IRenderer& r) {
    for (const Grenade& g : thrown_) {
        Probe(r, g.p);
        const Mat4 rot = gm::Mul(gm::RotationX(g.spin), gm::RotationZ(g.spin * 0.7f));
        auto part = [&](Float3 off, Float3 s, Float3 col) {
            r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(s.x, s.y, s.z), gm::Translation(off.x, off.y, off.z)), gm::Mul(rot, gm::Translation(g.p.x, g.p.y, g.p.z))), col);
        };
        part({0, 0, 0}, {0.075f, 0.105f, 0.075f}, {0.22f, 0.28f, 0.16f});
        part({0, 0.065f, 0}, {0.045f, 0.03f, 0.045f}, {0.35f, 0.35f, 0.36f});
        part({0.03f, 0.075f, 0}, {0.07f, 0.012f, 0.02f}, {0.45f, 0.45f, 0.46f});
        const float blink = std::fmod(g.fuse, 0.25f) < 0.06f && g.fuse < 1.2f ? 1.0f : 0.0f;
        if (blink > 0.0f) {
            const float col[4] = {1.0f, 0.2f, 0.1f, 0.8f};
            r.DrawSprite(g.p, 0.22f, col, 2.0f, 1, Blend::Add);
        }
    }
}

// ------------------------------------------------------------------ brass

namespace {

// weapon materials fixed in the shader (+32: rubbed bright on an edge)
constexpr float kMatDark = 3.0f, kMatBrass = 5.0f, kMatRed = 6.0f, kMatCopper = 7.0f, kMatEdge = 32.0f;

struct CaseSize {
    float radius, length;  // metres, real cartridge sizes a little enlarged so they can be seen
};
constexpr CaseSize kCaseSize[kCaseKinds] = {
    {0.0056f, 0.023f}, {0.0075f, 0.038f}, {0.0063f, 0.046f}, {0.0086f, 0.076f}, {0.0112f, 0.070f}};

struct ProfilePoint {
    float r, z, mat;  // radius and height as fractions of the case; mat colours the ring that follows
};

// a surface of revolution about +Z, centred on the middle of the case
void Turn(std::vector<render::MeshVertex>& v, std::vector<uint32_t>& idx, const ProfilePoint* p, int n, CaseSize size) {
    constexpr int kSeg = 14;
    for (int k = 0; k + 1 < n; ++k) {
        const float r0 = p[k].r * size.radius, r1 = p[k + 1].r * size.radius;
        const float z0 = (p[k].z - 0.5f) * size.length, z1 = (p[k + 1].z - 0.5f) * size.length;
        const float dr = r1 - r0, dz = z1 - z0, len = std::sqrt(dr * dr + dz * dz);
        if (len < 1e-6f) continue;
        const float nr = dz / len, nz = -dr / len;
        const uint32_t base = static_cast<uint32_t>(v.size());
        for (int s = 0; s <= kSeg; ++s) {
            const float a = static_cast<float>(s) * 2.0f * gm::kPi / kSeg, ca = std::cos(a), sa = std::sin(a);
            v.push_back({{r0 * ca, r0 * sa, z0}, {nr * ca, nr * sa, nz}, p[k].mat});
            v.push_back({{r1 * ca, r1 * sa, z1}, {nr * ca, nr * sa, nz}, p[k].mat});
        }
        for (int s = 0; s < kSeg; ++s) {
            const uint32_t i = base + static_cast<uint32_t>(s) * 2;
            for (uint32_t o : {0u, 2u, 3u, 0u, 3u, 1u}) idx.push_back(i + o);
        }
    }
}

int CasingOf(const WeaponStats& st) {
    const std::string_view id = st.id;
    if (st.pellets > 1) return kCaseShell;
    if (id == "longbow" || id == "osprey") return kCaseSniper;
    if (id == "hammer_50") return kCaseBigPistol;
    if (st.slot == 1 || id == "wasp_9" || id == "hornet" || id == "badger_45" || id == "mantis") return kCasePistol;
    return kCaseRifle;
}

}  // namespace

void Game::BuildCasingMeshes(render::IRenderer& r) {
    // head of the case: copper primer, rim, extractor groove
    const ProfilePoint straight[] = {
        {0.0f, 0.0f, kMatCopper},        {0.42f, 0.0f, kMatDark},          {0.50f, 0.0f, kMatBrass + kMatEdge},
        {0.96f, 0.0f, kMatBrass + kMatEdge}, {1.0f, 0.03f, kMatBrass},     {1.0f, 0.09f, kMatBrass},
        {0.82f, 0.13f, kMatBrass},       {0.82f, 0.17f, kMatBrass},        {0.99f, 0.22f, kMatBrass},
        {0.95f, 0.97f, kMatBrass + kMatEdge}, {0.93f, 1.0f, kMatBrass + kMatEdge}, {0.82f, 1.0f, kMatDark},
        {0.80f, 0.50f, kMatDark},        {0.0f, 0.50f, kMatDark}};
    const ProfilePoint bottle[] = {  // rifle and sniper cases: a shoulder and a neck
        {0.0f, 0.0f, kMatCopper},        {0.40f, 0.0f, kMatDark},          {0.50f, 0.0f, kMatBrass + kMatEdge},
        {0.95f, 0.0f, kMatBrass + kMatEdge}, {1.0f, 0.02f, kMatBrass},     {1.0f, 0.05f, kMatBrass},
        {0.83f, 0.07f, kMatBrass},       {0.83f, 0.09f, kMatBrass},        {0.99f, 0.12f, kMatBrass},
        {0.92f, 0.70f, kMatBrass},       {0.68f, 0.80f, kMatBrass},        {0.67f, 0.97f, kMatBrass + kMatEdge},
        {0.65f, 1.0f, kMatBrass + kMatEdge}, {0.55f, 1.0f, kMatDark},      {0.54f, 0.72f, kMatDark},
        {0.0f, 0.72f, kMatDark}};
    const ProfilePoint shell[] = {  // a fired 12 gauge: brass head, red hull, the crimp opened out
        {0.0f, 0.0f, kMatCopper},        {0.34f, 0.0f, kMatDark},          {0.42f, 0.0f, kMatBrass + kMatEdge},
        {0.96f, 0.0f, kMatBrass + kMatEdge}, {1.0f, 0.02f, kMatBrass},     {1.0f, 0.05f, kMatBrass},
        {0.90f, 0.07f, kMatBrass},       {0.93f, 0.23f, kMatBrass + kMatEdge}, {0.89f, 0.24f, kMatRed},
        {0.89f, 0.30f, kMatRed},         {0.91f, 0.31f, kMatRed},          {0.91f, 0.88f, kMatRed + kMatEdge},
        {0.80f, 0.93f, kMatRed},         {0.93f, 1.0f, kMatRed + kMatEdge}, {0.80f, 0.99f, kMatDark},
        {0.74f, 0.55f, kMatDark},        {0.0f, 0.55f, kMatDark}};
    for (int kind = 0; kind < kCaseKinds; ++kind) {
        std::vector<render::MeshVertex> v;
        std::vector<uint32_t> idx;
        if (kind == kCaseShell)
            Turn(v, idx, shell, static_cast<int>(std::size(shell)), kCaseSize[kind]);
        else if (kind == kCaseRifle || kind == kCaseSniper)
            Turn(v, idx, bottle, static_cast<int>(std::size(bottle)), kCaseSize[kind]);
        else
            Turn(v, idx, straight, static_cast<int>(std::size(straight)), kCaseSize[kind]);
        casingMesh_[kind] = r.CreateMesh(v.data(), v.size(), idx.data(), idx.size());
    }
}

void Game::EjectCasing() {
    if (cur_ < 0 || !slots_[cur_].st || slots_[cur_].st->melee) return;
    const WeaponStats& st = *slots_[cur_].st;
    if (casings_.size() >= 48) casings_.erase(casings_.begin());
    const Float3 vd = ViewDir();
    const Float3 rt = gm::Normalize(gm::Cross({0, 1, 0}, vd));
    const Float3 e = CamEye();
    Casing c;
    c.kind = CasingOf(st);
    c.p = {e.x + rt.x * 0.17f + vd.x * 0.42f, e.y - 0.12f + vd.y * 0.42f, e.z + rt.z * 0.17f + vd.z * 0.42f};
    const Float3 off = gm::Sub(ejectWorld_, e);
    if (ejectSeen_ && off.x * off.x + off.y * off.y + off.z * off.z < 1.0f) c.p = ejectWorld_;  // out of the port itself
    // up and to the right, a touch back, the way an extractor throws it
    const float side = (c.kind == kCaseShell ? 1.3f : 1.7f) + Rand() * 0.8f;
    const float back = -0.25f - Rand() * 0.45f;
    c.v = {rt.x * side + vd.x * back + (Rand() - 0.5f) * 0.3f, 1.3f + Rand() * 0.9f, rt.z * side + vd.z * back + (Rand() - 0.5f) * 0.3f};
    c.rot = {-std::asin(std::clamp(vd.y, -1.0f, 1.0f)), std::atan2(vd.x, vd.z), 0.0f};  // lying along the barrel
    c.w = {(Rand() < 0.5f ? -1.0f : 1.0f) * (14.0f + Rand() * 16.0f), -(6.0f + Rand() * 9.0f), (Rand() - 0.5f) * 6.0f};
    c.life = 25.0f;
    casings_.push_back(c);
}

void Game::UpdateCasings(float dt) {
    if (ejectIn_ > 0.0f && (ejectIn_ -= dt) <= 0.0f && cur_ == ejectSlot_) EjectCasing();
    for (size_t i = 0; i < casings_.size();) {  // brass tumbles, bounces, rolls a little and comes to rest
        Casing& k = casings_[i];
        k.life -= dt;
        if (k.life <= 0.0f) {
            casings_[i] = casings_.back();
            casings_.pop_back();
            continue;
        }
        ++i;
        if (k.rest) continue;
        k.v.y -= 9.8f * dt;
        k.p = {k.p.x + k.v.x * dt, k.p.y + k.v.y * dt, k.p.z + k.v.z * dt};
        k.rot = {k.rot.x + k.w.x * dt, k.rot.y + k.w.y * dt, k.rot.z + k.w.z * dt};
        const float fl = FloorBelow2(k.p) + kCaseSize[k.kind].radius;
        if (k.p.y >= fl) continue;
        k.p.y = fl;
        const float hit = -k.v.y;
        if (hit > 0.7f && k.bounces < 3) {
            ++k.bounces;
            if (k.bounces < 3) Emit(Snd::Casing, (k.kind == kCaseShell ? 0.22f : 0.38f) / static_cast<float>(k.bounces));
            k.v = {k.v.x * 0.55f + (Rand() - 0.5f) * 0.5f, hit * (k.kind == kCaseShell ? 0.24f : 0.36f), k.v.z * 0.55f + (Rand() - 0.5f) * 0.5f};
            k.w = {k.w.x * 0.55f, (Rand() - 0.5f) * 30.0f, 0.0f};
        } else {  // flat on the ground, sliding to a stop
            k.v = {k.v.x * std::max(0.0f, 1.0f - dt * 6.0f), 0.0f, k.v.z * std::max(0.0f, 1.0f - dt * 6.0f)};
            k.rot.x = 0.0f;
            k.rot.z = 0.0f;
            k.w = {0.0f, k.w.y * std::max(0.0f, 1.0f - dt * 5.0f), 0.0f};
            if (k.v.x * k.v.x + k.v.z * k.v.z < 0.004f) k.rest = true;
        }
    }
}

void Game::DrawCasings(render::IRenderer& r) {
    const Float3 eye = CamEye();
    static const Float3 kColors[3]{};  // only the fixed weapon materials are used
    r.SetSurface(render::kSurfWeapon);
    for (const Casing& c : casings_) {
        const float dx = c.p.x - eye.x, dz = c.p.z - eye.z;
        if (casingMesh_[c.kind] < 0 || dx * dx + dz * dz > 18.0f * 18.0f) continue;  // too small to see far off
        const Mat4 rot = gm::Mul(gm::Mul(gm::RotationX(c.rot.x), gm::RotationY(c.rot.y)), gm::RotationZ(c.rot.z));
        Probe(r, {c.p.x, c.p.y + 0.1f, c.p.z});
        r.DrawMesh(casingMesh_[c.kind], gm::Mul(rot, gm::Translation(c.p.x, c.p.y, c.p.z)), kColors);
    }
    r.SetSurface(render::kSurfPlain);
}

}  // namespace game
