#include "game/Map.h"

#include "render/IRenderer.h"

namespace game {

namespace {
Float3 Mul(Float3 c, float k) { return {c.x * k, c.y * k, c.z * k}; }
}  // namespace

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
    const Float3 concrete{0.54f, 0.54f, 0.56f};
    const Float3 steel{0.30f, 0.32f, 0.35f};
    const Float3 black{0.07f, 0.07f, 0.08f};

    // solid box. grid: panel lines / grit (concrete surfaces)
    auto box = [&](float x0, float z0, float x1, float z1, float y1, Float3 c, float y0 = 0.0f, bool grid = false) {
        m.boxes.push_back({{x0, y0, z0, x1, y1, z1}, c, true, grid, false});
    };
    // decoration: no collision
    auto deco = [&](float x0, float y0, float z0, float x1, float y1, float z1, Float3 c) {
        m.boxes.push_back({{x0, y0, z0, x1, y1, z1}, c, false, false, true});
    };
    auto paint = [&](float x0, float z0, float x1, float z1, Float3 c) { deco(x0, 0.0f, z0, x1, 0.02f, z1, c); };

    // shipping container: ribbed steel walls (drawn by the material), door end and roof rim
    auto container = [&](float x0, float z0, float x1, float z1, float h, Float3 c) {
        box(x0, z0, x1, z1, h, c);
        m.boxes.back().surface = render::kSurfRibbed;
        const bool alongX = (x1 - x0) >= (z1 - z0);
        deco(x0 - 0.03f, h - 0.1f, z0 - 0.03f, x1 + 0.03f, h + 0.06f, z1 + 0.03f, Mul(c, 0.6f));  // roof rim
        // door end with two locking bars
        if (alongX) {
            deco(x1, 0.2f, z0 + 0.1f, x1 + 0.05f, h - 0.2f, z1 - 0.1f, Mul(c, 0.7f));
            deco(x1, 0.3f, z0 + 0.35f, x1 + 0.09f, h - 0.3f, z0 + 0.42f, steel);
            deco(x1, 0.3f, z1 - 0.42f, x1 + 0.09f, h - 0.3f, z1 - 0.35f, steel);
        } else {
            deco(x0 + 0.1f, 0.2f, z1, x1 - 0.1f, h - 0.2f, z1 + 0.05f, Mul(c, 0.7f));
            deco(x0 + 0.35f, 0.3f, z1, x0 + 0.42f, h - 0.3f, z1 + 0.09f, steel);
            deco(x1 - 0.42f, 0.3f, z1, x1 - 0.35f, h - 0.3f, z1 + 0.09f, steel);
        }
    };
    auto crate = [&](float cx, float cz, float s, float y0 = 0.0f) {
        box(cx - s / 2, cz - s / 2, cx + s / 2, cz + s / 2, y0 + s, wood, y0);
        const Float3 band = Mul(wood, 0.62f);  // plank frame
        deco(cx - s / 2 - 0.02f, y0 + s * 0.46f, cz - s / 2 - 0.02f, cx + s / 2 + 0.02f, y0 + s * 0.54f, cz + s / 2 + 0.02f, band);
        deco(cx - s / 2 - 0.02f, y0, cz - s / 2 - 0.02f, cx - s / 2 + 0.07f, y0 + s, cz + s / 2 + 0.02f, band);
        deco(cx + s / 2 - 0.07f, y0, cz - s / 2 - 0.02f, cx + s / 2 + 0.02f, y0 + s, cz + s / 2 + 0.02f, band);
    };
    auto barrel = [&](float cx, float cz, Float3 c) {
        box(cx - 0.29f, cz - 0.29f, cx + 0.29f, cz + 0.29f, 0.95f, c);
        deco(cx - 0.31f, 0.2f, cz - 0.31f, cx + 0.31f, 0.27f, cz + 0.31f, Mul(c, 0.6f));
        deco(cx - 0.31f, 0.66f, cz - 0.31f, cx + 0.31f, 0.73f, cz + 0.31f, Mul(c, 0.6f));
        deco(cx - 0.25f, 0.95f, cz - 0.25f, cx + 0.25f, 0.98f, cz + 0.25f, black);
    };
    auto pole = [&](float cx, float cz) {
        const Float3 zinc{0.055f, 0.057f, 0.062f}, zincDark{0.035f, 0.036f, 0.040f};
        box(cx - 0.1f, cz - 0.1f, cx + 0.1f, cz + 0.1f, 5.2f, zinc);                                        // galvanised steel mast
        deco(cx - 0.16f, 0.25f, cz - 0.16f, cx + 0.16f, 1.1f, cz + 0.16f, zincDark);                         // thicker base section
        deco(cx - 0.24f, 0.0f, cz - 0.24f, cx + 0.24f, 0.25f, cz + 0.24f, {0.58f, 0.58f, 0.57f});            // concrete footing
        deco(cx - 0.20f, 0.25f, cz - 0.20f, cx + 0.20f, 0.30f, cz + 0.20f, zincDark);                        // base plate
        deco(cx - 0.45f, 5.1f, cz - 0.07f, cx + 0.12f, 5.2f, cz + 0.07f, zinc);                              // arm
        deco(cx - 0.55f, 4.98f, cz - 0.17f, cx - 0.02f, 5.10f, cz + 0.17f, {0.10f, 0.105f, 0.115f});           // lamp housing
        deco(cx - 0.50f, 4.93f, cz - 0.13f, cx - 0.07f, 4.98f, cz + 0.13f, {1.0f, 0.93f, 0.72f});            // lamp glass
    };
    auto pallet = [&](float cx, float cz, int stack) {
        box(cx - 0.6f, cz - 0.5f, cx + 0.6f, cz + 0.5f, 0.14f, wood);
        for (int i = 0; i < stack; ++i)
            box(cx - 0.5f, cz - 0.42f, cx + 0.5f, cz + 0.42f, 0.14f + 0.42f * static_cast<float>(i + 1), {0.58f, 0.50f, 0.36f}, 0.14f + 0.42f * static_cast<float>(i));
    };

