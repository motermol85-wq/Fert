#pragma once
// Game rules and state: movement, weapons, pickups, bots, blood, rendering of the world and the weapon model.
// Platform independent; the Android entry point feeds it touch input.
#include <array>
#include <memory>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "game/Audio.h"
#include "game/BotModel.h"
#include "game/LevelGeometry.h"
#include "game/Map.h"
#include "game/Nav.h"
#include "game/Physics.h"
#include "game/Settings.h"
#include "game/WeaponMesh.h"
#include "game/WeaponStats.h"
#include "render/IRenderer.h"

namespace game {

constexpr int kBuyArmor = -2;
constexpr int kArmorPrice = 650;

struct InputState {
    float moveX = 0, moveZ = 0;                       // -1..1
    bool fireHeld = false, jumpHeld = false, aimHeld = false;
    bool fireEdge = false, reloadEdge = false, useEdge = false;  // set on press, cleared by Game::Update
    int selectEdge = -1;                              // weapon slot pressed, or -1
    bool buyEdge = false;                             // BUY button pressed
    bool aimEdge = false;                             // AIM pressed (toggle mode)
    bool crouchEdge = false;                          // CROUCH pressed (toggle mode)
    bool grenadeEdge = false;                         // THROW pressed
    bool flyEdge = false;                             // FLY (test mode) pressed
    bool dragHeld = false;                            // DRAG held: pull the body in front of you
    bool crouchHeld = false;                          // CROUCH held (hold mode)
    bool pauseEdge = false;                           // pause button / back key
    bool inspectEdge = false;                         // INSPECT pressed: turn the weapon over and look at it
    bool tap = false;                                 // a finger went down while a menu is open
    float tapX = 0, tapY = 0;                         // screen pixels
};

using AssetLoader = std::function<bool(const std::string& path, std::vector<uint8_t>& bytes)>;

struct WeaponInstance {
    const WeaponStats* st = nullptr;
    int ammo = 0;
    int reserve = 0;
};

struct Pickup {
    Float3 pos{};
    WeaponInstance w;
    WeaponInstance home;
    bool present = true;
    float respawn = 0.0f;
    bool dropped = false;  // a weapon that fell from a dead bot: no respawn, it vanishes after a while
    float life = 0.0f;
    float yaw = 0.0f;
};

struct Supply {  // medkit or grenade crate lying on the map
    Float3 pos{};
    int kind = 0;  // 0 medkit, 1 grenade
    bool present = true;
    float respawn = 0.0f;
};

struct Grenade {  // thrown, bouncing, fuse burning
    Float3 p{}, v{};
    float fuse = 2.2f, spin = 0;
};

// Soft sprite particle: smoke, fire, sparks, muzzle smoke.
struct Puff {
    Float3 p{}, v{};
    float life = 1, maxLife = 1, s0 = 0.5f, s1 = 1.0f, alpha = 1, seed = 0, drag = 0, buoy = 0, grav = 0;
    float col[3]{1, 1, 1};
    int kind = 0;
    bool add = false;
};

enum CasingKind { kCasePistol = 0, kCaseBigPistol, kCaseRifle, kCaseSniper, kCaseShell, kCaseKinds };

struct Casing {  // ejected brass and spent shotgun hulls
    Float3 p{}, v{}, rot{}, w{};
    float life = 0;
    int kind = kCasePistol;
    int bounces = 0;
    bool rest = false;  // lying still on the floor
};

enum WoundKind { kWoundBullet = 0, kWoundStab, kWoundSlash };

struct Wound {
    int seg = 0, k = 0;  // k-th box of that body segment
    Float3 unit{};       // position in the box's own [-0.5, 0.5] coordinates
    float size = 0.3f;
    int kind = kWoundBullet;
    float angle = 0;     // direction of a slash across the face
    float born = 0;      // match time, blood runs down from it afterwards
};

// what is doing the damage right now
enum ShotKind { kShotBullet = 0, kShotPellet, kShotStab, kShotSlash };

// what a bot is doing about the player
enum BotTactic { kTacPatrol = 0, kTacInvestigate, kTacEngage, kTacCover, kTacPeek, kTacFlank, kTacPush, kTacEvade };

// A bot's head: where it is going, what it has seen and heard, its magazine.
struct BotMind {
    std::vector<Float3> route;  // way points to `goal`
    size_t at = 0;
    Float3 goal{};
    float repath = 0, stuck = 0;
    bool hasGoal = false, noRoute = false;
    Float3 lastSeen{};
    float sinceSeen = 99.0f;
    bool knows = false, spotted = false;
    float react = 0, tracking = 0;
    int burst = 3, bursts = 0, ammo = 30;
    float pause = 0, reload = 0;
    int tactic = kTacPatrol;
    float tacticT = 0, strafeT = 0;
    int strafe = 0;
    float callIn = -1, hearIn = -1;
    Float3 heard{};
    float lookYaw = 0;
    int searches = 0;
    Float3 cover{}, peek{};
    bool hasCover = false;
    float waiting = -1;
    float suppressed = 0;
    int lastHp = 100;
};

struct Bot {
    int id = 0;
    float x = 0, z = 0, yaw = 0;
    int hp = 100;
    bool alive = true;
    bool dropped = false;   // its weapon already fell on the floor
    float deadT = 0, shootCd = 0, aim = 0, alert = 0, flash = 0, hitFlash = 0;
    int path = 0, wp = 0, dir = 1;  // path < 0: stands still
    float homeX = 0, homeZ = 0;
    // animation / look
    float phase = 0, speed = 0, aimT = 0, flinch = 0, fall = 0, fallDir = 1, bleedT = 0;
    int team = 0;
    std::vector<Wound> wounds;
    bool helmetOff = false;
    int headBroke = 0;        // 0 whole; +1 / -1: a pistol or rifle round took that side of the head away
    // dismemberment: bit set per severed part (see kCut*), stump positions in bot-local space
    unsigned severed = 0;
    Float3 stump[5]{};
    float spurt = 0, spurtPulse = 0;  // arterial spray left, time to the next pulse
    // behaviour
    int state = 0;            // kBotNormal ... see below
    float stateT = 0;         // time left in the current state
    float brave = 0.5f;       // 0 coward .. 1 fights to the death
    float crouchT = 0, crouchWant = 0;
    bool crouchShooter = false;
    int grab = 0, grabSide = 1;  // pain pose (see BotPoseIn)
    float grabAmt = 0;
    float neckT = 0;          // bleed-out time left after a throat shot
    float writheT = 0, writhePhase = 0, moanT = 0;  // twitching on the ground
    bool bled = false;        // died from a throat wound: gurgles instead of groaning
    float fleeAng = 0, limp = 0;
    // slumping against a wall on death, and being dragged
    bool slump = false;       // dies sitting against the wall behind it
    float sit = 0;            // 0..1 current sitting pose
    float slumpX = 0, slumpZ = 0, slumpYaw = 0;
    float dragSmearD = 0;     // distance dragged since the last blood smear
    bool spine = false;       // the back is laid open: a heavy round, or five lighter ones
    int backHits = 0, backShot = -1;  // rounds taken in the back, and the last trigger pull counted
    int eye[2] = {0, 0};      // left, right: 0 in place, 1 hanging on its nerve, 2 fallen out, 3 destroyed
    float eyeT[2] = {0, 0};   // time a hanging eye still holds
    Ragdoll rag;              // physics body once dead (unless it slumped against a wall)
    int bloodySteps = 0;      // footprints left to make after walking through blood
    int lastStep = 0;
    // the guard in the booth (Guard.cpp)
    bool guard = false, startled = false;
    int guardStep = 0, plea = 0, lastHp = 100;
    float guardT = 0, sayT = 0, talkT = 0, pleadT = 0, unseen = 0;
    float chair = 0, handsUp = 0, kneel = 0;  // pose blends
    BotMind mind;
};
enum BotState { kBotNormal = 0, kBotClutch, kBotFlee, kBotHide, kBotNeck };

enum CutBit : unsigned { kCutHead = 1, kCutArmL = 2, kCutArmR = 4, kCutLegL = 8, kCutLegR = 16 };

struct GibBox {
    Mat4 local;  // relative to the gib's centre
    Float3 color;
    render::BoxShape shape = render::BoxShape::Cube;
};

// A severed body part flying around as a rigid group of boxes.
struct Gib {
    std::vector<GibBox> boxes;
    Float3 p{}, v{}, w{};  // centre, velocity, angular velocity (rad/s)
    Mat4 rot;
    float rad = 0.2f;
    float life = 0, bleed = 0, bleedT = 0;
    bool settled = false;
    bool eye = false;  // a loose eyeball: small, and a bullet finishes it
    bool hasGun = false;
    Mat4 gunLocal;
    int gunMesh = -1;
};

struct FeedLine {
    char text[48] = {};
    float life = 0;
};

struct Decal {
    Float3 pos{};
    int axis = 1;
    float sign = 1;
    float life = 0;
    bool cut = false;  // a knife scratch rather than a bullet hole
    float angle = 0;
};

struct BloodDecal {
    Float3 pos{};
    int axis = 1;
    float sign = 1;
    float sx = 0.1f, sz = 0.1f;
    float life = 0;
    float grow = 0;  // pools spread out for a few seconds
    float drip = 0;  // wall splashes run downwards for a moment
    bool smear = false;  // streak along the floor (a dragged body)
    bool print = false;  // a boot print (direction in yaw)
    float yaw = 0;       // smear direction
};

struct BloodDrop {
    Float3 p{}, v{};
    float life = 0, size = 0.03f;
    Float3 col{0.45f, 0.02f, 0.02f};
    bool chunk = false;  // flesh / bone fragment: bounces and stays on the ground
    bool mist = false;   // tiny spray: vanishes on contact
};

struct ScreenSplat {
    float x = 0, y = 0, size = 0, life = 0, maxLife = 1, drip = 0;
};

struct HitDir {
    float angle = 0, life = 0;  // radians relative to the view direction
};

inline constexpr float kCctvFov = 58.0f;  // vertical field of view of the security cameras

class Game {
public:
    Game();

