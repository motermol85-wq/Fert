#include "game/Game.h"
#include "game/Gore.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

#include "content/Content.h"
#include "game/Hud.h"
#include "game/Posters.h"
#include "game/Vehicles.h"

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
    {{-0.24f, 0.88f, -0.15f, 0.24f, 1.44f, 0.15f}, 1.00f},   // torso
    {{-0.13f, 1.58f, -0.13f, 0.13f, 1.81f, 0.13f}, 4.00f},   // head
    {{-0.36f, 0.92f, -0.10f, -0.24f, 1.45f, 0.10f}, 0.75f},  // left arm
    {{0.24f, 0.92f, -0.10f, 0.36f, 1.45f, 0.10f}, 0.75f},    // right arm
    {{-0.075f, 1.44f, -0.075f, 0.075f, 1.58f, 0.09f}, 1.60f},  // neck
};
constexpr int kNeckPart = 6;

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
    sunBlockers_ = SunBlockers(map_);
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
    gibs_.clear();
    bloodDecals_.clear();
    bloodDecalHead_ = 0;
    splats_.clear();
    for (auto& h : hitDirs_) h = HitDir{};
    for (auto& f : feed_) f = FeedLine{};
    screen_ = 0;
    Respawn();

    InitSupplies();
    puffs_.clear();
    casings_.clear();
    ejectIn_ = 0.0f;
    ejectSeen_ = false;
    blastFlash_ = 0;
    fly_ = false;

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
        b.brave = Rand();
        bots_.push_back(b);
    }
    AddGuard();
    speechT_ = 0;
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
    crouchT_ = 0;
    crouchToggle_ = false;
    trauma_ = 0;
    bleed_ = bleedTick_ = heartT_ = heartPulse_ = 0;
    recoilShots_ = 0;
    sinceShot_ = 10;
    kickZ_ = 0;
    camRoll_ = camYaw_ = camPitch_ = camX_ = camY_ = 0;
    viewYawPrev_ = yaw_;
    viewPitchPrev_ = turnX_ = turnY_ = 0;
    splats_.clear();
    const WeaponStats* pistol = FindWeaponStats("sentinel_9");
    const WeaponStats* knife = FindWeaponStats("combat_knife");
    slots_[0] = {};
    slots_[1] = {pistol, pistol->mag, pistol->reserve};
    slots_[2] = {knife, 0, 0};
    cur_ = 1;
    reloading_ = false;
    fireCd_ = fireBuf_ = bloom_ = kickAnim_ = meleeAnim_ = flash_ = 0;
    knifeBlood_ = 0;
    meleeKind_ = 0;
    meleeHit_ = true;
    meleeIdle_ = 10;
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
        {  // split by moving part (mat = material + 8 * part + 32 * bevel)
            std::vector<render::MeshVertex> verts[4];
            std::vector<uint32_t> inds[4];
            std::vector<uint32_t> remap(wm.vertices.size(), 0);
            std::vector<uint8_t> partOf(wm.vertices.size(), 0);
            for (size_t v = 0; v < wm.vertices.size(); ++v) {
                render::MeshVertex mv = wm.vertices[v];
                const int code = static_cast<int>(mv.mat + 0.5f);
                const int part = (code / 8) % 4;
                mv.mat = static_cast<float>(code % 8 + (code >= 32 ? 8 : 0));
                partOf[v] = static_cast<uint8_t>(part);
                remap[v] = static_cast<uint32_t>(verts[part].size());
                verts[part].push_back(mv);
            }
            for (uint32_t k : wm.indices) inds[partOf[k]].push_back(remap[k]);
            for (int part = 0; part < 4; ++part) {
                if (inds[part].empty()) continue;
                const int h = r.CreateMesh(verts[part].data(), verts[part].size(), inds[part].data(), inds[part].size());
                if (part == 0) mi.handle = h;
                else mi.part[part - 1] = h;
            }
            if (!verts[1].empty()) {
                Float3 sum{};
                for (const render::MeshVertex& v : verts[1]) sum = {sum.x + v.p[0], sum.y + v.p[1], sum.z + v.p[2]};
                const float n = static_cast<float>(verts[1].size());
                mi.magPos = {sum.x / n, sum.y / n, sum.z / n};
            }
        }
        for (int k = 0; k < 3; ++k) mi.colors[k] = wm.colors[k];
        mi.muzzle = wm.muzzle;
        mi.ejector = wm.ejector;

        // sight line and handguard position, read from the geometry
        float topY = -1e9f, topZ = 0.0f, minY = 1e9f;
        mi.maxY = -1e9f;
        mi.minZ = 1e9f;
        mi.maxZ = -1e9f;
        mi.halfW = 0.0f;
        for (const render::MeshVertex& v : wm.vertices) {
            minY = std::min(minY, v.p[1]);
            mi.maxY = std::max(mi.maxY, v.p[1]);
            mi.minZ = std::min(mi.minZ, v.p[2]);
            mi.maxZ = std::max(mi.maxZ, v.p[2]);
            mi.halfW = std::max(mi.halfW, std::fabs(v.p[0]));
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
        float fb = 1e9f;  // lowest point of the cross section where the left hand holds the gun
        for (size_t k = 0; k + 2 < wm.indices.size(); k += 3)
            for (int e = 0; e < 3; ++e) {
                const float* a = wm.vertices[wm.indices[k + e]].p;
                const float* b = wm.vertices[wm.indices[k + (e + 1) % 3]].p;
                if ((a[2] - mi.foreZ) * (b[2] - mi.foreZ) > 0.0f || std::fabs(b[2] - a[2]) < 1e-6f) continue;
                fb = std::min(fb, a[1] + (b[1] - a[1]) * (mi.foreZ - a[2]) / (b[2] - a[2]));
            }
        mi.foreBottom = fb < 1e8f ? fb : -0.04f;
        // the plain model for guns that are held by others or lie on the ground
        if (load(std::string("weapons/") + kWeaponStats[i].id + "_lo.wmesh", bytes)) {
            WeaponMesh low;
            if (ParseWeaponMesh(bytes.data(), bytes.size(), low)) {
                for (render::MeshVertex& v : low.vertices) v.mat = static_cast<float>(static_cast<int>(v.mat + 0.5f) % 8);
                mi.low = r.CreateMesh(low.vertices.data(), low.vertices.size(), low.indices.data(), low.indices.size());
            }
        }
    }
    posterMeshes_.clear();
    {
        std::vector<render::MeshVertex> verts;
        std::vector<uint32_t> inds;
        for (int k = 0; k < 3; ++k) {
            BuildHeadGash(static_cast<uint32_t>(k + 1), verts, inds);
            gashMeshes_[k] = r.CreateMesh(verts.data(), verts.size(), inds.data(), inds.size());
        }
        BuildHalfBrain(verts, inds);
        brainMesh_ = r.CreateMesh(verts.data(), verts.size(), inds.data(), inds.size());
        BuildCasingMeshes(r);
    }
    {
        std::vector<render::MeshVertex> verts;
        std::vector<uint32_t> inds;
        std::vector<render::MeshVertex> glass;
        std::vector<uint32_t> glassInds;
        for (int k = 0; k < 4; ++k) {
            BuildVehicle(static_cast<VehicleKind>(k), verts, inds);
            SplitVehicleGlass(verts, inds, glass, glassInds);
            vehicleMeshes_[k] = r.CreateMesh(verts.data(), verts.size(), inds.data(), inds.size());
            vehicleGlass_[k] = glass.empty() ? -1 : r.CreateMesh(glass.data(), glass.size(), glassInds.data(), glassInds.size());
        }
    }
    {
        std::vector<render::MeshVertex> verts;
        std::vector<uint32_t> inds;
        for (const Poster& p : map_.posters) {
            BuildPoster(p, verts, inds);
            posterMeshes_.push_back(r.CreateMesh(verts.data(), verts.size(), inds.data(), inds.size()));
        }
    }

    // bot weapons
    const WeaponStats* t = FindWeaponStats("kodiak_7");
    const WeaponStats* sf = FindWeaponStats("eagle_4");
    botGunMesh_[0] = t ? StatsIndex(t) : -1;
    botGunMesh_[1] = sf ? StatsIndex(sf) : -1;

    BakeLevel(r);
}

// The level is a few merged meshes (one per colour and material) with one lightmap: sun shadows, ambient
// occlusion and lamps are ray traced once on the CPU, so they cost nothing while playing.
void Game::BakeLevel(render::IRenderer& r) {
    if (!level_) level_ = std::make_unique<LevelGeometry>(BuildLevelGeometry(map_));
    lightmapped_ = r.SetLightmap(level_->lightmap.data(), level_->width, level_->height);
    for (const LevelBatch& b : level_->batches) {
        StaticBatch sb;
        if (lightmapped_) {
            sb.handle = r.CreateMesh(b.vertices.data(), b.vertices.size(), b.indices.data(), b.indices.size());
        } else {  // without a lightmap `mat` selects a colour again
            std::vector<render::MeshVertex> plain = b.vertices;
            for (render::MeshVertex& v : plain) v.mat = 0.0f;
            sb.handle = r.CreateMesh(plain.data(), plain.size(), b.indices.data(), b.indices.size());
        }
        sb.color = b.color;
        sb.surface = b.surface;
        sb.lit = lightmapped_;
        if (sb.handle < 0) {  // backend without mesh support: draw the boxes one by one
            batches_.clear();
            lightmapped_ = false;
            break;
        }
        batches_.push_back(sb);
    }
}

float Game::SunAt(const Float3& p) const { return SunVisibility(sunBlockers_, p); }

// Indoors there is less sky light, lamps make up part of it.
float Game::AmbientAt(const Float3& p) const {
    float a = 1.0f;
    for (const auto& r : map_.interiors)
        if (p.x > r[0] && p.z > r[1] && p.x < r[2] && p.z < r[3] && p.y < 4.0f) a = 0.62f;
    float lamp = 0.0f;
    for (const Lamp& l : map_.lamps) {
        const float dx = l.pos.x - p.x, dy = l.pos.y - p.y, dz = l.pos.z - p.z;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 >= l.radius * l.radius) continue;
        const float k = 1.0f - std::sqrt(d2) / l.radius;
        lamp += l.power * k * k;
    }
    return a + std::min(0.6f, lamp);
}

void Game::Look(float dyaw, float dpitch) {
    if (!alive_ || screen_ != 0) return;
    const float ratio = std::clamp(WorldVfov() / std::max(cfg_.fov, 1.0f), 0.15f, 1.0f);
    const float k = cfg_.sens * ratio * (1.0f + (cfg_.adsSens - 1.0f) * adsT_);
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
    if (cctv_) return cctvDir_;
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
    const float aspect = cctv_ ? 16.0f / 9.0f : std::max(1.0f, screenW_ / std::max(screenH_, 1.0f));
    const float hHalf = std::atan(std::tan((cctv_ ? kCctvFov : WorldVfov()) * kDeg * 0.5f) * aspect) + 0.2f;
    const float ang = std::acos(std::clamp(c, -1.0f, 1.0f));
    return ang < hHalf + std::asin(std::min(1.0f, radius / d));
}

void Game::Select(int slot) {
    if (slot < 0 || slot > 2 || !slots_[slot].st) return;
    if (slot == cur_ && switchAnim_ <= 0.0f && time_ > 0.0f) return;
    cur_ = slot;
    reloading_ = false;
    switchAnim_ = 1.0f;
    drawFast_ = false;
    inspecting_ = false;
    inspectW_ = 0.0f;
    fireBuf_ = 0;
    fireCd_ = std::max(fireCd_, 0.30f);
    adsToggle_ = false;
    Emit(Snd::Draw, 0.8f);
}

float Game::DrawTime(const WeaponStats& st) {
    if (st.melee) return 0.65f;
    if (st.slot == 1) return 0.58f;
    const std::string_view id = st.id;
    const int i = static_cast<int>(&st - kWeaponStats);
    if (id == "longbow" || id == "osprey" || i == 23) return 0.95f;  // heavy
    if (i <= 10) return 0.66f;                                        // submachine guns
    return 0.76f;
}

float Game::InspectTime(const WeaponStats& st) { return st.melee ? 3.2f : (st.slot == 1 ? 3.0f : 3.6f); }

void Game::StartReload() {
    WeaponInstance& w = slots_[cur_];
    if (!w.st || w.st->melee || reloading_ || w.ammo >= w.st->mag || w.reserve <= 0) return;
    reloading_ = true;
    reloadEmpty_ = w.ammo <= 0;
    reloadT_ = w.st->reload;
    adsToggle_ = false;
    Emit(w.st->slot == 1 ? Snd::ReloadPistol : Snd::Reload);
    if (std::string_view(w.st->id) == "thumper")
        for (int i = w.ammo; i < w.st->mag; ++i) EjectCasing();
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
        if (drops_.size() >= 380) drops_.erase(drops_.begin());
        BloodDrop d;
        d.p = p;
        const float sp = speed * (0.35f + Rand() * 0.9f);
        d.v = {dir.x * sp + (Rand() - 0.5f) * spread * 2.0f, dir.y * sp + (Rand() - 0.2f) * spread * 1.6f + 0.4f,
               dir.z * sp + (Rand() - 0.5f) * spread * 2.0f};
        d.life = 1.8f;
        d.size = 0.014f + Rand() * Rand() * 0.05f;  // many small drops, a few fat ones
        const float k = Rand();
        d.col = k < 0.6f ? Float3{0.36f, 0.015f, 0.015f} : (k < 0.9f ? Float3{0.55f, 0.03f, 0.03f} : Float3{0.46f, 0.10f, 0.09f});
        drops_.push_back(d);
    }
}