    // ---------------- ground and surroundings
    m.boxes.push_back({{-150, -1.0f, -150, 150, 0.0f, 150}, {0.33f, 0.34f, 0.34f}, false, true, false});  // ground (visual)
    // concrete aprons and lane markings
    deco(-40, 0.0f, -15, 40, 0.012f, 15, {0.40f, 0.41f, 0.42f});
    deco(-40, 0.0f, -30, 40, 0.012f, -16, {0.34f, 0.35f, 0.36f});
    for (int i = 0; i < 12; ++i) {
        const float x = -36.0f + 6.5f * static_cast<float>(i);
        paint(x, -0.08f, x + 3.0f, 0.08f, {0.85f, 0.85f, 0.80f});  // dashed centre line
    }
    paint(-39, -15.5f, 39, -15.4f, {0.20f, 0.50f, 0.80f});         // buy zone border
    // hazard stripes at the three doorways
    const float doors[3] = {-21.5f, 0.0f, 21.5f};
    for (float dx : doors)
        for (int i = 0; i < 6; ++i) {
            const float x = dx - 2.4f + 0.8f * static_cast<float>(i);
            deco(x, 0.0f, -17.2f, x + 0.4f, 0.025f, -16.2f, i % 2 ? black : yellow);
        }

    // ---------------- outer walls (with caps and a skyline behind them)
    box(-41, -31, 41, -30, 6, wall, 0.0f, true);
    box(-41, 30, 41, 31, 6, wall, 0.0f, true);
    box(-41, -30, -40, 30, 6, wall, 0.0f, true);
    box(40, -30, 41, 30, 6, wall, 0.0f, true);
    deco(-41.2f, 6.0f, -31.2f, 41.2f, 6.25f, -29.8f, dark);
    deco(-41.2f, 6.0f, 29.8f, 41.2f, 6.25f, 31.2f, dark);
    deco(-41.2f, 6.0f, -31.2f, -39.8f, 6.25f, 31.2f, dark);
    deco(39.8f, 6.0f, -31.2f, 41.2f, 6.25f, 31.2f, dark);
    deco(-41, 0.0f, -30.03f, 41, 0.35f, -29.95f, dark);  // dado stripe
    deco(-41, 0.0f, 29.95f, 41, 0.35f, 30.03f, dark);
    const Float3 stackC[5] = {red, blue, green, yellow, {0.45f, 0.45f, 0.48f}};
    auto stack = [&](float x0, float y0, float z0, float x1, float y1, float z1, Float3 c) {
        deco(x0, y0, z0, x1, y1, z1, c);
        m.boxes.back().surface = render::kSurfRibbed;
    };
    for (int i = 0; i < 7; ++i) {  // container stacks outside (backdrop)
        const float x = -38.0f + 12.0f * static_cast<float>(i);
        stack(x, 0.0f, 36.0f, x + 6.0f, 2.6f, 38.5f, stackC[i % 5]);
        stack(x + 1.0f, 2.6f, 36.0f, x + 7.0f, 5.2f, 38.5f, stackC[(i + 2) % 5]);
        stack(x, 0.0f, -40.0f, x + 6.0f, 2.6f, -37.5f, stackC[(i + 1) % 5]);
        stack(x + 2.0f, 2.6f, -40.0f, x + 8.0f, 5.2f, -37.5f, stackC[(i + 3) % 5]);
    }
    for (int i = 0; i < 5; ++i) {
        const float z = -28.0f + 14.0f * static_cast<float>(i);
        stack(46.0f, 0.0f, z, 48.5f, 2.6f, z + 6.0f, stackC[i % 5]);
        stack(-48.5f, 0.0f, z + 2.0f, -46.0f, 2.6f, z + 8.0f, stackC[(i + 2) % 5]);
    }
    // gantry crane behind the east wall
    deco(52.0f, 0.0f, -14.0f, 53.2f, 26.0f, -12.8f, steel);
    deco(52.0f, 0.0f, 12.8f, 53.2f, 26.0f, 14.0f, steel);
    deco(51.0f, 26.0f, -15.0f, 54.2f, 28.0f, 15.0f, {0.75f, 0.42f, 0.14f});
    deco(49.0f, 22.5f, -3.0f, 56.0f, 26.0f, 3.0f, {0.85f, 0.55f, 0.15f});

    // ---------------- spawn / midfield divider with three doorways
    const Float3 brick{0.55f, 0.30f, 0.22f};
    box(-40, -16, -24, -15, 4, brick, 0.0f, true);
    box(-19, -16, -3, -15, 4, brick, 0.0f, true);
    box(3, -16, 19, -15, 4, brick, 0.0f, true);
    box(24, -16, 40, -15, 4, brick, 0.0f, true);
    for (int i = 0; i < 4; ++i) {  // door frames
        const float xs[4] = {-24.0f, -19.0f, -3.0f, 3.0f};
        deco(xs[i] - 0.15f, 0.0f, -16.15f, xs[i] + 0.15f, 4.0f, -14.85f, steel);
    }
    const float xs2[2] = {19.0f, 24.0f};
    for (float x : xs2) deco(x - 0.15f, 0.0f, -16.15f, x + 0.15f, 4.0f, -14.85f, steel);
    deco(-40, 4.0f, -16.2f, 40, 4.25f, -14.8f, steel);  // wall cap

