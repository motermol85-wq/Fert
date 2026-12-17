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
    Float3 color;
};

const Float3 kPants{0.16f, 0.17f, 0.22f};
const Float3 kShirt{0.24f, 0.27f, 0.19f};
const Float3 kMask{0.09f, 0.09f, 0.10f};

// Humanoid bot built from boxes (local space: feet at the origin, facing +Z).
const Part kParts[] = {
    {{-0.20f, 0.00f, -0.12f, -0.02f, 0.85f, 0.12f}, 0.75f, kPants},  // left leg
    {{0.02f, 0.00f, -0.12f, 0.20f, 0.85f, 0.12f}, 0.75f, kPants},    // right leg
    {{-0.24f, 0.85f, -0.15f, 0.24f, 1.45f, 0.15f}, 1.00f, kShirt},   // torso
    {{-0.13f, 1.48f, -0.13f, 0.13f, 1.75f, 0.13f}, 4.00f, kMask},    // head
    {{-0.36f, 0.90f, -0.10f, -0.24f, 1.40f, 0.10f}, 0.75f, kShirt},  // left arm
    {{0.24f, 0.90f, -0.10f, 0.36f, 1.40f, 0.10f}, 0.75f, kShirt},    // right arm
};
const Aabb kBotGun{0.12f, 1.02f, 0.10f, 0.20f, 1.12f, 0.66f};  // visual only

// Gear without hitboxes: vest, head wrap, boots, backpack, belt.
const Part kBotGear[] = {
    {{-0.27f, 0.95f, -0.18f, 0.27f, 1.40f, 0.18f}, 0.0f, {0.40f, 0.35f, 0.26f}},   // plate vest
    {{-0.145f, 1.48f, -0.145f, 0.145f, 1.60f, 0.145f}, 0.0f, {0.55f, 0.48f, 0.36f}},  // wrap over the mouth
    {{-0.21f, 0.00f, -0.14f, -0.01f, 0.14f, 0.18f}, 0.0f, {0.07f, 0.07f, 0.08f}},  // boots
    {{0.01f, 0.00f, -0.14f, 0.21f, 0.14f, 0.18f}, 0.0f, {0.07f, 0.07f, 0.08f}},
    {{-0.16f, 0.95f, -0.27f, 0.16f, 1.35f, -0.15f}, 0.0f, {0.18f, 0.20f, 0.14f}},  // backpack
    {{-0.25f, 0.82f, -0.16f, 0.25f, 0.91f, 0.16f}, 0.0f, {0.16f, 0.12f, 0.09f}},   // belt
};

struct SlotLook {
    Float3 off;  // weapon origin relative to the camera
};

Mat4 BoxWorld(const Aabb& a) {
    return gm::Mul(gm::Scaling(a.x1 - a.x0, a.y1 - a.y0, a.z1 - a.z0),
                   gm::Translation((a.x0 + a.x1) * 0.5f, (a.y0 + a.y1) * 0.5f, (a.z0 + a.z1) * 0.5f));
}

float SmoothStep(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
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
    for (auto& f : feed_) f = FeedLine{};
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
        b.path = static_cast<int>(pi);
        b.x = b.homeX = map_.patrols[pi].points[0].x;
        b.z = b.homeZ = map_.patrols[pi].points[0].z;
        b.yaw = Rand() * 6.28f;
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
    int ok = 0;
    for (size_t i = 0; i < kWeaponStatsCount; ++i) {
        std::vector<uint8_t> bytes;
        if (!load || !load(std::string("weapons/") + kWeaponStats[i].id + ".wmesh", bytes)) continue;
        WeaponMesh wm;
        if (!ParseWeaponMesh(bytes.data(), bytes.size(), wm)) continue;
        MeshInfo& mi = meshes_[i];
        mi.handle = r.CreateMesh(wm.vertices.data(), wm.vertices.size(), wm.indices.data(), wm.indices.size());
        for (int k = 0; k < 3; ++k) mi.colors[k] = wm.colors[k];
        mi.muzzle = wm.muzzle;
        if (mi.handle >= 0) ++ok;
    }
    (void)ok;
}

