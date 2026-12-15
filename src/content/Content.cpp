#include "content/Content.h"

#include <algorithm>

namespace content {

namespace {

// ---------------------------------------------------------------- weapons

const WeaponDef kWeapons[] = {
    {"combat_knife", "Combat Knife", WeaponClass::Knife, "fixed-blade combat knife"},

    {"sentinel_9", "Sentinel-9", WeaponClass::Pistol, "compact 9 mm pistol"},
    {"marshal_45", "Marshal-45", WeaponClass::Pistol, "full-size .45 pistol"},
    {"falcon_hp", "Falcon HP", WeaponClass::Pistol, "high-capacity 9 mm pistol"},
    {"hammer_50", "Hammer-50", WeaponClass::Pistol, "heavy magnum pistol"},
    {"viper_m", "Viper-M", WeaponClass::Pistol, "select-fire machine pistol"},

    {"wasp_9", "Wasp-9", WeaponClass::Smg, "compact 9 mm submachine gun"},
    {"hornet", "Hornet", WeaponClass::Smg, "fast-firing submachine gun"},
    {"badger_45", "Badger-45", WeaponClass::Smg, ".45 submachine gun"},
    {"lynx_pdw", "Lynx PDW", WeaponClass::Smg, "personal defence weapon"},
    {"mantis", "Mantis", WeaponClass::Smg, "folding-stock submachine gun"},

    {"kodiak_7", "Kodiak-7", WeaponClass::Rifle, "7.62 mm assault rifle"},
    {"eagle_4", "Eagle-4", WeaponClass::Rifle, "5.56 mm carbine"},
    {"eagle_4s", "Eagle-4S", WeaponClass::Rifle, "suppressed 5.56 mm carbine"},
    {"aegis", "Aegis Bullpup", WeaponClass::Rifle, "bullpup rifle with optic"},
    {"nomad", "Nomad Carbine", WeaponClass::Rifle, "light carbine"},
    {"tundra_5", "Tundra-5", WeaponClass::Rifle, "5.45 mm rifle"},

    {"longbow", "Longbow", WeaponClass::Sniper, "bolt-action rifle"},
    {"marksman_sd", "Marksman SD", WeaponClass::Sniper, "semi-automatic sniper rifle"},
    {"osprey", "Osprey", WeaponClass::Sniper, "heavy bolt-action sniper rifle"},

    {"breaker_pump", "Breaker Pump", WeaponClass::Shotgun, "pump-action shotgun"},
    {"breaker_auto", "Breaker Auto", WeaponClass::Shotgun, "semi-automatic shotgun"},
    {"thumper", "Thumper", WeaponClass::Shotgun, "short double-barrel shotgun"},

    {"anvil", "Anvil LMG", WeaponClass::Machinegun, "light machine gun"},

    {"frag", "Frag Grenade", WeaponClass::Grenade, "fragmentation grenade"},
    {"flash", "Flash Grenade", WeaponClass::Grenade, "stun grenade"},
    {"smoke", "Smoke Grenade", WeaponClass::Grenade, "smoke grenade"},
    {"incendiary", "Incendiary Grenade", WeaponClass::Grenade, "incendiary grenade"},
    {"decoy", "Decoy Grenade", WeaponClass::Grenade, "decoy sound grenade"},
};

// ------------------------------------------------------------------ modes
// Fields: id, name, description, teamSize, maxPlayers, roundsToWin, roundTimeSec,
//         matchTimeSec, killLimit, economy, bomb, hostages, respawn, weaponLadder, mobileFriendly

const ModeDef kModes[kModeCount] = {
    {"defuse", "Bomb Defusal", "Attackers plant a bomb, defenders stop them. Economy, no respawn.",
     5, 10, 16, 115, 0, 0, true, true, false, false, false, false},
    {"rescue", "Hostage Rescue", "Defenders guard hostages, attackers escort them out.",
     5, 10, 16, 115, 0, 0, true, false, true, false, false, false},
    {"duo_ops", "Duo Ops", "Two against two on small maps, short matches.",
     2, 4, 9, 90, 0, 0, true, true, false, false, false, true},
    {"deathmatch", "Deathmatch", "Free for all with instant respawn and free weapon choice.",
     0, 16, 0, 0, 600, 0, false, false, false, true, false, true},
    {"team_deathmatch", "Team Deathmatch", "Two teams race to the kill limit.",
     8, 16, 0, 0, 600, 100, false, false, false, true, false, true},
    {"weapon_ladder", "Weapon Ladder", "Every kill upgrades your weapon; first to finish the ladder wins.",
     0, 10, 0, 0, 480, 0, false, false, false, true, true, true},
    {"recapture", "Recapture", "A site has fallen; the attackers retake it before the bomb goes off.",
     4, 8, 7, 45, 0, 0, false, true, false, false, false, true},
    {"blitz", "Blitz", "Three against three, five-round matches, built for short mobile sessions.",
     3, 6, 5, 75, 0, 0, true, true, false, false, false, true},
};

// ------------------------------------------------------------------- maps

constexpr uint32_t Bit(unsigned m) { return 1u << m; }

const MapDef kMaps[] = {
    {"harbor_yard", "Harbor Yard", "container port at dawn", MapSize::Large,
     Bit(kModeDefuse) | Bit(kModeTeamDeathmatch), 20, 120000},
    {"old_foundry", "Old Foundry", "abandoned steel foundry", MapSize::Medium,
     Bit(kModeDefuse) | Bit(kModeRecapture) | Bit(kModeBlitz), 16, 90000},
    {"desert_outpost", "Desert Outpost", "fortified desert checkpoint", MapSize::Large,
     Bit(kModeDefuse) | Bit(kModeRescue), 20, 120000},
    {"frozen_depot", "Frozen Depot", "arctic supply warehouse", MapSize::Medium,
     Bit(kModeDefuse) | Bit(kModeDuoOps), 16, 90000},
    {"city_bank", "City Bank", "downtown bank and vault", MapSize::Medium,
     Bit(kModeRescue) | Bit(kModeDefuse), 16, 90000},
    {"rooftop_arena", "Rooftop Arena", "linked rooftops at night", MapSize::Small,
     Bit(kModeDuoOps) | Bit(kModeBlitz) | Bit(kModeDeathmatch), 12, 60000},
    {"jungle_ruins", "Jungle Ruins", "overgrown temple complex", MapSize::Large,
     Bit(kModeDefuse) | Bit(kModeTeamDeathmatch), 20, 120000},
    {"metro_station", "Metro Station", "subway platforms and tunnels", MapSize::Medium,
     Bit(kModeDefuse) | Bit(kModeRecapture) | Bit(kModeBlitz), 16, 90000},
    {"freight_yard", "Freight Yard", "railway sorting yard", MapSize::Large,
     Bit(kModeDefuse) | Bit(kModeTeamDeathmatch), 20, 120000},
    {"villa_hills", "Villa Hills", "hillside villa with gardens", MapSize::Medium,
     Bit(kModeRescue), 16, 90000},
    {"courtyard", "Courtyard", "walled old-town courtyard", MapSize::Small,
     Bit(kModeDeathmatch) | Bit(kModeWeaponLadder) | Bit(kModeTeamDeathmatch) | Bit(kModeBlitz), 12, 60000},
    {"warehouse_pit", "Warehouse Pit", "two-level sunken warehouse", MapSize::Small,
     Bit(kModeDeathmatch) | Bit(kModeWeaponLadder) | Bit(kModeDuoOps), 12, 60000},
    {"container_park", "Container Park", "stacked shipping containers", MapSize::Small,
     Bit(kModeWeaponLadder) | Bit(kModeDeathmatch) | Bit(kModeBlitz), 12, 60000},
    {"clocktower_square", "Clocktower Square", "old-town square and market", MapSize::Medium,
     Bit(kModeDefuse) | Bit(kModeRecapture) | Bit(kModeRescue), 16, 90000},
};

// ------------------------------------------------------------------ skins

const PatternDef kPatterns[] = {
    {"Woodland Camo"}, {"Digital Pixels"}, {"Hexgrid"},      {"Carbon Weave"},   {"Wave Lines"},
    {"Shard Triangles"}, {"Circuit Trace"}, {"Cloud Noise"}, {"Ink Splatter"},   {"Zebra Stripes"},
    {"Dazzle Blocks"}, {"Tartan"},         {"Chevron"},      {"Polka Dots"},     {"Gradient Wash"},
    {"Ripple Rings"},  {"Marble"},         {"Reptile Scales"}, {"Brushed Metal"}, {"Crackle Glaze"},
    {"Frost Crystals"}, {"Topographic"},   {"Sunburst"},     {"Argyle"},         {"Mosaic Tiles"},
    {"Barcode"},       {"Houndstooth"},    {"Lattice"},
};

const PaletteDef kPalettes[] = {
    {"Ember", 0xD9480F, 0x7A1F00, 0xFFD43B},      {"Glacier", 0xA5D8FF, 0x4DABF7, 0xFFFFFF},
    {"Moss", 0x5C7F3B, 0x2F4A1D, 0xC8D9A0},       {"Sandstone", 0xD2B48C, 0x9C7A4D, 0xF5E6C8},
    {"Midnight", 0x101830, 0x2B3A67, 0x8FA8FF},   {"Cobalt", 0x1C5BD9, 0x0B2E73, 0x7FB2FF},
    {"Saffron", 0xF4A300, 0xB36B00, 0xFFE08A},    {"Orchid", 0xB45FD6, 0x6A2C8A, 0xF0C8FF},
    {"Slate", 0x5B6770, 0x363E45, 0xB8C2CA},      {"Copper", 0xB86B3A, 0x6E3A1B, 0xF2B287},
    {"Jade", 0x2FA37A, 0x145E45, 0x9BF0CD},       {"Rose Quartz", 0xE8A0B5, 0xA95874, 0xFFE0EA},
    {"Obsidian", 0x15151A, 0x2A2A33, 0x7A7A8C},   {"Ivory", 0xEFE8D8, 0xC9BFA6, 0xFFFFFF},
    {"Lagoon", 0x1FB5B0, 0x0A6B73, 0xA2F5EE},     {"Rust", 0x9C4A23, 0x5A230A, 0xE08A55},
    {"Lavender", 0xA99BE0, 0x5E4FB0, 0xE6E0FF},   {"Citrus", 0xC6E022, 0x7D9100, 0xFFF176},
    {"Graphite", 0x3A3D42, 0x202226, 0x9AA0A8},   {"Coral", 0xF2735A, 0xA33A28, 0xFFC4B8},
    {"Pine", 0x1F5A3A, 0x0E2F1E, 0x6DBF8E},       {"Dusk", 0x6B4A9E, 0x2D1E4F, 0xFF9E7A},
    {"Mint", 0x8FE3C0, 0x3BAA82, 0xFFFFFF},       {"Burgundy", 0x7A1230, 0x3D0818, 0xE06A8A},
    {"Steel Blue", 0x4A7FA8, 0x25465F, 0xBFD9EE}, {"Amber", 0xFFA81F, 0x9A5A00, 0xFFE3A3},
    {"Plum", 0x6A2A5E, 0x34102E, 0xD58AC6},       {"Olive Drab", 0x6B6B2F, 0x3A3A14, 0xB5B574},
    {"Arctic", 0xE8F1F7, 0x9FB8C8, 0x4DA3D9},     {"Charcoal", 0x2B2B2B, 0x141414, 0x8A8A8A},
    {"Magenta", 0xD6246E, 0x7A0F3C, 0xFF8FBF},    {"Teal", 0x0E7C86, 0x064A50, 0x7FD6DD},
    {"Gold Leaf", 0xD4AF37, 0x8A6B12, 0xFFF1A8},  {"Storm", 0x56637A, 0x2A3345, 0xA9B8D6},
};

// Finish -> base roughness / metallic.
struct FinishParams {
    float roughness;
    float metallic;
};
constexpr FinishParams kFinishParams[kFinishCount] = {
    {0.85f, 0.00f},  // Matte
    {0.50f, 0.10f},  // Satin
    {0.15f, 0.00f},  // Gloss
    {0.30f, 0.90f},  // Anodized
};

constexpr WeaponClass kSkinnableClasses[] = {WeaponClass::Pistol,  WeaponClass::Smg,        WeaponClass::Rifle,
                                             WeaponClass::Sniper,  WeaponClass::Shotgun,    WeaponClass::Machinegun,
                                             WeaponClass::Knife};
constexpr size_t kSkinnableCount = sizeof(kSkinnableClasses) / sizeof(kSkinnableClasses[0]);

// splitmix64: cheap, well distributed, identical on every platform.
uint64_t Mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

Rarity RarityFor(uint64_t h) {
    const uint64_t r = h % 1000;
    if (r < 550) return Rarity::Common;
    if (r < 800) return Rarity::Uncommon;
    if (r < 920) return Rarity::Rare;
    if (r < 980) return Rarity::Epic;
    return Rarity::Legendary;
}

void Unpack(uint32_t rgb, float out[3]) {
    out[0] = static_cast<float>((rgb >> 16) & 0xFF) / 255.0f;
    out[1] = static_cast<float>((rgb >> 8) & 0xFF) / 255.0f;
    out[2] = static_cast<float>(rgb & 0xFF) / 255.0f;
}

}  // namespace

// ------------------------------------------------------- names / lookups

const char* WeaponClassName(WeaponClass c) {
    switch (c) {
        case WeaponClass::Knife: return "Knife";
        case WeaponClass::Pistol: return "Pistol";
        case WeaponClass::Smg: return "SMG";
        case WeaponClass::Rifle: return "Rifle";
        case WeaponClass::Sniper: return "Sniper";
        case WeaponClass::Shotgun: return "Shotgun";
        case WeaponClass::Machinegun: return "Machine gun";
        case WeaponClass::Grenade: return "Grenade";
    }
    return "?";
}

const char* MapSizeName(MapSize s) {
    switch (s) {
        case MapSize::Small: return "Small";
        case MapSize::Medium: return "Medium";
        case MapSize::Large: return "Large";
    }
    return "?";
}

const char* RarityName(Rarity r) {
    switch (r) {
        case Rarity::Common: return "Common";
        case Rarity::Uncommon: return "Uncommon";
        case Rarity::Rare: return "Rare";
        case Rarity::Epic: return "Epic";
        case Rarity::Legendary: return "Legendary";
    }
    return "?";
}

const char* FinishName(Finish f) {
    switch (f) {
        case Finish::Matte: return "Matte";
        case Finish::Satin: return "Satin";
        case Finish::Gloss: return "Gloss";
        case Finish::Anodized: return "Anodized";
    }
    return "?";
}

const char* WearName(float wear) {
    if (wear < 0.10f) return "Pristine";
    if (wear < 0.25f) return "Light Wear";
    if (wear < 0.50f) return "Worn";
    if (wear < 0.75f) return "Heavy Wear";
    return "Battered";
}

std::span<const WeaponDef> Weapons() { return kWeapons; }
std::span<const ModeDef> Modes() { return kModes; }
std::span<const MapDef> Maps() { return kMaps; }

int ModeIndexOf(std::string_view id) {
    for (size_t i = 0; i < kModeCount; ++i) {
        if (id == kModes[i].id) return static_cast<int>(i);
    }
    return -1;
}

const ModeDef* FindMode(std::string_view id) {
    const int i = ModeIndexOf(id);
    return i < 0 ? nullptr : &kModes[i];
}

const MapDef* FindMap(std::string_view id) {
    for (const MapDef& m : kMaps) {
        if (id == m.id) return &m;
    }
    return nullptr;
}

bool MapSupportsMode(const MapDef& map, unsigned modeIndex) {
    return modeIndex < kModeCount && (map.modeMask & Bit(modeIndex)) != 0;
}

int EffectiveMaxPlayers(const MapDef& map, const ModeDef& mode) {
    return std::min(map.maxPlayers, mode.maxPlayers);
}

// ------------------------------------------------------------ skin database

const SkinDatabase& SkinDatabase::Instance() {
    static const SkinDatabase db;
    return db;
}

SkinDatabase::SkinDatabase() {
    const size_t patternCount = std::size(kPatterns);
    const size_t paletteCount = std::size(kPalettes);
    skins_.reserve(patternCount * paletteCount * kFinishCount);

    uint32_t id = kFirstId;
    for (size_t p = 0; p < patternCount; ++p) {
        for (size_t c = 0; c < paletteCount; ++c) {
            for (int f = 0; f < kFinishCount; ++f) {
                SkinDef s{};
                s.id = id++;
                s.pattern = static_cast<uint16_t>(p);
                s.palette = static_cast<uint16_t>(c);
                s.finish = static_cast<Finish>(f);

                const uint64_t h = Mix(s.id);
                s.rarity = RarityFor(h);

                // Every skin fits one weapon class, half of them fit a second one.
                uint8_t mask = ClassBit(kSkinnableClasses[(h >> 10) % kSkinnableCount]);
                if ((h >> 20) & 1) mask |= ClassBit(kSkinnableClasses[(h >> 24) % kSkinnableCount]);
                s.classMask = mask;

                skins_.push_back(s);
                ++perRarity_[static_cast<size_t>(s.rarity)];
                for (int cls = 0; cls < kWeaponClassCount; ++cls) {
                    if (mask & (1u << cls)) ++perClass_[cls];
                }
            }
        }
    }
}

std::span<const PatternDef> SkinDatabase::Patterns() const { return kPatterns; }
std::span<const PaletteDef> SkinDatabase::Palettes() const { return kPalettes; }

const SkinDef* SkinDatabase::Find(uint32_t id) const {
    if (id < kFirstId) return nullptr;
    const size_t index = id - kFirstId;
    return index < skins_.size() ? &skins_[index] : nullptr;
}

std::string SkinDatabase::Name(const SkinDef& skin) const {
    std::string name = kPalettes[skin.palette].name;
    name += ' ';
    name += kPatterns[skin.pattern].name;
    name += " (";
    name += FinishName(skin.finish);
    name += ')';
    return name;
}

size_t SkinDatabase::ItemCount() const {
    size_t total = 0;
    for (const WeaponDef& w : kWeapons) total += CountFor(w.cls);
    return total;
}

SkinMaterial SkinDatabase::Resolve(const SkinInstance& inst) const {
    SkinMaterial m{};
    const SkinDef* skin = Find(inst.skinId);
    if (!skin) skin = &skins_.front();  // unknown id falls back to the first skin

    const PaletteDef& pal = kPalettes[skin->palette];
    Unpack(pal.primary, m.primary);
    Unpack(pal.secondary, m.secondary);
    Unpack(pal.accent, m.accent);

    const FinishParams& fp = kFinishParams[static_cast<size_t>(skin->finish)];
    m.wear = std::clamp(inst.wear, 0.0f, 1.0f);
    m.roughness = std::clamp(fp.roughness + m.wear * 0.30f, 0.0f, 1.0f);
    m.metallic = std::clamp(fp.metallic * (1.0f - m.wear * 0.5f), 0.0f, 1.0f);
    m.pattern = skin->pattern;
    m.seed = inst.patternSeed;
    return m;
}

}  // namespace content