    // ---------------- armory: four tables, six weapons each (24 pickups, one per weapon)
    const float tableX[2] = {-8.0f, 8.0f};
    const float tableZ[2] = {-27.0f, -21.0f};
    for (float tz : tableZ)
        for (float tx : tableX) {
            box(tx - 2.1f, tz - 0.7f, tx + 2.1f, tz + 0.7f, 0.9f, table);
            m.boxes.back().invisible = true;
            deco(tx - 2.2f, 0.84f, tz - 0.8f, tx + 2.2f, 0.94f, tz + 0.8f, Mul(table, 1.35f));  // table top
            deco(tx - 2.05f, 0.24f, tz - 0.62f, tx + 2.05f, 0.28f, tz + 0.62f, table);          // lower shelf
            for (float lx : {-2.02f, 0.0f, 1.94f})
                for (float lz : {-0.66f, 0.58f}) deco(tx + lx, 0.0f, tz + lz, tx + lx + 0.08f, 0.84f, tz + lz + 0.08f, steel);
            const Float3 ammo{0.22f, 0.28f, 0.16f};
            for (int k = 0; k < 4; ++k) {  // ammunition cans on the lower shelf
                const float ax = tx - 1.75f + 1.05f * static_cast<float>(k);
                deco(ax, 0.28f, tz - 0.28f, ax + 0.42f, 0.56f, tz + 0.02f, ammo);
                deco(ax + 0.12f, 0.56f, tz - 0.16f, ax + 0.30f, 0.60f, tz - 0.10f, black);
                deco(ax + 0.04f, 0.38f, tz - 0.30f, ax + 0.38f, 0.45f, tz - 0.28f, {0.76f, 0.63f, 0.20f});
            }
            for (int k = 0; k < 6; ++k) m.pickupSpots.push_back({tx - 1.65f + 0.66f * static_cast<float>(k), 1.2f, tz - 0.3f});
        }
    // spawn yard dressing
    crate(-30, -27, 1.2f);
    crate(-30, -25.2f, 1.2f);
    crate(-29.4f, -26.1f, 1.0f, 1.2f);
    crate(31, -26, 1.2f);
    barrel(33, -27.5f, red);
    barrel(33.7f, -26.6f, blue);
    barrel(-35, -22, green);
    barrel(-35.8f, -21.2f, red);
    pallet(-24, -26, 3);
    pallet(25, -22, 2);
    pole(-14, -24);
    pole(14, -24);

    // ---------------- midfield cover
    box(-12, -8, -10, -6, 1.0f, wood);
    deco(-12.03f, 0.45f, -8.03f, -9.97f, 0.55f, -5.97f, Mul(wood, 0.62f));
    box(-11.5f, -7.5f, -10.5f, -6.5f, 2.0f, wood, 1.0f);
    box(10, -8, 12, -6, 1.0f, wood);
    box(12, -6, 14, -4, 1.0f, wood);
    box(-8, -10, -4, -9.4f, 1.2f, concrete, 0.0f, true);   // jersey barriers
    box(4, -10, 8, -9.4f, 1.2f, concrete, 0.0f, true);
    deco(-8, 1.2f, -10.05f, -4, 1.3f, -9.35f, Mul(concrete, 0.8f));
    deco(4, 1.2f, -10.05f, 8, 1.3f, -9.35f, Mul(concrete, 0.8f));
    container(-3, -3, 3, 3, 2.6f, red);                    // central container
    container(-22, -2, -16, 0.6f, 2.6f, blue);
    container(16, -4, 22, -1.4f, 2.6f, green);
    container(-8, 5, -2, 7.6f, 2.6f, yellow);
    container(4, 5, 10, 7.6f, 2.6f, red);
    box(-1, 9, 1, 11, 1.0f, wood);
    box(1, 9, 3, 11, 1.0f, wood);
    deco(-1.03f, 0.45f, 8.97f, 3.03f, 0.55f, 11.03f, Mul(wood, 0.62f));
    pole(-14, 12);
    pole(14, 12);
    barrel(-26, 3, blue);
    barrel(-26.8f, 3.8f, red);
    barrel(24, 3, green);
    barrel(24.8f, 3.9f, yellow);
    // forklift
    box(-30.5f, 5.0f, -29.2f, 7.2f, 1.1f, yellow);                // body
    deco(-30.4f, 1.1f, 5.4f, -29.3f, 2.1f, 5.5f, black);          // cab frame
    deco(-30.4f, 1.1f, 6.1f, -29.3f, 2.1f, 6.2f, black);
    deco(-30.5f, 2.1f, 5.3f, -29.2f, 2.2f, 6.4f, black);
    deco(-30.3f, 0.0f, 7.2f, -29.4f, 2.4f, 7.35f, steel);         // mast
    deco(-30.5f, 0.1f, 7.2f, -29.2f, 0.2f, 8.4f, steel);          // forks
    deco(-30.65f, 0.0f, 5.2f, -30.5f, 0.55f, 5.9f, black);        // wheels
    deco(-29.2f, 0.0f, 5.2f, -29.05f, 0.55f, 5.9f, black);
    // parked truck near the east platform
    box(30.0f, -14.5f, 32.4f, -12.5f, 2.2f, {0.72f, 0.72f, 0.70f});    // cab
    deco(30.0f, 1.4f, -12.45f, 32.4f, 2.0f, -12.4f, {0.25f, 0.38f, 0.50f});  // windscreen
    box(30.0f, -12.4f, 32.6f, -8.2f, 3.0f, {0.80f, 0.80f, 0.78f}, 0.5f);  // trailer box (clear underneath is not walkable)
    deco(29.9f, 0.0f, -14.0f, 30.05f, 0.9f, -13.3f, black);
    deco(32.35f, 0.0f, -14.0f, 32.5f, 0.9f, -13.3f, black);