// fine pink-red mist that hangs in the air for a moment
void Game::SpawnMist(Float3 p, Float3 dir, int count) {
    if (!cfg_.blood) return;
    for (int i = 0; i < count; ++i) {
        if (drops_.size() >= 380) drops_.erase(drops_.begin());
        BloodDrop d;
        d.p = p;
        const float sp = 2.0f + Rand() * 5.0f;
        d.v = {dir.x * sp + (Rand() - 0.5f) * 3.0f, dir.y * sp + (Rand() - 0.3f) * 3.0f + 0.3f, dir.z * sp + (Rand() - 0.5f) * 3.0f};
        d.life = 0.35f + Rand() * 0.35f;
        d.size = 0.007f + Rand() * 0.007f;
        d.mist = true;
        d.col = {0.55f, 0.07f, 0.06f};
        drops_.push_back(d);
    }
}

// flesh and bone fragments thrown out of a wound
void Game::SpawnChunks(Float3 p, Float3 dir, int count, bool brain) {
    if (!cfg_.blood) return;
    for (int i = 0; i < count; ++i) {
        if (drops_.size() >= 380) drops_.erase(drops_.begin());
        BloodDrop d;
        d.p = p;
        const float sp = 1.5f + Rand() * 4.0f;
        d.v = {dir.x * sp + (Rand() - 0.5f) * 3.0f, dir.y * sp + 1.5f + Rand() * 3.0f, dir.z * sp + (Rand() - 0.5f) * 3.0f};
        d.life = 10.0f;
        d.size = 0.025f + Rand() * 0.04f;
        d.chunk = true;
        const float k = Rand();
        d.col = k < 0.55f ? Float3{0.50f, 0.07f, 0.07f} : (k < 0.8f ? Float3{0.66f, 0.26f, 0.22f} : Float3{0.80f, 0.76f, 0.64f});
        if (brain && k < 0.35f) d.col = {0.74f, 0.46f, 0.46f};  // brain matter
        drops_.push_back(d);
    }
}

void Game::AddBloodDecal(Float3 p, int axis, float sign, float size, bool pool) {
    if (!cfg_.blood) return;
    constexpr size_t kMax = 180;
    BloodDecal d;
    d.pos = p;
    d.axis = axis;
    d.sign = sign;
    d.sx = size * (0.7f + Rand() * 0.7f);
    d.sz = size * (0.7f + Rand() * 0.7f);
    d.life = pool ? 70.0f : 45.0f;
    d.grow = pool ? 6.0f : 0.0f;
    if (axis != 1 && size > 0.05f) d.drip = 1.0f + Rand() * 1.6f;  // splashes on walls run down
    if (bloodDecals_.size() < kMax) {
        bloodDecals_.push_back(d);
    } else {
        bloodDecals_[bloodDecalHead_] = d;
        bloodDecalHead_ = (bloodDecalHead_ + 1) % kMax;
    }
}

void Game::BotRigOf(const Bot& b, bool lod, BotRig& rig) const {
    if (!b.rag.on) {
        BuildBot(PoseOf(b, lod), rig);
        return;
    }
    BotPoseIn p = b.rag.pose;
    p.lod = lod;
    p.backOpen = b.spine;
    BuildBot(p, rig);
    ApplyRagdoll(b.rag, BotPlace(b), rig);
}

// The back of the torso torn open down to the spine: by one sniper-class round, or by the fifth of any kind.
void Game::CheckSpine(Bot& b, Float3 dir, Float3 at, int damage, int part) {
    if (!cfg_.blood || b.spine || part != 2 || shotKind_ == kShotStab || shotKind_ == kShotSlash) return;
    BotRig rig;
    BotRigOf(b, false, rig);
    const Float3 fw{rig.neck.m[8], rig.neck.m[9], rig.neck.m[10]};  // the chest's forward axis, bot-local
    const float c = std::cos(b.yaw), s = std::sin(b.yaw);
    const Float3 wf{fw.x * c + fw.z * s, fw.y, -fw.x * s + fw.z * c};
    if (dir.x * wf.x + dir.y * wf.y + dir.z * wf.z < 0.35f) return;  // only from behind
    if (b.backShot != shotSeq_) {
        b.backShot = shotSeq_;
        ++b.backHits;
    }
    if (damage < 70 && b.backHits < 5) return;
    b.spine = true;
    SpawnBlood(at, {-dir.x, 0.25f, -dir.z}, 34, 5.0f, 1.5f);
    SpawnBlood(at, dir, 30, 7.0f, 1.8f);
    SpawnChunks(at, {-dir.x, 0.3f, -dir.z}, 10, false);
    SpawnMist(at, {-dir.x, 0.2f, -dir.z}, 22);
    BloodPuffs(at, {-dir.x, 0.2f, -dir.z}, 8, 0.9f);
    Emit(Snd::Splat, 1.0f);
}

void Game::StartBotRagdoll(Bot& b, Float3 vel, Float3 at) {
    if (b.rag.on) return;
    b.rag.pose = PoseOf(b, false);
    b.rag.pose.death = 0;
    b.rag.pose.writhe = 0;
    b.rag.pose.sit = 0;
    b.rag.pose.chair = b.rag.pose.hands = b.rag.pose.kneel = b.rag.pose.talk = 0;
    BotRig rig;
    // already posed (slumped on the floor, sitting, kneeling): the physics starts from that shape
    if (b.sit > 0.0f || b.guard) {
        BuildBot(PoseOf(b, false), rig);
        BotRig ref;
        BuildBot(b.rag.pose, ref);
        Ragdoll shape;
        StartRagdoll(shape, ref, BotPlace(b));  // stick lengths from the standing pose
        StartRagdoll(b.rag, rig, BotPlace(b));
        for (int i = 0; i < 40; ++i) b.rag.len[i] = shape.len[i];
    } else {
        BuildBot(b.rag.pose, rig);
        StartRagdoll(b.rag, rig, BotPlace(b));
    }
    constexpr float dt = 1.0f / 64.0f;
    PushRagdoll(b.rag, at, vel, dt);
    // knees give way in a random direction so the body never stays balanced on its feet
    const float a = Rand() * 2.0f * gm::kPi;
    for (int i : {static_cast<int>(kJKnL), static_cast<int>(kJKnR)}) {
        b.rag.q[i].x -= std::sin(a) * 1.3f * dt;
        b.rag.q[i].z -= std::cos(a) * 1.3f * dt;
    }
}

void Game::UpdateRagdoll(Bot& b, float dt) {
    // fixed steps whatever the frame rate: the joint solver behaves the same on every screen
    constexpr float kStep = 1.0f / 64.0f;
    b.rag.acc += dt;
    while (b.rag.acc >= kStep - 1e-5f) {
        b.rag.acc = std::max(0.0f, b.rag.acc - kStep);
        if (b.writheT > 0.0f && b.fall > 0.5f) {  // convulsions: hands and feet jerk
            b.rag.still = 0;
            const float k = std::min(1.0f, b.writheT) * kStep;
            const float ph = b.writhePhase;
            const int limbs[4] = {kJHaL, kJHaR, kJAnL, kJAnR};
            for (int i = 0; i < 4; ++i) {
                Float3& q = b.rag.q[limbs[i]];
                q.x -= std::sin(ph * 1.7f + static_cast<float>(i) * 2.1f) * 0.22f * k;
                q.z -= std::cos(ph * 1.3f + static_cast<float>(i) * 1.3f) * 0.22f * k;
                q.y -= std::max(0.0f, std::sin(ph * 1.1f + static_cast<float>(i))) * 0.20f * k;
            }
            if (b.bled && !(b.severed & kCutHead)) {  // hands stay at the throat
                const Float3 c = b.rag.p[kJChest];
                for (int i : {static_cast<int>(kJHaL), static_cast<int>(kJHaR)}) {
                    Float3& p = b.rag.p[i];
                    p = {p.x + (c.x - p.x) * 0.08f, p.y + (c.y + 0.1f - p.y) * 0.08f, p.z + (c.z - p.z) * 0.08f};
                }
            }
        }
        StepRagdoll(b.rag, map_.solids, kStep);
    }
    b.x = b.rag.p[kJPelvis].x;
    b.z = b.rag.p[kJPelvis].z;
}

bool Game::StandsInBlood(float x, float z) const {
    for (const BloodDecal& d : bloodDecals_) {
        if (d.life <= 0.0f || d.print || d.axis != 1 || d.pos.y > 0.1f) continue;
        const float r = 0.45f * std::max(d.sx, d.sz) + 0.08f;
        const float dx = d.pos.x - x, dz = d.pos.z - z;
        if (r > 0.18f && dx * dx + dz * dz < r * r) return true;
    }
    return false;
}

void Game::AddFootprint(float x, float z, float yaw, float side, float strength) {
    if (!cfg_.blood) return;
    constexpr size_t kMax = 180;
    BloodDecal d;
    d.pos = {x + std::cos(yaw) * 0.11f * side, 0.0f, z - std::sin(yaw) * 0.11f * side};
    d.axis = 1;
    d.sign = 1;
    d.sx = 0.11f;  // half width / half length of the boot
    d.sz = 0.21f;
    d.life = 18.0f + 26.0f * strength;
    d.print = true;
    d.yaw = yaw;
    if (bloodDecals_.size() < kMax) {
        bloodDecals_.push_back(d);
    } else {
        bloodDecals_[bloodDecalHead_] = d;
        bloodDecalHead_ = (bloodDecalHead_ + 1) % kMax;
    }
}

void Game::AddSmear(Float3 p, float yaw, float len, float width) {
    if (!cfg_.blood) return;
    constexpr size_t kMax = 180;
    BloodDecal d;
    d.pos = {p.x, 0.0f, p.z};
    d.axis = 1;
    d.sign = 1;
    d.sx = len;
    d.sz = width;
    d.life = 60.0f;
    d.smear = true;
    d.yaw = yaw;
    if (bloodDecals_.size() < kMax) {
        bloodDecals_.push_back(d);
    } else {
        bloodDecals_[bloodDecalHead_] = d;
        bloodDecalHead_ = (bloodDecalHead_ + 1) % kMax;
    }
}

// A bot that dies next to a wall slides down it and ends up sitting, leaving a bloody streak.
void Game::TrySlump(Bot& b) {
    b.slump = false;
    if (b.guard || b.spine || Rand() < 0.15f) return;
    const Float3 o{b.x, 0.9f, b.z};
    float bestT = 1.15f;
    RayHit best;
    bool any = false;
    for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * 0.7853982f;
        const Float3 d{std::sin(a), 0.0f, std::cos(a)};
        RayHit h;
        for (const Aabb& box : map_.solids) {
            if (box.y1 - box.y0 < 1.2f || box.y0 > 0.5f) continue;  // a real wall, not a crate
            if (RayAabb(o, d, box, bestT, h) && h.axis != 1 && h.t < bestT) {
                bestT = h.t;
                best = h;
                any = true;
            }
        }
    }
    if (!any) return;
    const float nx = best.axis == 0 ? best.sign : 0.0f, nz = best.axis == 2 ? best.sign : 0.0f;
    // wall position along its normal: the hit point, found from the ray again
    float wx = b.x, wz = b.z;
    if (best.axis == 0) wx = b.x - nx * 0.0f;
    // re-cast along the normal to get the exact wall plane
    const Float3 dn{-nx, 0.0f, -nz};
    RayHit hh;
    bool ok = false;
    for (const Aabb& box : map_.solids) {
        if (box.y1 - box.y0 < 1.2f || box.y0 > 0.5f) continue;
        if (RayAabb(o, dn, box, 2.0f, hh) && hh.axis == best.axis) { ok = true; break; }
    }
    if (!ok) return;
    wx = b.x + dn.x * hh.t;
    wz = b.z + dn.z * hh.t;
    const float tx = wx + nx * 0.40f, tz = wz + nz * 0.40f;
    if (Blocked(map_.solids, tx, 0.5f, tz) || Blocked(map_.solids, tx + nx * 0.5f, 0.5f, tz + nz * 0.5f)) return;
    b.slump = true;
    b.slumpX = tx;
    b.slumpZ = tz;
    b.slumpYaw = std::atan2(nx, nz);
    b.fallDir = -1.0f;
    // the streak where the back slid down the wall
    AddBloodDecal({wx, 0.95f, wz}, best.axis, best.sign, 0.22f, false);
    AddBloodDecal({wx, 0.55f, wz}, best.axis, best.sign, 0.16f, false);
    AddSmear({(wx + tx) * 0.5f, 0.0f, (wz + tz) * 0.5f}, std::atan2(nx, nz), 0.45f, 0.22f);
}

int Game::FindCorpse() const {
    int best = -1;
    float bd = 1.9f * 1.9f;
    for (size_t i = 0; i < bots_.size(); ++i) {
        const Bot& b = bots_[i];
        if (b.alive || b.fall < 0.6f) continue;
        const float dx = b.x - body_.x, dz = b.z - body_.z;
        const float d2 = dx * dx + dz * dz;
        if (d2 < bd) { bd = d2; best = static_cast<int>(i); }
    }
    return best;
}

