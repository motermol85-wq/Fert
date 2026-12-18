#include "game/Game.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "content/Content.h"
#include "game/Hud.h"

namespace game {

using render::Mat4;

namespace {

constexpr float kDeg = gm::kPi / 180.0f;

struct Part {
    Aabb a;
    float mult;  // damage multiplier
};

// Hit boxes of a bot (local space: feet at the origin, facing +Z). They follow the standing pose.
const Part kParts[] = {
    {{-0.20f, 0.00f, -0.12f, -0.02f, 0.88f, 0.14f}, 0.75f},  // left leg
    {{0.02f, 0.00f, -0.12f, 0.20f, 0.88f, 0.14f}, 0.75f},    // right leg
    {{-0.24f, 0.88f, -0.15f, 0.24f, 1.50f, 0.15f}, 1.00f},   // torso
    {{-0.13f, 1.52f, -0.13f, 0.13f, 1.78f, 0.13f}, 4.00f},   // head
    {{-0.36f, 0.92f, -0.10f, -0.24f, 1.45f, 0.10f}, 0.75f},  // left arm
    {{0.24f, 0.92f, -0.10f, 0.36f, 1.45f, 0.10f}, 0.75f},    // right arm
};

float SmoothStep(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float Approach(float v, float target, float rate) { return v + std::clamp(target - v, -rate, rate); }

// Smooth pseudo-noise from incommensurate sines (-1..1).
float Noise(float t, float seed) {
    return 0.5f * (std::sin(t * 1.0f + seed) + std::sin(t * 2.31f + seed * 1.7f) * 0.6f + std::sin(t * 4.77f + seed * 0.3f) * 0.4f) / 1.0f * 0.8f;
}


}  // namespace

Game::Game() {
    map_ = BuildHarborYard();
    Reset();
}

float Game::Rand() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<float>(rng_ & 0xFFFFFF) / 16777216.0f;
}

const char* Game::WeaponName(const WeaponStats& s) const {
    for (const content::WeaponDef& d : content::Weapons())
        if (std::strcmp(d.id, s.id) == 0) return d.name;
    return s.id;
}

void Game::Reset() {
    kills_ = deaths_ = 0;
    money_ = 800;
    decals_.clear();
    decalHead_ = 0;
    drops_.clear();
    bloodDecals_.clear();
    bloodDecalHead_ = 0;
    splats_.clear();
    for (auto& h : hitDirs_) h = HitDir{};
    for (auto& f : feed_) f = FeedLine{};
    screen_ = 0;
    Respawn();

    // one pickup per weapon on the armory tables
    pickups_.clear();
    for (size_t i = 0; i < map_.pickupSpots.size() && i < kWeaponStatsCount; ++i) {
        Pickup p;
        p.pos = map_.pickupSpots[i];
        const WeaponStats& s = kWeaponStats[i];
        p.w = {&s, s.mag, s.reserve};
        p.home = p.w;
        pickups_.push_back(p);
    }

    bots_.clear();
    int id = 1;
    for (size_t pi = 0; pi < map_.patrols.size(); ++pi) {
        Bot b;
        b.id = id++;
        b.team = b.id & 1;
        b.path = static_cast<int>(pi);
        b.x = b.homeX = map_.patrols[pi].points[0].x;
        b.z = b.homeZ = map_.patrols[pi].points[0].z;
        b.yaw = Rand() * 6.28f;
        b.phase = Rand() * 6.28f;
        bots_.push_back(b);
    }
}

void Game::Respawn() {
    body_ = Body{};
    body_.x = map_.spawn.x;
    body_.z = map_.spawn.z;
    yaw_ = map_.spawnYaw;
    pitch_ = punch_ = punchYaw_ = 0;
    hp_ = 100;
    armor_ = 0;
    menuOpen_ = false;
    alive_ = true;
    deadT_ = 0;
    hurt_ = 0;
    velX_ = velZ_ = speedMs_ = 0;
    eyeY_ = body_.y + kEyeHeight;
    landDip_ = 0;
    adsT_ = scoped_ = 0;
    adsToggle_ = false;
    sprintT_ = sprintBlock_ = 0;
    trauma_ = 0;
    bleed_ = bleedTick_ = heartT_ = heartPulse_ = 0;
    recoilShots_ = 0;
    sinceShot_ = 10;
    kickZ_ = 0;
    camRoll_ = camYaw_ = camPitch_ = camX_ = camY_ = 0;
    splats_.clear();
    const WeaponStats* pistol = FindWeaponStats("sentinel_9");
    const WeaponStats* knife = FindWeaponStats("combat_knife");
    slots_[0] = {};
    slots_[1] = {pistol, pistol->mag, pistol->reserve};
    slots_[2] = {knife, 0, 0};
    cur_ = 1;
    reloading_ = false;
    fireCd_ = fireBuf_ = bloom_ = kickAnim_ = meleeAnim_ = flash_ = 0;
    switchAnim_ = 1.0f;
}

void Game::AttachRenderer(render::IRenderer& r, const AssetLoader& load) {
    meshes_.assign(kWeaponStatsCount, MeshInfo{});
    batches_.clear();
    for (size_t i = 0; i < kWeaponStatsCount; ++i) {
        std::vector<uint8_t> bytes;
        if (!load || !load(std::string("weapons/") + kWeaponStats[i].id + ".wmesh", bytes)) continue;
        WeaponMesh wm;
        if (!ParseWeaponMesh(bytes.data(), bytes.size(), wm)) continue;
        MeshInfo& mi = meshes_[i];
        mi.handle = r.CreateMesh(wm.vertices.data(), wm.vertices.size(), wm.indices.data(), wm.indices.size());
        for (int k = 0; k < 3; ++k) mi.colors[k] = wm.colors[k];
        mi.muzzle = wm.muzzle;

        // sight line and handguard position, read from the geometry
        float topY = -1e9f, topZ = 0.0f, minY = 1e9f;
        for (const render::MeshVertex& v : wm.vertices) {
            minY = std::min(minY, v.p[1]);
            if (v.p[2] > -0.10f && v.p[2] < 0.22f && v.p[1] > topY) {
                topY = v.p[1];
                topZ = v.p[2];
            }
        }
        if (topY > -1e8f) {
            mi.sightY = topY - 0.004f;
            mi.sightZ = topZ;
        }
        mi.minY = minY;
        mi.foreZ = std::clamp(mi.muzzle.z * 0.5f, 0.16f, 0.42f);
        float fb = 1e9f;
        for (const render::MeshVertex& v : wm.vertices)
            if (std::fabs(v.p[2] - mi.foreZ) < 0.05f) fb = std::min(fb, v.p[1]);
        mi.foreBottom = fb < 1e8f ? fb : -0.04f;
    }
    // bot weapons
    const WeaponStats* t = FindWeaponStats("kodiak_7");
    const WeaponStats* sf = FindWeaponStats("eagle_4");
    botGunMesh_[0] = t ? StatsIndex(t) : -1;
    botGunMesh_[1] = sf ? StatsIndex(sf) : -1;

    // Merge the level into a few meshes (one per colour): a handful of draw calls instead of hundreds.
    struct Key {
        Float3 c;
        bool grid;
    };
    std::vector<Key> keys;
    std::vector<std::vector<render::MeshVertex>> verts;
    std::vector<std::vector<uint32_t>> idxs;
    static const float nrm[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const MapBox& mb : map_.boxes) {
        size_t k = 0;
        for (; k < keys.size(); ++k)
            if (keys[k].grid == mb.grid && std::fabs(keys[k].c.x - mb.color.x) < 0.004f && std::fabs(keys[k].c.y - mb.color.y) < 0.004f &&
                std::fabs(keys[k].c.z - mb.color.z) < 0.004f)
                break;
        if (k == keys.size() || verts[k].size() > 60000) {
            if (k == keys.size()) {
                keys.push_back({mb.color, mb.grid});
                verts.emplace_back();
                idxs.emplace_back();
            } else {  // this batch is full: start another one with the same colour
                k = keys.size();
                keys.push_back({mb.color, mb.grid});
                verts.emplace_back();
                idxs.emplace_back();
            }
        }
        const Aabb& a = mb.b;
        const float lo[3] = {a.x0, a.y0, a.z0}, hi[3] = {a.x1, a.y1, a.z1};
        for (int f = 0; f < 6; ++f) {
            const int axis = f / 2;
            const int a1 = (axis + 1) % 3, a2 = (axis + 2) % 3;
            const float sgn = nrm[f][axis];
            const uint32_t base = static_cast<uint32_t>(verts[k].size());
            const float u[4] = {0, 1, 1, 0}, w[4] = {0, 0, 1, 1};
            for (int c = 0; c < 4; ++c) {
                render::MeshVertex v{};
                v.p[axis] = sgn > 0 ? hi[axis] : lo[axis];
                v.p[a1] = lo[a1] + (hi[a1] - lo[a1]) * u[c];
                v.p[a2] = lo[a2] + (hi[a2] - lo[a2]) * w[c];
                v.n[0] = nrm[f][0];
                v.n[1] = nrm[f][1];
                v.n[2] = nrm[f][2];
                v.mat = 0.0f;
                verts[k].push_back(v);
            }
            const uint32_t q[6] = {0, 1, 2, 0, 2, 3};
            for (uint32_t qi : q) idxs[k].push_back(base + qi);
        }
    }
    for (size_t k = 0; k < keys.size(); ++k) {
        StaticBatch sb;
        sb.handle = r.CreateMesh(verts[k].data(), verts[k].size(), idxs[k].data(), idxs[k].size());
        sb.color = keys[k].c;
        sb.grid = keys[k].grid;
        if (sb.handle < 0) {  // backend without mesh support: draw the boxes one by one
            batches_.clear();
            break;
        }
        batches_.push_back(sb);
    }
}

void Game::Look(float dyaw, float dpitch) {
    if (!alive_ || screen_ != 0) return;
    const float ratio = std::clamp(WorldVfov() / std::max(cfg_.fov, 1.0f), 0.15f, 1.0f);
    const float k = cfg_.sens * ratio * (1.0f - 0.15f * adsT_);
    dyaw *= k;
    dpitch *= k;
    yawAcc_ += dyaw;
    pitchAcc_ += dpitch;
    yaw_ += dyaw;
    if (yaw_ > gm::kPi) yaw_ -= 2.0f * gm::kPi;
    if (yaw_ < -gm::kPi) yaw_ += 2.0f * gm::kPi;
    pitch_ = std::clamp(pitch_ + dpitch, -1.5f, 1.5f);
}

Float3 Game::AimDir() const {
    const float p = pitch_ + punch_, y = yaw_ + punchYaw_;
    const float cp = std::cos(p);
    return {cp * std::sin(y), std::sin(p), cp * std::cos(y)};
}

Float3 Game::ViewDir() const {
    const float p = pitch_ + punch_ + camPitch_, y = yaw_ + punchYaw_ + camYaw_;
    const float cp = std::cos(p);
    return {cp * std::sin(y), std::sin(p), cp * std::cos(y)};
}

float Game::AdsZoom(int idx) const {
    if (idx <= 0) return 1.0f;
    if (idx <= 5) return 1.12f;
    if (idx <= 10) return 1.25f;
    if (idx <= 16) return 1.45f;
    if (idx <= 19) return 3.2f;
    if (idx <= 22) return 1.18f;
    return 1.3f;
}

float Game::WorldVfov() const {
    const WeaponInstance& w = slots_[cur_];
    const float zoom = w.st ? AdsZoom(StatsIndex(w.st)) : 1.0f;
    return cfg_.fov / (1.0f + (zoom - 1.0f) * SmoothStep(adsT_));
}

Float3 Game::ConeDir(float deg) {
    const Float3 f = AimDir();
    const Float3 right = gm::Normalize(gm::Cross({0, 1, 0}, f));
    const Float3 up = gm::Cross(f, right);
    const float ang = std::tan(deg * kDeg);
    const float r = std::sqrt(Rand()) * ang, th = Rand() * 2.0f * gm::kPi;
    const float a = r * std::cos(th), b = r * std::sin(th);
    return gm::Normalize({f.x + right.x * a + up.x * b, f.y + right.y * a + up.y * b, f.z + right.z * a + up.z * b});
}

void Game::PushFeed(const char* text) {
    feed_[2] = feed_[1];
    feed_[1] = feed_[0];
    std::snprintf(feed_[0].text, sizeof(feed_[0].text), "%s", text);
    feed_[0].life = 4.0f;
}

bool Game::InView(Float3 p, float radius) const {
    const Float3 e = Eye();
    const Float3 v = gm::Sub(p, e);
    const float d2 = gm::Dot(v, v);
    if (d2 < (radius + 1.5f) * (radius + 1.5f)) return true;
    const float d = std::sqrt(d2);
    const Float3 f = ViewDir();
    const float c = gm::Dot(v, f) / d;
    // half of the horizontal field of view plus the angular size of the object, with a safety margin
    const float aspect = std::max(1.0f, screenW_ / std::max(screenH_, 1.0f));
    const float hHalf = std::atan(std::tan(WorldVfov() * kDeg * 0.5f) * aspect) + 0.2f;
    const float ang = std::acos(std::clamp(c, -1.0f, 1.0f));
    return ang < hHalf + std::asin(std::min(1.0f, radius / d));
}

void Game::Select(int slot) {
    if (slot < 0 || slot > 2 || !slots_[slot].st) return;
    if (slot == cur_ && switchAnim_ <= 0.0f && time_ > 0.0f) return;
    cur_ = slot;
    reloading_ = false;
    switchAnim_ = 1.0f;
    fireBuf_ = 0;
    fireCd_ = std::max(fireCd_, 0.30f);
    adsToggle_ = false;
    Emit(Snd::Draw, 0.8f);
}

void Game::StartReload() {
    WeaponInstance& w = slots_[cur_];
    if (!w.st || w.st->melee || reloading_ || w.ammo >= w.st->mag || w.reserve <= 0) return;
    reloading_ = true;
    reloadT_ = w.st->reload;
    adsToggle_ = false;
    Emit(Snd::Reload);
}

void Game::FinishReload() {
    WeaponInstance& w = slots_[cur_];
    reloading_ = false;
    if (!w.st) return;
    const int take = std::min(w.st->mag - w.ammo, w.reserve);
    w.ammo += take;
    w.reserve -= take;
}

void Game::AddDecal(Float3 p, int axis, float sign) {
    constexpr size_t kMax = 40;
    Decal d;
    d.pos = p;
    d.axis = axis;
    d.sign = sign;
    d.life = 30.0f;
    if (decals_.size() < kMax) {
        decals_.push_back(d);
    } else {
        decals_[decalHead_] = d;
        decalHead_ = (decalHead_ + 1) % kMax;
    }
}

// ------------------------------------------------------------------ blood

void Game::SpawnBlood(Float3 p, Float3 dir, int count, float speed, float spread) {
    if (!cfg_.blood) return;
    for (int i = 0; i < count; ++i) {
        if (drops_.size() >= 280) drops_.erase(drops_.begin());
        BloodDrop d;
        d.p = p;
        const float sp = speed * (0.35f + Rand() * 0.9f);
        d.v = {dir.x * sp + (Rand() - 0.5f) * spread * 2.0f, dir.y * sp + (Rand() - 0.2f) * spread * 1.6f + 0.4f,
               dir.z * sp + (Rand() - 0.5f) * spread * 2.0f};
        d.life = 1.8f;
        d.size = 0.016f + Rand() * 0.034f;
        const float k = Rand();
        d.col = k < 0.6f ? Float3{0.42f, 0.02f, 0.02f} : (k < 0.9f ? Float3{0.62f, 0.04f, 0.04f} : Float3{0.50f, 0.14f, 0.12f});
        drops_.push_back(d);
    }
}

void Game::AddBloodDecal(Float3 p, int axis, float sign, float size, bool pool) {
    if (!cfg_.blood) return;
    constexpr size_t kMax = 110;
    BloodDecal d;
    d.pos = p;
    d.axis = axis;
    d.sign = sign;
    d.sx = size * (0.7f + Rand() * 0.7f);
    d.sz = size * (0.7f + Rand() * 0.7f);
    d.life = pool ? 60.0f : 40.0f;
    d.grow = pool ? 3.0f : 0.0f;
    if (bloodDecals_.size() < kMax) {
        bloodDecals_.push_back(d);
    } else {
        bloodDecals_[bloodDecalHead_] = d;
        bloodDecalHead_ = (bloodDecalHead_ + 1) % kMax;
    }
}

void Game::UpdateBlood(float dt) {
    for (BloodDecal& d : bloodDecals_) {
        d.life -= dt;
        if (d.grow > 0.0f) {
            d.grow -= dt;
            d.sx += dt * 0.22f;
            d.sz += dt * 0.22f;
        }
    }
    for (size_t i = 0; i < drops_.size();) {
        BloodDrop& d = drops_[i];
        d.life -= dt;
        d.v.y -= 11.0f * dt;
        d.p.x += d.v.x * dt;
        d.p.y += d.v.y * dt;
        d.p.z += d.v.z * dt;
        bool gone = d.life <= 0.0f;
        if (!gone && d.p.y <= 0.0f) {
            AddBloodDecal({d.p.x, 0.0f, d.p.z}, 1, 1.0f, 0.04f + d.size * 3.0f, false);
            gone = true;
        }
        if (!gone && d.p.y < 6.0f) {
            for (const Aabb& b : map_.solids) {
                if (d.p.x < b.x0 || d.p.x > b.x1 || d.p.y < b.y0 || d.p.y > b.y1 || d.p.z < b.z0 || d.p.z > b.z1) continue;
                const float dist[6] = {d.p.x - b.x0, b.x1 - d.p.x, d.p.y - b.y0, b.y1 - d.p.y, d.p.z - b.z0, b.z1 - d.p.z};
                int best = 0;
                for (int k = 1; k < 6; ++k)
                    if (dist[k] < dist[best]) best = k;
                const int axis = best / 2;
                const float sign = (best % 2) ? 1.0f : -1.0f;
                Float3 q = d.p;
                float* c[3] = {&q.x, &q.y, &q.z};
                *c[axis] = (sign > 0 ? (axis == 0 ? b.x1 : axis == 1 ? b.y1 : b.z1) : (axis == 0 ? b.x0 : axis == 1 ? b.y0 : b.z0));
                AddBloodDecal(q, axis, sign, 0.03f + d.size * 2.5f, false);
                gone = true;
                break;
            }
        }
        if (gone) {
            drops_[i] = drops_.back();
            drops_.pop_back();
        } else {
            ++i;
        }
    }
}

BotPoseIn Game::PoseOf(const Bot& b, bool lod) const {
    BotPoseIn p;
    p.phase = b.phase;
    p.speed = b.speed;
    p.aim = b.aimT;
    p.flinch = b.flinch;
    p.team = b.team;
    p.lod = lod;
    return p;
}

void Game::AddWound(Bot& b, Float3 world) {
    const float c = std::cos(b.yaw), s = std::sin(b.yaw);
    const float ox = world.x - b.x, oz = world.z - b.z;
    const Float3 local{ox * c - oz * s, world.y, ox * s + oz * c};
    BotRig rig;
    BuildBot(PoseOf(b, false), rig);
    int idx = -1;
    Float3 unit{};
    if (!LocateOnBot(rig, local, idx, unit)) return;
    Wound w;
    w.seg = rig.boxes[static_cast<size_t>(idx)].seg;
    w.k = 0;
    for (int i = 0; i < idx; ++i)
        if (rig.boxes[static_cast<size_t>(i)].seg == w.seg) ++w.k;
    w.unit = unit;
    w.size = 0.30f + Rand() * 0.25f;
    if (b.wounds.size() >= 14) b.wounds.erase(b.wounds.begin());
    b.wounds.push_back(w);
}

void Game::AddSplats(int n) {
    if (!cfg_.blood) return;
    for (int i = 0; i < n; ++i) {
        if (splats_.size() >= 22) splats_.erase(splats_.begin());
        ScreenSplat s;
        s.x = 0.08f + Rand() * 0.84f;
        s.y = 0.08f + Rand() * 0.6f;
        s.size = 0.03f + Rand() * 0.07f;
        s.maxLife = s.life = 6.0f + Rand() * 5.0f;
        s.drip = 0.004f + Rand() * 0.010f;
        splats_.push_back(s);
    }
}

// ------------------------------------------------------------------ combat

void Game::CastBullet(Float3 o, Float3 d, int damage, float range, bool decals) {
    float bestT = range;
    enum { kNone, kStatic, kBot } kind = kNone;
    RayHit sh, h;
    int botIdx = -1;
    float mult = 1.0f;

    for (const Aabb& b : map_.solids)
        if (RayAabb(o, d, b, bestT, h) && h.t < bestT) {
            bestT = h.t;
            kind = kStatic;
            sh = h;
        }
    if (d.y < -1e-5f && o.y > 0.0f) {  // ground plane
        const float t = -o.y / d.y;
        if (t < bestT) {
            bestT = t;
            kind = kStatic;
            sh.t = t;
            sh.axis = 1;
            sh.sign = 1.0f;
        }
    }
    for (size_t i = 0; i < bots_.size(); ++i) {
        const Bot& b = bots_[i];
        if (!b.alive) continue;
        const float c = std::cos(b.yaw), s = std::sin(b.yaw);
        const float ox = o.x - b.x, oz = o.z - b.z;
        const Float3 lo{ox * c - oz * s, o.y, ox * s + oz * c};      // world -> bot local (inverse of RotationY)
        const Float3 ld{d.x * c - d.z * s, d.y, d.x * s + d.z * c};
        for (const Part& p : kParts)
            if (RayAabb(lo, ld, p.a, bestT, h) && h.t < bestT) {
                bestT = h.t;
                kind = kBot;
                botIdx = static_cast<int>(i);
                mult = p.mult;
            }
    }

    const Float3 hitP{o.x + d.x * bestT, o.y + d.y * bestT, o.z + d.z * bestT};
    if (kind == kStatic) {
        if (decals) AddDecal(hitP, sh.axis, sh.sign);
    } else if (kind == kBot) {
        Bot& b = bots_[static_cast<size_t>(botIdx)];
        const int dmg = static_cast<int>(static_cast<float>(damage) * mult);
        b.hp -= dmg;
        b.alert = 4.0f;
        b.hitFlash = 0.12f;
        b.flinch = 1.0f;
        hitMarker_ = 0.18f;
        lastKill_ = false;
        const bool head = mult >= 4.0f;
        Emit(b.hp <= 0 ? Snd::Kill : Snd::Hit);
        Emit(Snd::Splat, 0.7f);
        // wound, spray out of the back and a little back toward the shooter
        AddWound(b, hitP);
        const int n = 8 + dmg / 5 + (head ? 14 : 0);
        SpawnBlood(hitP, d, n, head ? 6.5f : 4.5f, 1.3f);
        SpawnBlood(hitP, {-d.x, -d.y, -d.z}, n / 3, 1.8f, 0.8f);
        if (b.hp <= 0) {
            b.alive = false;
            b.deadT = 0;
            b.fall = 0;
            b.speed = 0;
            const float fx = std::sin(b.yaw), fz = std::cos(b.yaw);
            b.fallDir = (d.x * fx + d.z * fz) > 0.0f ? 1.0f : -1.0f;  // shot from behind: falls forward
            b.x += d.x * 0.12f;
            b.z += d.z * 0.12f;
            ++kills_;
            money_ += 300;
            hitMarker_ = 0.35f;
            lastKill_ = true;
            SpawnBlood(hitP, d, head ? 40 : 24, head ? 7.0f : 5.0f, 1.8f);
            AddBloodDecal({b.x, 0.0f, b.z}, 1, 1.0f, 0.35f, true);
            trauma_ = std::min(1.0f, trauma_ + 0.1f);
            char buf[48];
            std::snprintf(buf, sizeof(buf), head ? "HEADSHOT! BOT %d +$300" : "BOT %d ELIMINATED +$300", b.id);
            PushFeed(buf);
        }
    }
}

void Game::Fire() {
    WeaponInstance& w = slots_[cur_];
    const WeaponStats& st = *w.st;
    --w.ammo;
    fireCd_ = 60.0f / static_cast<float>(st.rpm);
    const float adsCut = 1.0f - 0.55f * SmoothStep(adsT_);

    float spread = st.spread + speedFrac_ * (st.pellets > 1 ? 0.6f : 2.4f) + (body_.onGround ? 0.0f : 3.5f) + bloom_;
    if (st.damage >= 80) spread += speedFrac_ * 5.0f;  // snipers are inaccurate on the move
    spread *= adsCut;
    for (int i = 0; i < st.pellets; ++i) CastBullet(Eye(), ConeDir(spread), st.damage, 90.0f, true);
    const int si = StatsIndex(&st);
    Emit(si <= 5 ? Snd::Pistol : si <= 10 ? Snd::Smg : si <= 16 ? Snd::Rifle : si <= 19 ? Snd::Sniper : si <= 22 ? Snd::Shotgun : Snd::Lmg);

    // recoil: climbs while the trigger is held, with a drifting side pattern
    sinceShot_ = 0.0f;
    const float climb = 1.0f + std::min(recoilShots_, 10) * 0.06f;
    const float kick = st.kick * climb * (1.0f - 0.35f * SmoothStep(adsT_));
    ++recoilShots_;
    bloom_ = std::min(bloom_ + st.kick * 0.3f, 3.0f);
    punch_ = std::min(punch_ + kick * kDeg, 14.0f * kDeg);
    const float pattern = std::sin(static_cast<float>(recoilShots_) * 1.3f);
    punchYaw_ += (pattern * 0.45f + (Rand() - 0.5f) * 0.55f) * kick * 0.6f * kDeg;
    trauma_ = std::min(1.0f, trauma_ + 0.05f + st.kick * 0.012f);
    kickAnim_ = 1.0f;
    kickZ_ = std::min(1.0f, kickZ_ + 0.6f);
    flash_ = 0.05f;
}

void Game::Melee() {
    fireCd_ = 60.0f / static_cast<float>(slots_[cur_].st->rpm);
    meleeAnim_ = 1.0f;
    Emit(Snd::Knife);
    CastBullet(Eye(), AimDir(), slots_[cur_].st->damage, 1.9f, false);
}

void Game::DamagePlayer(int amount, float sourceAngle) {
    if (!alive_) return;
    if (armor_ > 0) {  // vest takes half of the damage
        const int absorbed = std::min(armor_, amount / 2);
        armor_ -= absorbed;
        amount -= absorbed;
    }
    hp_ -= amount;
    hurt_ = 0.6f;
    trauma_ = std::min(1.0f, trauma_ + 0.3f + static_cast<float>(amount) * 0.01f);
    Emit(Snd::Hurt, 0.9f);
    Emit(Snd::Splat, 0.8f);
    AddSplats(1 + amount / 5);
    HitDir* slot = &hitDirs_[0];
    for (HitDir& h : hitDirs_)
        if (h.life < slot->life) slot = &h;
    slot->angle = sourceAngle;
    slot->life = 1.6f;
    if (hp_ > 0 && hp_ < 65 && Rand() < 0.7f) bleed_ = 9.0f;
    if (hp_ <= 0) {
        hp_ = 0;
        alive_ = false;
        deadT_ = 0;
        ++deaths_;
        reloading_ = false;
        bleed_ = 0;
        PushFeed("YOU WERE ELIMINATED");
    }
}

void Game::BotShoot(Bot& b, float dist) {
    Emit(Snd::BotShot, std::clamp(1.1f - dist / 38.0f, 0.15f, 1.0f));
    const float chance = std::clamp(0.75f - dist * 0.022f, 0.12f, 0.65f);
    // a near miss still rattles the camera
    if (dist < 20.0f) trauma_ = std::min(1.0f, trauma_ + 0.03f);
    if (Rand() < chance) {
        const float toBot = std::atan2(b.x - body_.x, b.z - body_.z);
        float rel = toBot - yaw_;
        while (rel > gm::kPi) rel -= 2.0f * gm::kPi;
        while (rel < -gm::kPi) rel += 2.0f * gm::kPi;
        DamagePlayer(5 + static_cast<int>(Rand() * 5.0f), rel);
    }
}

void Game::UpdateBots(float dt) {
    const Float3 pe = Eye();
    for (Bot& b : bots_) {
        b.flinch = std::max(0.0f, b.flinch - dt * 4.5f);
        if (!b.alive) {
            b.deadT += dt;
            b.fall = std::min(1.0f, b.fall + dt / 0.55f);
            if (b.deadT > 8.5f) {
                b.alive = true;
                b.hp = 100;
                b.x = b.homeX;
                b.z = b.homeZ;
                b.wp = 0;
                b.dir = 1;
                b.alert = 0;
                b.fall = 0;
                b.aimT = 0;
                b.wounds.clear();
            }
            continue;
        }
        b.flash -= dt;
        b.hitFlash -= dt;
        b.shootCd -= dt;
        b.alert -= dt;

        const float px = b.x, pz = b.z;
        const float dx = pe.x - b.x, dz = pe.z - b.z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        const float toPlayer = std::atan2(dx, dz);
        float diff = toPlayer - b.yaw;
        while (diff > gm::kPi) diff -= 2.0f * gm::kPi;
        while (diff < -gm::kPi) diff += 2.0f * gm::kPi;

        bool sees = false;
        if (alive_ && dist < 35.0f && (b.alert > 0.0f || std::fabs(diff) < 1.4f))
            sees = LineOfSight(map_.solids, {b.x, 1.55f, b.z}, {pe.x, pe.y - 0.1f, pe.z});

        if (sees) {
            b.alert = 3.0f;
            const float step = 5.0f * dt;
            b.yaw += std::clamp(diff, -step, step);
            b.aim += dt;
            b.aimT = Approach(b.aimT, 1.0f, dt * 5.0f);
            if (b.aim > 0.45f && b.shootCd <= 0.0f) {
                b.shootCd = 0.5f;
                b.flash = 0.06f;
                BotShoot(b, dist);
            }
        } else {
            b.aim = 0.0f;
            b.aimT = Approach(b.aimT, b.alert > 0.0f ? 0.6f : 0.0f, dt * 2.0f);
            if (b.path >= 0 && b.path < static_cast<int>(map_.patrols.size())) {
                const auto& pts = map_.patrols[static_cast<size_t>(b.path)].points;
                const Float3& t = pts[static_cast<size_t>(b.wp)];
                const float tx = t.x - b.x, tz = t.z - b.z;
                const float td = std::sqrt(tx * tx + tz * tz);
                if (td < 0.3f) {
                    int next = b.wp + b.dir;
                    if (next < 0 || next >= static_cast<int>(pts.size())) {
                        b.dir = -b.dir;
                        next = b.wp + b.dir;
                    }
                    b.wp = std::clamp(next, 0, static_cast<int>(pts.size()) - 1);
                } else {
                    float want = std::atan2(tx, tz) - b.yaw;
                    while (want > gm::kPi) want -= 2.0f * gm::kPi;
                    while (want < -gm::kPi) want += 2.0f * gm::kPi;
                    const float step = 4.0f * dt;
                    b.yaw += std::clamp(want, -step, step);
                    if (std::fabs(want) < 0.6f) {
                        b.x += std::sin(b.yaw) * 2.2f * dt;
                        b.z += std::cos(b.yaw) * 2.2f * dt;
                    }
                }
            }
        }

        // animation state from the real movement
        const float moved = std::sqrt((b.x - px) * (b.x - px) + (b.z - pz) * (b.z - pz));
        const float v = dt > 0.0f ? moved / dt : 0.0f;
        b.speed += (v - b.speed) * std::min(1.0f, dt * 8.0f);
        if (b.speed > 0.15f) {
            const float amp = std::max(0.30f * std::clamp(b.speed / 2.4f, 0.0f, 1.2f), 0.05f);
            b.phase += dt * 1.885f * b.speed / amp;
            if (b.phase > 2.0f * gm::kPi * 8.0f) b.phase -= 2.0f * gm::kPi * 8.0f;
        }
        b.bleedT -= dt;
        if (b.hp < 60 && b.bleedT <= 0.0f) {  // wounded bots drip
            b.bleedT = 0.7f;
            AddBloodDecal({b.x, 0.0f, b.z}, 1, 1.0f, 0.04f + 0.02f * Rand(), false);
        }
    }
}

// ------------------------------------------------------------------ economy

void Game::Buy(int item) {
    if (!alive_) return;
    if (!InBuyZone()) {
        PushFeed("BUY ONLY IN THE SPAWN AREA");
        return;
    }
    if (item == kBuyArmor) {
        if (armor_ >= 100) return;
        if (money_ < kArmorPrice) {
            PushFeed("NOT ENOUGH MONEY");
            return;
        }
        money_ -= kArmorPrice;
        armor_ = 100;
        PushFeed("BOUGHT KEVLAR VEST");
        Emit(Snd::Buy);
        return;
    }
    if (item <= 0 || item >= static_cast<int>(kWeaponStatsCount)) return;
    const WeaponStats& st = kWeaponStats[item];
    if (slots_[st.slot].st == &st) return;  // already carrying it
    if (money_ < st.price) {
        PushFeed("NOT ENOUGH MONEY");
        return;
    }
    money_ -= st.price;
    slots_[st.slot] = {&st, st.mag, st.reserve};
    char buf[48];
    std::snprintf(buf, sizeof(buf), "BOUGHT %s", WeaponName(st));
    PushFeed(buf);
    Emit(Snd::Buy);
    cur_ = -1;
    Select(st.slot);
}

void Game::HandleMenuTap(float x, float y) {
    const MenuLayout m = BuyMenuLayout(screenW_, screenH_);
    if (m.close.Hit(x, y) || !m.panel.Hit(x, y)) {
        menuOpen_ = false;
        return;
    }
    for (int i = 0; i < kMenuTabs; ++i)
        if (m.tabs[i].Hit(x, y)) menuTab_ = i;
    for (int i = 0; i < kMenuItems; ++i)
        if (m.items[i].Hit(x, y)) {
            const int item = BuyMenuItem(menuTab_, i);
            if (item != -1) Buy(item);
        }
}

void Game::HandlePauseTap(float x, float y) {
    if (screen_ == 1) {
        const PauseLayout m = PauseMenuLayout(screenW_, screenH_);
        for (int i = 0; i < kPauseButtons; ++i) {
            if (!m.buttons[i].Hit(x, y)) continue;
            if (i == 0) screen_ = 0;
            else if (i == 1) screen_ = 2;
            else if (i == 2) Reset();
            else quit_ = true;
        }
    } else if (screen_ == 2) {
        const SettingsLayout m = SettingsMenuLayout(screenW_, screenH_);
        if (m.back.Hit(x, y)) {
            screen_ = 1;
            return;
        }
        for (int i = 0; i < kSettingRows; ++i) {
            if (m.minus[i].Hit(x, y)) {
                AdjustSetting(cfg_, i, -1);
                cfgDirty_ = true;
            } else if (m.plus[i].Hit(x, y)) {
                AdjustSetting(cfg_, i, +1);
                cfgDirty_ = true;
            }
        }
    }
}

int Game::FindNearbyPickup() const {
    int best = -1;
    float bestD = 2.2f * 2.2f;
    for (size_t i = 0; i < pickups_.size(); ++i) {
        const Pickup& p = pickups_[i];
        if (!p.present) continue;
        const float dx = p.pos.x - body_.x, dz = p.pos.z - body_.z;
        const float d = dx * dx + dz * dz;
        if (d < bestD && std::fabs(p.pos.y - (body_.y + 1.0f)) < 1.6f) {
            bestD = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void Game::TakePickup(int i) {
    Pickup& p = pickups_[static_cast<size_t>(i)];
    if (!p.present || !p.w.st) return;
    const int slot = p.w.st->slot;
    const WeaponStats* taken = p.w.st;
    if (slots_[slot].st) {
        std::swap(slots_[slot], p.w);  // swap with what we hold: the old weapon stays on the table
    } else {
        slots_[slot] = p.w;
        p.present = false;
        p.respawn = 10.0f;
    }
    char buf[48];
    std::snprintf(buf, sizeof(buf), "PICKED UP %s", WeaponName(*taken));
    PushFeed(buf);
    cur_ = -1;  // force the switch animation even when the slot is the same
    Select(slot);
    Emit(Snd::Pickup);
}

// ------------------------------------------------------------------ camera

void Game::UpdateCamera(float dt, float stepSpeed) {
    const float shake = cfg_.shake * (cfg_.bodycam ? 1.0f : 0.7f);
    const float adsDamp = 1.0f - 0.7f * SmoothStep(adsT_);
    const float sp = std::min(stepSpeed / 6.0f, 1.2f);
    const bool limp = hp_ < 35 && alive_;
    float amp = 0.042f * sp * shake * adsDamp * (1.0f + 0.5f * sprintT_);
    if (limp) amp *= 1.0f + 0.9f * (0.5f + 0.5f * std::sin(bobPhase_));
    camY_ = -0.5f * amp * std::cos(2.0f * bobPhase_);
    camX_ = 0.5f * amp * std::sin(bobPhase_);
    float roll = std::sin(bobPhase_) * 0.011f * sp * shake * adsDamp;
    if (limp) roll += 0.012f * std::sin(bobPhase_ * 0.5f);

    // breathing and the wander of a chest-mounted camera
    const float breath = (cfg_.bodycam ? 1.6f : 0.8f) * shake * adsDamp;
    float yawOff = 0.0016f * breath * std::sin(time_ * 0.9f) + 0.0022f * breath * Noise(time_ * 1.1f, 1.0f);
    float pitchOff = 0.0022f * breath * std::sin(time_ * 1.7f) + 0.0016f * breath * Noise(time_ * 1.3f, 5.0f);

    // trauma shake: shots, hits and landings
    trauma_ = std::max(0.0f, trauma_ - dt * 1.5f);
    const float t2 = trauma_ * trauma_ * shake * (1.0f - 0.4f * SmoothStep(adsT_));
    yawOff += t2 * 0.040f * Noise(time_ * 19.0f, 2.0f);
    pitchOff += t2 * 0.032f * Noise(time_ * 17.0f, 7.0f);
    roll += t2 * 0.060f * Noise(time_ * 13.0f, 11.0f);

    if (!alive_) roll += std::min(deadT_ * 0.6f, 0.75f);
    camYaw_ = yawOff;
    camPitch_ = pitchOff;
    camRoll_ = roll;
}

Float3 Game::CamEye() const {
    const Float3 e = Eye();
    const Float3 f = ViewDir();
    const Float3 right = gm::Normalize(gm::Cross({0, 1, 0}, f));
    return {e.x + right.x * camX_, e.y + camY_, e.z + right.z * camX_};
}

// ------------------------------------------------------------------ update

void Game::Update(float dt, InputState& in) {
    lastIn_ = in;

    // ---- pause menu ----
    if (in.pauseEdge) {
        if (screen_ == 0) {
            screen_ = 1;
            menuOpen_ = false;
        } else if (screen_ == 1) {
            screen_ = 0;
        } else {
            screen_ = 1;
        }
    }
    if (screen_ != 0) {
        if (in.tap) HandlePauseTap(in.tapX, in.tapY);
        in.fireEdge = in.reloadEdge = in.useEdge = in.buyEdge = in.tap = in.aimEdge = in.pauseEdge = false;
        in.selectEdge = -1;
        return;
    }

    time_ += dt;
    hitMarker_ = std::max(0.0f, hitMarker_ - dt);
    hurt_ = std::max(0.0f, hurt_ - dt);
    flash_ = std::max(0.0f, flash_ - dt);
    kickAnim_ = std::max(0.0f, kickAnim_ - dt * 9.0f);
    kickZ_ = std::max(0.0f, kickZ_ - dt * 7.0f);
    meleeAnim_ = std::max(0.0f, meleeAnim_ - dt * 3.2f);
    switchAnim_ = std::max(0.0f, switchAnim_ - dt * 3.0f);
    fireCd_ = std::max(0.0f, fireCd_ - dt);
    sinceShot_ += dt;
    if (sinceShot_ > 0.30f) recoilShots_ = 0;
    for (FeedLine& f : feed_) f.life = std::max(0.0f, f.life - dt);
    for (Decal& d : decals_) d.life -= dt;
    for (HitDir& h : hitDirs_) h.life = std::max(0.0f, h.life - dt);
    for (size_t i = 0; i < splats_.size();) {
        ScreenSplat& s = splats_[i];
        s.life -= dt;
        s.y += s.drip * dt;
        if (s.life <= 0.0f) {
            splats_[i] = splats_.back();
            splats_.pop_back();
        } else {
            ++i;
        }
    }
    heartPulse_ = std::max(0.0f, heartPulse_ - dt * 2.5f);
    for (Pickup& p : pickups_)
        if (!p.present && (p.respawn -= dt) <= 0.0f) {
            p.present = true;
            p.w = p.home;
        }

    UpdateBots(dt);
    UpdateBlood(dt);

    // look speed (for the weapon sway): smoothed rate of the yaw / pitch the player applied
    {
        const float k = std::min(1.0f, dt * 14.0f);
        lookVY_ += (yawAcc_ / std::max(dt, 1e-4f) - lookVY_) * k;
        lookVP_ += (pitchAcc_ / std::max(dt, 1e-4f) - lookVP_) * k;
        yawAcc_ = pitchAcc_ = 0.0f;
        // the weapon lags behind the turning view and leans into the turn
        const float ads = SmoothStep(adsT_);
        const float tx = std::clamp(-lookVY_ * 0.016f, -0.07f, 0.07f) * (1.0f - 0.7f * ads);
        const float ty = std::clamp(-lookVP_ * 0.014f, -0.05f, 0.05f) * (1.0f - 0.7f * ads);
        const float sk = std::min(1.0f, dt * 9.0f);
        swayX_ += (tx - swayX_) * sk;
        swayY_ += (ty - swayY_) * sk;
        swayRoll_ += (-swayX_ * 1.6f - swayRoll_) * sk;
    }

    if (!alive_) {
        deadT_ += dt;
        eyeY_ = std::max(0.35f, eyeY_ - dt * 2.4f);
        velX_ = velZ_ = 0;
        adsT_ = std::max(0.0f, adsT_ - dt * 4.0f);
        scoped_ = 0;
        UpdateCamera(dt, 0.0f);
        if (deadT_ > 2.5f) Respawn();
        in.fireEdge = in.reloadEdge = in.useEdge = in.buyEdge = in.tap = in.aimEdge = in.pauseEdge = false;
        in.selectEdge = -1;
        return;
    }

    // ---- buy menu ----
    if (in.buyEdge) menuOpen_ = !menuOpen_;
    if (in.tap && menuOpen_) HandleMenuTap(in.tapX, in.tapY);
    if (menuOpen_) {
        in.moveX = in.moveZ = 0;
        in.fireHeld = in.fireEdge = in.reloadEdge = in.useEdge = in.jumpHeld = in.aimHeld = in.aimEdge = false;
        in.selectEdge = -1;
    }

    const WeaponStats& st = *slots_[cur_].st;
    const int curIdx = StatsIndex(&st);

    // ---- sprint, aim ----
    const float inLen = std::sqrt(in.moveX * in.moveX + in.moveZ * in.moveZ);
    sprintBlock_ = std::max(0.0f, sprintBlock_ - dt);
    if (in.fireHeld || in.fireEdge || in.aimHeld || reloading_) sprintBlock_ = 0.35f;
    const bool sprinting = body_.onGround && inLen > 0.93f && in.moveZ > 0.4f && sprintBlock_ <= 0.0f && adsT_ < 0.2f;
    sprintT_ += (((sprinting) ? 1.0f : 0.0f) - sprintT_) * std::min(1.0f, dt * 7.0f);

    bool aimWant = false;
    if (cfg_.toggleAim) {
        if (in.aimEdge) adsToggle_ = !adsToggle_;
        aimWant = adsToggle_;
    } else {
        aimWant = in.aimHeld;
    }
    if (st.melee || reloading_ || sprinting || switchAnim_ > 0.6f) {
        aimWant = false;
        adsToggle_ = false;
    }
    {
        const float adsTime = curIdx <= 5 ? 0.14f : curIdx <= 10 ? 0.17f : curIdx <= 16 ? 0.22f : curIdx <= 19 ? 0.32f : curIdx <= 22 ? 0.20f : 0.30f;
        adsT_ = Approach(adsT_, aimWant ? 1.0f : 0.0f, dt / adsTime);
        scoped_ = (curIdx >= 17 && curIdx <= 19) ? adsT_ : 0.0f;
    }

    // ---- movement with inertia ----
    {
        float target = 0.0f;
        if (inLen > 0.05f) {
            if (sprinting) target = 6.3f * st.speed;
            else target = 4.4f * st.speed * std::min(1.0f, inLen / 0.93f);
            target *= 1.0f - 0.45f * SmoothStep(adsT_);
            if (hp_ < 35) target *= 0.8f;
        }
        float dirX = 0.0f, dirZ = 0.0f;
        if (inLen > 0.05f) {
            const float mx = in.moveX / std::max(inLen, 1.0f), mz = in.moveZ / std::max(inLen, 1.0f);
            const float s = std::sin(yaw_), c = std::cos(yaw_);
            const float l = std::sqrt(mx * mx + mz * mz);
            dirX = (mz * s + mx * c) / std::max(l, 1e-4f);
            dirZ = (mz * c - mx * s) / std::max(l, 1e-4f);
        }
        const float wantX = dirX * target, wantZ = dirZ * target;
        const float accel = body_.onGround ? (target > 0.0f ? 34.0f : 42.0f) : 4.0f;
        float ax = wantX - velX_, az = wantZ - velZ_;
        const float al = std::sqrt(ax * ax + az * az), maxStep = accel * dt;
        if (al > maxStep) {
            ax *= maxStep / al;
            az *= maxStep / al;
        }
        velX_ += ax;
        velZ_ += az;

        const bool wasGround = body_.onGround;
        const float vyBefore = body_.vy;
        MoveBody(body_, map_.solids, dt, velX_, velZ_, in.jumpHeld);
        if (!wasGround && body_.onGround && vyBefore < -3.5f) {  // landing thud
            landDip_ = std::min(0.14f, -vyBefore * 0.011f);
            trauma_ = std::min(1.0f, trauma_ + std::min(0.35f, -vyBefore * 0.02f));
            Emit(Snd::Land, std::min(1.0f, -vyBefore * 0.12f));
        }
    }
    speedMs_ = std::sqrt(velX_ * velX_ + velZ_ * velZ_);
    speedFrac_ = std::min(1.0f, speedMs_ / 5.4f);

    // eye height follows the body smoothly (stairs, landings) instead of snapping
    {
        landDip_ = std::max(0.0f, landDip_ - dt * 0.35f);
        landDip_ *= std::max(0.0f, 1.0f - dt * 6.0f);
        const float target = body_.y + kEyeHeight - landDip_;
        if (body_.onGround && std::fabs(target - eyeY_) < 1.2f) eyeY_ += (target - eyeY_) * std::min(1.0f, dt * 16.0f);
        else eyeY_ = target;
    }

    // footsteps follow the walk cycle
    if (body_.onGround && speedMs_ > 0.6f) {
        bobPhase_ += dt * speedMs_ * gm::kPi / 1.05f;
        const int idx = static_cast<int>(std::floor(bobPhase_ / gm::kPi));
        if (idx != lastStepIdx_) {
            lastStepIdx_ = idx;
            Emit(Snd::Step, speedMs_ < 2.6f ? 0.35f : (sprinting ? 1.0f : 0.7f));
        }
    }
    if (bobPhase_ > gm::kPi * 400.0f) {
        bobPhase_ -= gm::kPi * 400.0f;
        lastStepIdx_ -= 400;
    }
    UpdateCamera(dt, body_.onGround ? speedMs_ : 0.0f);

    // view punch settles back, accuracy bloom recovers
    punch_ -= punch_ * std::min(1.0f, dt * 6.0f);
    punchYaw_ -= punchYaw_ * std::min(1.0f, dt * 6.0f);
    bloom_ = std::max(0.0f, bloom_ - dt * 2.5f);
    spreadNow_ = (st.spread + speedFrac_ * (st.pellets > 1 ? 0.6f : 2.4f) + (body_.onGround ? 0.0f : 3.5f) + bloom_) *
                 (1.0f - 0.55f * SmoothStep(adsT_));

    // ---- wounds ----
    if (bleed_ > 0.0f) {
        bleed_ -= dt;
        bleedTick_ += dt;
        if (bleedTick_ > 1.4f) {
            bleedTick_ = 0.0f;
            if (hp_ > 12) --hp_;
            AddBloodDecal({body_.x, body_.y, body_.z}, 1, 1.0f, 0.05f, false);
            AddSplats(1);
        }
    }
    if (hp_ < 35) {
        heartT_ -= dt;
        if (heartT_ <= 0.0f) {
            heartT_ = 0.55f + static_cast<float>(hp_) * 0.014f;
            heartPulse_ = 1.0f;
            Emit(Snd::Heart, 0.8f);
        }
    }

    // ---- weapon handling ----
    if (in.selectEdge >= 0) Select(in.selectEdge);

    nearby_ = FindNearbyPickup();
    nearbyName_[0] = 0;
    if (nearby_ >= 0) {
        std::snprintf(nearbyName_, sizeof(nearbyName_), "%s", WeaponName(*pickups_[static_cast<size_t>(nearby_)].w.st));
        if (in.useEdge) TakePickup(nearby_);
    }

    if (in.reloadEdge) StartReload();
    if (reloading_ && (reloadT_ -= dt) <= 0.0f) FinishReload();

    WeaponInstance& w = slots_[cur_];
    const WeaponStats& cs = *w.st;
    if (in.fireEdge) fireBuf_ = 0.15f;
    else fireBuf_ = std::max(0.0f, fireBuf_ - dt);
    const bool want = (cs.automatic || cs.melee) ? in.fireHeld : fireBuf_ > 0.0f;
    if (want && fireCd_ <= 0.0f && !reloading_ && switchAnim_ < 0.6f && sprintT_ < 0.45f) {
        if (cs.melee) {
            Melee();
        } else if (w.ammo > 0) {
            Fire();
            fireBuf_ = 0.0f;
        } else if (w.reserve > 0) {
            StartReload();
        } else {
            fireCd_ = 0.25f;
            Emit(Snd::Empty);
        }
    }

    in.fireEdge = in.reloadEdge = in.useEdge = in.buyEdge = in.tap = in.aimEdge = in.pauseEdge = false;
    in.selectEdge = -1;
}

}  // namespace game