    // ---------------- east sniper platform with steps
    box(30, -8, 38, 0, 1.4f, dark, 0.0f, true);
    deco(29.9f, 1.4f, -8.1f, 38.1f, 1.5f, 0.1f, Mul(dark, 1.3f));
    box(27, -6, 28, -2, 0.35f, concrete);
    box(28, -6, 29, -2, 0.70f, concrete);
    box(29, -6, 30, -2, 1.05f, concrete);
    box(30, -8, 38, -7.8f, 2.2f, steel, 1.4f);   // low railing / cover on the platform edge
    deco(30, 2.2f, -8.05f, 38, 2.3f, -7.75f, black);

    // ---------------- site A (west)
    m.boxes.push_back({{-30, 0.0f, 16, -22, 0.03f, 24}, {0.56f, 0.24f, 0.19f}, false, false, false});
    box(-38, 10, -30, 10.6f, 3, wall, 0.0f, true);
    box(-34, 12, -31, 15, 1.5f, wood);
    deco(-34.03f, 0.7f, 11.97f, -30.97f, 0.8f, 15.03f, Mul(wood, 0.62f));
    box(-27, 19, -25, 21, 1.0f, wood);
    container(-22, 24, -19, 27, 2.0f, blue);
    box(-37, 20, -35, 22, 1.0f, wood);
    deco(-29.6f, 0.0f, 19.4f, -22.4f, 0.04f, 19.55f, {0.95f, 0.85f, 0.2f});  // site markings
    deco(-29.6f, 0.0f, 20.45f, -22.4f, 0.04f, 20.6f, {0.95f, 0.85f, 0.2f});
    deco(-26.3f, 0.0f, 17.5f, -25.7f, 0.04f, 22.5f, {0.95f, 0.85f, 0.2f});
    pole(-30, 27);

    // ---------------- site B (east)
    m.boxes.push_back({{22, 0.0f, 16, 30, 0.03f, 24}, {0.56f, 0.24f, 0.19f}, false, false, false});
    box(26, 10, 38, 10.6f, 3, wall, 0.0f, true);
    box(31, 13, 34, 16, 1.5f, wood);
    deco(30.97f, 0.7f, 12.97f, 34.03f, 0.8f, 16.03f, Mul(wood, 0.62f));
    box(24, 20, 26, 22, 1.0f, wood);
    container(19, 24, 25, 26.6f, 2.6f, red);
    box(35, 21, 37, 23, 1.0f, wood);
    deco(22.4f, 0.0f, 19.4f, 29.6f, 0.04f, 19.55f, {0.95f, 0.85f, 0.2f});
    deco(22.4f, 0.0f, 20.45f, 29.6f, 0.04f, 20.6f, {0.95f, 0.85f, 0.2f});
    deco(25.7f, 0.0f, 17.5f, 26.3f, 0.04f, 22.5f, {0.95f, 0.85f, 0.2f});
    barrel(36.5f, 27, red);
    barrel(35.7f, 27.8f, blue);
    pole(34, 25);

    // ---------------- warehouse in the middle-north, roofed, with a mezzanine
    const Float3 depot{0.58f, 0.36f, 0.27f};
    box(-12, 16, -2, 16.6f, 4, depot, 0.0f, true);
    box(2, 16, 12, 16.6f, 4, depot, 0.0f, true);
    box(-12, 16, -11.4f, 21, 4, depot, 0.0f, true);
    box(-12, 25, -11.4f, 28, 4, depot, 0.0f, true);
    box(11.4f, 16, 12, 21, 4, depot, 0.0f, true);
    box(11.4f, 25, 12, 28, 4, depot, 0.0f, true);
    box(-12, 28, 12, 28.6f, 4, depot, 0.0f, true);
    box(-6, 21, -5, 22, 4, dark, 0.0f, true);
    box(5, 21, 6, 22, 4, dark, 0.0f, true);
    box(-3, 22, 3, 24, 1.0f, wood);
    deco(-3.03f, 0.45f, 21.97f, 3.03f, 0.55f, 24.03f, Mul(wood, 0.62f));
    // roof strips with skylight gaps (the sun comes through as visible beams)
    const float roofZ[8] = {16.0f, 18.5f, 19.5f, 22.5f, 23.5f, 26.5f, 27.5f, 28.6f};
    for (int i = 0; i < 8; i += 2) {
        box(-12.0f, roofZ[i], 12.0f, roofZ[i + 1], 4.3f, steel, 4.0f);
        m.boxes.back().surface = render::kSurfRibbed;
    }
    for (int i = 0; i < 3; ++i) {
        const float gz = 0.5f * (roofZ[1 + 2 * i] + roofZ[2 + 2 * i]);
        m.shafts.push_back({{0.0f, 4.0f, gz}, 22.0f, 1.0f});
    }
    m.interiors.push_back({-11.4f, 16.6f, 11.4f, 28.0f});
    // mezzanine at the back, reached by stairs from the east door
    box(-11.4f, 24.85f, 11.4f, 28.0f, 2.6f, {0.38f, 0.40f, 0.43f}, 2.25f);
    for (int i = 0; i < 4; ++i) {
        const float cx = -10.5f + 7.0f * static_cast<float>(i);
        box(cx - 0.25f, 24.95f, cx + 0.25f, 25.45f, 2.25f, steel);
    }
    for (int i = 0; i < 7; ++i)
        box(9.6f, 21.0f + 0.55f * static_cast<float>(i), 11.3f, 21.55f + 0.55f * static_cast<float>(i), 0.37f * static_cast<float>(i + 1), concrete, 0.0f, true);
    box(-11.4f, 24.85f, 9.4f, 25.0f, 3.5f, steel, 2.6f);       // front rail (solid cover)
    deco(-11.4f, 3.5f, 24.8f, 9.4f, 3.58f, 25.05f, black);
    // warehouse dressing
    pallet(-9, 18.5f, 3);
    pallet(8.8f, 27, 2);
    pallet(-9.2f, 26.8f, 1);
    crate(-4.5f, 27, 1.2f);
    barrel(-10.5f, 23, red);
    deco(-12.0f, 2.45f, 16.62f, 12.0f, 2.65f, 16.72f, steel);   // pipes along the north wall
    deco(-12.0f, 2.80f, 16.62f, 12.0f, 2.95f, 16.75f, {0.55f, 0.20f, 0.16f});

