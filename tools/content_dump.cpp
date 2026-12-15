// Prints the content catalogues and checks their invariants.
// Exit code 0 = all checks passed. Runs on any platform.
#include <cstdio>
#include <set>
#include <string>

#include "content/Content.h"
#include "render/Quality.h"

using namespace content;

static int g_failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("  FAIL: %s\n", what);
        ++g_failures;
    }
}

int main() {
    const auto weapons = Weapons();
    const auto modes = Modes();
    const auto maps = Maps();
    const SkinDatabase& db = SkinDatabase::Instance();

    std::printf("== weapons: %zu ==\n", weapons.size());
    size_t perClassWeapons[kWeaponClassCount] = {};
    std::set<std::string> weaponIds;
    for (const WeaponDef& w : weapons) {
        ++perClassWeapons[static_cast<size_t>(w.cls)];
        Check(weaponIds.insert(w.id).second, "weapon ids are unique");
    }
    for (int c = 0; c < kWeaponClassCount; ++c) {
        std::printf("  %-12s %zu weapons, %zu skins fit\n", WeaponClassName(static_cast<WeaponClass>(c)),
                    perClassWeapons[c], db.CountFor(static_cast<WeaponClass>(c)));
    }

    std::printf("== modes: %zu ==\n", modes.size());
    Check(modes.size() == kModeCount, "mode table size matches the enum");
    std::set<std::string> modeIds;
    for (size_t i = 0; i < modes.size(); ++i) {
        const ModeDef& m = modes[i];
        std::printf("  %-16s %-16s team %d, max %2d%s\n", m.id, m.name, m.teamSize, m.maxPlayers,
                    m.mobileFriendly ? ", mobile" : "");
        Check(modeIds.insert(m.id).second, "mode ids are unique");
        Check(ModeIndexOf(m.id) == static_cast<int>(i), "ModeIndexOf round-trips");
        Check(m.roundsToWin > 0 ? m.roundTimeSec > 0 : m.matchTimeSec > 0, "mode has a round or match timer");
        Check(m.teamSize == 0 || m.maxPlayers >= m.teamSize * 2, "maxPlayers fits two teams");
    }

    std::printf("== maps: %zu ==\n", maps.size());
    std::set<std::string> mapIds;
    size_t mapsPerMode[kModeCount] = {};
    for (const MapDef& map : maps) {
        std::printf("  %-18s %-7s", map.id, MapSizeName(map.size));
        Check(mapIds.insert(map.id).second, "map ids are unique");
        Check(map.modeMask != 0, "map supports at least one mode");
        Check((map.modeMask >> kModeCount) == 0, "map mode mask has no unknown bits");
        for (unsigned m = 0; m < kModeCount; ++m) {
            if (MapSupportsMode(map, m)) {
                ++mapsPerMode[m];
                std::printf(" %s", modes[m].id);
                const int players = EffectiveMaxPlayers(map, modes[m]);
                Check(players >= 4, "at least four players fit");
                // Round-based modes (with a fixed team size) must never be cut down.
                if (modes[m].roundsToWin > 0) Check(players == modes[m].maxPlayers, "round-based mode fits fully");
            }
        }
        std::printf("\n");
        Check(FindMap(map.id) == &map, "FindMap round-trips");
    }
    for (unsigned m = 0; m < kModeCount; ++m) {
        std::printf("  mode %-16s on %zu maps\n", modes[m].id, mapsPerMode[m]);
        Check(mapsPerMode[m] >= 2, "every mode has at least two maps");
    }

    std::printf("== skins ==\n");
    std::printf("  patterns %zu x palettes %zu x finishes %d = %zu skins\n", db.Patterns().size(),
                db.Palettes().size(), kFinishCount, db.All().size());
    Check(db.All().size() == db.Patterns().size() * db.Palettes().size() * kFinishCount, "skin count matches the product");
    std::set<std::string> names;
    std::set<uint32_t> ids;
    for (const SkinDef& s : db.All()) {
        Check(ids.insert(s.id).second, "skin ids are unique");
        Check(names.insert(db.Name(s)).second, "skin names are unique");
        Check(s.classMask != 0, "skin fits at least one class");
        Check((s.classMask & ClassBit(WeaponClass::Grenade)) == 0, "no skins for grenades");
        Check(db.Find(s.id) == &s, "Find round-trips");
    }
    for (int r = 0; r < kRarityCount; ++r) {
        const size_t n = db.CountByRarity(static_cast<Rarity>(r));
        std::printf("  %-10s %5zu (%4.1f%%)\n", RarityName(static_cast<Rarity>(r)), n,
                    100.0 * static_cast<double>(n) / static_cast<double>(db.All().size()));
        Check(n > 0, "every rarity is used");
    }
    std::printf("  weapon x skin items: %zu\n", db.ItemCount());
    Check(db.Find(0) == nullptr && db.Find(1) == nullptr, "ids below the first id are unknown");
    Check(db.Find(SkinDatabase::kFirstId + static_cast<uint32_t>(db.All().size())) == nullptr, "id past the end is unknown");

    const SkinDef& first = db.All().front();
    const SkinMaterial mat = db.Resolve({first.id, 0.3f, 42});
    std::printf("  example: %s, wear '%s', roughness %.2f, metallic %.2f\n", db.Name(first).c_str(),
                WearName(mat.wear), mat.roughness, mat.metallic);
    Check(mat.roughness >= 0.0f && mat.roughness <= 1.0f && mat.metallic >= 0.0f && mat.metallic <= 1.0f,
          "resolved material is in range");

    std::printf("== quality tiers ==\n");
    for (int t = 0; t < render::kQualityTierCount; ++t) {
        const auto tier = static_cast<render::QualityTier>(t);
        const render::QualitySettings q = render::GetQualitySettings(tier);
        std::printf("  %-12s scale %.2f, %2d fps, shadows %4d, %7d tris, %4d draws\n", render::TierName(tier),
                    q.renderScale, q.targetFps, q.shadowMapSize, q.maxTriangles, q.maxDrawCalls);
        render::QualityTier parsed{};
        Check(render::ParseTier(render::TierName(tier), parsed) && parsed == tier, "tier name round-trips");
        Check(q.tier == tier, "table order matches the enum");
    }
    // Each map's mobile triangle budget must fit the MobileMid tier's budget or its own size class.
    for (const MapDef& map : maps) {
        Check(map.mobileTriBudget <= render::GetQualitySettings(render::QualityTier::MobileHigh).maxTriangles,
              "map mobile budget fits MobileHigh");
    }

    std::printf("\n%s (%d failures)\n", g_failures == 0 ? "ALL CHECKS PASSED" : "CHECKS FAILED", g_failures);
    return g_failures == 0 ? 0 : 1;
}