    void Reset();                                  // fresh match: spawn, pistol + knife, bots
    void AttachRenderer(render::IRenderer& r, const AssetLoader& load);  // (re)uploads meshes
    void Look(float dyaw, float dpitch);
    void Update(float dt, InputState& in);         // one fixed tick; clears the input edges
    void Render(render::IRenderer& r, float screenW, float screenH);

    // sounds produced since the last call (the platform plays them)
    void DrainSounds(std::vector<SoundEvent>& out) {
        out.insert(out.end(), sounds_.begin(), sounds_.end());
        sounds_.clear();
    }

    // ---- settings / pause ----
    Settings& Cfg() { return cfg_; }
    const Settings& Cfg() const { return cfg_; }
    bool SettingsDirty() const { return cfgDirty_; }
    void ClearSettingsDirty() { cfgDirty_ = false; }
    int Screen() const { return screen_; }           // 0 playing, 1 pause, 2 settings, 3 main menu, 4 how to play
    void OpenMainMenu() { screen_ = 3; menuBack_ = 3; }
    bool Crouching() const { return crouchT_ > 0.5f; }
    // what the guard is saying right now, or null
    const char* Speech() const {
        const float dx = body_.x - map_.guard.seat.x, dz = body_.z - map_.guard.seat.z;
        return speechT_ > 0.0f && dx * dx + dz * dz < 256.0f ? speech_ : nullptr;
    }
    int GrenadeCount() const { return grenadeCount_; }
    float BlastFlash() const { return blastFlash_; }
    bool Flying() const { return fly_; }
    const std::vector<Supply>& Supplies() const { return supplies_; }
    size_t PuffCount() const { return puffs_.size(); }
    void TestExplode(Float3 p) { Explode(p); }
    void TestThrow() { ThrowGrenade(); }
    std::vector<Supply>& TestSupplies() { return supplies_; }
    std::vector<Grenade>& TestGrenades() { return thrown_; }
    void TestSetHp(int hp) { hp_ = hp; }
    float EyeY() const { return eyeY_; }
    float SpreadNow() const { return spreadNow_; }
    float SpeedMs() const { return speedMs_; }
    float CrouchT() const { return crouchT_; }
    bool Paused() const { return screen_ != 0; }
    bool QuitRequested() const { return quit_; }
    void SetFps(float f) { fps_ = f; }
    float Fps() const { return fps_; }