    // ================= v3 additions: second sniper walkway, booths, vehicles, wall detail, ground detail
    const Float3 sand{0.66f, 0.58f, 0.40f};
    const Float3 asphaltDark{0.18f, 0.18f, 0.19f};
    const Float3 oil{0.14f, 0.12f, 0.10f};
    const Float3 safety{0.92f, 0.62f, 0.10f};
    const Float3 white{0.82f, 0.83f, 0.82f};

    auto sandbags = [&](float x0, float z0, float x1, float z1, float h) {
        box(x0, z0, x1, z1, h, sand);
        const bool alongX = (x1 - x0) >= (z1 - z0);
        for (float y = 0.25f; y < h; y += 0.25f) {
            if (alongX) {
                deco(x0 - 0.04f, y - 0.03f, z0 - 0.05f, x1 + 0.04f, y + 0.03f, z1 + 0.05f, Mul(sand, 0.72f));
            } else {
                deco(x0 - 0.05f, y - 0.03f, z0 - 0.04f, x1 + 0.05f, y + 0.03f, z1 + 0.04f, Mul(sand, 0.72f));
            }
        }
    };
    auto car = [&](float cx, float cz, bool alongX, Float3 c) {
        const float l = 2.15f, w = 0.95f;
        const float ex = alongX ? l : w, ez = alongX ? w : l;
        box(cx - ex, cz - ez, cx + ex, cz + ez, 0.95f, c, 0.28f);                        // body
        const float cxs = alongX ? 1.1f : w - 0.1f, czs = alongX ? w - 0.1f : 1.1f;
        box(cx - cxs, cz - czs, cx + cxs, cz + czs, 1.5f, c, 0.95f);                      // cabin
        const float gx = alongX ? 1.12f : w - 0.08f, gz = alongX ? w - 0.08f : 1.12f;
        deco(cx - gx, 1.0f, cz - gz, cx + gx, 1.42f, cz + gz, {0.10f, 0.14f, 0.19f});      // glass band
        for (int i = 0; i < 4; ++i) {                                                       // wheels
            const float sxm = (i & 1) ? 1.0f : -1.0f, szm = (i & 2) ? 1.0f : -1.0f;
            const float wx = alongX ? sxm * 1.35f : szm * (w + 0.0f), wz = alongX ? szm * (w + 0.0f) : sxm * 1.35f;
            deco(cx + wx - 0.34f, 0.0f, cz + wz - 0.34f, cx + wx + 0.34f, 0.62f, cz + wz + 0.34f, black);
        }
    };
    auto tires = [&](float cx, float cz, int n) {
        for (int i = 0; i < n; ++i)
            box(cx - 0.42f, cz - 0.42f, cx + 0.42f, cz + 0.42f, 0.28f * static_cast<float>(i + 1), {0.08f, 0.08f, 0.09f}, 0.28f * static_cast<float>(i));
    };
    auto letter = [&](char ch, float x, float zc, float dir) {  // block letter on a side wall; dir = +1 inwards from the west wall
        const float t = 0.10f;
        auto bar = [&](float z0, float z1, float y0, float y1) { deco(x, y0, zc + z0, x + dir * t, y1, zc + z1, safety); };
        if (ch == 'A') {
            bar(-1.2f, -0.7f, 2.0f, 5.0f);
            bar(0.7f, 1.2f, 2.0f, 5.0f);
            bar(-1.2f, 1.2f, 4.5f, 5.0f);
            bar(-1.2f, 1.2f, 3.2f, 3.7f);
        } else {
            bar(-1.2f, -0.7f, 2.0f, 5.0f);
            bar(-1.2f, 1.0f, 4.5f, 5.0f);
            bar(-1.2f, 1.0f, 3.2f, 3.8f);
            bar(-1.2f, 1.0f, 2.0f, 2.5f);
            bar(0.7f, 1.2f, 3.8f, 4.5f);
            bar(0.7f, 1.2f, 2.5f, 3.2f);
        }
    };