// Hold DRAG next to a body to pull it after you; it leaves a smear of blood on the floor.
void Game::UpdateDrag(float dt, const InputState& in) {
    nearCorpse_ = FindCorpse();
    if (!in.dragHeld || (dragging_ < 0 && nearCorpse_ < 0)) {
        dragging_ = -1;
        return;
    }
    if (dragging_ < 0) dragging_ = nearCorpse_;
    Bot& b = bots_[static_cast<size_t>(dragging_)];
    if (b.alive) { dragging_ = -1; return; }
    b.deadT = std::min(b.deadT, 6.0f);  // it does not vanish while you are dragging it
    if (!b.rag.on) StartBotRagdoll(b, {0, 0, 0}, {b.x, 0.5f, b.z});
    b.slump = false;
    b.sit = 0.0f;
    float dx = body_.x - b.x, dz = body_.z - b.z;
    const float dist = std::sqrt(dx * dx + dz * dz);
    if (dist < 0.05f) return;
    dx /= dist;
    dz /= dist;
    // pulled by the collar: the rest of the body trails behind on its own
    Float3& c = b.rag.p[kJChest];
    float cx = body_.x - c.x, cz = body_.z - c.z;
    const float cd = std::sqrt(cx * cx + cz * cz);
    b.rag.still = 0;
    if (cd > 0.9f) {
        const float step = std::min(cd - 0.9f, (std::max(speedMs_, 1.0f) + 0.4f) * dt);
        const float nx = c.x + cx / cd * step, nz = c.z + cz / cd * step;
        const Float3 was = c;
        float moved = 0.0f;
        if (!Blocked(map_.solids, nx, 0.3f, c.z)) { moved += std::fabs(nx - c.x); c.x = nx; }
        if (!Blocked(map_.solids, c.x, 0.3f, nz)) { moved += std::fabs(nz - c.z); c.z = nz; }
        b.dragSmearD += moved;
        b.rag.prev[kJChest].x += c.x - was.x;
        b.rag.prev[kJChest].z += c.z - was.z;
    }
    c.y += (0.42f - c.y) * std::min(1.0f, dt * 10.0f);
    if (b.dragSmearD > 0.5f) {
        b.dragSmearD = 0.0f;
        AddSmear({b.x, 0.0f, b.z}, std::atan2(dx, dz), 0.95f, 0.17f);
        if (Rand() < 0.5f) SpawnBlood({b.x, 0.1f, b.z}, {0, 1, 0}, 3, 1.0f, 0.4f);
    }
}

