#pragma once
// Game rules and state: movement, weapons, pickups, bots, rendering of the world and the weapon model.
// Platform independent; the Android entry point feeds it touch input.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "game/Audio.h"
#include "game/Map.h"
#include "game/Physics.h"
#include "game/WeaponMesh.h"
#include "game/WeaponStats.h"
#include "render/IRenderer.h"

namespace game {

constexpr int kBuyArmor = -2;
constexpr int kArmorPrice = 650;

struct InputState {
    float moveX = 0, moveZ = 0;                       // -1..1
    bool fireHeld = false, jumpHeld = false;
    bool fireEdge = false, reloadEdge = false, useEdge = false;  // set on press, cleared by Game::Update
    int selectEdge = -1;                              // weapon slot pressed, or -1
    bool buyEdge = false;                             // BUY button pressed
    bool tap = false;                                 // a finger went down while the buy menu is open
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
};

struct Bot {
    int id = 0;
    float x = 0, z = 0, yaw = 0;
    int hp = 100;
    bool alive = true;
    float deadT = 0, shootCd = 0, aim = 0, alert = 0, flash = 0, hitFlash = 0;
    int path = 0, wp = 0, dir = 1;  // path < 0: stands still
    float homeX = 0, homeZ = 0;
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
};

class Game {
public:
    Game();

    void Reset();                                  // fresh match: spawn, pistol + knife, bots
    void AttachRenderer(render::IRenderer& r, const AssetLoader& load);  // (re)uploads the weapon meshes
    void Look(float dyaw, float dpitch);
    void Update(float dt, InputState& in);         // one fixed tick; clears the input edges
    void Render(render::IRenderer& r, float screenW, float screenH);

    // sounds produced since the last call (the platform plays them)
    void DrainSounds(std::vector<SoundEvent>& out) {
        out.insert(out.end(), sounds_.begin(), sounds_.end());
        sounds_.clear();
    }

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
    int MenuTab() const { return menuTab_; }
    bool InBuyZone() const { return body_.z < -15.5f; }
    bool Owns(const WeaponStats* s) const { return s && slots_[s->slot].st == s; }
    int Deaths() const { return deaths_; }
    bool Alive() const { return alive_; }
    float HurtFlash() const { return hurt_; }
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
    const char* NearbyPickupName() const { return nearbyName_; }
    const char* WeaponName(const WeaponStats& s) const;

    // ---- hooks for tests ----
    Body& TestBody() { return body_; }
    void TestSetView(float yaw, float pitch) { yaw_ = yaw; pitch_ = pitch; punch_ = punchYaw_ = 0; }
    std::vector<Bot>& TestBots() { return bots_; }
    std::vector<Pickup>& TestPickups() { return pickups_; }
    WeaponInstance& TestSlot(int i) { return slots_[i]; }
    void TestSelect(int slot) { Select(slot); fireCd_ = 0; switchAnim_ = 0; }
    float TestPunch() const { return punch_; }
    void TestOpenMenu(bool open) { menuOpen_ = open; }
    void TestMoney(int m) { money_ = m; }
    void TestBuy(int statsIndex) { Buy(statsIndex); }

private:
    struct MeshInfo {
        int handle = -1;
        Float3 colors[3]{};
        Float3 muzzle{0, 0.04f, 0.5f};
    };

    float Rand();
    Float3 Eye() const { return {body_.x, body_.y + kEyeHeight, body_.z}; }
    Float3 AimDir() const;
    Float3 ConeDir(float deg);
    void Select(int slot);
    void StartReload();
    void FinishReload();
    void Fire();
    void Melee();
    void CastBullet(Float3 origin, Float3 dir, int damage, float range, bool decals);
    void AddDecal(Float3 p, int axis, float sign);
    void DamagePlayer(int amount);
    void Respawn();
    void UpdateBots(float dt);
    void BotShoot(Bot& b, float dist);
    int FindNearbyPickup() const;
    void TakePickup(int i);
    void PushFeed(const char* text);
    void Emit(Snd id, float gain = 1.0f) {
        if (sounds_.size() < 32) sounds_.push_back({id, gain});
    }
    void Buy(int statsIndex);  // index into kWeaponStats, or kBuyArmor
    void HandleMenuTap(float x, float y);
    int StatsIndex(const WeaponStats* s) const { return static_cast<int>(s - kWeaponStats); }

    void DrawWorld(render::IRenderer& r);
    void DrawBots(render::IRenderer& r);
    void DrawViewmodel(render::IRenderer& r);

    Map map_;
    Body body_;
    float yaw_ = 0, pitch_ = 0, punch_ = 0, punchYaw_ = 0;
    int hp_ = 100, money_ = 800, kills_ = 0, deaths_ = 0;
    bool alive_ = true;
    float deadT_ = 0, hurt_ = 0, time_ = 0;

    WeaponInstance slots_[3];
    int cur_ = 1;
    float fireCd_ = 0, fireBuf_ = 0, reloadT_ = 0, switchAnim_ = 0, kickAnim_ = 0, meleeAnim_ = 0, flash_ = 0;
    float bloom_ = 0, spreadNow_ = 0, bob_ = 0, speedFrac_ = 0;
    bool reloading_ = false;

    std::vector<Pickup> pickups_;
    std::vector<Bot> bots_;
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
    InputState lastIn_;
    uint32_t rng_ = 0x1234abcd;
};

}  // namespace game