    // west walkway, mirror of the east platform
    box(-38, -8, -30, 0, 1.4f, dark, 0.0f, true);
    deco(-38.1f, 1.4f, -8.1f, -29.9f, 1.5f, 0.1f, Mul(dark, 1.3f));
    box(-28, -6, -27, -2, 0.35f, concrete);
    box(-29, -6, -28, -2, 0.70f, concrete);
    box(-30, -6, -29, -2, 1.05f, concrete);
    box(-38, -8, -30, -7.8f, 2.2f, steel, 1.4f);
    deco(-38, 2.2f, -8.05f, -30, 2.3f, -7.75f, black);

    // guard booths (solid, with windows and a door on the face towards the middle)
    auto booth = [&](float x0, float z0, float x1, float z1, Float3 c) {
        box(x0, z0, x1, z1, 2.7f, c, 0.0f, true);
        m.boxes.back().surface = render::kSurfRibbed;  // a site cabin
        deco(x0 - 0.15f, 2.7f, z0 - 0.15f, x1 + 0.15f, 2.9f, z1 + 0.15f, Mul(c, 0.55f));       // roof slab
        deco(x0 + 0.5f, 1.2f, z0 - 0.04f, x1 - 1.6f, 2.2f, z0, {0.12f, 0.17f, 0.24f});          // window
        deco(x1 - 1.3f, 0.0f, z0 - 0.04f, x1 - 0.4f, 2.1f, z0, {0.28f, 0.20f, 0.12f});          // door
        deco(x0 + 0.45f, 1.15f, z0 - 0.07f, x1 - 1.55f, 1.2f, z0 - 0.02f, black);               // sill
        deco(x0 + 0.5f, 2.25f, z0 - 0.5f, x0 + 1.6f, 2.32f, z0, safety);                        // awning
    };
    booth(33, 3, 37.5f, 6.5f, {0.70f, 0.70f, 0.66f});
    booth(-37.5f, 3, -33, 6.5f, {0.62f, 0.66f, 0.70f});

    // vehicles and heavy props
    car(-7.4f, 12.6f, true, {0.30f, 0.34f, 0.42f});
    car(10.0f, 12.6f, true, {0.62f, 0.60f, 0.55f});
    box(-17.6f, 11.4f, -15.0f, 13.0f, 1.0f, {0.18f, 0.40f, 0.26f});                               // dumpster
    deco(-17.7f, 1.0f, 11.3f, -14.9f, 1.12f, 13.1f, {0.12f, 0.28f, 0.18f});
    tires(-19.5f, 12.4f, 3);
    tires(-19.3f, 13.4f, 2);
    box(36.0f, -13.2f, 38.6f, -11.6f, 1.7f, {0.50f, 0.52f, 0.47f});                              // generator
    deco(36.1f, 1.7f, -13.1f, 38.5f, 1.78f, -11.7f, safety);
    for (int i = 0; i < 4; ++i) deco(35.96f, 0.5f, -13.0f + 0.38f * static_cast<float>(i), 36.0f, 1.4f, -12.8f + 0.38f * static_cast<float>(i), black);
    box(-38.4f, -13.2f, -36.0f, -11.6f, 1.4f, {0.22f, 0.30f, 0.46f});                            // utility cabinet
    deco(-38.3f, 1.4f, -13.1f, -36.1f, 1.46f, -11.7f, black);
    // concrete pipes
    box(16, 13.2f, 19.2f, 14.4f, 1.2f, concrete, 0.0f, true);
    box(16.4f, 14.4f, 18.8f, 15.4f, 1.0f, concrete, 0.0f, true);
    // sandbag lines and barrels
    sandbags(-34, -13.2f, -30, -12.6f, 1.0f);
    sandbags(34, -12.6f, 36, -12.0f, 0.75f);
    sandbags(-16.4f, -2.4f, -13.6f, -1.8f, 1.0f);
    sandbags(13.6f, -13.4f, 16.4f, -12.8f, 1.0f);
    sandbags(-15, 20.5f, -14.4f, 22.5f, 1.0f);
    sandbags(14.4f, 20.5f, 15, 22.5f, 1.0f);
    barrel(-14.0f, -13.0f, red);
    barrel(-14.8f, -12.4f, yellow);
    barrel(14.0f, -2.0f, blue);
    barrel(14.9f, -2.6f, green);

    // wall detail: buttresses, high windows, site letters
    for (int i = 0; i < 10; ++i) {
        const float x = -36.0f + 8.0f * static_cast<float>(i);
        if (x > 36.5f) break;
        deco(x - 0.4f, 0.0f, 29.62f, x + 0.4f, 6.0f, 30.0f, Mul(wall, 0.86f));
        deco(x - 0.4f, 0.0f, -30.0f, x + 0.4f, 6.0f, -29.62f, Mul(wall, 0.86f));
        if (i < 9) {
            deco(x + 1.2f, 3.9f, 29.94f, x + 6.8f, 5.3f, 30.0f, {0.10f, 0.15f, 0.22f});
            deco(x + 1.2f, 3.9f, -30.0f, x + 6.8f, 5.3f, -29.94f, {0.10f, 0.15f, 0.22f});
        }
    }
    for (int i = 0; i < 7; ++i) {
        const float z = -24.0f + 8.0f * static_cast<float>(i);
        deco(-40.0f, 0.0f, z - 0.4f, -39.62f, 6.0f, z + 0.4f, Mul(wall, 0.86f));
        deco(39.62f, 0.0f, z - 0.4f, 40.0f, 6.0f, z + 0.4f, Mul(wall, 0.86f));
        if (i < 6) {
            deco(-40.0f, 3.9f, z + 1.2f, -39.94f, 5.3f, z + 6.8f, {0.10f, 0.15f, 0.22f});
            deco(39.94f, 3.9f, z + 1.2f, 40.0f, 5.3f, z + 6.8f, {0.10f, 0.15f, 0.22f});
        }
    }
    letter('A', -40.0f, 20.0f, +1.0f);
    letter('B', 40.0f, 20.0f, -1.0f);