    // ---- read-only state for the HUD ----
    const InputState& LastInput() const { return lastIn_; }
    const Map& GetMap() const { return map_; }
    const std::vector<Bot>& Bots() const { return bots_; }
    const std::vector<Pickup>& Pickups() const { return pickups_; }
    float PlayerX() const { return body_.x; }
    float PlayerZ() const { return body_.z; }
    float PlayerY() const { return body_.y; }
    float Yaw() const { return yaw_; }
    float Pitch() const { return pitch_; }
    int Health() const { return hp_; }
    int Money() const { return money_; }
    int Kills() const { return kills_; }
    int Armor() const { return armor_; }
    bool MenuOpen() const { return menuOpen_; }
    bool AnyMenuOpen() const { return menuOpen_ || screen_ != 0; }
    int MenuTab() const { return menuTab_; }
    bool InSpawn() const { return body_.z < kSpawnEdge; }
    bool InBuyZone() const { return InSpawn(); }
    bool Owns(const WeaponStats* s) const { return s && slots_[s->slot].st == s; }
    int Deaths() const { return deaths_; }
    bool Alive() const { return alive_; }
    float HurtFlash() const { return hurt_; }
    bool PostActive() const { return postActive_; }
    float HitMarker() const { return hitMarker_; }
    bool LastHitKill() const { return lastKill_; }
    float SpreadDeg() const { return spreadNow_; }
    float Time() const { return time_; }
    bool Reloading() const { return reloading_; }
    int CurrentSlot() const { return cur_; }
    const WeaponInstance& Current() const { return slots_[cur_]; }
    const WeaponInstance& Slot(int i) const { return slots_[i]; }
    const std::array<FeedLine, 3>& Feed() const { return feed_; }
    bool NearbyPickup() const { return nearby_ >= 0; }
    bool NearbyCorpse() const { return nearCorpse_ >= 0 || dragging_ >= 0; }
    bool Dragging() const { return dragging_ >= 0; }
    const char* NearbyPickupName() const { return nearbyName_; }
    const char* WeaponName(const WeaponStats& s) const;
    float AimT() const { return adsT_; }
    bool Scoped() const { return scoped_ > 0.92f; }
    float ScopeT() const { return scoped_; }
    bool Sprinting() const { return sprintT_ > 0.5f; }
    float Bleeding() const { return bleed_; }
    float Vitality() const { return std::clamp(static_cast<float>(hp_) / 100.0f, 0.0f, 1.0f); }
    const std::vector<ScreenSplat>& Splats() const { return splats_; }
    const std::array<HitDir, 4>& HitDirs() const { return hitDirs_; }
    float CamRoll() const { return camRoll_; }
    float Heartbeat() const { return heartPulse_; }