void Game::Look(float dyaw, float dpitch) {
    if (!alive_) return;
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

void Game::Select(int slot) {
    if (slot < 0 || slot > 2 || !slots_[slot].st) return;
    if (slot == cur_ && switchAnim_ <= 0.0f && time_ > 0.0f) return;
    cur_ = slot;
    reloading_ = false;
    switchAnim_ = 1.0f;
    fireBuf_ = 0;
    fireCd_ = std::max(fireCd_, 0.30f);
}

void Game::StartReload() {
    WeaponInstance& w = slots_[cur_];
    if (!w.st || w.st->melee || reloading_ || w.ammo >= w.st->mag || w.reserve <= 0) return;
    reloading_ = true;
    reloadT_ = w.st->reload;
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

    if (kind == kStatic) {
        if (decals) {
            Float3 p{o.x + d.x * bestT, o.y + d.y * bestT, o.z + d.z * bestT};
            AddDecal(p, sh.axis, sh.sign);
        }
    } else if (kind == kBot) {
        Bot& b = bots_[static_cast<size_t>(botIdx)];
        const int dmg = static_cast<int>(static_cast<float>(damage) * mult);
        b.hp -= dmg;
        b.alert = 4.0f;
        b.hitFlash = 0.12f;
        hitMarker_ = 0.18f;
        lastKill_ = false;
        Emit(b.hp <= 0 ? Snd::Kill : Snd::Hit);
        if (b.hp <= 0) {
            b.alive = false;
            b.deadT = 0;
            ++kills_;
            money_ += 300;
            hitMarker_ = 0.35f;
            lastKill_ = true;
            char buf[48];
            std::snprintf(buf, sizeof(buf), mult >= 4.0f ? "HEADSHOT! BOT %d +$300" : "BOT %d ELIMINATED +$300", b.id);
            PushFeed(buf);
        }
    }
}

void Game::Fire() {
    WeaponInstance& w = slots_[cur_];
    const WeaponStats& st = *w.st;
    --w.ammo;
    fireCd_ = 60.0f / static_cast<float>(st.rpm);

    float spread = st.spread + speedFrac_ * (st.pellets > 1 ? 0.6f : 2.4f) + (body_.onGround ? 0.0f : 3.5f) + bloom_;
    if (st.damage >= 80) spread += speedFrac_ * 5.0f;  // snipers are inaccurate on the move
    for (int i = 0; i < st.pellets; ++i) CastBullet(Eye(), ConeDir(spread), st.damage, 90.0f, true);
    const int si = StatsIndex(&st);
    Emit(si <= 5 ? Snd::Pistol : si <= 10 ? Snd::Smg : si <= 16 ? Snd::Rifle : si <= 19 ? Snd::Sniper : si <= 22 ? Snd::Shotgun : Snd::Lmg);

    bloom_ = std::min(bloom_ + st.kick * 0.3f, 3.0f);
    punch_ = std::min(punch_ + st.kick * kDeg, 12.0f * kDeg);
    punchYaw_ += (Rand() - 0.5f) * st.kick * 0.5f * kDeg;
    kickAnim_ = 1.0f;
    flash_ = 0.05f;
}

void Game::Melee() {
    fireCd_ = 60.0f / static_cast<float>(slots_[cur_].st->rpm);
    meleeAnim_ = 1.0f;
    Emit(Snd::Knife);
    CastBullet(Eye(), AimDir(), slots_[cur_].st->damage, 1.9f, false);
}

void Game::DamagePlayer(int amount) {
    if (!alive_) return;
    if (armor_ > 0) {  // vest takes half of the damage
        const int absorbed = std::min(armor_, amount / 2);
        armor_ -= absorbed;
        amount -= absorbed;
    }
    hp_ -= amount;
    hurt_ = 0.6f;
    Emit(Snd::Hurt, 0.9f);
    if (hp_ <= 0) {
        hp_ = 0;
        alive_ = false;
        deadT_ = 0;
        ++deaths_;
        reloading_ = false;
        PushFeed("YOU WERE ELIMINATED");
    }
}

void Game::BotShoot(Bot& b, float dist) {
    Emit(Snd::BotShot, std::clamp(1.1f - dist / 38.0f, 0.15f, 1.0f));
    const float chance = std::clamp(0.75f - dist * 0.022f, 0.12f, 0.65f);
    if (Rand() < chance) DamagePlayer(5 + static_cast<int>(Rand() * 5.0f));
    (void)b;
}

void Game::UpdateBots(float dt) {
    const Float3 pe = Eye();
    for (Bot& b : bots_) {
        if (!b.alive) {
            b.deadT += dt;
            if (b.deadT > 5.0f) {
                b.alive = true;
                b.hp = 100;
                b.x = b.homeX;
                b.z = b.homeZ;
                b.wp = 0;
                b.dir = 1;
                b.alert = 0;
            }
            continue;
        }
        b.flash -= dt;
        b.hitFlash -= dt;
        b.shootCd -= dt;
        b.alert -= dt;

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
            if (b.aim > 0.45f && b.shootCd <= 0.0f) {
                b.shootCd = 0.5f;
                b.flash = 0.06f;
                BotShoot(b, dist);
            }
        } else {
            b.aim = 0.0f;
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
    }
}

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

void Game::Update(float dt, InputState& in) {
    time_ += dt;
    lastIn_ = in;

    hitMarker_ = std::max(0.0f, hitMarker_ - dt);
    hurt_ = std::max(0.0f, hurt_ - dt);
    flash_ = std::max(0.0f, flash_ - dt);
    kickAnim_ = std::max(0.0f, kickAnim_ - dt * 9.0f);
    meleeAnim_ = std::max(0.0f, meleeAnim_ - dt * 3.2f);
    switchAnim_ = std::max(0.0f, switchAnim_ - dt * 3.0f);
    fireCd_ = std::max(0.0f, fireCd_ - dt);
    for (FeedLine& f : feed_) f.life = std::max(0.0f, f.life - dt);
    for (Decal& d : decals_) d.life -= dt;
    for (Pickup& p : pickups_)
        if (!p.present && (p.respawn -= dt) <= 0.0f) {
            p.present = true;
            p.w = p.home;
        }

    UpdateBots(dt);

    if (!alive_) {
        deadT_ += dt;
        if (deadT_ > 2.5f) Respawn();
        in.fireEdge = in.reloadEdge = in.useEdge = in.buyEdge = in.tap = false;
        in.selectEdge = -1;
        return;
    }

    // ---- buy menu ----
    if (in.buyEdge) menuOpen_ = !menuOpen_;
    if (in.tap && menuOpen_) HandleMenuTap(in.tapX, in.tapY);
    if (menuOpen_) {
        in.moveX = in.moveZ = 0;
        in.fireHeld = in.fireEdge = in.reloadEdge = in.useEdge = in.jumpHeld = false;
        in.selectEdge = -1;
    }

    // ---- movement ----
    const WeaponStats& st = *slots_[cur_].st;
    StepBody(body_, map_.solids, dt, yaw_, in.moveX, in.moveZ, in.jumpHeld, 5.4f * st.speed);
    if (body_.onGround && std::fabs(in.moveX) + std::fabs(in.moveZ) > 0.25f) {
        stepT_ += dt;
        if (stepT_ > 0.42f) {
            stepT_ = 0.0f;
            Emit(Snd::Step);
        }
    }
    speedFrac_ = std::min(1.0f, std::sqrt(in.moveX * in.moveX + in.moveZ * in.moveZ));
    if (body_.onGround) bob_ += dt * speedFrac_ * 9.0f;

    // view punch settles back, accuracy bloom recovers
    punch_ -= punch_ * std::min(1.0f, dt * 6.0f);
    punchYaw_ -= punchYaw_ * std::min(1.0f, dt * 6.0f);
    bloom_ = std::max(0.0f, bloom_ - dt * 2.5f);
    spreadNow_ = st.spread + speedFrac_ * (st.pellets > 1 ? 0.6f : 2.4f) + (body_.onGround ? 0.0f : 3.5f) + bloom_;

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
    if (want && fireCd_ <= 0.0f && !reloading_ && switchAnim_ < 0.6f) {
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

    in.fireEdge = in.reloadEdge = in.useEdge = in.buyEdge = in.tap = false;
    in.selectEdge = -1;
}

// ------------------------------------------------------------------ rendering

void Game::DrawWorld(render::IRenderer& r) {
    for (const MapBox& m : map_.boxes) r.DrawBox(BoxWorld(m.b), m.color, m.grid);

    for (const Decal& d : decals_) {
        if (d.life <= 0.0f) continue;
        float s[3] = {0.07f, 0.07f, 0.07f};
        s[d.axis] = 0.012f;
        float c[3] = {d.pos.x, d.pos.y, d.pos.z};
        c[d.axis] += d.sign * 0.006f;
        r.DrawBox(gm::Mul(gm::Scaling(s[0], s[1], s[2]), gm::Translation(c[0], c[1], c[2])), {0.06f, 0.06f, 0.06f});
    }

    for (size_t i = 0; i < pickups_.size(); ++i) {
        const Pickup& p = pickups_[i];
        if (!p.present || !p.w.st) continue;
        const float bob = 0.03f * std::sin(time_ * 2.0f + static_cast<float>(i));
        const MeshInfo* mi = static_cast<size_t>(StatsIndex(p.w.st)) < meshes_.size() ? &meshes_[static_cast<size_t>(StatsIndex(p.w.st))] : nullptr;
        const Mat4 world = gm::Mul(gm::Scaling(1, 1, 1), gm::Translation(p.pos.x, p.pos.y + bob, p.pos.z));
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

void Game::DrawBots(render::IRenderer& r) {
    for (const Bot& b : bots_) {
        if (!b.alive && b.deadT > 4.0f) continue;
        const float fall = b.alive ? 1.0f : std::max(0.12f, 1.0f - b.deadT * 3.0f);  // collapses when killed
        const Mat4 place = gm::Mul(gm::RotationY(b.yaw), gm::Translation(b.x, 0.0f, b.z));
        for (const Part& p : kParts) {
            Float3 c = p.color;
            if (b.hitFlash > 0.0f) c = {1.0f, 0.3f, 0.25f};
            const Mat4 local = gm::Mul(gm::Mul(BoxWorld(p.a), gm::Scaling(1, fall, 1)), place);
            r.DrawBox(local, c);
        }
        for (const Part& p : kBotGear) {
            const Float3 c = b.hitFlash > 0.0f ? Float3{1.0f, 0.3f, 0.25f} : p.color;
            r.DrawBox(gm::Mul(gm::Mul(BoxWorld(p.a), gm::Scaling(1, fall, 1)), place), c);
        }
        if (b.alive) {
            r.DrawBox(gm::Mul(BoxWorld(kBotGun), place), {0.08f, 0.08f, 0.09f});
            if (b.flash > 0.0f) {
                const Float3 tip = gm::TransformPoint(place, {0.16f, 1.07f, 0.70f});
                r.DrawBox(gm::Mul(gm::Scaling(0.18f, 0.18f, 0.18f), gm::Translation(tip.x, tip.y, tip.z)), {1.0f, 0.85f, 0.35f});
            }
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

    Float3 off = st.slot == 1 ? Float3{0.15f, -0.16f, 0.36f} : (st.slot == 2 ? Float3{0.19f, -0.20f, 0.42f} : Float3{0.17f, -0.19f, 0.38f});
    const float bobX = std::sin(bob_) * 0.010f * speedFrac_, bobY = std::fabs(std::cos(bob_)) * 0.010f * speedFrac_;
    const float progress = reloading_ && st.reload > 0.0f ? 1.0f - reloadT_ / st.reload : 0.0f;
    const float reloadDip = reloading_ ? std::sin(gm::kPi * std::clamp(progress, 0.0f, 1.0f)) : 0.0f;
    const float raise = SmoothStep(switchAnim_);

    float pitchTilt = -kickAnim_ * 0.07f + reloadDip * 0.55f + raise * 0.6f;
    float yawTilt = -0.03f + reloadDip * 0.25f;
    float rollTilt = 0.0f;
    float fwd = -kickAnim_ * 0.05f;
    float down = -reloadDip * 0.16f - raise * 0.30f;
    if (st.melee && meleeAnim_ > 0.0f) {
        const float t = 1.0f - meleeAnim_;
        pitchTilt += -std::sin(gm::kPi * t) * 1.1f;
        rollTilt += std::sin(gm::kPi * t) * 0.6f;
        fwd += std::sin(gm::kPi * t) * 0.18f;
    }
    Mat4 local = gm::Mul(gm::Mul(gm::Mul(gm::RotationZ(rollTilt), gm::RotationX(pitchTilt)), gm::RotationY(yawTilt)),
                         gm::Translation(off.x + bobX, off.y + bobY + down, off.z + fwd));
    const Mat4 world = gm::Mul(local, gm::CameraToWorld(Eye(), AimDir(), {0, 1, 0}));
    r.DrawMesh(mi.handle, world, mi.colors);

    if (flash_ > 0.0f && !st.melee) {
        const Float3 tip = gm::TransformPoint(world, {mi.muzzle.x, mi.muzzle.y, mi.muzzle.z + 0.04f});
        const float s = 0.05f + 0.05f * Rand();
        r.DrawBox(gm::Mul(gm::Mul(gm::Scaling(s, s, s * 1.6f), gm::RotationZ(Rand() * 3.0f)), gm::Translation(tip.x, tip.y, tip.z)),
                  {1.0f, 0.82f, 0.35f});
    }
}

void Game::Render(render::IRenderer& r, float W, float H) {
    screenW_ = W;
    screenH_ = H;
    const float aspect = r.Aspect();
    const Float3 eye = Eye();
    const Mat4 view = gm::LookToLH(eye, AimDir(), {0, 1, 0});
    r.BeginFrame(view, gm::ProjectionV(68.0f, aspect, 0.05f, 300.0f), eye);
    DrawWorld(r);
    DrawBots(r);
    if (alive_) {
        r.ClearDepth();  // the weapon never clips into walls
        r.SetCamera(view, gm::ProjectionV(56.0f, aspect, 0.02f, 10.0f), eye);
        DrawViewmodel(r);
    }
    DrawHud(r, *this, W, H);
    r.EndFrame();
}

}  // namespace game