    // warehouse ceiling beams and lamps
    for (int i = 0; i < 6; ++i) {
        const float z = 17.0f + 2.2f * static_cast<float>(i);
        deco(-11.4f, 3.55f, z, 11.4f, 3.85f, z + 0.22f, steel);
    }
    for (int i = 0; i < 3; ++i) {
        const float z = 19.0f + 3.5f * static_cast<float>(i);
        for (float x : {-6.0f, 0.0f, 6.0f}) {
            deco(x - 0.5f, 3.35f, z, x + 0.5f, 3.5f, z + 0.3f, black);
            deco(x - 0.45f, 3.3f, z + 0.03f, x + 0.45f, 3.35f, z + 0.27f, {1.0f, 0.95f, 0.78f});
        }
    }

    // ground detail: oil stains, tyre marks, cracks, manholes, parking bays, arrows
    for (int i = 0; i < 9; ++i) {
        const float x = -34.0f + 8.5f * static_cast<float>(i), z = -9.0f + 6.0f * static_cast<float>((i * 5) % 7) - 4.0f;
        paint(x, z, x + 1.8f + 0.2f * static_cast<float>(i % 3), z + 1.3f, oil);
        paint(x + 0.4f, z + 0.3f, x + 1.3f, z + 0.9f, asphaltDark);
    }
    for (int i = 0; i < 6; ++i) {  // tyre marks
        const float x = -30.0f + 11.0f * static_cast<float>(i);
        paint(x, 7.0f + 1.5f * static_cast<float>(i % 3), x + 7.0f, 7.12f + 1.5f * static_cast<float>(i % 3), asphaltDark);
        paint(x, 7.9f + 1.5f * static_cast<float>(i % 3), x + 7.0f, 8.02f + 1.5f * static_cast<float>(i % 3), asphaltDark);
    }
    for (int i = 0; i < 12; ++i) {  // cracks
        const float x = -36.0f + 6.3f * static_cast<float>(i), z = -12.0f + 3.1f * static_cast<float>((i * 7) % 9);
        paint(x, z, x + 2.2f, z + 0.035f, black);
        paint(x + 1.5f, z, x + 1.535f, z + 1.0f, black);
    }
    const float manX[5] = {-26.0f, -8.0f, 12.0f, 28.0f, 1.0f};
    const float manZ[5] = {-4.0f, 13.0f, 2.0f, -12.0f, -20.0f};
    for (int i = 0; i < 5; ++i) {
        paint(manX[i] - 0.5f, manZ[i] - 0.5f, manX[i] + 0.5f, manZ[i] + 0.5f, {0.16f, 0.16f, 0.17f});
        paint(manX[i] - 0.38f, manZ[i] - 0.38f, manX[i] + 0.38f, manZ[i] + 0.38f, {0.26f, 0.26f, 0.27f});
    }
    for (int i = 0; i < 8; ++i) {  // parking bays in the spawn yard
        const float x = -38.0f + 2.8f * static_cast<float>(i);
        paint(x, -29.5f, x + 0.12f, -27.0f, white);
    }
    for (float dx : doors) {
        paint(dx - 0.1f, -13.8f, dx + 0.1f, -12.2f, white);
        paint(dx - 0.5f, -12.4f, dx + 0.5f, -12.2f, white);
    }
    // safety lines around the warehouse
    paint(-12.0f, 15.2f, 12.0f, 15.4f, safety);
    paint(-12.2f, 15.2f, -12.0f, 21.0f, safety);
    paint(12.0f, 15.2f, 12.2f, 21.0f, safety);

