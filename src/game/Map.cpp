#include "game/Map.h"

namespace game {

Map BuildHarborYard() {
    Map m;
    const Float3 wall{0.62f, 0.60f, 0.56f};
    const Float3 dark{0.40f, 0.42f, 0.46f};
    const Float3 wood{0.55f, 0.42f, 0.26f};
    const Float3 red{0.58f, 0.22f, 0.17f};
    const Float3 blue{0.20f, 0.34f, 0.54f};
    const Float3 green{0.26f, 0.42f, 0.30f};
    const Float3 yellow{0.76f, 0.63f, 0.20f};
    const Float3 table{0.36f, 0.30f, 0.24f};
    const Float3 concrete{0.70f, 0.70f, 0.72f};

    auto box = [&](float x0, float z0, float x1, float z1, float y1, Float3 c, float y0 = 0.0f) {
        m.boxes.push_back({{x0, y0, z0, x1, y1, z1}, c, true, false});
    };

    m.boxes.push_back({{-150, -1.0f, -150, 150, 0.0f, 150}, {0.50f, 0.52f, 0.54f}, false, true});  // ground

    // outer walls
    box(-41, -31, 41, -30, 6, wall);
    box(-41, 30, 41, 31, 6, wall);
    box(-41, -30, -40, 30, 6, wall);
    box(40, -30, 41, 30, 6, wall);

    // spawn / midfield divider with three doorways
    box(-40, -16, -24, -15, 4, dark);
    box(-19, -16, -3, -15, 4, dark);
    box(3, -16, 19, -15, 4, dark);
    box(24, -16, 40, -15, 4, dark);

    // armory: four tables, six weapons each (24 pickups, one per weapon)
    const float tableX[2] = {-8.0f, 8.0f};
    const float tableZ[2] = {-27.0f, -21.0f};
    for (float tz : tableZ)
        for (float tx : tableX) {
            box(tx - 2.1f, tz - 0.7f, tx + 2.1f, tz + 0.7f, 0.9f, table);
            for (int k = 0; k < 6; ++k) m.pickupSpots.push_back({tx - 1.65f + 0.66f * static_cast<float>(k), 1.2f, tz - 0.3f});
        }

    // midfield cover
    box(-12, -8, -10, -6, 1.0f, wood);
    box(-11.5f, -7.5f, -10.5f, -6.5f, 2.0f, wood, 1.0f);
    box(10, -8, 12, -6, 1.0f, wood);
    box(12, -6, 14, -4, 1.0f, wood);
    box(-8, -10, -4, -9.4f, 1.2f, concrete);
    box(4, -10, 8, -9.4f, 1.2f, concrete);
    box(-3, -3, 3, 3, 2.6f, red);              // central container
    box(-22, -2, -16, 0.6f, 2.6f, blue);
    box(16, -4, 22, -1.4f, 2.6f, green);
    box(-8, 5, -2, 7.6f, 2.6f, yellow);
    box(4, 5, 10, 7.6f, 2.6f, red);
    box(-1, 9, 1, 11, 1.0f, wood);
    box(1, 9, 3, 11, 1.0f, wood);

    // east sniper platform with steps
    box(30, -8, 38, 0, 1.4f, dark);
    box(27, -6, 28, -2, 0.35f, concrete);
    box(28, -6, 29, -2, 0.70f, concrete);
    box(29, -6, 30, -2, 1.05f, concrete);

    // site A (west)
    m.boxes.push_back({{-30, 0.0f, 16, -22, 0.03f, 24}, {0.75f, 0.25f, 0.20f}, false, false});
    box(-38, 10, -30, 10.6f, 3, wall);
    box(-34, 12, -31, 15, 1.5f, wood);
    box(-27, 19, -25, 21, 1.0f, wood);
    box(-22, 24, -19, 27, 2.0f, blue);
    box(-37, 20, -35, 22, 1.0f, wood);

    // site B (east)
    m.boxes.push_back({{22, 0.0f, 16, 30, 0.03f, 24}, {0.75f, 0.25f, 0.20f}, false, false});
    box(26, 10, 38, 10.6f, 3, wall);
    box(31, 13, 34, 16, 1.5f, wood);
    box(24, 20, 26, 22, 1.0f, wood);
    box(19, 24, 25, 26.6f, 2.6f, red);
    box(35, 21, 37, 23, 1.0f, wood);

    // warehouse in the middle-north
    box(-12, 16, -2, 16.6f, 4, wall);
    box(2, 16, 12, 16.6f, 4, wall);
    box(-12, 16, -11.4f, 21, 4, wall);
    box(-12, 25, -11.4f, 28, 4, wall);
    box(11.4f, 16, 12, 21, 4, wall);
    box(11.4f, 25, 12, 28, 4, wall);
    box(-12, 28, 12, 28.6f, 4, wall);
    box(-6, 21, -5, 22, 4, dark);
    box(5, 21, 6, 22, 4, dark);
    box(-3, 22, 3, 24, 1.0f, wood);

    m.patrols = {
        {{{-20, 0, -9}, {-6, 0, -12}, {-20, 0, -4}}},
        {{{20, 0, -10}, {8, 0, -12}, {20, 0, -6}}},
        {{{-12, 0, 8.3f}, {12, 0, 8.3f}}},
        {{{-34, 0, 19}, {-26, 0, 13}, {-34, 0, 26}}},
        {{{34, 0, 20}, {28, 0, 18}, {22, 0, 12}}},
        {{{-8, 0, 19}, {8, 0, 19}, {8, 0, 26}, {-8, 0, 26}}},
    };

    m.Finish();
    return m;
}

}  // namespace game