    // ---- hooks for tests ----
    Body& TestBody() { return body_; }
    void TestSetView(float yaw, float pitch) {
        yaw_ = yaw;
        pitch_ = pitch;
        punch_ = punchYaw_ = 0;
        eyeY_ = body_.y + kEyeHeight;
    }
    void TestSnapEye() { eyeY_ = body_.y + kEyeHeight; }
    std::vector<Bot>& TestBots() { return bots_; }
    std::vector<Pickup>& TestPickups() { return pickups_; }
    WeaponInstance& TestSlot(int i) { return slots_[i]; }
    void TestSelect(int slot) { Select(slot); fireCd_ = 0; switchAnim_ = 0; }
    // draw01 >= 0: that far into drawing the weapon; inspect01 >= 0: that far into looking it over
    void TestAnim(float draw01, float inspect01) {
        switchAnim_ = draw01 >= 0.0f ? 1.0f - draw01 : 0.0f;
        inspecting_ = inspect01 >= 0.0f;
        inspectW_ = inspecting_ ? 1.0f : 0.0f;
        const WeaponStats* st = slots_[cur_].st;
        inspectT_ = inspecting_ && st ? inspect01 * InspectTime(*st) : 0.0f;
    }
    bool Inspecting() const { return inspecting_; }
    // poses the knife: move `kind` at time t (kind < 0: idle), how far the draw still has to go, blood on the blade
    void TestKnife(int kind, float t, float draw, float blood) {
        cur_ = 2;
        meleeKind_ = kind < 0 ? 0 : kind;
        meleeAnim_ = kind < 0 ? 0.0f : 1.0f - t;
        meleeHit_ = true;
        switchAnim_ = draw;
        knifeBlood_ = blood;
    }
    float TestPunch() const { return punch_; }
    void TestOpenMenu(bool open) { menuOpen_ = open; }
    void TestMoney(int m) { money_ = m; }
    void TestBuy(int statsIndex) { Buy(statsIndex); }
    size_t TestBloodDrops() const { return drops_.size(); }
    void TestSlumpKill(size_t bot) { Bot& b = bots_[bot]; b.alive = false; b.hp = 0; b.deadT = 0; b.fall = 0; b.speed = 0; b.fallDir = -1; TrySlump(b); }
    void TestDrag(float dt, bool held) { InputState in; in.dragHeld = held; UpdateDrag(dt, in); }
    int TestDragging() const { return dragging_; }
    size_t TestFootprints() const { size_t n = 0; for (const BloodDecal& d : bloodDecals_) n += d.print && d.life > 0 ? 1 : 0; return n; }
    void TestPool(float x, float z, float size) { AddBloodDecal({x, 0.0f, z}, 1, 1.0f, size, true); }
    void TestSpine(size_t bot, Float3 dir, int damage) { CheckSpine(bots_[bot], dir, {bots_[bot].x, 1.2f, bots_[bot].z}, damage); }
    void TestBlast(size_t bot) { KillByBlast(bots_[bot], {0.3f, 0.0f, 1.0f}, 0.0f); }
    void TestView(const char* weapon, int ammo, float reload01, float shot01) {  // pose the viewmodel for screenshots
        WeaponInstance& w = slots_[cur_];
        if (const WeaponStats* st = FindWeaponStats(weapon)) w.st = st;
        w.ammo = ammo; w.reserve = 90; switchAnim_ = 0; kickAnim_ = 0; flash_ = 0;
        reloading_ = reload01 >= 0.0f; reloadEmpty_ = ammo == 0;
        if (reloading_) reloadT_ = w.st->reload * (1.0f - reload01);
        fireCd_ = shot01 >= 0.0f ? 60.0f / static_cast<float>(w.st->rpm) * (1.0f - shot01) : 0.0f;
    }
    void TestRig(size_t bot, BotRig& rig) const { BotRigOf(bots_[bot], false, rig); }
    void TestKill(size_t bot, float dir) {
        Bot& b = bots_[bot];
        b.alive = false; b.hp = 0; b.deadT = 0; b.fall = 0; b.speed = 0; b.fallDir = dir;
    }
    size_t TestGibs() const { return gibs_.size(); }
    void TestBloodRay(Float3 o, Float3 d, float size, bool pool) {
        float bt = 60.0f;
        RayHit h, best;
        bool any = false;
        for (const Aabb& b : map_.solids)
            if (RayAabb(o, d, b, bt, h) && h.t < bt) { bt = h.t; best = h; any = true; }
        if (d.y < -1e-5f && o.y > 0.0f && -o.y / d.y < bt) { bt = -o.y / d.y; best.axis = 1; best.sign = 1.0f; any = true; }
        if (any) AddBloodDecal({o.x + d.x * bt, o.y + d.y * bt, o.z + d.z * bt}, best.axis, best.sign, size, pool);
    }
    const std::vector<BloodDecal>& TestDecals() const { return bloodDecals_; }
    void TestBurst(size_t bot) { Sever(bots_[bot], kCutHead, {0, 0, 1}, 4.0f, true); }
    void TestCast(Float3 o, Float3 d, int damage) { CastBullet(o, d, damage, 90.0f, true); }
    void TestNextShot() { ++shotSeq_; }
    const std::vector<Gib>& TestGibList() const { return gibs_; }
    void TestPopEye(size_t bot, int side, int how) { PopEye(bots_[bot], side, {0, 0, 1}, how); }
    void TestSever(size_t bot, unsigned mask) {
        if (bot < bots_.size()) {
            bots_[bot].alive = false;
            Sever(bots_[bot], mask, {0, 0, 1}, 4.0f);
        }
    }
    size_t TestBloodDecals() const { return bloodDecals_.size(); }
    void TestHurt(int dmg) { DamagePlayer(dmg, 0.0f); }
    float TestEyeY() const { return eyeY_; }
    float TestSpeed() const { return speedMs_; }
    void TestOpenScreen(int s) { screen_ = s; }

private:
    struct MeshInfo {
        int handle = -1;
        Float3 colors[3]{};
        Float3 muzzle{0, 0.04f, 0.5f};
        Float3 ejector{-0.02f, 0.05f, 0.0f};  // the ejection port
        float sightY = 0.06f, sightZ = 0.0f;  // iron sight line, weapon space
        float foreZ = 0.25f, foreBottom = -0.04f;
        float minY = -0.1f;
        float maxY = 0.1f, minZ = -0.3f, maxZ = 0.6f, halfW = 0.03f;  // size, for laying it down flat
        int part[3] = {-1, -1, -1};  // magazine, slide / bolt, pump: drawn separately so they can move
        int low = -1;                 // plain version of the whole gun for other characters and the floor
        Float3 magPos{};              // centre of the magazine, weapon space
    };
    // Draws somebody else's gun: the plain model unless it is right in front of the camera.
    void DrawPosters(render::IRenderer& r) const;
    void DrawVehicles(render::IRenderer& r) const;
    void DrawVehicleGlass(render::IRenderer& r) const;
    void DrawGun(render::IRenderer& r, const MeshInfo& mi, const Mat4& world) const;
    struct StaticBatch {
        int handle = -1;
        Float3 color{};
        int surface = 0;
        bool lit = false;
    };
    // light reaching moving things, matched to the baked yard
    float SunAt(const Float3& p) const;
    float AmbientAt(const Float3& p) const;
    void Probe(render::IRenderer& r, const Float3& p) const { r.SetProbe(SunAt(p), AmbientAt(p)); }
    void BakeLevel(render::IRenderer& r);
    void SetupView(render::IRenderer& r);