    // ================= v4 additions: overhead catwalk, fuel depot, crate yard, light poles, far skyline
    m.v4Start = m.boxes.size();
    {
        // catwalk bridge over the middle lane: overhead cover, walk underneath
        box(-9.4f, 3.0f, -8.8f, 3.6f, 2.9f, steel);
        box(8.8f, 3.0f, 9.4f, 3.6f, 2.9f, steel);
        box(-9.4f, 3.0f, 9.4f, 4.4f, 2.95f, steel, 2.70f);
        deco(-9.4f, 2.95f, 3.0f, 9.4f, 3.05f, 3.06f, yellow);
        deco(-9.4f, 2.95f, 4.34f, 9.4f, 3.05f, 4.4f, yellow);
        deco(-9.4f, 3.05f, 3.0f, 9.4f, 3.12f, 3.04f, steel);
        for (int i = 0; i < 9; ++i) {
            const float x = -9.0f + 2.25f * static_cast<float>(i);
            deco(x, 2.95f, 3.0f, x + 0.05f, 3.9f, 3.05f, steel);
            deco(x, 2.95f, 4.35f, x + 0.05f, 3.9f, 4.4f, steel);
        }
        deco(-9.4f, 3.85f, 3.0f, 9.4f, 3.92f, 3.06f, steel);
        deco(-9.4f, 3.85f, 4.34f, 9.4f, 3.92f, 4.4f, steel);
        deco(-9.4f, 2.60f, 3.1f, 9.4f, 2.70f, 4.3f, Mul(steel, 0.6f));  // underside beams
    }
    {
        // fuel depot in the north-east corner: two tanks, pipe rack, pump house
        for (int k = 0; k < 2; ++k) {
            const float x0 = 26.0f + 4.2f * static_cast<float>(k);
            box(x0, 23.6f, x0 + 3.6f, 27.2f, 3.0f, k == 0 ? Float3{0.66f, 0.66f, 0.62f} : Float3{0.60f, 0.62f, 0.64f});
            deco(x0 - 0.04f, 0.0f, 23.56f, x0 + 3.64f, 0.5f, 27.24f, Mul(steel, 0.8f));
            deco(x0 - 0.04f, 1.4f, 23.56f, x0 + 3.64f, 1.55f, 27.24f, red);
            deco(x0 + 0.2f, 3.0f, 24.0f, x0 + 3.4f, 3.12f, 26.8f, Mul(steel, 0.7f));
            deco(x0 + 1.7f, 3.12f, 25.2f, x0 + 2.1f, 3.5f, 25.6f, steel);
        }
        deco(29.5f, 1.0f, 24.6f, 30.3f, 1.2f, 25.0f, steel);  // pipe between the tanks
        box(37.0f, 22.8f, 39.2f, 25.6f, 2.4f, {0.46f, 0.48f, 0.44f});  // pump house
        deco(36.9f, 2.4f, 22.7f, 39.3f, 2.55f, 25.7f, steel);
        deco(36.96f, 0.0f, 24.0f, 37.0f, 2.0f, 24.9f, black);
        box(25.5f, 28.0f, 34.0f, 28.5f, 1.0f, concrete, 0.0f, true);  // low containment wall
        deco(25.4f, 1.0f, 27.95f, 34.1f, 1.08f, 28.55f, Mul(concrete, 0.85f));
    }
    {
        // crate yard in the middle
        box(3.4f, -6.6f, 6.0f, -4.4f, 1.3f, wood, 0.0f, true);
        box(3.8f, -6.2f, 5.6f, -4.8f, 2.4f, Mul(wood, 0.9f), 1.3f, true);
        box(6.6f, -5.2f, 8.2f, -3.8f, 1.0f, wood, 0.0f, true);
        deco(3.3f, 1.3f, -6.7f, 6.1f, 1.38f, -4.3f, steel);
        box(12.0f, 5.4f, 13.6f, 7.0f, 1.0f, Mul(blue, 0.9f), 0.0f, true);
        box(14.2f, 6.0f, 15.4f, 7.2f, 1.7f, Mul(red, 0.95f), 0.0f, true);
    }
    {
        // light poles with lamp heads (the sun is the only real light, these are decoration with collision)
        const float poles[6][2] = {{-9.5f, -9.0f}, {9.5f, -9.0f}, {-25.0f, 1.0f}, {25.0f, 1.0f}, {-9.5f, 10.0f}, {9.5f, 10.0f}};
        const Float3 zinc{0.055f, 0.057f, 0.062f}, zincDark{0.035f, 0.036f, 0.040f};
        for (const auto& pl : poles) {
            const float x = pl[0], z = pl[1];
            box(x - 0.12f, z - 0.12f, x + 0.12f, z + 0.12f, 5.2f, zinc);
            deco(x - 0.18f, 0.3f, z - 0.18f, x + 0.18f, 1.2f, z + 0.18f, zincDark);
            deco(x - 0.28f, 0.0f, z - 0.28f, x + 0.28f, 0.3f, z + 0.28f, concrete);
            deco(x - 0.55f, 5.1f, z - 0.08f, x + 0.14f, 5.2f, z + 0.08f, zinc);
            deco(x - 0.65f, 4.98f, z - 0.19f, x - 0.02f, 5.10f, z + 0.19f, {0.10f, 0.105f, 0.115f});
            deco(x - 0.60f, 4.93f, z - 0.15f, x - 0.07f, 4.98f, z + 0.15f, {1.0f, 0.93f, 0.72f});
        }
    }
    {
        // far skyline behind the walls: water tower, chimney, cranes (no collision)
        const Float3 far{0.52f, 0.55f, 0.60f};
        deco(-20.0f, 0.0f, 44.0f, -19.0f, 14.0f, 45.0f, far);
        deco(-21.0f, 12.0f, 43.0f, -18.0f, 15.0f, 46.0f, Mul(far, 0.9f));
        deco(-18.8f, 0.0f, 44.0f, -18.4f, 12.0f, 44.4f, far);
        deco(8.0f, 0.0f, 48.0f, 10.0f, 22.0f, 50.0f, Mul(far, 0.95f));
        deco(7.8f, 22.0f, 47.8f, 10.2f, 22.6f, 50.2f, red);
        deco(30.0f, 0.0f, 46.0f, 31.0f, 17.0f, 47.0f, far);
        deco(20.0f, 17.0f, 46.0f, 40.0f, 17.8f, 47.0f, far);
        deco(-42.0f, 0.0f, 10.0f, -41.4f, 16.0f, 11.0f, far);
        deco(-60.0f, 0.0f, 20.0f, -58.0f, 9.0f, 30.0f, Mul(far, 1.05f));
    }

    // ---------------- patrol routes
    DressYard(m);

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