void Game::UpdateBlood(float dt) {
    for (BloodDecal& d : bloodDecals_) {
        d.life -= dt;
        if (d.grow > 0.0f) {
            d.grow -= dt;
            const float k = 0.14f * dt * std::max(0.25f, d.grow / 6.0f);  // slows down as it spreads
            d.sx += k;
            d.sz += k;
        }
        if (d.drip > 0.0f) {
            d.drip -= dt;
            const float add = dt * 0.10f;
            float& vert = d.axis == 0 ? d.sx : d.sz;  // which extent runs up and down on this wall
            vert += add;
            d.pos.y -= add * 0.5f;
            if (d.pos.y < 0.05f) d.drip = 0.0f;
        }
    }
    for (size_t i = 0; i < drops_.size();) {
        BloodDrop& d = drops_[i];
        d.life -= dt;
        d.v.y -= (d.mist ? 4.0f : 11.0f) * dt;
        d.p.x += d.v.x * dt;
        d.p.y += d.v.y * dt;
        d.p.z += d.v.z * dt;
        bool gone = d.life <= 0.0f;
        if (!gone && d.mist) {
            gone = d.p.y <= 0.0f;
        } else if (!gone && d.chunk) {
            if (d.p.y <= d.size * 0.5f) {
                d.p.y = d.size * 0.5f;
                if (d.v.y < -1.2f) {
                    AddBloodDecal({d.p.x, 0.0f, d.p.z}, 1, 1.0f, 0.06f + d.size, false);
                    d.v = {d.v.x * 0.5f, -d.v.y * 0.3f, d.v.z * 0.5f};
                } else {
                    d.v = {0, 0, 0};
                }
            }
            if (d.p.y < 6.0f)
                for (const Aabb& b : map_.solids)
                    if (d.p.x > b.x0 && d.p.x < b.x1 && d.p.y > b.y0 && d.p.y < b.y1 && d.p.z > b.z0 && d.p.z < b.z1) {
                        d.p.x -= d.v.x * dt;
                        d.p.y -= d.v.y * dt;
                        d.p.z -= d.v.z * dt;
                        d.v = {-d.v.x * 0.2f, d.v.y * 0.2f, -d.v.z * 0.2f};
                        break;
                    }
        } else if (!gone) {
            if (d.p.y <= 0.0f) {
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
        }
        if (gone) {
            drops_[i] = drops_.back();
            drops_.pop_back();
        } else {
            ++i;
        }
    }
    UpdateGibs(dt);
}

// ------------------------------------------------------------------ dismemberment

namespace {

int CutBitOfSeg(int seg) {
    switch (seg) {
        case kSegHead: return kCutHead;
        case kSegArmUL: case kSegArmFL: return kCutArmL;
        case kSegArmUR: case kSegArmFR: return kCutArmR;
        case kSegThighL: case kSegShinL: return kCutLegL;
        case kSegThighR: case kSegShinR: return kCutLegR;
        default: return 0;
    }
}

int BitIndex(unsigned bit) {
    int i = 0;
    while (bit > 1u) {
        bit >>= 1;
        ++i;
    }
    return i;
}

// end of an oriented box that is highest (top) or lowest (!top)
Float3 BoxEnd(const BotBox& b, bool top) {
    int ax = 0;
    for (int i = 1; i < 3; ++i)
        if (std::fabs(b.ax[i].y) > std::fabs(b.ax[ax].y)) ax = i;
    const float h = (b.half.x * (ax == 0) + b.half.y * (ax == 1) + b.half.z * (ax == 2));
    const float s = ((b.ax[ax].y > 0.0f) == top) ? 1.0f : -1.0f;
    return {b.center.x + b.ax[ax].x * h * s, b.center.y + b.ax[ax].y * h * s, b.center.z + b.ax[ax].z * h * s};
}

}  // namespace

Mat4 Game::BotPlace(const Bot& b) const {
    return gm::Mul(gm::RotationY(b.yaw), gm::Translation(b.x, 0.0f, b.z));  // the fall itself is part of the pose
}

// Cuts the parts in `mask` off a bot (pose as it is right now) and throws them away as gibs.
void Game::Sever(Bot& b, unsigned mask, Float3 dir, float force, bool burst) {
    if (!cfg_.blood) return;
    mask &= ~b.severed;
    if (!mask) return;
    BotRig rig;
    BotRigOf(b, false, rig);
    const Mat4 place = BotPlace(b);
    for (unsigned bit = 1; bit <= kCutLegR; bit <<= 1) {
        if (!(mask & bit)) continue;
        const int bi = BitIndex(bit);
        // collect the boxes of this part and find the cut end
        Float3 sum{};
        int n = 0;
        const BotBox* root = nullptr;
        for (const BotBox& bx : rig.boxes) {
            if (CutBitOfSeg(bx.seg) != static_cast<int>(bit)) continue;
            sum = {sum.x + bx.center.x, sum.y + bx.center.y, sum.z + bx.center.z};
            ++n;
            const bool head = bit == kCutHead;
            const bool isRoot = bx.seg == kSegArmUL || bx.seg == kSegArmUR || bx.seg == kSegThighL || bx.seg == kSegThighR || head;
            if (isRoot && (!root || (head ? bx.center.y < root->center.y : bx.center.y > root->center.y))) root = &bx;
        }
        if (n == 0 || !root) continue;
        const Float3 cl{sum.x / static_cast<float>(n), sum.y / static_cast<float>(n), sum.z / static_cast<float>(n)};
        Float3 cut = BoxEnd(*root, bit != kCutHead);
        if (bit == kCutHead) cut = gm::TransformPoint(rig.neck, {0.0f, 0.575f, 0.0f});  // the neck stays on the body
        b.stump[bi] = cut;
        if (bit == kCutHead) burst = true;  // heads never fly off whole: they are destroyed
        b.severed |= bit;

        if (burst && bit == kCutHead) {  // the head is destroyed: no head flies off, a cloud of gore does
            const Float3 hp = gm::TransformPoint(place, cl);
            HeadPieces(b, dir);
            {
                const int side = Rand() < 0.5f ? 0 : 1;
                if ((b.eye[side] < 2 || b.eye[1 - side] < 2) && Rand() < 0.65f)
                    ThrowEye(hp, {dir.x * 2.0f + (Rand() - 0.5f) * 1.6f, 1.6f + Rand() * 1.8f, dir.z * 2.0f + (Rand() - 0.5f) * 1.6f}, b.team);
                b.eye[0] = b.eye[1] = 3;
            }
            SpawnBlood(hp, dir, 46, 6.5f, 2.0f);
            SpawnBlood(hp, {0, 1, 0}, 30, 5.0f, 1.8f);
            SpawnBlood(hp, {-dir.x, 0.3f, -dir.z}, 20, 3.0f, 1.2f);
            SpawnChunks(hp, dir, 30, true);
            SpawnMist(hp, dir, 60);
            SpawnMist(hp, {0, 1, 0}, 30);
            BloodPuffs(hp, dir, 14, 1.0f);
            BloodPuffs(hp, {0, 1, 0}, 8, 0.9f);
            BloodPuffs(hp, {-dir.x, 0.2f, -dir.z}, 6, 0.8f);
            for (int k = 0; k < 3; ++k) AddBloodDecal({hp.x + dir.x * (1.0f + k), 0.0f, hp.z + dir.z * (1.0f + k)}, 1, 1.0f, 0.25f, true);
            b.spurt = 7.0f;
            b.spurtPulse = 0.0f;
            continue;
        }
        Gib g;
        const Float3 cw = gm::TransformPoint(place, cl);
        const Mat4 toLocal = gm::Mul(place, gm::Translation(-cw.x, -cw.y, -cw.z));
        for (const BotBox& bx : rig.boxes)
            if (CutBitOfSeg(bx.seg) == static_cast<int>(bit)) g.boxes.push_back({gm::Mul(bx.world, toLocal), bx.color, bx.shape});
        const Float3 cutW = gm::TransformPoint(place, cut);
        const float cap = bit == kCutHead ? 0.13f : (bit == kCutArmL || bit == kCutArmR) ? 0.10f : 0.15f;
        g.boxes.push_back({gm::Mul(gm::Scaling(cap, 0.04f, cap), gm::Translation(cutW.x - cw.x, cutW.y - cw.y, cutW.z - cw.z)),
                           {0.45f, 0.035f, 0.035f}});
        g.boxes.push_back({gm::Mul(gm::Scaling(cap * 0.35f, 0.055f, cap * 0.35f),
                                   gm::Translation(cutW.x - cw.x, cutW.y - cw.y + 0.004f, cutW.z - cw.z)),
                           {0.82f, 0.78f, 0.66f}});
        if (bit == kCutArmR) {  // the rifle goes with the right hand
            const int gi = b.guard ? -1 : botGunMesh_[b.team & 1];
            if (gi >= 0) {
                g.hasGun = true;
                g.gunMesh = gi;
                g.gunLocal = gm::Mul(rig.gun, toLocal);
            }
        }
        g.p = cw;
        g.rot = gm::Identity();
        const float f = force * (bit == kCutHead ? 0.8f : 1.0f) * (0.6f + Rand() * 0.8f);
        g.v = {dir.x * f + (Rand() - 0.5f) * 2.0f, 1.5f + Rand() * 3.0f + (bit == kCutHead ? 1.5f : 0.0f), dir.z * f + (Rand() - 0.5f) * 2.0f};
        g.w = {(Rand() - 0.5f) * 20.0f, (Rand() - 0.5f) * 14.0f, (Rand() - 0.5f) * 20.0f};
        g.bleed = 3.5f;
        g.life = 0;
        AddGib(g);

        // fountain, chunks, mist and a bigger pool
        const Float3 up = gm::Normalize(gm::Sub(gm::TransformPoint(place, {cut.x, cut.y + 0.3f, cut.z}), cutW));
        SpawnBlood(cutW, up, 30, 4.8f, 1.5f);
        SpawnBlood(cutW, dir, 18, 3.5f, 1.2f);
        SpawnChunks(cutW, dir, 7);
        SpawnMist(cutW, dir, 22);
        b.spurt = 6.0f;
        b.spurtPulse = 0.0f;
    }
    AddBloodDecal({b.x, 0.0f, b.z}, 1, 1.0f, 0.5f, true);
    Emit(Snd::Splat, 1.0f);
    trauma_ = std::min(1.0f, trauma_ + 0.12f);
}

void Game::AddGib(const Gib& g) {
    if (gibs_.size() >= 32) gibs_.erase(gibs_.begin());
    gibs_.push_back(g);
}

namespace {
const Float3 kHeadSkin{0.56f, 0.40f, 0.31f}, kHeadMeat{0.42f, 0.03f, 0.035f}, kHeadBone{0.86f, 0.82f, 0.70f}, kHeadBrain{0.74f, 0.46f, 0.46f};

// a small box of a head piece, placed against the piece's own centre
GibBox HeadBit(Float3 size, Float3 at, Float3 color) {
    return {gm::Mul(gm::Scaling(size.x, size.y, size.z), gm::Translation(at.x, at.y, at.z)), color};
}
}  // namespace

// The rest of the head comes apart: pieces of skull with skin or headgear still on them, bone and brain.
void Game::HeadPieces(Bot& b, Float3 dir, int count, float side) {
    BotRig rig;
    BotRigOf(b, false, rig);
    const BotBox* skull = nullptr;
    for (const BotBox& bx : rig.boxes)
        if (bx.seg == kSegHead) {
            skull = &bx;
            break;
        }
    if (!skull) return;
    const Float3 mid = gm::TransformPoint(BotPlace(b), skull->center);
    const Float3 cover = b.team != 0 ? Float3{0.13f, 0.09f, 0.06f} : skull->color;  // hair under a helmet, or the balaclava
    const Float3 face = b.team != 0 ? kHeadSkin : skull->color;
    const Float3 right{std::cos(b.yaw), 0.0f, -std::sin(b.yaw)};
    for (int i = 0; i < count; ++i) {
        const float a = static_cast<float>(i) * 0.898f + Rand() * 0.7f;  // spread all the way round
        Float3 out{std::cos(a), Rand() * 0.9f - 0.1f, std::sin(a)};
        if (side != 0.0f) {  // only that side comes off: everything flies away from it
            out = {right.x * side + out.x * 0.55f, std::fabs(out.y) + 0.3f, right.z * side + out.z * 0.55f};
        }
        Gib g;
        g.p = {mid.x + out.x * 0.06f, mid.y + out.y * 0.06f, mid.z + out.z * 0.06f};
        if (i == 5 || (side != 0.0f && i == 2)) {  // a lump of brain
            g.boxes.push_back(HeadBit({0.060f, 0.045f, 0.055f}, {0, 0, 0}, kHeadBrain));
            g.boxes.push_back(HeadBit({0.035f, 0.050f, 0.030f}, {0.02f, 0.008f, 0.012f}, kHeadMeat));
        } else if (i == 6 && side == 0.0f) {  // the jaw
            g.boxes.push_back(HeadBit({0.085f, 0.028f, 0.070f}, {0, 0, 0}, face));
            g.boxes.push_back(HeadBit({0.070f, 0.010f, 0.050f}, {0, 0.018f, 0}, kHeadBone));
            g.boxes.push_back(HeadBit({0.060f, 0.014f, 0.040f}, {0, -0.016f, -0.010f}, kHeadMeat));
        } else {  // a plate of skull: outside, the bone, the torn inside
            const float w = 0.055f + 0.035f * Rand(), h = 0.045f + 0.035f * Rand();
            g.boxes.push_back(HeadBit({w, h, 0.016f}, {0, 0, 0.012f}, i % 2 ? cover : face));
            g.boxes.push_back(HeadBit({w * 0.92f, h * 0.90f, 0.010f}, {0.004f, 0, -0.001f}, kHeadBone));
            g.boxes.push_back(HeadBit({w * 0.70f, h * 0.65f, 0.012f}, {-0.006f, 0.004f, -0.011f}, kHeadMeat));
        }
        g.rot = gm::Mul(gm::RotationX(Rand() * 6.0f), gm::RotationY(Rand() * 6.0f));
        const float f = 1.4f + Rand() * 2.2f;
        g.v = {out.x * f + dir.x * 1.6f, 1.4f + Rand() * 2.6f + out.y, out.z * f + dir.z * 1.6f};
        g.w = {(Rand() - 0.5f) * 24.0f, (Rand() - 0.5f) * 18.0f, (Rand() - 0.5f) * 24.0f};
        g.rad = 0.05f;
        g.bleed = 1.6f;
        g.life = 6.0f;  // small pieces are cleared away sooner than limbs
        AddGib(g);
    }
}

// A pistol or light rifle round to the head takes one side of it away and leaves the rest on the neck.
// The next round finishes it: nothing is left.
void Game::BreakHead(Bot& b, Float3 dir, Float3 hit) {
    if (!cfg_.blood || (b.severed & kCutHead)) return;
    if (b.headBroke != 0) {
        if (shotKind_ == kShotPellet && headPellets_ > 1) return;  // the same blast that broke it
        Sever(b, kCutHead, dir, 4.0f, true);
        return;
    }
    BotRig rig;
    BotRigOf(b, false, rig);
    const BotBox* skull = nullptr;
    for (const BotBox& bx : rig.boxes)
        if (bx.seg == kSegHead) {
            skull = &bx;
            break;
        }
    if (!skull) return;
    const Float3 mid = gm::TransformPoint(BotPlace(b), skull->center);
    const Float3 right{std::cos(b.yaw), 0.0f, -std::sin(b.yaw)};
    const float at = (hit.x - mid.x) * right.x + (hit.z - mid.z) * right.z;  // which side the round went in
    b.headBroke = std::fabs(at) > 0.015f ? (at > 0.0f ? 1 : -1) : (Rand() < 0.5f ? 1 : -1);
    const float side = static_cast<float>(b.headBroke);
    KnockHelmet(b, dir);
    HeadPieces(b, dir, 6, side);
    const Float3 away{right.x * side, 0.5f, right.z * side};
    const int lost = b.headBroke > 0 ? 1 : 0;
    if (b.eye[lost] < 2) {
        if (Rand() < 0.45f) PopEye(b, lost, {away.x * 2.0f, 0.0f, away.z * 2.0f}, 2);
        b.eye[lost] = b.eye[lost] == 2 ? 2 : 3;
    }
    if (b.eye[1 - lost] == 0 && Rand() < 0.30f) PopEye(b, 1 - lost, dir, 1);
    const Float3 top{mid.x + right.x * side * 0.05f, mid.y + 0.05f, mid.z + right.z * side * 0.05f};
    SpawnBlood(top, away, 30, 4.2f, 1.4f);
    SpawnBlood(top, dir, 24, 6.0f, 1.3f);
    SpawnBlood(top, {0, 1, 0}, 16, 3.5f, 1.2f);
    SpawnChunks(top, away, 12, true);
    if (shotExits_) SpawnChunks(top, dir, 8, true);
    SpawnMist(top, away, 26);
    SpawnMist(top, dir, 16);
    BloodPuffs(top, away, 8, 0.8f);
    BloodPuffs(top, dir, 5, 0.7f);
    AddBloodDecal({mid.x + dir.x * 1.2f, 0.0f, mid.z + dir.z * 1.2f}, 1, 1.0f, 0.22f, true);
    Emit(Snd::Splat, 0.9f);
}

void Game::ThrowEye(Float3 at, Float3 vel, int team) {
    if (!cfg_.blood) return;
    using render::BoxShape;
    Gib g;
    g.eye = true;
    g.p = at;
    g.rot = gm::Mul(gm::RotationX(Rand() * 6.0f), gm::RotationY(Rand() * 6.0f));
    g.rad = 0.018f;
    auto part = [&](Float3 size, float z, Float3 color, BoxShape shape) {
        g.boxes.push_back({gm::Mul(gm::Scaling(size.x, size.y, size.z), gm::Translation(0.0f, 0.0f, z)), color, shape});
    };
    part({0.034f, 0.034f, 0.034f}, 0.0f, {0.94f, 0.95f, 0.93f}, BoxShape::Round);
    part({0.017f, 0.018f, 0.006f}, 0.0158f, team ? Float3{0.10f, 0.22f, 0.34f} : Float3{0.16f, 0.08f, 0.03f}, BoxShape::Soft);
    part({0.008f, 0.009f, 0.003f}, 0.0188f, {0.008f, 0.006f, 0.005f}, BoxShape::Cube);
    part({0.007f, 0.007f, 0.036f}, -0.031f, {0.55f, 0.07f, 0.07f}, BoxShape::Cube);  // the torn nerve
    part({0.012f, 0.010f, 0.012f}, -0.052f, {0.30f, 0.02f, 0.02f}, BoxShape::Soft);
    g.v = vel;
    g.w = {(Rand() - 0.5f) * 18.0f, (Rand() - 0.5f) * 14.0f, (Rand() - 0.5f) * 18.0f};
    g.bleed = 0.9f;
    AddGib(g);
}

void Game::PopEye(Bot& b, int side, Float3 dir, int how) {
    if (!cfg_.blood || b.eye[side] >= 2 || b.eye[side] == how || (b.severed & kCutHead)) return;
    BotRig rig;
    BotRigOf(b, false, rig);
    const BotBox* bx = EyeOf(rig, side);
    if (!bx) return;
    const Mat4 place = BotPlace(b);
    const Float3 fwdLocal = bx->ax[2];
    Float3 local = bx->center;
    if (b.eye[side] == 1) {
        const Float3 h = EyeHang(fwdLocal);
        local = {local.x + h.x, local.y + h.y, local.z + h.z};
    }
    const Float3 at = gm::TransformPoint(place, local);
    const Float3 fwd = gm::Normalize(gm::Sub(gm::TransformPoint(place, {local.x + fwdLocal.x, local.y + fwdLocal.y, local.z + fwdLocal.z}), at));
    b.eye[side] = how;
    if (how == 1) b.eyeT[side] = 4.0f + Rand() * 7.0f;
    if (how == 2)
        ThrowEye(at, {fwd.x * 1.1f + dir.x * 0.8f, 0.7f + Rand(), fwd.z * 1.1f + dir.z * 0.8f}, b.team);
    SpawnBlood(at, fwd, how == 3 ? 16 : 7, how == 3 ? 2.6f : 1.4f, 0.8f);
    if (how == 3) {
        SpawnChunks(at, {-dir.x, 0.2f, -dir.z}, 4);
        SpawnMist(at, fwd, 6);
    }
    Emit(Snd::Splat, how == 3 ? 0.6f : 0.35f);
}

// A round or a blade going through an eye leaves next to nothing of it.
void Game::HitEyes(Bot& b, Float3 o, Float3 d, float maxT) {
    if (!cfg_.blood || (b.severed & kCutHead) || (b.eye[0] >= 2 && b.eye[1] >= 2)) return;
    BotRig rig;
    BotRigOf(b, false, rig);
    const Mat4 place = BotPlace(b);
    for (int side = 0; side < 2; ++side) {
        const BotBox* bx = b.eye[side] < 2 ? EyeOf(rig, side) : nullptr;
        if (!bx) continue;
        Float3 local = bx->center;
        if (b.eye[side] == 1) {
            const Float3 h = EyeHang(bx->ax[2]);
            local = {local.x + h.x, local.y + h.y, local.z + h.z};
        }
        const Float3 to = gm::Sub(gm::TransformPoint(place, local), o);
        const float t = gm::Dot(to, d);
        if (t <= 0.0f || t > maxT + 0.3f) continue;
        const Float3 off{to.x - d.x * t, to.y - d.y * t, to.z - d.z * t};
        if (gm::Dot(off, off) < 0.032f * 0.032f) PopEye(b, side, d, 3);
    }
}

void Game::HitLooseEyes(Float3 o, Float3 d, float maxT) {
    for (size_t i = 0; i < gibs_.size();) {
        const Gib& g = gibs_[i];
        const Float3 to = gm::Sub(g.p, o);
        const float t = gm::Dot(to, d);
        const Float3 off{to.x - d.x * t, to.y - d.y * t, to.z - d.z * t};
        if (g.eye && t > 0.0f && t < maxT + 0.05f && gm::Dot(off, off) < 0.04f * 0.04f) {
            SpawnBlood(g.p, d, 9, 2.2f, 0.7f);
            AddBloodDecal({g.p.x, 0.0f, g.p.z}, 1, 1.0f, 0.09f, false);
            Emit(Snd::Splat, 0.45f);
            gibs_.erase(gibs_.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        ++i;
    }
}

void Game::UpdateGibs(float dt) {
    for (size_t i = 0; i < gibs_.size();) {
        Gib& g = gibs_[i];
        g.life += dt;
        if (g.life > 16.0f) {
            gibs_.erase(gibs_.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        if (!g.settled) {
            g.v.y -= 9.8f * dt;
            g.p = {g.p.x + g.v.x * dt, g.p.y + g.v.y * dt, g.p.z + g.v.z * dt};
            g.rot = gm::Mul(g.rot, gm::Mul(gm::RotationX(g.w.x * dt), gm::Mul(gm::RotationY(g.w.y * dt), gm::RotationZ(g.w.z * dt))));

            // lowest point of the part against the floor
            const Mat4 gw = gm::Mul(g.rot, gm::Translation(g.p.x, g.p.y, g.p.z));
            float low = 1e9f;
            for (const GibBox& bx : g.boxes) {
                const Mat4 m = gm::Mul(bx.local, gw);
                for (int c = 0; c < 8; ++c) {
                    const Float3 q = gm::TransformPoint(m, {(c & 1) ? 0.5f : -0.5f, (c & 2) ? 0.5f : -0.5f, (c & 4) ? 0.5f : -0.5f});
                    low = std::min(low, q.y);
                }
            }
            if (low < 0.0f) {
                g.p.y -= low;
                if (g.v.y < -1.0f) {
                    AddBloodDecal({g.p.x, 0.0f, g.p.z}, 1, 1.0f, g.eye ? 0.04f : 0.12f + 0.03f * Rand(), false);
                    SpawnBlood({g.p.x, 0.05f, g.p.z}, {0, 1, 0}, g.eye ? 2 : 6, g.eye ? 0.9f : 1.6f, 1.0f);
                    if (!g.eye) Emit(Snd::Land, 0.5f);
                }
                g.v = {g.v.x * 0.65f, g.v.y < -1.0f ? -g.v.y * 0.28f : 0.0f, g.v.z * 0.65f};
                g.w = {g.w.x * 0.55f, g.w.y * 0.55f, g.w.z * 0.55f};
                if (std::fabs(g.v.x) + std::fabs(g.v.z) < 0.35f && g.v.y < 0.2f) g.settled = true;
            }
            // walls and crates
            if (g.p.y < 6.0f)
                for (const Aabb& b : map_.solids) {
                    const float m = 0.12f;
                    if (g.p.x < b.x0 - m || g.p.x > b.x1 + m || g.p.y < b.y0 - m || g.p.y > b.y1 + m || g.p.z < b.z0 - m || g.p.z > b.z1 + m)
                        continue;
                    const float dist[6] = {g.p.x - b.x0 + m, b.x1 - g.p.x + m, g.p.y - b.y0 + m, b.y1 - g.p.y + m, g.p.z - b.z0 + m, b.z1 - g.p.z + m};
                    int best = 0;
                    for (int k = 1; k < 6; ++k)
                        if (dist[k] < dist[best]) best = k;
                    const int axis = best / 2;
                    const float sign = (best % 2) ? 1.0f : -1.0f;
                    float* pc[3] = {&g.p.x, &g.p.y, &g.p.z};
                    float* vc[3] = {&g.v.x, &g.v.y, &g.v.z};
                    *pc[axis] += sign * dist[best];
                    *vc[axis] = -*vc[axis] * 0.3f;
                    g.w = {g.w.x * 0.6f, g.w.y * 0.6f, g.w.z * 0.6f};
                    break;
                }
            // blood trail
            g.bleed -= dt;
            g.bleedT -= dt;
            if (g.bleed > 0.0f && g.bleedT <= 0.0f) {
                g.bleedT = 0.05f;
                SpawnBlood(g.p, {0, 0, 0}, 2, 0.6f, 0.8f);
            }
        } else {
            g.bleed -= dt;
            g.bleedT -= dt;
            if (g.bleed > 0.0f && g.bleedT <= 0.0f) {  // keeps leaking on the ground
                g.bleedT = 0.35f;
                AddBloodDecal({g.p.x, 0.0f, g.p.z}, 1, 1.0f, g.eye ? 0.03f : 0.07f + 0.03f * Rand(), false);
            }
        }
        ++i;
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
    p.crouch = b.crouchT;
    p.grab = b.grab;
    p.grabSide = b.grabSide;
    p.grabAmt = b.grabAmt;
    p.writhe = (!b.alive && b.writheT > 0.0f) ? std::min(1.0f, b.writheT) : 0.0f;
    p.writhePhase = b.writhePhase;
    p.death = b.alive ? 0.0f : b.fall;
    p.deathDir = b.fallDir;
    p.sit = b.alive ? 0.0f : b.sit;
    p.backOpen = b.spine;
    if (b.guard) {
        p.aim = 0.0f;
        p.chair = b.chair;
        p.hands = b.handsUp;
        p.kneel = b.kneel;
        p.plead = b.alive ? b.pleadT : 0.0f;
        p.talk = b.alive && b.talkT > 0.0f ? 0.5f + 0.5f * std::sin(b.talkT * 19.0f) : 0.0f;
    }
    return p;
}

void Game::AddWound(Bot& b, Float3 world, float angle, Float3 dir) {
    const float c = std::cos(b.yaw), s = std::sin(b.yaw);
    const float ox = world.x - b.x, oz = world.z - b.z;
    const Float3 local{ox * c - oz * s, world.y, ox * s + oz * c};
    BotRig rig;
    BotRigOf(b, false, rig);
    int idx = -1;
    Float3 unit{};
    // on the surface the shot or the blade actually met; failing that, on the nearest part
    const Float3 ld{dir.x * c - dir.z * s, dir.y, dir.x * s + dir.z * c};
    if (!CastOnBot(rig, {local.x - ld.x * 0.5f, local.y - ld.y * 0.5f, local.z - ld.z * 0.5f}, ld, idx, unit) &&
        !LocateOnBot(rig, local, idx, unit))
        return;
    Wound w;
    w.seg = rig.boxes[static_cast<size_t>(idx)].seg;
    w.k = 0;
    for (int i = 0; i < idx; ++i)
        if (rig.boxes[static_cast<size_t>(i)].seg == w.seg && !rig.boxes[static_cast<size_t>(i)].detail) ++w.k;
    w.unit = unit;
    w.size = 0.30f + Rand() * 0.25f;
    w.kind = shotKind_ == kShotStab ? kWoundStab : shotKind_ == kShotSlash ? kWoundSlash : kWoundBullet;
    w.angle = angle;
    w.born = time_;
    if (b.wounds.size() >= 14) b.wounds.erase(b.wounds.begin());
    b.wounds.push_back(w);
}

void Game::AddSplats(int n) {
    if (!cfg_.blood || cfg_.screenBlood == 0) return;
    const float lifeScale = cfg_.screenBlood == 1 ? 0.38f : 1.0f;
    if (cfg_.screenBlood == 1) n = (n + 1) / 2;
    for (int i = 0; i < n; ++i) {
        if (splats_.size() >= 22) splats_.erase(splats_.begin());
        ScreenSplat s;
        s.x = 0.08f + Rand() * 0.84f;
        s.y = 0.08f + Rand() * 0.6f;
        s.size = 0.03f + Rand() * 0.07f;
        s.maxLife = s.life = (6.0f + Rand() * 5.0f) * lifeScale;
        s.drip = 0.004f + Rand() * 0.010f;
        splats_.push_back(s);
    }
}

void Game::KnockHelmet(Bot& b, Float3 dir) {
    if (b.team != 1 || b.helmetOff) return;
    BotRig rig;
    BotRigOf(b, false, rig);
    b.helmetOff = true;
    const Mat4 place = BotPlace(b);
    int k = 0;
    for (const BotBox& bx : rig.boxes) {
        if (bx.seg != kSegHead || k++ != 1) continue;
        Gib g;
        const Float3 cw = gm::TransformPoint(place, bx.center), col = bx.color;
        const Float3 dark{col.x * 0.55f, col.y * 0.55f, col.z * 0.55f}, pad{0.05f, 0.04f, 0.035f};
        auto slab = [&](float w, float h, float d, float y, float z, Float3 c2) {
            g.boxes.push_back({gm::Mul(gm::Scaling(w, h, d), gm::Translation(0.0f, y, z)), c2});
        };
        slab(0.250f, 0.022f, 0.285f, -0.040f, 0.0f, dark);   // rim
        slab(0.232f, 0.050f, 0.262f, -0.005f, 0.0f, col);    // shell, stepping in to a rounded crown
        slab(0.196f, 0.032f, 0.224f, 0.034f, 0.0f, col);
        slab(0.130f, 0.018f, 0.156f, 0.058f, 0.0f, col);
        slab(0.196f, 0.010f, 0.222f, -0.054f, 0.0f, pad);    // padding inside
        slab(0.090f, 0.030f, 0.012f, -0.004f, 0.136f, dark);  // night vision mount
        for (float x : {-0.105f, 0.105f})  // torn chin straps
            g.boxes.push_back({gm::Mul(gm::Scaling(0.008f, 0.085f, 0.022f), gm::Translation(x, -0.092f, 0.02f)), pad});
        g.p = cw;
        g.rot = gm::RotationY(b.yaw);
        g.rad = 0.12f;
        g.v = {dir.x * 2.5f + (Rand() - 0.5f), 2.2f + Rand(), dir.z * 2.5f + (Rand() - 0.5f)};
        g.w = {(Rand() - 0.5f) * 12.0f, (Rand() - 0.5f) * 8.0f, (Rand() - 0.5f) * 12.0f};
        AddGib(g);
        break;
    }
}

// ------------------------------------------------------------------ combat

void Game::CastBullet(Float3 o, Float3 d, int damage, float range, bool decals) {
    float bestT = range;
    enum { kNone, kStatic, kBot } kind = kNone;
    RayHit sh, h;
    int botIdx = -1, partIdx = -1;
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
        // a body that has only just gone down can still be torn apart by the rest of a shotgun blast
        if (!b.alive && b.fall >= 0.3f && b.deadT < 8.3f) {  // a body on the floor can be shot, stabbed and finished off
            float tc = bestT;
            int pc = -1;
            if (CorpseRay(b, o, d, bestT, tc, pc) && tc < bestT) {
                bestT = tc;
                kind = kBot;
                botIdx = static_cast<int>(i);
                partIdx = pc;
                mult = kParts[pc].mult;
            }
            continue;
        }
        if (!b.alive && !(b.deadT < 0.05f && b.fall < 0.01f)) continue;
        if (b.guard) {  // sitting, kneeling, hands up: test the figure as it is posed
            float tc = bestT;
            int pc = -1;
            if (CorpseRay(b, o, d, bestT, tc, pc) && tc < bestT) {
                bestT = tc;
                kind = kBot;
                botIdx = static_cast<int>(i);
                partIdx = pc;
                mult = kParts[pc].mult;
            }
            continue;
        }
        const float c = std::cos(b.yaw), s = std::sin(b.yaw);
        const float ox = o.x - b.x, oz = o.z - b.z;
        const float ysc = 1.0f - 0.27f * SmoothStep(b.crouchT);  // crouching bots are shorter
        const Float3 lo{ox * c - oz * s, o.y / ysc, ox * s + oz * c};      // world -> bot local (inverse of RotationY)
        const Float3 ld{d.x * c - d.z * s, d.y / ysc, d.x * s + d.z * c};
        for (size_t pi = 0; pi < sizeof(kParts) / sizeof(kParts[0]); ++pi)
            if (RayAabb(lo, ld, kParts[pi].a, bestT, h) && h.t < bestT) {
                bestT = h.t;
                kind = kBot;
                botIdx = static_cast<int>(i);
                partIdx = static_cast<int>(pi);
                mult = kParts[pi].mult;
            }
    }

    const Float3 hitP{o.x + d.x * bestT, o.y + d.y * bestT, o.z + d.z * bestT};
    const bool blade = shotKind_ == kShotStab || shotKind_ == kShotSlash;
    if (!blade) {  // a round that cracks past makes a bot flinch and look where it came from
        for (size_t i = 0; i < bots_.size(); ++i) {
            Bot& b = bots_[i];
            if (!b.alive || (kind == kBot && static_cast<int>(i) == botIdx)) continue;
            const Float3 to{b.x - o.x, 1.2f - o.y, b.z - o.z};
            const float along = std::clamp(to.x * d.x + to.y * d.y + to.z * d.z, 0.0f, bestT);
            const Float3 off{to.x - d.x * along, to.y - d.y * along, to.z - d.z * along};
            if (off.x * off.x + off.y * off.y + off.z * off.z > 1.0f) continue;
            b.mind.suppressed = 1.0f;
            if (b.guard) b.startled = true;
            if (b.mind.hearIn < 0.0f && b.mind.sinceSeen > 1.0f && !fly_) {
                b.mind.hearIn = 0.2f;
                b.mind.heard = {o.x, 0.0f, o.z};
            }
        }
    }
    // the way the knife edge is travelling: blood flies off to that side, cuts follow it
    const float sweep = meleeKind_ == 1 ? 1.0f : -1.0f;
    const Float3 side{d.z * sweep, -0.25f, -d.x * sweep};
    const float cutAngle = (shotKind_ == kShotStab ? 1.45f : sweep * 0.55f) + (Rand() - 0.5f) * 0.3f;
    if (blade && kind == kBot) knifeBlood_ = std::min(1.0f, knifeBlood_ + 0.34f);
    HitLooseEyes(o, d, bestT);
    if (kind == kBot) HitEyes(bots_[static_cast<size_t>(botIdx)], o, d, bestT);
    if (kind == kStatic) {
        if (decals) AddDecal(hitP, sh.axis, sh.sign);
        if (blade) {
            AddDecal(hitP, sh.axis, sh.sign);
            Decal& cut = decals_.size() < 40 ? decals_.back() : decals_[(decalHead_ + 39) % 40];
            cut.cut = true;
            cut.angle = cutAngle;
        }
    } else if (kind == kBot) {
        Bot& b = bots_[static_cast<size_t>(botIdx)];
        if (!b.alive) {  // corpse still standing: more pellets, more gore
            hitMarker_ = 0.12f;
            SpawnBlood(hitP, blade ? side : d, 10, blade ? 2.6f : 4.5f, 1.3f);
            SpawnMist(hitP, blade ? side : d, blade ? 4 : 10);
            Emit(Snd::Splat, 0.5f);
            AddWound(b, hitP, blade ? cutAngle : Rand() * gm::kPi, d);
            CheckSpine(b, d, hitP, damage, partIdx);
            if (b.writheT > 0.0f && b.fall >= 0.3f) {  // still twitching: this finishes it off
                b.writheT = 0.0f;
                money_ += 100;
                Emit(Snd::Kill);
                char fb[48];
                std::snprintf(fb, sizeof(fb), "BOT %d FINISHED OFF +$100", b.id + 1);
                PushFeed(fb);
            }
            if (shotKind_ != kShotStab && shotKind_ != kShotSlash) {  // a blade never takes anything off
                static const unsigned kBitOfPart[7] = {kCutLegL, kCutLegR, 0u, kCutHead, kCutArmL, kCutArmR, 0u};
                const unsigned bit = kBitOfPart[partIdx];
                if (bit == kCutHead) {
                    if (shotKind_ == kShotPellet) ++headPellets_;
                    if (DestroysHead(damage)) Sever(b, bit, d, 4.0f);
                    else BreakHead(b, d, hitP);
                } else if (bit && (damage >= 80 || shotKind_ == kShotPellet) && Rand() < 0.4f) {
                    Sever(b, bit, d, 4.0f);
                }
            }
            return;
        }
        int dmg = static_cast<int>(static_cast<float>(damage) * mult);
        if (cfg_.blood && mult >= 4.0f && shotKind_ != kShotStab && shotKind_ != kShotSlash)
            dmg = std::max(dmg, b.hp);  // nobody stays up with a piece of the head gone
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
        if (mult < 4.0f) CheckSpine(b, d, hitP, damage, partIdx);
        if (partIdx == 3 && shotKind_ == kShotPellet) ++headPellets_;
        AddWound(b, hitP, blade ? cutAngle : Rand() * gm::kPi, d);
        const int n = 8 + dmg / 5 + (head && !blade ? 14 : 0);
        if (blade) {  // nothing goes through: blood is flicked off along the cut and runs back at the hand
            SpawnBlood(hitP, side, n, 2.4f, 1.1f);
            SpawnBlood(hitP, {-d.x, 0.2f, -d.z}, n / 2, 1.6f, 0.8f);
            SpawnMist(hitP, side, 3);
            AddBloodDecal({hitP.x + side.x * 0.45f, 0.0f, hitP.z + side.z * 0.45f}, 1, 1.0f, 0.10f, false);
            AddSplats(1);
        } else {
            SpawnBlood(hitP, d, n, head ? 6.5f : 4.5f, 1.3f);
            SpawnBlood(hitP, {-d.x, -d.y, -d.z}, n / 3, 1.8f, 0.8f);
            SpawnMist(hitP, d, 8 + (head ? 8 : 0));
            SpawnMist(hitP, {-d.x, -d.y, -d.z}, 5);
            BloodPuffs(hitP, d, 3 + (head ? 3 : 0), 0.55f);
        }
        if (!blade) {  // the exit wound paints whatever stands behind the target
            float bt = 3.2f;
            RayHit h, best;
            bool any = false;
            for (const Aabb& box : map_.solids)
                if (RayAabb(hitP, d, box, bt, h) && h.t < bt) { bt = h.t; best = h; any = true; }
            if (any && damage >= 30) {
                const Float3 at{hitP.x + d.x * bt, hitP.y + d.y * bt, hitP.z + d.z * bt};
                const float big = damage >= 70 ? 0.55f : 0.26f;
                AddBloodDecal(at, best.axis, best.sign, big, false);
                for (int i = 0; i < (damage >= 70 ? 4 : 2); ++i) {
                    Float3 q = at;
                    float* c[3] = {&q.x, &q.y, &q.z};
                    *c[(best.axis + 1) % 3] += (Rand() - 0.5f) * big * 2.2f;
                    *c[(best.axis + 2) % 3] += (Rand() - 0.5f) * big * 2.2f;
                    AddBloodDecal(q, best.axis, best.sign, big * 0.3f, false);
                }
            }
        }
        if (b.hp <= 0) {
            b.alive = false;
            b.deadT = 0;
            b.fall = 0;
            b.speed = 0;
            const float fx = std::sin(b.yaw), fz = std::cos(b.yaw);
            b.fallDir = (d.x * fx + d.z * fz) > 0.0f ? 1.0f : -1.0f;  // shot from behind: falls forward
            b.state = kBotNormal;
            b.grab = 0;
            b.grabAmt = 0;
            b.writheT = head ? 3.2f + Rand() * 2.4f : 2.5f + Rand() * 3.5f;  // every kill ends in convulsions on the ground
            b.writhePhase = Rand() * 6.0f;
            b.moanT = 0.25f;
            b.bled = false;
            TrySlump(b);
            if (!b.slump) {
                const float push = blade ? 0.7f : std::clamp(static_cast<float>(damage) / 22.0f, 1.2f, 4.5f);
                StartBotRagdoll(b, {d.x * push, d.y * push + 0.3f, d.z * push}, hitP);
            }
            if (!head && Rand() < 0.8f) Emit(PickCry(1), VoiceGain(b));
            b.x += d.x * 0.12f;
            b.z += d.z * 0.12f;
            ++kills_;
            money_ += 300;
            hitMarker_ = 0.35f;
            lastKill_ = true;
            SpawnBlood(hitP, blade ? side : d, blade ? 14 : head ? 40 : 24, blade ? 2.6f : head ? 7.0f : 5.0f, 1.8f);
            AddBloodDecal({b.x, 0.0f, b.z}, 1, 1.0f, 0.35f, true);
            trauma_ = std::min(1.0f, trauma_ + 0.1f);
            // A sniper round or a shotgun at arm's length bursts the head at once and can tear off limbs.
            // Pistols and rifles need two rounds to take the whole head; a blade leaves cuts and nothing else.
            const float over = static_cast<float>(-b.hp);
            unsigned cut = 0;
            const bool blade = shotKind_ == kShotStab || shotKind_ == kShotSlash;
            const bool heavy = !blade && (damage >= 80 || shotKind_ == kShotPellet);
            switch (partIdx) {
                case 3:
                    if (blade) break;
                    if (DestroysHead(damage)) cut = kCutHead;
                    else BreakHead(b, d, hitP);
                    break;
                case 4:
                case 5:
                    if (heavy && over >= 6.0f && Rand() < 0.6f) cut = partIdx == 4 ? kCutArmL : kCutArmR;
                    break;
                case 0:
                case 1:
                    if (heavy && over >= 6.0f && Rand() < 0.5f) cut = partIdx == 0 ? kCutLegL : kCutLegR;
                    break;
                default:  // a heavy round through the chest can take an arm with it
                    if (heavy && over >= 35.0f && Rand() < 0.4f) cut = Rand() < 0.5f ? kCutArmL : kCutArmR;
                    break;
            }
            const bool burst = (cut & kCutHead) != 0;
            if (cut) Sever(b, cut, d, 3.0f + std::min(over, 80.0f) * 0.05f, burst);
            char buf[48];
            if (b.guard) std::snprintf(buf, sizeof(buf), "GUARD ELIMINATED +$300");
            else std::snprintf(buf, sizeof(buf), head ? "HEADSHOT! BOT %d +$300" : "BOT %d ELIMINATED +$300", b.id);
            PushFeed(buf);
        } else if (b.state != kBotNeck) {
            // not dead: the wound hurts. Throat shots bleed out, limbs and body make the bot clutch the spot.
            if (partIdx == kNeckPart) StartClutch(b, partIdx, true);
            else if (partIdx != 3 && Rand() < 0.8f) StartClutch(b, partIdx, false);
            else Emit(PickCry(0), VoiceGain(b) * 0.9f);
        }
    }
}

namespace {

// which recording a weapon fires
Snd ShotSound(const char* id, int slot) {
    if (!std::strcmp(id, "eagle_4s") || !std::strcmp(id, "marksman_sd")) return Snd::Silenced;
    if (!std::strcmp(id, "marshal_45") || !std::strcmp(id, "hammer_50")) return Snd::HeavyPistol;
    if (!std::strcmp(id, "eagle_4") || !std::strcmp(id, "aegis") || !std::strcmp(id, "nomad")) return Snd::Carbine;
    if (slot <= 5) return Snd::Pistol;
    if (slot <= 10) return Snd::Smg;
    if (slot <= 16) return Snd::Rifle;
    if (slot <= 19) return Snd::Sniper;
    if (slot <= 22) return Snd::Shotgun;
    return Snd::Lmg;
}

}  // namespace

void Game::Fire() {
    WeaponInstance& w = slots_[cur_];
    const WeaponStats& st = *w.st;
    --w.ammo;
    fireCd_ = 60.0f / static_cast<float>(st.rpm) + std::min(0.0f, fireCd_);
    const float adsCut = 1.0f - 0.55f * SmoothStep(adsT_);

    float spread = st.spread + speedFrac_ * (st.pellets > 1 ? 0.6f : 2.4f) + (body_.onGround ? 0.0f : 3.5f) + bloom_;
    if (st.damage >= 80) spread += speedFrac_ * 5.0f;  // snipers are inaccurate on the move
    spread *= adsCut * (1.0f - 0.35f * SmoothStep(crouchT_));
    const int si = StatsIndex(&st);
    shotKind_ = st.pellets > 1 ? kShotPellet : kShotBullet;
    shotExits_ = (si >= 11 && si <= 16) || si > 22;  // rifles and the machine gun
    headPellets_ = 0;
    ++shotSeq_;
    for (int i = 0; i < st.pellets; ++i) CastBullet(Eye(), ConeDir(spread), st.damage, 90.0f, true);
    shotKind_ = kShotBullet;
    shotExits_ = false;
    const Snd report = ShotSound(w.st->id, si);
    Emit(report, 1.2f);
    if (!fly_) MakeNoise({body_.x, 0.0f, body_.z}, report == Snd::Silenced ? 12.0f : 45.0f);

    // recoil: climbs while the trigger is held, with a drifting side pattern
    sinceShot_ = 0.0f;
    const float climb = 1.0f + std::min(recoilShots_, 10) * 0.06f;
    const float kick = st.kick * 1.2f * climb * (1.0f - 0.35f * SmoothStep(adsT_)) * (1.0f - 0.38f * SmoothStep(crouchT_));
    ++recoilShots_;
    bloom_ = std::min(bloom_ + st.kick * 0.3f, 3.0f);
    punch_ = std::min(punch_ + kick * kDeg, 14.0f * kDeg);
    const float pattern = std::sin(static_cast<float>(recoilShots_) * 1.3f);
    punchYaw_ += (pattern * 0.45f + (Rand() - 0.5f) * 0.55f) * kick * 0.6f * kDeg;
    trauma_ = std::min(1.0f, trauma_ + 0.09f + st.kick * 0.02f);
    kickAnim_ = 1.0f;
    kickZ_ = std::min(1.0f, kickZ_ + 0.85f);
    jitX_ += (Rand() - 0.5f) * 0.05f * (1.0f - 0.5f * SmoothStep(adsT_));
    jitY_ += (0.3f + Rand() * 0.7f) * 0.035f * (1.0f - 0.5f * SmoothStep(adsT_));
    swayRoll_ += (Rand() - 0.5f) * 0.10f;
    flash_ = 0.06f;
    muzzleSmoke_ = true;
    const std::string_view id = st.id;
    if (id == "longbow" || id == "osprey" || id == "breaker_pump") {  // worked by hand after the shot
        ejectIn_ = 0.47f * 60.0f / static_cast<float>(st.rpm);
        ejectSlot_ = cur_;
    } else if (id != "thumper") {  // the double barrel keeps its hulls until it is broken open
        EjectCasing();
    }
}

// Starts the next knife move; the blade does its damage part of the way through (UpdateMelee).
void Game::Melee() {
    meleeKind_ = meleeIdle_ > 1.1f ? 0 : (meleeKind_ + 1) % 3;  // slash, backhand, then a stab
    const bool stab = meleeKind_ == 2;
    meleeDur_ = stab ? 0.62f : 0.46f;
    fireCd_ = stab ? 0.66f : 0.48f;
    meleeAnim_ = 1.0f;
    ++shotSeq_;
    meleeHit_ = false;
    meleeIdle_ = 0.0f;
    Emit(Snd::Knife);
}

void Game::UpdateMelee(float dt) {
    meleeIdle_ += dt;
    if (meleeAnim_ <= 0.0f) return;
    meleeAnim_ = std::max(0.0f, meleeAnim_ - dt / meleeDur_);
    const bool stab = meleeKind_ == 2;
    if (meleeHit_ || 1.0f - meleeAnim_ < (stab ? 0.42f : 0.36f)) return;
    meleeHit_ = true;
    if (cur_ != 2 || !alive_) return;
    shotKind_ = stab ? kShotStab : kShotSlash;
    CastBullet(Eye(), AimDir(), slots_[cur_].st->damage + (stab ? 25 : 0), 1.9f, false);
    shotKind_ = kShotBullet;
}

void Game::DamagePlayer(int amount, float sourceAngle) {
    if (!alive_ || fly_) return;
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

float Game::FloorBelow2(Float3 p) const {
    float g = 0.0f;
    for (const Aabb& b : map_.solids) {
        if (b.y1 > p.y + 0.15f) continue;
        if (p.x < b.x0 || p.x > b.x1 || p.z < b.z0 || p.z > b.z1) continue;
        g = std::max(g, b.y1);
    }
    return g;
}

Snd Game::PickCry(int mode) {
    const float r = Rand();
    const Snd screams[3] = {Snd::Scream, Snd::Scream2, Snd::CryNo};
    const Snd pleas[6] = {Snd::Help, Snd::Help2, Snd::NoNo, Snd::NoNo2, Snd::StopPlease, Snd::StopPlease2};
    auto plea = [&]() { return pleas[static_cast<int>(Rand() * 5.99f)]; };
    auto scream = [&]() { return screams[static_cast<int>(Rand() * 2.99f)]; };
    if (mode == 1) return r < 0.55f ? scream() : plea();       // dying: screams and begging
    if (mode == 2) return r < 0.5f ? plea() : Snd::Groan;      // lying wounded
    return r < 0.3f ? scream() : (r < 0.75f ? plea() : Snd::Yelp);  // hit
}

float Game::VoiceGain(const Bot& b) const {
    const float dx = b.x - body_.x, dz = b.z - body_.z;
    return std::clamp(1.15f - std::sqrt(dx * dx + dz * dz) / 32.0f, 0.12f, 1.0f);
}

// Tries a step in world direction `ang`; false if a wall is in the way.
bool Game::BotStep(Bot& b, float ang, float dist) {
    const float nx = b.x + std::sin(ang) * dist, nz = b.z + std::cos(ang) * dist;
    if (Blocked(map_.solids, nx, 0.0f, nz)) return false;
    if (nz < kBotMinZ && nz < b.z) return false;  // never deeper into the spawn yard
    if (nx < map_.minX + 0.6f || nx > map_.maxX - 0.6f || nz < map_.minZ + 0.6f || nz > map_.maxZ - 0.6f) return false;
    b.x = nx;
    b.z = nz;
    return true;
}

void Game::StartClutch(Bot& b, int part, bool neck) {
    b.grabSide = (part == 0 || part == 4) ? -1 : 1;
    if (neck) {
        b.state = kBotNeck;
        b.neckT = 3.0f + Rand() * 1.4f;
        b.grab = 1;
        b.spurt = b.neckT;
        b.spurtPulse = 0.0f;
        b.moanT = 0.0f;
        b.crouchWant = 0.0f;
        Emit(Rand() < 0.7f ? PickCry(1) : Snd::CryNo, VoiceGain(b) * 0.8f);
        return;
    }
    b.state = kBotClutch;
    b.stateT = 0.9f + Rand() * 1.0f;
    b.grab = (part == 4 || part == 5) ? 2 : (part == 0 || part == 1) ? 3 : 4;
    b.crouchWant = (b.grab == 3) ? 0.7f : 0.0f;
    b.limp = b.grab == 3 ? 6.0f : 0.0f;
    Emit(PickCry(0), VoiceGain(b));
}

// A bot that was shot through the throat finally collapses.
void Game::FinishBleedOut(Bot& b) {
    b.alive = false;
    b.hp = 0;
    b.deadT = 0;
    b.fall = 0;
    b.speed = 0;
    b.fallDir = Rand() < 0.5f ? 1.0f : -1.0f;
    b.state = kBotNormal;
    b.bled = true;
    TrySlump(b);
    if (!b.slump) StartBotRagdoll(b, {0, 0, 0}, {b.x, 1.4f, b.z});
    b.writheT = 4.5f + Rand() * 2.0f;
    b.writhePhase = Rand() * 6.0f;
    b.moanT = 0.2f;
    ++kills_;
    money_ += 300;
    lastKill_ = true;
    hitMarker_ = 0.35f;
    AddBloodDecal({b.x, 0.0f, b.z}, 1, 1.0f, 0.5f, true);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "BOT %d BLED OUT +$300", b.id);
    PushFeed(buf);
}

void Game::UpdateBots(float dt) {
    if (!nav_.Ready()) {
        nav_.Build(map_.solids, map_.minX, map_.maxX, map_.minZ, map_.maxZ);
        nav_.Forbid(kBotMinZ);
    }
    const Float3 pe = Eye();
    speechT_ = std::max(0.0f, speechT_ - dt);
    for (Bot& b : bots_) {
        b.flinch = std::max(0.0f, b.flinch - dt * 4.5f);
        for (int side = 0; side < 2; ++side)
            if (b.eye[side] == 1 && (b.eyeT[side] -= dt) <= 0.0f) PopEye(b, side, {0.0f, 0.0f, 0.0f}, 2);
        if (b.alive && b.speed > 0.4f) {  // bots track blood too
            if (StandsInBlood(b.x, b.z)) b.bloodySteps = 10;
            const int step = static_cast<int>(std::floor(b.phase / gm::kPi));
            if (step != b.lastStep) {
                b.lastStep = step;
                if (b.bloodySteps > 0 && !StandsInBlood(b.x, b.z)) {
                    AddFootprint(b.x, b.z, b.yaw, (step & 1) ? 1.0f : -1.0f, static_cast<float>(b.bloodySteps) / 10.0f);
                    --b.bloodySteps;
                }
            }
        }
        if (!b.alive) {
            b.deadT += dt;
            if (b.deadT > 0.35f) DropWeapon(b);
            b.fall = std::min(1.0f, b.fall + dt / (b.slump ? 1.1f : 0.85f));
            b.crouchT = 0.0f;
            if (b.rag.on) UpdateRagdoll(b, dt);
            if (b.slump && !b.rag.on) {  // slides back to the wall while turning its back to it
                b.sit = std::min(1.0f, b.sit + dt * 3.0f);
                const float k = std::min(1.0f, dt * 5.0f);
                b.x += (b.slumpX - b.x) * k;
                b.z += (b.slumpZ - b.z) * k;
                float da = b.slumpYaw - b.yaw;
                while (da > gm::kPi) da -= 2.0f * gm::kPi;
                while (da < -gm::kPi) da += 2.0f * gm::kPi;
                b.yaw += da * k;
            }
            if (b.writheT > 0.0f && b.fall > 0.5f) {  // twitching, moaning on the ground
                b.writheT -= dt;
                b.writhePhase += dt * (6.0f + 4.0f * std::min(1.0f, b.writheT));
                b.moanT -= dt;
                if (b.moanT <= 0.0f) {
                    b.moanT = (b.bled ? 1.5f : 1.7f) + Rand() * 0.8f;
                    if (b.severed & kCutHead) Emit(Snd::Splat, 0.5f);  // no head, no voice: only wet convulsions
                    else Emit(b.bled ? Snd::Gurgle : PickCry(2), VoiceGain(b) * 0.85f);
                }
                if (b.bled) {
                    b.bleedT -= dt;
                    if (b.bleedT <= 0.0f) {
                        b.bleedT = 0.28f;
                        const float hx = b.rag.on ? b.rag.p[kJChest].x : b.x + std::sin(b.yaw) * 0.55f * b.fallDir;
                        const float hz = b.rag.on ? b.rag.p[kJChest].z : b.z + std::cos(b.yaw) * 0.55f * b.fallDir;
                        SpawnBlood({hx, 0.2f, hz}, {0, 1, 0}, 5, 1.6f, 0.5f);
                        if (Rand() < 0.4f) AddBloodDecal({hx, 0.0f, hz}, 1, 1.0f, 0.18f, true);
                    }
                }
            }
            if (b.spurt > 0.0f && b.severed) {  // arterial spray from the stumps, in pulses like a heartbeat
                b.spurt -= dt;
                b.spurtPulse -= dt;
                if (b.spurtPulse <= 0.0f) {
                    b.spurtPulse = 0.32f;
                    const Mat4 place = BotPlace(b);
                    const float power = 1.0f + 3.2f * std::clamp(b.spurt / 6.0f, 0.0f, 1.0f);
                    for (unsigned bit = 1, i = 0; bit <= kCutLegR; bit <<= 1, ++i) {
                        if (!(b.severed & bit)) continue;
                        Float3 p0 = gm::TransformPoint(place, b.stump[i]);
                        Float3 p1 = gm::TransformPoint(place, {b.stump[i].x, b.stump[i].y + (bit == kCutHead ? 0.3f : -0.3f), b.stump[i].z});
                        if (b.rag.on) {  // the stumps move with the physics body
                            const int root = bit == kCutHead ? kJChest : bit == kCutArmL ? kJShL : bit == kCutArmR ? kJShR : bit == kCutLegL ? kJHipL : kJHipR;
                            const int from = bit == kCutHead ? kJPelvis : bit == kCutArmL || bit == kCutArmR ? kJChest : kJPelvis;
                            p0 = b.rag.p[root];
                            p1 = {p0.x * 2.0f - b.rag.p[from].x, p0.y * 2.0f - b.rag.p[from].y, p0.z * 2.0f - b.rag.p[from].z};
                        }
                        const Float3 dirv = gm::Normalize(gm::Sub(p1, p0));
                        SpawnBlood(p0, dirv, 7, power, 0.45f);
                        BloodPuffs(p0, dirv, 3, 0.5f + 0.25f * power);
                    }
                }
            }
            // the guard stays gone until you have been away for a while
            const bool back = !b.guard ? b.deadT > 8.5f
                                       : b.deadT > 40.0f && (pe.x - b.homeX) * (pe.x - b.homeX) + (pe.z - b.homeZ) * (pe.z - b.homeZ) > 196.0f;
            if (back) {
                b.alive = true;
                b.dropped = false;
                b.hp = 100;
                b.x = b.homeX;
                b.z = b.homeZ;
                b.wp = 0;
                b.dir = 1;
                b.alert = 0;
                b.fall = 0;
                b.sit = 0;
                b.slump = false;
                b.spine = false;
                b.backHits = 0;
                b.backShot = -1;
                b.eye[0] = b.eye[1] = 0;
                b.rag.on = false;
                b.bloodySteps = 0;
                b.aimT = 0;
                b.wounds.clear();
                b.helmetOff = false;
                b.headBroke = 0;
                b.severed = 0;
                b.spurt = 0;
                b.state = kBotNormal;
                b.grab = 0;
                b.grabAmt = 0;
                b.crouchT = b.crouchWant = 0;
                b.writheT = 0;
                b.bled = false;
                b.limp = 0;
                b.brave = Rand();
                b.mind = BotMind{};
                if (b.guard) ResetGuard(b);
            }
            continue;
        }
        b.flash -= dt;
        b.hitFlash -= dt;
        b.shootCd -= dt;
        b.alert -= dt;
        b.limp = std::max(0.0f, b.limp - dt);
        b.crouchT = Approach(b.crouchT, b.crouchWant, dt * 4.0f);
        b.grabAmt = Approach(b.grabAmt, b.grab ? 1.0f : 0.0f, dt * 6.0f);
        if (!b.grab && b.grabAmt <= 0.0f) b.grabSide = 1;

        if (b.guard && b.state != kBotNeck) {
            UpdateGuard(b, dt);
            continue;
        }
        if (b.guard) {  // a throat wound: no more sitting or holding hands up
            b.chair = Approach(b.chair, 0.0f, dt * 3.0f);
            b.handsUp = Approach(b.handsUp, 0.0f, dt * 3.0f);
            b.kneel = Approach(b.kneel, 0.0f, dt * 2.0f);
        }

        const float px = b.x, pz = b.z;
        const float dx = pe.x - b.x, dz = pe.z - b.z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        const float toPlayer = std::atan2(dx, dz);
        float diff = toPlayer - b.yaw;
        while (diff > gm::kPi) diff -= 2.0f * gm::kPi;
        while (diff < -gm::kPi) diff += 2.0f * gm::kPi;
        auto turnTo = [&](float target, float rate) {
            float w = target - b.yaw;
            while (w > gm::kPi) w -= 2.0f * gm::kPi;
            while (w < -gm::kPi) w += 2.0f * gm::kPi;
            b.yaw += std::clamp(w, -rate * dt, rate * dt);
        };

        bool sees = false;
        if (alive_ && !fly_ && !InSpawn() && dist < 35.0f && (b.alert > 0.0f || std::fabs(diff) < 1.4f))
            sees = LineOfSight(map_.solids, {b.x, 1.55f, b.z}, {pe.x, pe.y - 0.1f, pe.z});

        bool busy = false;
        if (b.state == kBotNeck) {  // shot through the throat: both hands clamp it, blood pumps out, then the legs give way
            busy = true;
            b.neckT -= dt;
            b.aimT = Approach(b.aimT, 0.0f, dt * 4.0f);
            b.spurtPulse -= dt;
            if (b.spurtPulse <= 0.0f) {
                b.spurtPulse = 0.16f;
                const Mat4 place = BotPlace(b);
                const Float3 np = gm::TransformPoint(place, {0.0f, 1.42f - 0.4f * b.crouchT, 0.10f});
                const float fade = std::clamp(b.neckT / 3.0f, 0.25f, 1.0f);
                SpawnBlood(np, {std::sin(b.yaw) * 0.6f, 0.5f, std::cos(b.yaw) * 0.6f}, 7, 2.0f + 3.0f * fade, 0.7f);
                SpawnMist(np, {std::sin(b.yaw), 0.3f, std::cos(b.yaw)}, 4);
                if (Rand() < 0.5f) AddBloodDecal({b.x + (Rand() - 0.5f) * 0.6f, 0.0f, b.z + (Rand() - 0.5f) * 0.6f}, 1, 1.0f, 0.12f + 0.12f * Rand(), true);
            }
            b.moanT -= dt;
            if (b.moanT <= 0.0f) {
                b.moanT = 1.2f + Rand() * 0.4f;
                Emit(Snd::Gurgle, VoiceGain(b));
            }
            // staggers about blindly, then drops to the knees
            b.fleeAng += (Rand() - 0.5f) * 6.0f * dt;
            b.yaw += std::sin(b.neckT * 3.0f) * 1.4f * dt;
            if (b.neckT > 1.2f) BotStep(b, b.yaw + b.fleeAng * 0.2f, 0.9f * dt);
            b.crouchWant = b.neckT < 1.5f ? 0.8f : 0.0f;
            if (b.neckT <= 0.0f) FinishBleedOut(b);
        } else if (b.state == kBotClutch) {
            busy = true;
            b.stateT -= dt;
            b.aimT = Approach(b.aimT, 0.0f, dt * 4.0f);
            turnTo(toPlayer, 1.5f);
            b.moanT -= dt;
            if (b.moanT <= 0.0f) {
                b.moanT = 0.7f + Rand() * 0.4f;
                if (Rand() < 0.6f) Emit(Snd::Groan, VoiceGain(b) * 0.8f);
            }
            if (b.grab == 3) BotStep(b, toPlayer + 3.14f, 0.35f * dt);  // limps away from the pain
            if (b.stateT <= 0.0f) {
                b.grab = 0;
                b.crouchWant = 0.0f;
                if (b.hp < 45 && b.brave < 0.7f) {
                    b.state = kBotFlee;
                    b.stateT = 3.0f + Rand() * 2.5f;
                    b.fleeAng = toPlayer + 3.14159f;
                } else if (b.hp < 80 && Rand() < 0.4f) {
                    b.state = kBotHide;
                    b.stateT = 2.5f + Rand() * 2.5f;
                    b.crouchWant = 1.0f;
                } else {
                    b.state = kBotNormal;
                    b.alert = 5.0f;
                }
            }
        } else if (b.state == kBotFlee) {  // runs away, then ducks into cover
            busy = true;
            b.stateT -= dt;
            b.aimT = Approach(b.aimT, 0.0f, dt * 4.0f);
            b.crouchWant = 0.0f;
            BotFlee(b, dt);
            if (Rand() < dt * 0.5f) Emit(PickCry(0), VoiceGain(b) * 0.75f);
            if (b.stateT <= 0.0f || dist > 28.0f) {
                b.state = kBotHide;
                b.stateT = 3.0f + Rand() * 3.0f;
                b.crouchWant = 1.0f;
            }
        } else if (b.state == kBotHide) {
            busy = true;
            b.stateT -= dt;
            b.aimT = Approach(b.aimT, 0.3f, dt * 3.0f);
            b.crouchWant = 1.0f;
            if (sees) turnTo(toPlayer, 2.0f);
            if (b.stateT <= 0.0f) {  // peeks back out
                b.state = kBotNormal;
                b.crouchWant = 0.0f;
                b.alert = 5.0f;
            }
        }

        if (!busy) {
            // a cowardly bot that has watched the player win decides it is outgunned
            if (sees && b.brave < 0.4f && kills_ >= 2 && Rand() < dt * 0.25f) {
                b.state = kBotFlee;
                b.stateT = 3.0f + Rand() * 2.0f;
                b.mind.hasGoal = false;
                continue;
            }
            ThinkBot(b, dt);
        }

        // animation state from the real movement
        const float moved = std::sqrt((b.x - px) * (b.x - px) + (b.z - pz) * (b.z - pz));
        const float v = dt > 0.0f ? moved / dt : 0.0f;
        b.speed += (v - b.speed) * std::min(1.0f, dt * 8.0f);
        if (b.speed > 0.15f) {  // the same gait the model is posed with, so planted feet do not slide
            b.phase += dt * 2.0f * gm::kPi * GaitOf(b.speed, b.crouchT).rate;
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
    if (screen_ == 1 || screen_ == 3) {
        const PauseLayout m = PauseMenuLayout(screenW_, screenH_);
        const int n = PauseButtonCount(screen_);
        for (int i = 0; i < n; ++i) {
            if (!m.buttons[i].Hit(x, y)) continue;
            if (screen_ == 1) {
                if (i == 0) screen_ = 0;
                else if (i == 1) { menuBack_ = 1; screen_ = 2; }
                else if (i == 2) { menuBack_ = 1; screen_ = 4; }
                else if (i == 3) Reset();
                else quit_ = true;
            } else {
                if (i == 0) { Reset(); screen_ = 0; }
                else if (i == 1) { menuBack_ = 3; screen_ = 2; }
                else if (i == 2) { menuBack_ = 3; screen_ = 4; }
                else quit_ = true;
            }
            return;
        }
    } else if (screen_ == 4) {
        const SettingsLayout m = SettingsMenuLayout(screenW_, screenH_);
        if (m.back.Hit(x, y)) screen_ = menuBack_;
    } else if (screen_ == 2) {
        const SettingsLayout m = SettingsMenuLayout(screenW_, screenH_);
        if (m.back.Hit(x, y)) {
            screen_ = menuBack_;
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
        p.respawn = p.dropped ? 1e9f : 10.0f;
    }
    if (p.dropped && p.present) p.life = 45.0f;  // the weapon we swapped out lies there now
    char buf[48];
    std::snprintf(buf, sizeof(buf), "PICKED UP %s", WeaponName(*taken));
    PushFeed(buf);
    cur_ = -1;  // force the switch animation even when the slot is the same
    Select(slot);
    Emit(Snd::Pickup);
}

// ------------------------------------------------------------------ camera

void Game::UpdateCamera(float dt, float stepSpeed) {
    const float shake = cfg_.shake * (cfg_.bodycam > 0 ? 1.0f : 0.7f);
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
    const float breath = (cfg_.bodycam > 0 ? 1.0f + 0.3f * cfg_.bodycam : 0.8f) * shake * adsDamp;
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

    // how fast the view turns (motion blur and rolling shutter of the body camera)
    const float vy = yaw_ + punchYaw_ + camYaw_, vp = pitch_ + punch_ + camPitch_;
    float dy = vy - viewYawPrev_;
    while (dy > gm::kPi) dy -= 2.0f * gm::kPi;
    while (dy < -gm::kPi) dy += 2.0f * gm::kPi;
    const float inv = dt > 1e-4f ? 1.0f / dt : 0.0f, blend = std::min(1.0f, dt * 18.0f);
    turnX_ += (dy * inv - turnX_) * blend;
    turnY_ += ((vp - viewPitchPrev_) * inv - turnY_) * blend;
    viewYawPrev_ = vy;
    viewPitchPrev_ = vp;

    const Float3 e = Eye();
    float roofed = 0.0f;
    for (const auto& r : map_.interiors)
        if (e.x > r[0] && e.z > r[1] && e.x < r[2] && e.z < r[3] && e.y < 4.0f) roofed = 1.0f;
    camSun_ += (SunAt({e.x, e.y - 0.25f, e.z}) - camSun_) * std::min(1.0f, dt * 7.0f);
    camRoofed_ += (roofed - camRoofed_) * std::min(1.0f, dt * 1.6f);  // the camera's slow auto exposure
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
            menuBack_ = 1;
            menuOpen_ = false;
        } else if (screen_ == 1) {
            screen_ = 0;
        } else if (screen_ == 2 || screen_ == 4) {
            screen_ = menuBack_;
        }
    }
    if (screen_ != 0) {
        menuT_ += dt;
        turnX_ = turnY_ = 0.0f;
        if (screen_ == 3 || screen_ == 4 || (screen_ == 2 && menuBack_ == 3)) {
            yaw_ = 0.5f + menuT_ * 0.10f;
            pitch_ = -0.04f;
        }
        if (in.tap) HandlePauseTap(in.tapX, in.tapY);
        in.fireEdge = in.reloadEdge = in.useEdge = in.buyEdge = in.tap = in.aimEdge = in.pauseEdge = in.crouchEdge = in.grenadeEdge = in.flyEdge = in.inspectEdge = false;
        in.selectEdge = -1;
        return;
    }

    time_ += dt;
    hitMarker_ = std::max(0.0f, hitMarker_ - dt);
    hurt_ = std::max(0.0f, hurt_ - dt);
    flash_ = std::max(0.0f, flash_ - dt);
    kickAnim_ = std::max(0.0f, kickAnim_ - dt * 9.0f);
    kickZ_ = std::max(0.0f, kickZ_ - dt * 7.0f);
    UpdateMelee(dt);
    // the knife takes longer to draw: it is flipped open on the way up
    if (slots_[cur_].st) switchAnim_ = std::max(0.0f, switchAnim_ - dt / DrawTime(*slots_[cur_].st) * (drawFast_ ? 4.0f : 1.0f));
    fireCd_ = fireCd_ > 0.0f ? fireCd_ - dt : 0.0f;  // keeps this frame's overshoot for Fire()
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
    for (Pickup& p : pickups_) {
        if (p.dropped) {
            if (p.present && (p.life -= dt) <= 0.0f) p.present = false;
            continue;
        }
        if (!p.present && (p.respawn -= dt) <= 0.0f) {
            p.present = true;
            p.w = p.home;
        }
    }

    UpdateBots(dt);
    UpdateBlood(dt);
    UpdateGrenades(dt);
    UpdatePuffs(dt);
    UpdateSupplies(dt);
    blastFlash_ = std::max(0.0f, blastFlash_ - dt * 1.4f);
    jitX_ *= std::max(0.0f, 1.0f - dt * 14.0f);
    jitY_ *= std::max(0.0f, 1.0f - dt * 14.0f);
    UpdateCasings(dt);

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
        inspecting_ = false;
        inspectW_ = 0.0f;
        UpdateCamera(dt, 0.0f);
        if (deadT_ > 2.5f) Respawn();
        in.fireEdge = in.reloadEdge = in.useEdge = in.buyEdge = in.tap = in.aimEdge = in.pauseEdge = in.crouchEdge = in.grenadeEdge = in.flyEdge = in.inspectEdge = false;
        in.selectEdge = -1;
        return;
    }

    // ---- buy menu ----
    if (in.buyEdge) menuOpen_ = !menuOpen_;
    if (in.tap && menuOpen_) HandleMenuTap(in.tapX, in.tapY);
    if (menuOpen_) {
        in.moveX = in.moveZ = 0;
        in.fireHeld = in.fireEdge = in.reloadEdge = in.useEdge = in.jumpHeld = in.aimHeld = in.aimEdge = in.inspectEdge = false;
        in.selectEdge = -1;
    }

    const WeaponStats& st = *slots_[cur_].st;
    const int curIdx = StatsIndex(&st);

    // ---- sprint, aim ----
    const float inLen = std::sqrt(in.moveX * in.moveX + in.moveZ * in.moveZ);
    sprintBlock_ = std::max(0.0f, sprintBlock_ - dt);
    if (in.fireHeld || in.fireEdge || in.aimHeld || reloading_) sprintBlock_ = 0.35f;
    // crouch: toggle or hold; sprinting and jumping stand the player up
    bool crouchWant = false;
    if (cfg_.toggleCrouch) {
        if (in.crouchEdge) crouchToggle_ = !crouchToggle_;
        crouchWant = crouchToggle_;
    } else {
        crouchToggle_ = false;
        crouchWant = in.crouchHeld;
    }
    if (in.jumpHeld) {
        crouchWant = false;
        crouchToggle_ = false;
    }
    if (in.flyEdge) {
        fly_ = !fly_;
        body_.vy = 0.0f;
        velX_ = velZ_ = 0.0f;
        PushFeed(fly_ ? "FLY MODE ON - BOTS IGNORE YOU" : "FLY MODE OFF");
    }
    if (in.grenadeEdge) ThrowGrenade();
    crouchT_ = Approach(crouchT_, crouchWant ? 1.0f : 0.0f, dt / 0.16f);
    const float crouchS = SmoothStep(crouchT_);
    const bool sprinting = body_.onGround && inLen > 0.93f && in.moveZ > 0.4f && sprintBlock_ <= 0.0f && adsT_ < 0.2f && crouchT_ < 0.3f;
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
    if (fly_) {  // test mode: free flight through everything
        const Float3 vd = ViewDir();
        const Float3 rt = gm::Normalize(gm::Cross({0, 1, 0}, vd));
        const float mx = in.moveX, mz = in.moveZ;
        const float sp = (inLen > 0.93f ? 20.0f : 9.0f);
        body_.x += (vd.x * mz + rt.x * mx) * sp * dt;
        body_.y += (vd.y * mz) * sp * dt + ((in.jumpHeld ? 7.0f : 0.0f) - ((in.crouchHeld || crouchT_ > 0.5f) ? 7.0f : 0.0f)) * dt;
        body_.z += (vd.z * mz + rt.z * mx) * sp * dt;
        body_.y = std::clamp(body_.y, -6.0f, 60.0f);
        body_.vy = 0.0f;
        body_.onGround = false;
        velX_ = velZ_ = 0.0f;
    } else {
        float target = 0.0f;
        if (inLen > 0.05f) {
            if (sprinting) target = 6.3f * st.speed;
            else target = 4.4f * st.speed * std::min(1.0f, inLen / 0.93f);
            target *= 1.0f - 0.45f * SmoothStep(adsT_);
            target *= 1.0f - 0.5f * crouchS;
            if (dragging_ >= 0) target *= 0.55f;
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
        const float target = body_.y + kEyeHeight - 0.50f * SmoothStep(crouchT_) - landDip_;
        if (body_.onGround && std::fabs(target - eyeY_) < 1.2f) eyeY_ += (target - eyeY_) * std::min(1.0f, dt * 16.0f);
        else eyeY_ = target;
    }

    // footsteps follow the walk cycle
    if (body_.onGround && !fly_ && StandsInBlood(body_.x, body_.z)) bloodySteps_ = 12;  // boots soaked
    if (body_.onGround && speedMs_ > 0.6f) {
        bobPhase_ += dt * speedMs_ * gm::kPi / 1.05f;
        const int idx = static_cast<int>(std::floor(bobPhase_ / gm::kPi));
        if (idx != lastStepIdx_) {
            lastStepIdx_ = idx;
            Emit(Snd::Step, speedMs_ < 2.6f ? 0.35f : (sprinting ? 1.0f : 0.7f));
            if (!fly_ && speedMs_ >= 2.6f) MakeNoise({body_.x, 0.0f, body_.z}, sprinting ? 11.0f : 5.0f);
            if (!fly_) {
                if (bloodySteps_ > 0 && !StandsInBlood(body_.x, body_.z)) {
                    const float mx = body_.x - stepX_, mz = body_.z - stepZ_;
                    const float heading = mx * mx + mz * mz > 0.01f ? std::atan2(mx, mz) : yaw_;
                    AddFootprint(body_.x, body_.z, heading, (idx & 1) ? 1.0f : -1.0f, static_cast<float>(bloodySteps_) / 12.0f);
                    --bloodySteps_;
                }
            }
            stepX_ = body_.x;
            stepZ_ = body_.z;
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
                 (1.0f - 0.55f * SmoothStep(adsT_)) * (1.0f - 0.35f * SmoothStep(crouchT_));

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

    UpdateDrag(dt, in);

    if (in.reloadEdge) StartReload();
    if (reloading_ && (reloadT_ -= dt) <= 0.0f) FinishReload();

    // ---- draw flourish and inspect: anything else the hands are needed for ends them ----
    {
        const WeaponStats& held = *slots_[cur_].st;
        const bool busy = in.fireHeld || in.fireEdge || aimWant || reloading_ || sprintT_ > 0.35f || in.grenadeEdge || dragging_ >= 0;
        if (switchAnim_ > 0.0f && (in.fireHeld || in.fireEdge || aimWant || reloading_)) drawFast_ = true;
        if (in.inspectEdge && !busy && adsT_ < 0.05f) {  // pressed again: start over
            if (!inspecting_) Emit(Snd::Draw, 0.5f);
            inspecting_ = true;
            inspectT_ = 0.0f;
            drawFast_ = true;
        }
        if (inspecting_) {
            if (busy) {
                inspecting_ = false;
            } else if ((inspectT_ += dt) >= InspectTime(held)) {
                inspecting_ = false;
            }
        }
        inspectW_ = Approach(inspectW_, inspecting_ ? 1.0f : 0.0f, dt / 0.12f);
    }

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

    in.fireEdge = in.reloadEdge = in.useEdge = in.buyEdge = in.tap = in.aimEdge = in.pauseEdge = in.crouchEdge = in.grenadeEdge = in.flyEdge = in.inspectEdge = false;
    in.selectEdge = -1;
}

}  // namespace game