    float Rand();
    Float3 Eye() const { return cctv_ ? cctvEye_ : Float3{body_.x, eyeY_, body_.z}; }
    Float3 AimDir() const;
    Float3 ConeDir(float deg);
    Float3 ViewDir() const;
    float WorldVfov() const;
    float AdsZoom(int idx) const;
    void Select(int slot);
    void StartReload();
    void FinishReload();
    void Fire();
    void Melee();
    void UpdateMelee(float dt);
    void CastBullet(Float3 origin, Float3 dir, int damage, float range, bool decals);
    void AddDecal(Float3 p, int axis, float sign);
    void DamagePlayer(int amount, float sourceAngle);
    void Respawn();
    void UpdateBots(float dt);
    // bot brain (BotBrain.cpp)
    void ThinkBot(Bot& b, float dt);
    void BotShoot(Bot& b, float dist);
    void BotFlee(Bot& b, float dt);
    void MakeNoise(Float3 p, float radius);  // something loud happened here
    void BotGoTo(Bot& b, Float3 goal);
    bool BotWalk(Bot& b, float dt, float speed, float look);
    bool FindCover(Bot& b, Float3 eye, float reach);
    int FindNearbyPickup() const;
    void TakePickup(int i);
    void PushFeed(const char* text);
    void Emit(Snd id, float gain = 1.0f) {
        if (sounds_.size() < 40) sounds_.push_back({id, gain});
    }
    void Buy(int statsIndex);  // index into kWeaponStats, or kBuyArmor
    void HandleMenuTap(float x, float y);
    void HandlePauseTap(float x, float y);
    int StatsIndex(const WeaponStats* s) const { return static_cast<int>(s - kWeaponStats); }

