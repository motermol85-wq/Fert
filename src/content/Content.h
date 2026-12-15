#pragma once
// Game content catalogues: weapons, modes, maps and the skin database.
// Platform independent (no Windows / graphics headers) so it builds on PC and Android.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace content {

// ---------------------------------------------------------------- weapons

enum class WeaponClass : uint8_t { Knife, Pistol, Smg, Rifle, Sniper, Shotgun, Machinegun, Grenade };
constexpr int kWeaponClassCount = 8;

constexpr uint8_t ClassBit(WeaponClass c) { return static_cast<uint8_t>(1u << static_cast<unsigned>(c)); }
const char* WeaponClassName(WeaponClass c);

struct WeaponDef {
    const char* id;
    const char* name;
    WeaponClass cls;
    const char* prototype;  // real-world archetype the model is based on
};

std::span<const WeaponDef> Weapons();

// ------------------------------------------------------------------ modes

enum ModeIndex : unsigned {
    kModeDefuse = 0,
    kModeRescue,
    kModeDuoOps,
    kModeDeathmatch,
    kModeTeamDeathmatch,
    kModeWeaponLadder,
    kModeRecapture,
    kModeBlitz,
    kModeCount
};

struct ModeDef {
    const char* id;
    const char* name;
    const char* description;
    int teamSize;      // players per team, 0 = free for all
    int maxPlayers;
    int roundsToWin;   // 0 = not round based
    int roundTimeSec;  // 0 = not round based
    int matchTimeSec;  // 0 = round based
    int killLimit;     // 0 = none
    bool economy;
    bool bomb;
    bool hostages;
    bool respawn;
    bool weaponLadder;
    bool mobileFriendly;
};

std::span<const ModeDef> Modes();
const ModeDef* FindMode(std::string_view id);
int ModeIndexOf(std::string_view id);  // -1 if unknown

// ------------------------------------------------------------------- maps

enum class MapSize : uint8_t { Small, Medium, Large };
const char* MapSizeName(MapSize s);

struct MapDef {
    const char* id;
    const char* name;
    const char* setting;
    MapSize size;
    uint32_t modeMask;      // bit i set = Modes()[i] is playable here
    int maxPlayers;
    int mobileTriBudget;    // visible triangle budget on the MobileMid tier
};

std::span<const MapDef> Maps();
const MapDef* FindMap(std::string_view id);
bool MapSupportsMode(const MapDef& map, unsigned modeIndex);
// Players actually allowed when `mode` is played on `map`: deathmatch-style modes
// shrink to the map's capacity, round-based modes always need the full count.
int EffectiveMaxPlayers(const MapDef& map, const ModeDef& mode);

// ------------------------------------------------------------------ skins

enum class Rarity : uint8_t { Common, Uncommon, Rare, Epic, Legendary };
enum class Finish : uint8_t { Matte, Satin, Gloss, Anodized };
constexpr int kRarityCount = 5;
constexpr int kFinishCount = 4;

const char* RarityName(Rarity r);
const char* FinishName(Finish f);
const char* WearName(float wear);  // wear 0 = factory fresh, 1 = destroyed

struct PatternDef {
    const char* name;  // index in the table = procedural pattern id in the skin shader
};

struct PaletteDef {
    const char* name;
    uint32_t primary;    // 0xRRGGBB
    uint32_t secondary;
    uint32_t accent;
};

struct SkinDef {
    uint32_t id;
    uint16_t pattern;
    uint16_t palette;
    Finish finish;
    Rarity rarity;
    uint8_t classMask;  // weapon classes the skin can be applied to
};

// One owned skin on one weapon.
struct SkinInstance {
    uint32_t skinId = 0;
    float wear = 0.0f;         // 0..1
    uint32_t patternSeed = 0;  // moves / rotates the pattern on the weapon
};

// Everything the skin shader needs, resolved from a SkinInstance.
struct SkinMaterial {
    float primary[3];
    float secondary[3];
    float accent[3];
    float roughness;
    float metallic;
    float wear;
    uint32_t pattern;
    uint32_t seed;
};

// Skins are generated, not hand-listed: patterns x palettes x finishes.
// The generator is deterministic, so every client and server gets the same ids.
class SkinDatabase {
public:
    static const SkinDatabase& Instance();

    std::span<const SkinDef> All() const { return skins_; }
    std::span<const PatternDef> Patterns() const;
    std::span<const PaletteDef> Palettes() const;

    const SkinDef* Find(uint32_t id) const;
    std::string Name(const SkinDef& skin) const;  // "Ember Hexgrid (Satin)"
    bool Fits(const SkinDef& skin, WeaponClass cls) const { return (skin.classMask & ClassBit(cls)) != 0; }

    size_t CountFor(WeaponClass cls) const { return perClass_[static_cast<size_t>(cls)]; }
    size_t CountByRarity(Rarity r) const { return perRarity_[static_cast<size_t>(r)]; }
    size_t ItemCount() const;  // every (weapon, skin) pair that exists

    SkinMaterial Resolve(const SkinInstance& inst) const;

    static constexpr uint32_t kFirstId = 1000;

private:
    SkinDatabase();
    std::vector<SkinDef> skins_;
    size_t perClass_[kWeaponClassCount] = {};
    size_t perRarity_[kRarityCount] = {};
};

}  // namespace content
