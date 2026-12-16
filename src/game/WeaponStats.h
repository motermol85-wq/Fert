#pragma once
// Gameplay numbers for every pickable weapon (ids match src/content/Content.cpp and the models).
#include <cstddef>
#include <iterator>
#include <string_view>

namespace game {

struct WeaponStats {
    const char* id;
    int slot;        // 0 primary, 1 secondary, 2 knife
    int damage;      // per bullet / pellet
    int rpm;
    int mag;
    int reserve;
    float reload;    // seconds
    float spread;    // degrees, standing still
    float kick;      // view punch per shot, degrees
    bool automatic;
    int pellets;
    int price;
    float speed;     // movement multiplier
    bool melee;
};

inline constexpr WeaponStats kWeaponStats[] = {
    {"combat_knife", 2, 40, 110, 0, 0, 0.0f, 0.0f, 0.0f, false, 1, 0, 1.00f, true},
    // pistols
    {"sentinel_9", 1, 28, 400, 20, 120, 2.2f, 0.6f, 1.0f, false, 1, 200, 1.00f, false},
    {"marshal_45", 1, 33, 350, 12, 100, 2.2f, 0.6f, 1.2f, false, 1, 300, 1.00f, false},
    {"falcon_hp", 1, 25, 420, 18, 90, 2.3f, 0.6f, 0.9f, false, 1, 250, 1.00f, false},
    {"hammer_50", 1, 55, 200, 7, 35, 2.4f, 0.5f, 2.6f, false, 1, 700, 0.97f, false},
    {"viper_m", 1, 22, 900, 20, 100, 2.4f, 1.2f, 0.9f, true, 1, 500, 1.00f, false},
    // submachine guns
    {"wasp_9", 0, 24, 800, 30, 120, 2.1f, 1.1f, 0.7f, true, 1, 1050, 0.98f, false},
    {"hornet", 0, 26, 700, 30, 120, 2.2f, 1.0f, 0.7f, true, 1, 1250, 0.97f, false},
    {"badger_45", 0, 30, 650, 25, 100, 2.4f, 1.1f, 0.9f, true, 1, 1100, 0.96f, false},
    {"lynx_pdw", 0, 23, 900, 50, 100, 2.5f, 1.2f, 0.7f, true, 1, 1500, 0.98f, false},
    {"mantis", 0, 27, 750, 30, 90, 2.3f, 0.9f, 0.8f, true, 1, 1200, 0.97f, false},
    // rifles
    {"kodiak_7", 0, 36, 600, 30, 90, 2.5f, 0.35f, 1.3f, true, 1, 2700, 0.92f, false},
    {"eagle_4", 0, 33, 666, 30, 90, 2.4f, 0.30f, 1.0f, true, 1, 3100, 0.93f, false},
    {"eagle_4s", 0, 33, 600, 25, 75, 3.0f, 0.25f, 0.9f, true, 1, 2900, 0.93f, false},
    {"aegis", 0, 31, 680, 30, 90, 2.6f, 0.30f, 0.9f, true, 1, 3300, 0.92f, false},
    {"nomad", 0, 30, 700, 30, 90, 2.2f, 0.40f, 1.0f, true, 1, 2000, 0.95f, false},
    {"tundra_5", 0, 35, 600, 30, 90, 2.5f, 0.35f, 1.2f, true, 1, 2500, 0.92f, false},
    // snipers
    {"longbow", 0, 115, 45, 10, 30, 3.0f, 0.05f, 4.0f, false, 1, 4750, 0.85f, false},
    {"marksman_sd", 0, 80, 240, 20, 60, 3.0f, 0.10f, 2.2f, false, 1, 5000, 0.87f, false},
    {"osprey", 0, 150, 60, 5, 20, 3.5f, 0.05f, 4.5f, false, 1, 4200, 0.82f, false},
    // shotguns
    {"breaker_pump", 0, 26, 70, 8, 32, 3.0f, 3.5f, 3.0f, false, 9, 1100, 0.95f, false},
    {"breaker_auto", 0, 18, 200, 7, 32, 2.8f, 3.2f, 2.0f, false, 6, 1800, 0.93f, false},
    {"thumper", 0, 20, 120, 2, 24, 2.5f, 4.0f, 3.5f, false, 12, 1400, 0.95f, false},
    // machine gun
    {"anvil", 0, 32, 750, 100, 200, 5.0f, 0.8f, 0.9f, true, 1, 5200, 0.80f, false},
};

inline constexpr size_t kWeaponStatsCount = std::size(kWeaponStats);

inline const WeaponStats* FindWeaponStats(std::string_view id) {
    for (const WeaponStats& s : kWeaponStats)
        if (id == s.id) return &s;
    return nullptr;
}

}  // namespace game