    // blood and wounds
    void SpawnBlood(Float3 p, Float3 dir, int count, float speed, float spread);
    void SpawnMist(Float3 p, Float3 dir, int count);
    void DropWeapon(Bot& b);
    bool CorpseRay(const Bot& b, Float3 o, Float3 d, float maxT, float& t, int& part) const;
    void BloodPuffs(Float3 p, Float3 dir, int count, float scale);
    void SpawnChunks(Float3 p, Float3 dir, int count, bool brain = false);
    Mat4 BotPlace(const Bot& b) const;
    void Sever(Bot& b, unsigned mask, Float3 dir, float force, bool burst = false);
    void UpdateGibs(float dt);
    void DrawGibs(render::IRenderer& r);
    void DrawWound(render::IRenderer& r, const Wound& w, const BotBox& host, const Mat4& place) const;
    void DrawBrokenHead(render::IRenderer& r, const Bot& b, const BotBox& skull, const Mat4& place) const;
    void AddBloodDecal(Float3 p, int axis, float sign, float size, bool pool);
    void AddSmear(Float3 p, float yaw, float len, float width);
    void TrySlump(Bot& b);
    void BotRigOf(const Bot& b, bool lod, BotRig& rig) const;  // posed, or following the ragdoll
    void CheckSpine(Bot& b, Float3 dir, Float3 at, int damage, int part = 2);
    // eyes: shot out, left hanging or thrown clear of the head
    void PopEye(Bot& b, int side, Float3 dir, int how);  // how: 1 hanging, 2 out of the head, 3 destroyed
    void ThrowEye(Float3 at, Float3 vel, int team);
    void HitEyes(Bot& b, Float3 o, Float3 d, float maxT);
    void HitLooseEyes(Float3 o, Float3 d, float maxT);
    void DrawEye(render::IRenderer& r, Float3 at, Float3 right, Float3 up, Float3 fwd, int state, int team, int id, const Mat4& place) const;
    void StartBotRagdoll(Bot& b, Float3 vel, Float3 at);
    void UpdateRagdoll(Bot& b, float dt);
    void AddFootprint(float x, float z, float yaw, float side, float strength);
    bool StandsInBlood(float x, float z) const;
    void UpdateDrag(float dt, const InputState& in);
    int FindCorpse() const;
    void UpdateBlood(float dt);
    void AddWound(Bot& b, Float3 worldHit, float angle, Float3 dir);  // dir: the way the shot or blade travelled
    void KnockHelmet(Bot& b, Float3 dir);
    void BreakHead(Bot& b, Float3 dir, Float3 hit);  // pistol and rifle: half the head on one round, the rest on the next
    void HeadPieces(Bot& b, Float3 dir, int count = 7, float side = 0.0f);  // skull, jaw and brain flying apart
    void AddGib(const Gib& g);
    bool DestroysHead(int damage) const { return damage >= 100 || (shotKind_ == kShotPellet && headPellets_ >= 4); }  // heavy snipers, a close shotgun
    void AddSplats(int n);
    BotPoseIn PoseOf(const Bot& b, bool lod) const;
    bool InView(Float3 p, float radius) const;

    // the booth: its guard, and the security cameras on his monitor
    void AddGuard();
    void ResetGuard(Bot& b);
    void UpdateGuard(Bot& b, float dt);
    void GuardSays(Bot& b, const char* text, Snd voice);
    void RenderCctv(render::IRenderer& r);
    void DrawSelfFigure(render::IRenderer& r);
    void DrawMonitor(render::IRenderer& r);
    const char* speech_ = nullptr;
    float speechT_ = 0;
    bool cctv_ = false;  // drawing the view of a security camera
    Float3 cctvEye_{}, cctvDir_{0, 0, 1};
    int cctvWait_ = 0, cctvShown_ = -1;

    // camera
    void UpdateCamera(float dt, float stepSpeed);
    Float3 CamEye() const;

    void DrawSky(render::IRenderer& r, float W, float H);
    void DrawWorld(render::IRenderer& r);
    void DrawShadows(render::IRenderer& r);
    void SelectOccluders(render::IRenderer& r);
    void DrawBots(render::IRenderer& r);
    void DrawBlood(render::IRenderer& r);
    void StartClutch(Bot& b, int part, bool neck);
    void ThrowGrenade();
    void UpdateGrenades(float dt);
    void Explode(Float3 pos);
    void KillByBlast(Bot& b, Float3 dir, float power);
    void AddPuff(Float3 p, Float3 v, float life, float s0, float s1, float alpha, Float3 col, int kind, bool add, float drag, float buoy, float grav);
    void UpdatePuffs(float dt);
    void DrawPuffs(render::IRenderer& r);
    void DrawSupplies(render::IRenderer& r);
    void DrawGrenades(render::IRenderer& r);
    void DrawCasings(render::IRenderer& r);
    void UpdateSupplies(float dt);
    void InitSupplies();
    float FloorBelow2(Float3 p) const;
    void EjectCasing();
    void UpdateCasings(float dt);
    void BuildCasingMeshes(render::IRenderer& r);
    void FinishBleedOut(Bot& b);
    float VoiceGain(const Bot& b) const;
    Snd PickCry(int mode);  // 0 pain/clutch, 1 death, 2 moan: scream, plea (help / no no / stop please) or yelp
    bool BotStep(Bot& b, float ang, float dist);
    void DrawViewmodel(render::IRenderer& r);
    static float DrawTime(const WeaponStats& st);     // seconds to bring the weapon up
    static float InspectTime(const WeaponStats& st);  // seconds of the look-over animation

    Settings cfg_;
    bool cfgDirty_ = false;
    int screen_ = 0;
    bool quit_ = false;
    float fps_ = 0;

    Map map_;
    Body body_;
    float yaw_ = 0, pitch_ = 0, punch_ = 0, punchYaw_ = 0;
    int hp_ = 100, money_ = 800, kills_ = 0, deaths_ = 0;
    bool alive_ = true;
    float deadT_ = 0, hurt_ = 0, time_ = 0;

    WeaponInstance slots_[3];
    int cur_ = 1;
    float fireCd_ = 0, fireBuf_ = 0, reloadT_ = 0, switchAnim_ = 0, kickAnim_ = 0, meleeAnim_ = 0, flash_ = 0;
    bool drawFast_ = false;     // shooting or aiming cuts the draw flourish short
    bool inspecting_ = false;
    float inspectT_ = 0, inspectW_ = 0;  // seconds into the inspect, and how much of its pose shows
    float bloom_ = 0, spreadNow_ = 0, speedFrac_ = 0;
    bool reloading_ = false;
    bool reloadEmpty_ = false;

    // movement feel
    float velX_ = 0, velZ_ = 0, speedMs_ = 0;
    float eyeY_ = kEyeHeight, landDip_ = 0;
    float bobPhase_ = 0;
    int lastStepIdx_ = 0;
    float sprintT_ = 0, sprintBlock_ = 0;
    float crouchT_ = 0;
    int grenadeCount_ = 3;
    float throwCd_ = 0;
    bool fly_ = false;
    int nearCorpse_ = -1, dragging_ = -1;
    int bloodySteps_ = 0;  // footprints the player still leaves
    float stepX_ = 0, stepZ_ = 0;
    std::vector<Supply> supplies_;
    std::vector<Grenade> thrown_;
    std::vector<Puff> puffs_;
    std::vector<Casing> casings_;
    int casingMesh_[kCaseKinds] = {-1, -1, -1, -1, -1};
    float ejectIn_ = 0.0f;  // a bolt or a pump throws the case out when it is worked, not at the shot
    int ejectSlot_ = -1;
    Float3 ejectWorld_{};   // where the port of the gun in hand was when it was last drawn
    bool ejectSeen_ = false;
    Float3 muzzleWorld_{}, blastPos_{};
    std::unique_ptr<LevelGeometry> level_;  // baked once, re-uploaded after the surface is recreated
    std::vector<Aabb> sunBlockers_;
    bool lightmapped_ = false;
    float camSun_ = 1.0f, camRoofed_ = 0.0f;           // smoothed: sun on the player, standing under the roof
    bool postActive_ = false;                            // the renderer applies the body camera itself
    float viewYawPrev_ = 0, viewPitchPrev_ = 0, turnX_ = 0, turnY_ = 0;  // camera turn rate, rad / s
    bool muzzleSmoke_ = false;
    float jitX_ = 0, jitY_ = 0, blastFlash_ = 0;
    std::vector<uint8_t> rtChosen_;
    bool crouchToggle_ = false;
    int menuBack_ = 1;
    float menuT_ = 0;
    bool wasGround_ = true;

    // aiming and camera
    float adsT_ = 0, scoped_ = 0;
    bool adsToggle_ = false;
    float trauma_ = 0;
    float camYaw_ = 0, camPitch_ = 0, camRoll_ = 0, camX_ = 0, camY_ = 0;
    float swayX_ = 0, swayY_ = 0, swayRoll_ = 0, lookVY_ = 0, lookVP_ = 0, yawAcc_ = 0, pitchAcc_ = 0;
    int recoilShots_ = 0;
    float sinceShot_ = 10, kickZ_ = 0;
    float limpPhase_ = 0;

    // wounds
    float bleed_ = 0, bleedTick_ = 0, heartT_ = 0, heartPulse_ = 0, dripT_ = 0;
    std::vector<ScreenSplat> splats_;
    std::array<HitDir, 4> hitDirs_{};
    std::vector<BloodDrop> drops_;
    std::vector<Gib> gibs_;
    std::vector<BloodDecal> bloodDecals_;
    size_t bloodDecalHead_ = 0;

    std::vector<Pickup> pickups_;
    std::vector<Bot> bots_;
    NavGrid nav_;  // where bots can walk, built on first use
    std::vector<Decal> decals_;
    size_t decalHead_ = 0;
    std::array<FeedLine, 3> feed_{};
    float hitMarker_ = 0;
    bool lastKill_ = false;
    int nearby_ = -1;
    char nearbyName_[48] = {};

    int armor_ = 0;
    bool menuOpen_ = false;
    int menuTab_ = 0;
    float screenW_ = 2400, screenH_ = 1080, stepT_ = 0;
    std::vector<SoundEvent> sounds_;

    std::vector<MeshInfo> meshes_;
    std::vector<int> posterMeshes_;  // one per map_.posters
    int vehicleMeshes_[4] = {-1, -1, -1, -1};  // by VehicleKind
    int vehicleGlass_[4] = {-1, -1, -1, -1};   // their window panes, drawn see-through
    int gashMeshes_[3] = {-1, -1, -1};
    int brainMesh_ = -1;
    int shotKind_ = kShotBullet;
    bool shotExits_ = false;  // a rifle round also bursts out of the far side
    int headPellets_ = 0;
    int shotSeq_ = 0;  // one per trigger pull or knife swing: a shotgun blast counts as one hit
    // knife: which move is playing (0 slash from the right, 1 backhand, 2 stab) and whether the blade has landed
    int meleeKind_ = 0;
    float meleeDur_ = 0.46f, meleeIdle_ = 10.0f, knifeBlood_ = 0.0f;
    bool meleeHit_ = true;
    std::vector<StaticBatch> batches_;
    int botGunMesh_[2] = {-1, -1};
    InputState lastIn_;
    uint32_t rng_ = 0x1234abcd;
};

}  // namespace game
