// The decoration pass over the yard: wall fittings, barbed wire, warehouse shelving, the sheds over
// the armory, litter and weeds, and the town behind the walls. It also gives every box its surface material.
// The play space only changes by a few invisible collision blocks under the new furniture.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "game/Map.h"
#include "render/IRenderer.h"

namespace game {

namespace {

// deterministic scatter: the yard looks the same every launch
struct Rng {
    uint32_t s = 0x2545F491u;
    float Next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<float>(s & 0xFFFFFFu) / 16777216.0f;
    }
    float Range(float a, float b) { return a + (b - a) * Next(); }
    int Int(int n) { return std::min(n - 1, static_cast<int>(Next() * static_cast<float>(n))); }
};

const Float3 kWallTone{0.62f, 0.60f, 0.56f};
const Float3 kDarkTone{0.40f, 0.42f, 0.46f};
const Float3 kConcrete{0.54f, 0.54f, 0.56f};
const Float3 kSill{0.64f, 0.63f, 0.60f};
const Float3 kSteel{0.30f, 0.32f, 0.35f};
const Float3 kZinc{0.42f, 0.44f, 0.46f};
const Float3 kBlack{0.07f, 0.07f, 0.08f};
const Float3 kWood{0.55f, 0.42f, 0.26f};
const Float3 kYellow{0.92f, 0.70f, 0.08f};
const Float3 kOrange{0.90f, 0.36f, 0.06f};
const Float3 kWhite{0.82f, 0.83f, 0.82f};
const Float3 kRed{0.62f, 0.10f, 0.08f};
const Float3 kLamp{1.0f, 0.93f, 0.72f};

// A wall face seen from inside the yard: `u` runs along it, `d` sticks out of it.
struct Side {
    bool alongX;
    float face;
    float in;
};

struct Builder {
    Map& m;

    void Deco(float x0, float y0, float z0, float x1, float y1, float z1, Float3 c, int surface = 0) {
        MapBox b{{x0, y0, z0, x1, y1, z1}, c, false, false, true};
        b.surface = surface;
        m.boxes.push_back(b);
    }
    // a drum, pipe or disc filling the box, turned about `axis`
    void Cyl(int axis, float x0, float y0, float z0, float x1, float y1, float z1, Float3 c, float bevel = 0.0f, float hole = 0.0f,
             float taper = 1.0f, int surface = 0) {
        Deco(x0, y0, z0, x1, y1, z1, c, surface);
        MakeRound(m.boxes.back(), axis, bevel, hole, taper);
    }
    // the same for an upright one, by its middle
    void Post(float x, float z, float r, float y0, float y1, Float3 c, float bevel = 0.0f, float taper = 1.0f, int surface = 0) {
        Cyl(1, x - r, y0, z - r, x + r, y1, z + r, c, bevel, 0.0f, taper, surface);
    }
    // collision that is never drawn (the drawing is made of the pieces inside it)
    void Block(float x0, float y0, float z0, float x1, float y1, float z1) {
        MapBox b{{x0, y0, z0, x1, y1, z1}, kSteel, true, false, false};
        b.invisible = true;
        m.boxes.push_back(b);
    }
    void On(const Side& w, float u0, float u1, float y0, float y1, float d0, float d1, Float3 c, int surface = 0) {
        const float a = w.face + w.in * d0, b = w.face + w.in * d1;
        if (w.alongX)
            Deco(u0, y0, std::min(a, b), u1, y1, std::max(a, b), c, surface);
        else
            Deco(std::min(a, b), y0, u0, std::max(a, b), y1, u1, c, surface);
    }
    // a point `d` metres in front of the wall
    Float3 At(const Side& w, float u, float y, float d) {
        const float f = w.face + w.in * d;
        return w.alongX ? Float3{u, y, f} : Float3{f, y, u};
    }

    void WallLamp(const Side& w, float u, float d, float radius, float power) {
        On(w, u - 0.07f, u + 0.07f, 3.40f, 3.72f, d, d + 0.04f, kSteel);
        On(w, u - 0.18f, u + 0.18f, 3.36f, 3.48f, d, d + 0.26f, kBlack);
        On(w, u - 0.14f, u + 0.14f, 3.28f, 3.36f, d + 0.05f, d + 0.22f, kLamp);
        m.lamps.push_back({At(w, u, 3.18f, d + 0.36f), radius, power});
    }
};

bool Near(const Float3& a, const Float3& b);

void Windows(Builder& b, const Side& w, float first, int count) {
    const Float3 frame{0.13f, 0.14f, 0.15f};
    for (int i = 0; i < count; ++i) {
        const float a = first + 8.0f * static_cast<float>(i) + 1.2f, e = a + 5.6f;
        b.On(w, a - 0.15f, e + 0.15f, 3.76f, 3.90f, 0.0f, 0.17f, kSill);
        b.On(w, a - 0.15f, e + 0.15f, 5.30f, 5.46f, 0.0f, 0.13f, kSill);
        b.On(w, a - 0.10f, a, 3.90f, 5.30f, 0.0f, 0.10f, kSill);
        b.On(w, e, e + 0.10f, 3.90f, 5.30f, 0.0f, 0.10f, kSill);
        for (int k = 1; k <= 4; ++k) {
            const float u = a + 1.12f * static_cast<float>(k);
            b.On(w, u - 0.03f, u + 0.03f, 3.90f, 5.30f, 0.06f, 0.09f, frame);
        }
        b.On(w, a, e, 4.58f, 4.64f, 0.06f, 0.095f, frame);
    }
}

void DrainPipe(Builder& b, const Side& w, float u) {
    b.On(w, u - 0.07f, u + 0.07f, 0.32f, 5.92f, 0.04f, 0.18f, kZinc);
    MakeRound(b.m.boxes.back(), 1, 0.0f);
    for (float y : {1.0f, 2.6f, 4.2f, 5.5f}) b.On(w, u - 0.10f, u + 0.10f, y, y + 0.06f, 0.0f, 0.20f, kSteel);
    b.On(w, u - 0.07f, u + 0.07f, 0.18f, 0.32f, 0.04f, 0.34f, kZinc);
    b.On(w, u - 0.15f, u + 0.15f, 5.92f, 6.02f, 0.0f, 0.26f, kZinc);
}

void AirConditioner(Builder& b, const Side& w, float u, float y) {
    const Float3 body{0.74f, 0.75f, 0.73f}, grille{0.15f, 0.16f, 0.17f};
    b.On(w, u - 0.35f, u - 0.30f, y - 0.05f, y, 0.0f, 0.30f, kSteel);
    b.On(w, u + 0.30f, u + 0.35f, y - 0.05f, y, 0.0f, 0.30f, kSteel);
    b.On(w, u - 0.46f, u + 0.46f, y, y + 0.62f, 0.02f, 0.34f, body);
    b.On(w, u - 0.38f, u + 0.14f, y + 0.07f, y + 0.55f, 0.34f, 0.355f, grille);
    for (int k = 0; k < 4; ++k) {
        const float h = y + 0.13f + 0.11f * static_cast<float>(k);
        b.On(w, u - 0.38f, u + 0.14f, h, h + 0.02f, 0.355f, 0.37f, body);
    }
    b.On(w, u + 0.22f, u + 0.40f, y + 0.10f, y + 0.50f, 0.34f, 0.35f, kZinc);
    b.On(w, u + 0.38f, u + 0.42f, y - 1.1f, y, 0.02f, 0.06f, kBlack);  // drain hose
}

void Cabinet(Builder& b, const Side& w, float u) {
    const Float3 body{0.50f, 0.52f, 0.50f};
    b.On(w, u - 0.34f, u + 0.34f, 0.75f, 1.85f, 0.0f, 0.22f, body);
    b.On(w, u - 0.008f, u + 0.008f, 0.80f, 1.80f, 0.22f, 0.226f, kBlack);
    b.On(w, u + 0.06f, u + 0.09f, 1.22f, 1.38f, 0.22f, 0.25f, kBlack);
    b.On(w, u - 0.24f, u - 0.08f, 1.45f, 1.61f, 0.22f, 0.228f, kYellow);
    b.On(w, u - 0.17f, u - 0.15f, 1.48f, 1.58f, 0.228f, 0.232f, kBlack);
    b.On(w, u - 0.20f, u - 0.17f, 1.85f, 3.9f, 0.02f, 0.07f, kBlack);
    b.On(w, u + 0.14f, u + 0.17f, 1.85f, 3.0f, 0.02f, 0.07f, kBlack);
}

// which way a sheet on this wall faces
float Facing(const Side& w) {
    if (w.alongX) return w.in > 0 ? 0.0f : 3.14159265f;
    return w.in > 0 ? 1.57079633f : -1.57079633f;
}

void Sign(Builder& b, const Side& w, float u, const char* text, float top = 2.55f) {
    b.On(w, u - 0.55f, u + 0.55f, top - 0.71f, top + 0.03f, 0.0f, 0.004f, kBlack);
    b.m.posters.push_back({b.At(w, u, top, 0.004f), Facing(w), 1.04f, 0.68f, kYellow, kBlack, kBlack, text, false});
}

// a paper notice stuck to the wall, `top` metres above the ground
void Notice(Builder& b, const Side& w, float u, float top, int kind) {
    struct Sheet {
        const char* text;
        Float3 paper, accent;
    };
    static const Sheet sheets[] = {
        {"РОЗЫСК\nОСОБО ОПАСНЫЙ БОТ\nПО КЛИЧКЕ МОЛЧУН\nНЕ ПОДХОДИТЬ\nБЕЗ ОРУЖИЯ\nНАГРАДА $800", {0.86f, 0.77f, 0.56f}, {0.62f, 0.10f, 0.08f}},
        {"ПРАВИЛА БАЗЫ\n1. ПРОВЕРЬ МАГАЗИН\n2. НЕ СТОЙ НА МЕСТЕ\n3. ДЕРЖИ ПРИЦЕЛ\n4. НЕ БЕГАЙ ОДИН\n5. БЕРЕГИ АПТЕЧКУ", {0.90f, 0.89f, 0.84f}, {0.16f, 0.30f, 0.50f}},
        {"ПРОПАЛ КОТ\nРЫЖИЙ И ТОЛСТЫЙ\nОТЗЫВАЕТСЯ НА\nКЛИЧКУ ПАТРОН\nВИДЕЛИ У СКЛАДА\nВЕРНИТЕ ЗА ТУШЁНКУ", {0.92f, 0.91f, 0.86f}, {0.85f, 0.45f, 0.10f}},
        {"ВНИМАНИЕ!\nСТРЕЛЬБЫ С 9 ДО 18\nБЕЗ КАСКИ НЕ ВХОДИТЬ\nГРАНАТЫ РУКАМИ\nНЕ ТРОГАТЬ\nКОМАНДИР БАЗЫ", {0.90f, 0.86f, 0.72f}, {0.62f, 0.10f, 0.08f}},
        {"НАБОР В ОТРЯД\nНУЖНЫ МЕТКИЕ\nИ СПОКОЙНЫЕ\nОПЫТ НЕ ВАЖЕН\nСПРОСИТЬ У ВОРОТ\nСКЛАД №3", {0.74f, 0.80f, 0.66f}, {0.20f, 0.34f, 0.18f}},
        {"СТОЛОВАЯ\nОБЕД В 13:00\nСЕГОДНЯ В МЕНЮ\nГРЕЧКА И ЧАЙ\nДОБАВКИ НЕТ\nНЕ СПРАШИВАТЬ", {0.91f, 0.90f, 0.87f}, {0.20f, 0.36f, 0.48f}},
        {"ОСТОРОЖНО\nЗА ЭТОЙ СТЕНОЙ\nЧАСТО СТРЕЛЯЮТ\nПРИГНИСЬ\nИ НЕ ВЫСОВЫВАЙСЯ", {0.93f, 0.74f, 0.20f}, {0.08f, 0.08f, 0.09f}},
    };
    const Sheet& s = sheets[kind % 7];
    b.m.posters.push_back({b.At(w, u, top, 0.0f), Facing(w), 0.70f, 0.94f, s.paper, {0.09f, 0.09f, 0.11f}, s.accent, s.text, true});
}

void OuterWalls(Builder& b) {
    const Side north{true, 30.0f, -1.0f}, south{true, -30.0f, 1.0f}, west{false, -40.0f, 1.0f}, east{false, 40.0f, -1.0f};
    Windows(b, north, -36.0f, 9);
    Windows(b, south, -36.0f, 9);
    Windows(b, west, -24.0f, 5);  // the sixth bay on each side carries the site letter
    Windows(b, east, -24.0f, 5);

    for (const Side& w : {north, south}) {
        for (float u : {-35.4f, -19.4f, -3.4f, 12.6f, 28.6f}) DrainPipe(b, w, u);
        b.On(w, -40.0f, 40.0f, 0.35f, 0.40f, 0.0f, 0.08f, kConcrete);
    }
    for (const Side& w : {west, east}) {
        for (float u : {-23.4f, -7.4f, 8.6f, 24.6f}) DrainPipe(b, w, u);
        b.On(w, -30.0f, 30.0f, 0.0f, 0.35f, 0.0f, 0.05f, kDarkTone);
        b.On(w, -30.0f, 30.0f, 0.35f, 0.40f, 0.0f, 0.08f, kConcrete);
    }

    // barbed wire along the top
    const Float3 wire{0.20f, 0.20f, 0.21f};
    for (const Side& w : {north, south, west, east}) {
        const float half = w.alongX ? 40.0f : 30.0f;
        for (float u = -half; u <= half + 0.1f; u += 4.0f) b.On(w, u - 0.03f, u + 0.03f, 6.25f, 6.92f, -0.55f, -0.49f, kSteel);
        for (int s = 0; s < 2; ++s) {
            const float y = 6.52f + 0.30f * static_cast<float>(s);
            b.On(w, -half, half, y, y + 0.016f, -0.528f, -0.512f, wire);
            for (float u = -half + 0.5f + 0.6f * static_cast<float>(s); u < half; u += 1.2f) {
                b.On(w, u, u + 0.018f, y - 0.05f, y + 0.066f, -0.529f, -0.511f, wire);
                b.On(w, u - 0.045f, u + 0.063f, y - 0.001f, y + 0.017f, -0.529f, -0.511f, wire);
            }
        }
    }

    AirConditioner(b, north, -10.5f, 2.5f);
    AirConditioner(b, north, 22.0f, 2.7f);
    AirConditioner(b, south, -30.0f, 2.6f);
    AirConditioner(b, south, 26.0f, 2.5f);
    AirConditioner(b, west, -12.0f, 2.6f);
    AirConditioner(b, east, -20.0f, 2.4f);
    AirConditioner(b, east, 12.0f, 2.7f);
    Cabinet(b, north, -33.0f);
    Cabinet(b, south, 7.0f);
    Cabinet(b, west, 13.0f);
    Cabinet(b, east, -17.0f);
    const Side booth{true, 28.0f, -1.0f};  // the long wall standing in front of the north wall
    Sign(b, booth, 0.0f, "ОПАСНО!\nВЫСОКОЕ НАПРЯЖЕНИЕ\nНЕ ВЛЕЗАЙ - УБЬЁТ", 2.12f);
    Sign(b, south, -13.3f, "СТОЙ!\nЗАПРЕТНАЯ ЗОНА\nПРОХОД ЗАКРЫТ");
    Sign(b, south, 18.0f, "НЕ КУРИТЬ!\nРЯДОМ ТОПЛИВО\nИ БОЕПРИПАСЫ");
    Sign(b, west, -4.0f, "СЕКТОР А\nОБЪЕКТ ОХРАНЯЕТСЯ\nСТРЕЛЯЮТ БЕЗ СЛОВ");
    Sign(b, east, -4.0f, "СЕКТОР Б\nОБЪЕКТ ОХРАНЯЕТСЯ\nСТРЕЛЯЮТ БЕЗ СЛОВ");
    Notice(b, south, -5.4f, 2.25f, 1);
    Notice(b, south, -2.9f, 2.15f, 2);
    Notice(b, south, 2.9f, 2.30f, 5);
    Notice(b, booth, -5.5f, 2.20f, 3);
    Notice(b, booth, 8.2f, 2.25f, 0);
    Notice(b, west, 1.0f, 2.20f, 4);
    Notice(b, east, 2.0f, 2.20f, 6);

    for (float u : {-24.0f, -8.0f, 8.0f, 24.0f}) {
        b.WallLamp(north, u, 0.0f, 4.5f, 0.6f);
        b.WallLamp(south, u, 0.0f, 4.5f, 0.6f);
        b.WallLamp(west, u, 0.38f, 4.5f, 0.6f);  // on the buttresses
        b.WallLamp(east, u, 0.38f, 4.5f, 0.6f);
    }
}

// The wall between the spawn yard and midfield.
void Divider(Builder& b) {
    const Side spawnSide{true, -16.0f, -1.0f}, midSide{true, -15.0f, 1.0f};
    const float seg[4][2] = {{-40.0f, -24.0f}, {-19.0f, -3.0f}, {3.0f, 19.0f}, {24.0f, 40.0f}};
    for (const Side& w : {spawnSide, midSide}) {
        for (float x : {-34.0f, -28.0f, -13.0f, -8.0f, 8.0f, 13.0f, 28.0f, 34.0f}) {
            b.On(w, x - 0.26f, x + 0.26f, 0.0f, 4.0f, 0.0f, 0.15f, kConcrete);
            b.On(w, x - 0.32f, x + 0.32f, 0.0f, 0.34f, 0.0f, 0.21f, kDarkTone);
        }
        for (const auto& s : seg) b.On(w, s[0], s[1], 0.0f, 0.28f, 0.0f, 0.06f, kDarkTone);
        for (float cx : {-21.5f, 0.0f, 21.5f}) {
            b.On(w, cx - 0.2f, cx + 0.2f, 3.52f, 3.66f, 0.0f, 0.26f, kBlack);
            b.On(w, cx - 0.16f, cx + 0.16f, 3.44f, 3.52f, 0.04f, 0.22f, kLamp);
            b.m.lamps.push_back({b.At(w, cx, 3.3f, 0.42f), 4.0f, 0.55f});
        }
    }
    for (float cx : {-21.5f, 0.0f, 21.5f}) b.Deco(cx - 2.35f, 3.62f, -16.0f, cx + 2.35f, 4.0f, -15.0f, kConcrete);

    Notice(b, spawnSide, -31.0f, 2.30f, 0);
    Notice(b, spawnSide, -16.4f, 2.20f, 1);
    Notice(b, spawnSide, -5.5f, 2.32f, 3);
    Notice(b, spawnSide, -4.6f, 2.18f, 2);
    Notice(b, spawnSide, 5.4f, 2.28f, 4);
    Notice(b, spawnSide, 15.8f, 2.22f, 5);
    Notice(b, spawnSide, 31.3f, 2.25f, 6);
    Notice(b, midSide, -30.5f, 2.25f, 6);
    Notice(b, midSide, -5.8f, 2.25f, 0);
    Notice(b, midSide, 6.0f, 2.20f, 3);
    Notice(b, midSide, 26.7f, 2.28f, 2);

    // painted directions on the spawn side
    auto bar = [&](float u0, float u1, float y0, float y1) { b.On(spawnSide, u0, u1, y0, y1, 0.0f, 0.012f, kWhite); };
    const float a = -10.4f;  // "A"
    bar(a, a + 0.28f, 1.8f, 3.0f);
    bar(a + 1.12f, a + 1.4f, 1.8f, 3.0f);
    bar(a + 0.28f, a + 1.12f, 2.72f, 3.0f);
    bar(a + 0.28f, a + 1.12f, 2.20f, 2.45f);
    const float c = 9.0f;  // "B"
    bar(c, c + 0.28f, 1.8f, 3.0f);
    bar(c + 0.28f, c + 1.2f, 2.74f, 3.0f);
    bar(c + 0.28f, c + 1.2f, 2.28f, 2.52f);
    bar(c + 0.28f, c + 1.2f, 1.80f, 2.06f);
    bar(c + 1.12f, c + 1.4f, 2.52f, 2.74f);
    bar(c + 1.12f, c + 1.4f, 2.06f, 2.28f);
    bar(-12.0f, -11.0f, 2.30f, 2.50f);  // arrows
    bar(11.0f, 12.0f, 2.30f, 2.50f);
    for (int k = 0; k < 4; ++k) {
        const float o = 0.11f * static_cast<float>(k), h = 0.09f * static_cast<float>(k + 1);
        bar(-12.44f + o, -12.33f + o, 2.4f - h, 2.4f + h);
        bar(12.33f - o, 12.44f - o, 2.4f - h, 2.4f + h);
    }
}

void Warehouse(Builder& b, Rng& rng) {
    const Float3 upright{0.18f, 0.26f, 0.44f}, shelf{0.42f, 0.44f, 0.46f}, tape{0.34f, 0.26f, 0.14f};
    const Float3 card[3] = {{0.56f, 0.42f, 0.25f}, {0.48f, 0.36f, 0.22f}, {0.62f, 0.50f, 0.32f}};

    // racks with cardboard along both side walls
    for (int side = 0; side < 2; ++side) {
        const float x0 = side == 0 ? -11.4f : 10.7f, x1 = x0 + 0.7f;
        for (float z : {16.8f, 18.68f, 20.56f})
            for (float x : {x0, x1 - 0.05f}) b.Deco(x, 0.0f, z, x + 0.05f, 2.2f, z + 0.05f, upright);
        const float level[4] = {0.0f, 0.62f, 1.36f, 2.08f};
        for (int l = 1; l < 4; ++l) b.Deco(x0, level[l] - 0.04f, 16.8f, x1, level[l], 20.61f, shelf);
        for (int l = 0; l < 3; ++l) {
            float z = 16.9f;
            while (z < 20.1f) {
                const float len = rng.Range(0.34f, 0.62f), h = rng.Range(0.24f, 0.54f), in = rng.Range(0.02f, 0.12f);
                const float ze = std::min(z + len, 20.54f);
                const Float3 c = card[rng.Int(3)];
                if (rng.Next() > 0.14f) {
                    b.Deco(x0 + in, level[l], z, x1 - in, level[l] + h, ze, c, render::kSurfCloth);
                    const float mid = 0.5f * (z + ze);
                    b.Deco(x0 + in - 0.006f, level[l] + h - 0.14f, mid - 0.04f, x1 - in + 0.006f, level[l] + h + 0.006f, mid + 0.04f, tape);
                }
                z = ze + rng.Range(0.03f, 0.16f);
            }
        }
        b.Block(x0, 0.0f, 16.8f, x1, 2.1f, 20.6f);
    }

    // workbench with a tool board
    b.Deco(4.0f, 0.84f, 16.62f, 6.6f, 0.92f, 17.35f, kWood);
    for (float x : {4.05f, 6.47f})
        for (float z : {16.66f, 17.23f}) b.Deco(x, 0.0f, z, x + 0.08f, 0.84f, z + 0.08f, kSteel);
    b.Deco(5.6f, 0.45f, 16.66f, 6.45f, 0.84f, 17.28f, {0.24f, 0.30f, 0.40f});
    b.Deco(5.7f, 0.68f, 17.28f, 6.35f, 0.71f, 17.31f, kZinc);
    b.Deco(4.15f, 0.92f, 16.75f, 4.75f, 1.14f, 17.05f, kRed);
    b.Deco(4.3f, 1.14f, 16.88f, 4.6f, 1.19f, 16.92f, kBlack);
    b.Deco(5.0f, 0.92f, 16.9f, 5.5f, 0.95f, 16.97f, kZinc);
    b.Deco(5.9f, 0.92f, 16.8f, 6.1f, 1.08f, 17.0f, kZinc);
    b.Deco(4.2f, 1.35f, 16.60f, 6.4f, 2.25f, 16.63f, {0.30f, 0.22f, 0.14f}, render::kSurfWood);
    for (int i = 0; i < 9; ++i) {
        const float x = 4.34f + 0.23f * static_cast<float>(i), len = 0.28f + 0.09f * static_cast<float>((i * 3) % 4);
        b.Deco(x, 2.06f - len, 16.63f, x + 0.05f, 2.06f, 16.66f, kZinc);
        b.Deco(x - 0.025f, 2.02f, 16.63f, x + 0.075f, 2.10f, 16.665f, kBlack);
    }
    b.Block(4.0f, 0.0f, 16.62f, 6.6f, 0.92f, 17.35f);

    // cable trays, the ventilation duct, extinguishers
    b.Deco(-11.4f, 3.05f, 27.74f, 11.4f, 3.11f, 28.0f, kSteel);
    b.Deco(11.14f, 3.05f, 16.6f, 11.4f, 3.11f, 27.74f, kSteel);
    b.Deco(-11.4f, 3.11f, 27.80f, 11.4f, 3.16f, 27.86f, kBlack);
    b.Deco(11.22f, 3.11f, 16.6f, 11.28f, 3.16f, 27.74f, kBlack);
    b.Deco(-9.5f, 3.02f, 16.6f, -8.9f, 3.46f, 24.8f, {0.55f, 0.57f, 0.58f});
    for (float z = 17.6f; z < 24.6f; z += 1.4f) {
        b.Deco(-9.54f, 2.98f, z, -8.86f, 3.50f, z + 0.07f, kZinc);
        b.Deco(-9.22f, 3.46f, z + 0.01f, -9.18f, 4.0f, z + 0.05f, kBlack);
    }
    for (const Float3& p : {Float3{-11.4f, 0.0f, 20.72f}, Float3{11.24f, 0.0f, 25.2f}}) {
        b.Cyl(1, p.x, 0.85f, p.z, p.x + 0.16f, 1.40f, p.z + 0.16f, kRed, 0.045f);
        b.Deco(p.x + 0.05f, 1.38f, p.z + 0.05f, p.x + 0.11f, 1.47f, p.z + 0.11f, kBlack);
        b.Deco(p.x + 0.02f, 1.47f, p.z + 0.03f, p.x + 0.14f, 1.50f, p.z + 0.07f, kBlack);
    }

    // the baked light of the ceiling lamps, plus one more under the mezzanine
    for (int i = 0; i < 3; ++i) {
        const float z = 19.0f + 3.5f * static_cast<float>(i) + 0.15f;
        for (float x : {-6.0f, 0.0f, 6.0f}) b.m.lamps.push_back({{x, 3.18f, z}, 6.0f, 0.5f});
    }
    b.Deco(-0.5f, 2.18f, 26.28f, 0.5f, 2.25f, 26.52f, kBlack);
    b.Deco(-0.45f, 2.14f, 26.31f, 0.45f, 2.18f, 26.49f, kLamp);
    b.m.lamps.push_back({{0.0f, 2.0f, 26.4f}, 5.0f, 0.5f});

    // outside of the front wall: roller shutter box, door frame, hall number
    const Side front{true, 16.0f, -1.0f};
    b.On(front, -2.3f, 2.3f, 3.30f, 3.78f, 0.0f, 0.30f, kZinc, render::kSurfRibbed);
    b.On(front, -2.18f, -2.0f, 0.0f, 3.30f, 0.0f, 0.08f, kYellow);
    b.On(front, 2.0f, 2.18f, 0.0f, 3.30f, 0.0f, 0.08f, kYellow);
    for (float u : {-11.9f, 11.6f}) b.On(front, u, u + 0.3f, 0.0f, 4.0f, 0.0f, 0.14f, kConcrete);
    auto digit = [&](float u0, float u1, float y0, float y1) { b.On(front, u0, u1, y0, y1, 0.0f, 0.012f, kWhite); };
    // "03"
    digit(-7.6f, -7.42f, 1.7f, 2.9f);
    digit(-6.98f, -6.8f, 1.7f, 2.9f);
    digit(-7.42f, -6.98f, 2.72f, 2.9f);
    digit(-7.42f, -6.98f, 1.7f, 1.88f);
    digit(-5.9f, -5.72f, 1.7f, 2.9f);
    digit(-6.55f, -5.9f, 2.72f, 2.9f);
    digit(-6.45f, -5.9f, 2.22f, 2.38f);
    digit(-6.55f, -5.9f, 1.7f, 1.88f);
    b.WallLamp(front, -3.2f, 0.0f, 3.5f, 0.45f);
    b.WallLamp(front, 3.2f, 0.0f, 3.5f, 0.45f);
}

// Corrugated range sheds over the armory tables, with lamps hanging under the roof.
void Sheds(Builder& b) {
    const Float3 sheet{0.40f, 0.45f, 0.42f}, rust{0.44f, 0.30f, 0.22f};
    for (float side : {-1.0f, 1.0f}) {
        const float x0 = side < 0 ? -11.2f : 4.8f, x1 = x0 + 6.4f;
        for (float x : {x0 + 0.15f, x1 - 0.15f})
            for (float z : {-28.7f, -23.9f, -19.1f}) {
                MapBox post{{x - 0.07f, 0.0f, z - 0.07f, x + 0.07f, 3.10f, z + 0.07f}, kSteel, true, false, false};
                MakeRound(post, 1, 0.0f);
                b.m.boxes.push_back(post);
                b.Deco(x - 0.18f, 0.0f, z - 0.18f, x + 0.18f, 0.08f, z + 0.18f, kConcrete);
            }
        for (float x : {x0 + 0.15f, x1 - 0.15f}) b.Deco(x - 0.06f, 3.10f, -28.9f, x + 0.06f, 3.22f, -18.9f, kSteel);
        for (float z = -28.7f; z < -19.0f; z += 1.6f) b.Deco(x0, 3.22f, z - 0.05f, x1, 3.30f, z + 0.05f, kSteel);
        int i = 0;
        for (float z = -29.0f; z < -18.9f; z += 1.26f, ++i) {  // roofing sheets, one patched with a rusty one
            const bool odd = (i == 3 && side < 0) || (i == 5 && side > 0);
            const float lift = (i % 2) * 0.012f;
            b.Deco(x0 - 0.25f, 3.30f + lift, z, x1 + 0.25f, 3.335f + lift, std::min(z + 1.30f, -18.7f), odd ? rust : sheet, render::kSurfRibbed);
        }
        const float cx = 0.5f * (x0 + x1);
        for (float z : {-27.0f, -21.0f}) {
            b.Deco(cx - 0.015f, 2.86f, z - 0.015f, cx + 0.015f, 3.22f, z + 0.015f, kBlack);
            b.Deco(cx - 0.45f, 2.78f, z - 0.11f, cx + 0.45f, 2.86f, z + 0.11f, kBlack);
            b.Deco(cx - 0.40f, 2.745f, z - 0.08f, cx + 0.40f, 2.78f, z + 0.08f, kLamp);
            b.m.lamps.push_back({{cx, 2.62f, z}, 4.6f, 0.55f});
        }
    }
}

void ContainerFittings(Builder& b) {
    const size_t count = b.m.boxes.size();
    const Float3 casting{0.16f, 0.17f, 0.18f}, id{0.86f, 0.86f, 0.82f};
    for (size_t n = 0; n < count; ++n) {
        const MapBox c = b.m.boxes[n];  // a copy: the list grows below
        if (!c.solid || c.surface != render::kSurfRibbed || c.b.y0 > 0.01f) continue;
        const Aabb& a = c.b;
        const bool alongX = a.x1 - a.x0 >= a.z1 - a.z0;
        const float h = a.y1;
        for (int k = 0; k < 8; ++k) {
            const float x = (k & 1) ? a.x1 - 0.13f : a.x0 - 0.05f, z = (k & 2) ? a.z1 - 0.13f : a.z0 - 0.05f;
            const float y = (k & 4) ? h - 0.16f : 0.0f;
            b.Deco(x, y, z, x + 0.18f, y + 0.18f, z + 0.18f, casting);
        }
        const float len = alongX ? a.x1 - a.x0 : a.z1 - a.z0;
        const float start = alongX ? a.x0 : a.z0;
        for (int s = 0; s < 2; ++s) {
            const Side w{alongX, s == 0 ? (alongX ? a.z0 : a.x0) : (alongX ? a.z1 : a.x1), s == 0 ? -1.0f : 1.0f};
            b.On(w, start + 0.13f, start + len - 0.13f, 0.0f, 0.13f, 0.0f, 0.03f, casting);
            for (float f : {0.28f, 0.72f}) b.On(w, start + len * f - 0.24f, start + len * f + 0.24f, 0.02f, 0.11f, 0.03f, 0.036f, kBlack);
            for (int row = 0; row < 2; ++row) {  // owner code and size code
                float u = start + (s == 0 ? 0.35f : len - 1.45f);
                for (int ch = 0; ch < (row == 0 ? 8 : 5); ++ch) {
                    const float y = h - 0.46f - 0.22f * static_cast<float>(row);
                    b.On(w, u, u + 0.085f, y, y + 0.035f, 0.0f, 0.008f, id);
                    b.On(w, u, u + 0.085f, y + 0.11f, y + 0.145f, 0.0f, 0.008f, id);
                    b.On(w, u + ((ch + row) % 2 ? 0.0f : 0.055f), u + ((ch + row) % 2 ? 0.03f : 0.085f), y, y + 0.145f, 0.0f, 0.008f, id);
                    u += 0.12f + (ch == 3 ? 0.08f : 0.0f);
                }
            }
        }
        if (a.x0 == -3.0f && a.z0 == -3.0f) {  // a ladder up the middle container
            const Side w{false, -3.0f, -1.0f};
            for (float z : {-0.34f, 0.30f}) b.On(w, z, z + 0.05f, 0.15f, h + 0.45f, 0.07f, 0.12f, kZinc);
            for (float y = 0.35f; y < h; y += 0.3f) b.On(w, -0.29f, 0.30f, y, y + 0.035f, 0.075f, 0.11f, kZinc);
        }
    }
}

void Weed(Builder& b, Rng& rng, float x, float z) {
    const Float3 tone = rng.Next() < 0.6f ? Float3{0.22f, 0.32f, 0.12f} : Float3{0.44f, 0.40f, 0.18f};
    const int blades = 5 + rng.Int(5);
    for (int i = 0; i < blades; ++i) {
        const float bx = x + rng.Range(-0.09f, 0.09f), bz = z + rng.Range(-0.09f, 0.09f);
        const float h = rng.Range(0.09f, 0.27f);
        b.Deco(bx, 0.0f, bz, bx + 0.011f, h, bz + 0.011f, tone, render::kSurfCloth);
    }
}

// One bit of rubbish near a wall.
void Litter(Builder& b, Rng& rng, float x, float z) {
    switch (rng.Int(7)) {
        case 0:
        case 1: {  // rubble
            const int n = 2 + rng.Int(4);
            for (int i = 0; i < n; ++i) {
                const float px = x + rng.Range(-0.18f, 0.18f), pz = z + rng.Range(-0.18f, 0.18f), s = rng.Range(0.025f, 0.10f);
                const float g = 0.33f + 0.09f * static_cast<float>(rng.Int(3));  // few shades: few draw calls
                b.Deco(px, 0.0f, pz, px + s, s * rng.Range(0.4f, 0.9f), pz + s * rng.Range(0.6f, 1.4f), {g, g, g * 0.97f}, render::kSurfConcrete);
            }
            break;
        }
        case 2:
        case 3: Weed(b, rng, x, z); break;
        case 4: {  // paper and card, flat on the ground
            const float w = rng.Range(0.09f, 0.24f);
            const Float3 c = rng.Next() < 0.5f ? Float3{0.70f, 0.69f, 0.64f} : Float3{0.44f, 0.34f, 0.20f};
            const float y = 0.013f + rng.Range(0.0f, 0.004f);
            b.Deco(x, 0.0f, z, x + w, y, z + w * rng.Range(0.5f, 0.9f), c, render::kSurfCloth);
            break;
        }
        case 5: {  // a broken brick or two
            const Float3 c{0.52f, 0.24f, 0.16f};
            b.Deco(x, 0.0f, z, x + 0.22f, 0.065f, z + 0.10f, c, render::kSurfConcrete);
            if (rng.Next() < 0.5f) b.Deco(x + 0.04f, 0.065f, z + 0.01f, x + 0.15f, 0.125f, z + 0.11f, c, render::kSurfConcrete);
            break;
        }
        default: {  // tin can
            b.Cyl(1, x, 0.0f, z, x + 0.07f, 0.11f, z + 0.07f, rng.Next() < 0.5f ? kRed : kZinc, 0.006f);
            break;
        }
    }
}

void Scatter(Builder& b, Rng& rng) {
    // along the foot of the outer walls and the divider
    for (float x = -39.3f; x < 39.0f; x += 1.15f) {
        if (rng.Next() < 0.75f) Litter(b, rng, x + rng.Range(-0.3f, 0.3f), 29.45f + rng.Range(-0.25f, 0.3f));
        if (rng.Next() < 0.75f) Litter(b, rng, x + rng.Range(-0.3f, 0.3f), -29.75f + rng.Range(0.0f, 0.4f));
        const bool door = std::fabs(x) < 3.2f || std::fabs(std::fabs(x) - 21.5f) < 3.2f;
        if (!door && rng.Next() < 0.5f) Litter(b, rng, x, -16.45f + rng.Range(-0.2f, 0.15f));
        if (!door && rng.Next() < 0.5f) Litter(b, rng, x, -14.85f + rng.Range(0.0f, 0.3f));
    }
    for (float z = -29.3f; z < 29.0f; z += 1.15f) {
        if (rng.Next() < 0.75f) Litter(b, rng, -39.6f + rng.Range(0.0f, 0.35f), z);
        if (rng.Next() < 0.75f) Litter(b, rng, 39.3f + rng.Range(0.0f, 0.3f), z);
    }
    // round the containers and along the warehouse
    const size_t count = b.m.boxes.size();
    for (size_t n = 0; n < count; ++n) {
        const MapBox c = b.m.boxes[n];
        if (!c.solid || c.surface != render::kSurfRibbed || c.b.y0 > 0.01f) continue;
        for (float x = c.b.x0; x < c.b.x1; x += 0.95f) {
            if (rng.Next() < 0.4f) Litter(b, rng, x, c.b.z0 - 0.3f);
            if (rng.Next() < 0.4f) Litter(b, rng, x, c.b.z1 + 0.18f);
        }
        for (float z = c.b.z0; z < c.b.z1; z += 0.95f) {
            if (rng.Next() < 0.4f) Litter(b, rng, c.b.x0 - 0.3f, z);
            if (rng.Next() < 0.4f) Litter(b, rng, c.b.x1 + 0.18f, z);
        }
    }
    for (float x = -11.6f; x < 11.6f; x += 1.0f) {
        if (std::fabs(x) > 2.3f && rng.Next() < 0.45f) Litter(b, rng, x, 15.65f);
        if (rng.Next() < 0.45f) Litter(b, rng, x, 28.75f);
    }
    // loose stones all over the yard
    for (int i = 0; i < 160; ++i) {
        const float x = rng.Range(-38.0f, 38.0f), z = rng.Range(-28.0f, 28.0f), s = rng.Range(0.02f, 0.06f);
        const float g = 0.33f + 0.09f * static_cast<float>(rng.Int(3));
        b.Deco(x, 0.0f, z, x + s, s * 0.6f, z + s * rng.Range(0.6f, 1.3f), {g, g, g * 0.96f}, render::kSurfConcrete);
    }
}

void Props(Builder& b) {
    auto cone = [&](float x, float z) {
        b.Deco(x - 0.21f, 0.0f, z - 0.21f, x + 0.21f, 0.045f, z + 0.21f, kBlack);
        MakeSoft(b.m.boxes.back(), 0.02f);
        b.Post(x, z, 0.140f, 0.045f, 0.22f, kOrange, 0.0f, 0.76f);  // one straight taper, in three colours
        b.Post(x, z, 0.106f, 0.22f, 0.36f, kWhite, 0.0f, 0.75f);
        b.Post(x, z, 0.080f, 0.36f, 0.64f, kOrange, 0.012f, 0.40f);
    };
    cone(-28.6f, 8.8f);
    cone(-31.2f, 8.5f);
    cone(29.3f, -11.2f);
    cone(29.3f, -9.0f);
    cone(-18.3f, 13.9f);
    cone(34.8f, -10.6f);

    auto spool = [&](float x, float z) {  // a cable drum standing on its rims
        for (float o : {-0.46f, 0.38f}) {
            b.Cyl(2, x - 0.52f, 0.0f, z + o, x + 0.52f, 1.04f, z + o + 0.08f, kWood, 0.015f);
            b.Cyl(2, x - 0.09f, 0.43f, z + o - 0.015f, x + 0.09f, 0.61f, z + o + 0.095f, kSteel, 0.01f);
        }
        b.Cyl(2, x - 0.30f, 0.22f, z - 0.38f, x + 0.30f, 0.82f, z + 0.38f, kBlack);
        b.Block(x - 0.52f, 0.0f, z - 0.46f, x + 0.52f, 1.0f, z + 0.46f);
    };
    spool(-17.0f, 28.0f);
    spool(21.0f, 29.0f);

    // tarpaulin thrown over the big crate on site A
    const Float3 tarp{0.20f, 0.32f, 0.42f};
    b.Deco(-34.12f, 1.50f, 11.88f, -31.7f, 1.56f, 15.12f, tarp, render::kSurfCloth);
    b.Deco(-34.12f, 0.75f, 11.88f, -34.04f, 1.50f, 13.5f, tarp, render::kSurfCloth);
    b.Deco(-34.12f, 1.15f, 13.5f, -34.04f, 1.50f, 15.12f, tarp, render::kSurfCloth);
    b.Deco(-34.04f, 1.05f, 11.88f, -32.6f, 1.50f, 11.96f, tarp, render::kSurfCloth);
    b.Deco(-32.6f, 1.25f, 11.88f, -31.7f, 1.50f, 11.96f, tarp, render::kSurfCloth);
}

// A rail mounted yard crane working the container row behind the east wall: two rails, wheeled bogies,
// four box legs, a pair of girders with walkways, the trolley with its cab and a container on the cables.
void GantryCrane(Builder& b) {
    const Float3 paint{0.86f, 0.52f, 0.07f}, paintDark{0.55f, 0.33f, 0.06f}, house{0.70f, 0.71f, 0.70f};
    const Float3 glass{0.10f, 0.16f, 0.22f}, box{0.16f, 0.30f, 0.50f};
    constexpr int P = render::kSurfPaint;
    const float rails[2] = {43.9f, 55.6f}, frames[2] = {-6.0f, 6.0f};
    for (float x : rails) {
        b.Deco(x - 0.6f, 0.0f, -32.0f, x + 0.6f, 0.05f, 32.0f, kConcrete, render::kSurfConcrete);
        b.Deco(x - 0.07f, 0.05f, -32.0f, x + 0.07f, 0.17f, 32.0f, kSteel, P);
        for (float zc : frames) {
            b.Deco(x - 0.34f, 0.72f, zc - 1.9f, x + 0.34f, 1.22f, zc + 1.9f, paint, P);
            b.Deco(x - 0.20f, 1.22f, zc - 0.8f, x + 0.20f, 1.55f, zc + 0.8f, kSteel, P);
            for (float o : {-1.5f, -0.75f, 0.75f, 1.5f}) {
                b.Cyl(0, x - 0.24f, 0.17f, zc + o - 0.34f, x + 0.24f, 0.85f, zc + o + 0.34f, kBlack, 0.05f, 0.0f, 1.0f, P);
                b.Cyl(0, x - 0.37f, 0.43f, zc + o - 0.08f, x + 0.37f, 0.59f, zc + o + 0.08f, kZinc, 0.02f, 0.0f, 1.0f, P);
            }
            for (float end : {-2.05f, 1.9f}) b.Deco(x - 0.20f, 0.45f, zc + end, x + 0.20f, 0.75f, zc + end + 0.15f, kBlack, P);
            // the leg, with flange plates where its sections are bolted together
            b.Deco(x - 0.42f, 1.55f, zc - 0.50f, x + 0.42f, 19.4f, zc + 0.50f, paint, P);
            for (float y : {6.5f, 11.0f, 15.5f}) b.Deco(x - 0.47f, y, zc - 0.55f, x + 0.47f, y + 0.14f, zc + 0.55f, paintDark, P);
            for (int i = 0; i < 6; ++i) {  // hazard bands at the foot
                const float y = 1.65f + 0.26f * static_cast<float>(i);
                b.Deco(x - 0.435f, y, zc - 0.515f, x + 0.435f, y + 0.26f, zc + 0.515f, i % 2 ? paint : kBlack, P);
            }
            b.Deco(x - 0.08f, 21.0f, zc - 0.08f, x + 0.08f, 21.9f, zc + 0.08f, kSteel, P);
            b.Deco(x - 0.13f, 21.9f, zc - 0.13f, x + 0.13f, 22.12f, zc + 0.13f, {0.85f, 0.08f, 0.05f}, P);
        }
        b.Deco(x - 0.28f, 2.9f, frames[0] + 0.5f, x + 0.28f, 3.6f, frames[1] - 0.5f, paint, P);   // sill beam
        b.Deco(x - 0.22f, 18.3f, frames[0] + 0.5f, x + 0.22f, 18.9f, frames[1] - 0.5f, paint, P);  // head tie
    }
    // the girders, each with a walkway and a handrail on its outer side
    for (float zc : frames) {
        const float out = zc < 0.0f ? -1.0f : 1.0f;
        b.Deco(41.9f, 19.4f, zc - 0.38f, 58.6f, 20.85f, zc + 0.38f, paint, P);
        b.Deco(41.9f, 20.85f, zc - 0.10f, 58.6f, 20.97f, zc + 0.10f, kSteel, P);  // trolley rail
        const float a = zc + out * 0.38f, c = zc + out * 1.15f;
        b.Deco(41.9f, 19.9f, std::min(a, c), 58.6f, 19.98f, std::max(a, c), kSteel, P);
        for (float x = 42.0f; x < 58.6f; x += 1.65f) b.Deco(x, 19.98f, c - 0.03f, x + 0.06f, 21.05f, c + 0.03f, kZinc, P);
        for (float y : {20.5f, 21.0f}) b.Deco(41.9f, y, c - 0.03f, 58.6f, y + 0.05f, c + 0.03f, kZinc, P);
        for (float x : {41.75f, 58.6f}) b.Deco(x, 19.35f, zc - 0.42f, x + 0.15f, 21.0f, zc + 0.42f, kBlack, P);
    }
    for (float x : {42.2f, 58.0f}) b.Deco(x, 19.5f, frames[0] + 0.38f, x + 0.35f, 20.4f, frames[1] - 0.38f, paint, P);
    // trolley: frame, machinery house with vents, rope drums
    for (float x : {48.5f, 51.1f}) {
        b.Deco(x, 20.97f, -6.5f, x + 0.4f, 21.45f, 6.5f, kSteel, P);
        for (float zc : frames) b.Cyl(2, x - 0.05f, 20.97f, zc - 0.22f, x + 0.45f, 21.47f, zc + 0.22f, kBlack, 0.03f, 0.0f, 1.0f, P);
    }
    b.Deco(48.5f, 21.45f, -3.4f, 51.5f, 21.6f, 3.4f, kSteel, P);
    b.Deco(48.8f, 21.6f, -3.1f, 51.2f, 23.2f, 0.6f, house, P);
    b.Deco(48.7f, 23.2f, -3.2f, 51.3f, 23.34f, 0.7f, kSteel, P);
    for (int i = 0; i < 5; ++i) {
        const float y = 22.0f + 0.18f * static_cast<float>(i);
        b.Deco(48.77f, y, -2.7f, 48.8f, y + 0.07f, -1.5f, kDarkTone, P);
        b.Deco(48.77f, y, -1.1f, 48.8f, y + 0.07f, 0.1f, kDarkTone, P);
    }
    for (float z : {1.4f, 2.5f}) {
        b.Cyl(0, 49.1f, 21.65f, z - 0.45f, 50.9f, 22.55f, z + 0.45f, kDarkTone, 0.04f, 0.0f, 1.0f, P);
        for (float x : {49.0f, 50.9f}) b.Cyl(0, x, 21.58f, z - 0.52f, x + 0.1f, 22.62f, z + 0.52f, paint, 0.02f, 0.0f, 1.0f, P);
    }
    // the operator's cab hangs in front of the trolley, glazed all round
    for (float z : {-0.9f, 0.9f}) b.Deco(52.3f, 19.2f, z - 0.06f, 52.42f, 21.3f, z + 0.06f, kSteel, P);
    b.Deco(51.5f, 21.3f, -1.0f, 52.5f, 21.42f, 1.0f, kSteel, P);
    b.Deco(51.7f, 17.0f, -1.15f, 53.5f, 17.75f, 1.15f, paint, P);
    b.Deco(51.74f, 17.75f, -1.11f, 53.46f, 18.9f, 1.11f, glass, render::kSurfGlass);
    for (float x : {51.7f, 52.57f, 53.44f})
        for (float z : {-1.15f, 1.09f}) b.Deco(x, 17.75f, z, x + 0.06f, 18.9f, z + 0.06f, house, P);
    b.Deco(51.65f, 18.9f, -1.2f, 53.55f, 19.2f, 1.2f, house, P);
    // ropes, spreader and the container being carried
    for (float x : {49.2f, 50.74f})
        for (float z : {-2.3f, 2.24f}) b.Deco(x, 12.35f, z, x + 0.06f, 20.97f, z + 0.06f, kBlack, P);
    b.Deco(49.0f, 12.05f, -2.6f, 51.0f, 12.4f, -2.0f, paint, P);
    b.Deco(49.0f, 12.05f, 2.0f, 51.0f, 12.4f, 2.6f, paint, P);
    b.Deco(49.8f, 11.9f, -2.0f, 50.2f, 12.2f, 2.0f, paint, P);
    b.Deco(48.75f, 11.72f, -3.02f, 51.25f, 11.9f, 3.02f, paintDark, P);
    b.Deco(48.78f, 9.12f, -3.0f, 51.22f, 11.72f, 3.0f, box, render::kSurfRibbed);
    for (float x : {48.75f, 51.13f})
        for (float z : {-3.02f, 2.90f}) b.Deco(x, 9.08f, z, x + 0.12f, 11.75f, z + 0.12f, kSteel, P);
    for (float y : {9.08f, 11.6f}) b.Deco(48.75f, y, -3.02f, 51.25f, y + 0.14f, 3.02f, kSteel, P);
    // ladder up one leg
    for (float z : {5.72f, 6.22f}) b.Deco(56.1f, 1.6f, z, 56.16f, 19.9f, z + 0.06f, kZinc, P);
    for (float y = 1.9f; y < 19.8f; y += 0.42f) b.Deco(56.11f, y, 5.75f, 56.15f, y + 0.04f, 6.25f, kZinc, P);
    for (float y : {3.4f, 8.0f, 12.6f, 17.2f}) b.Deco(56.0f, y, 5.9f, 56.12f, y + 0.08f, 6.1f, kSteel, P);
}

// The town behind the walls.
void Backdrop(Builder& b, Rng& rng) {
    const Float3 facade[5] = {{0.62f, 0.54f, 0.46f}, {0.46f, 0.49f, 0.55f}, {0.56f, 0.38f, 0.30f}, {0.66f, 0.62f, 0.52f}, {0.40f, 0.44f, 0.44f}};
    const Float3 roof{0.22f, 0.22f, 0.24f};
    for (int side = 0; side < 4; ++side) {
        const bool alongX = side < 2;
        const float near = side == 0 ? 60.0f : (side == 1 ? -60.0f : (side == 2 ? 68.0f : -68.0f));
        const float dir = (side % 2 == 0) ? 1.0f : -1.0f;
        const float half = alongX ? 76.0f : 56.0f;
        float u = -half;
        while (u < half) {
            const float w = rng.Range(8.0f, 17.0f), h = rng.Range(7.0f, 19.0f), back = rng.Range(0.0f, 6.0f), depth = rng.Range(7.0f, 11.0f);
            const float a = near + dir * back, e = a + dir * depth;
            const float lo = std::min(a, e), hi = std::max(a, e);
            const Float3 c = facade[rng.Int(5)];
            auto put = [&](float u0, float u1, float y0, float y1, float v0, float v1, Float3 col, int surf) {
                if (alongX)
                    b.Deco(u0, y0, v0, u1, y1, v1, col, surf);
                else
                    b.Deco(v0, y0, u0, v1, y1, u1, col, surf);
            };
            put(u, u + w, 0.0f, h, lo, hi, c, render::kSurfFacade);
            put(u - 0.25f, u + w + 0.25f, h, h + 0.45f, lo - 0.25f, hi + 0.25f, roof, render::kSurfConcrete);
            const float ux = u + rng.Range(1.0f, w - 3.5f), vz = lo + rng.Range(1.0f, depth - 3.0f);
            put(ux, ux + 2.4f, h + 0.45f, h + 1.8f, vz, vz + 1.8f, kZinc, render::kSurfPaint);
            put(ux + 3.0f, ux + 3.08f, h + 0.45f, h + rng.Range(2.6f, 4.8f), vz, vz + 0.08f, kBlack, render::kSurfPaint);
            u += w + rng.Range(0.6f, 3.0f);
        }
    }
    auto chimney = [&](float x, float z, float h) {
        for (int i = 0; i * 4.0f < h; ++i) {
            const float y = 4.0f * static_cast<float>(i), r = 1.5f - 0.05f * static_cast<float>(i);
            b.Post(x, z, r, y, y + 4.0f, i % 2 ? Float3{0.80f, 0.79f, 0.76f} : Float3{0.58f, 0.18f, 0.14f}, 0.0f, 1.0f - 0.05f / r,
                   render::kSurfConcrete);
        }
    };
    chimney(-31.0f, 80.0f, 36.0f);
    chimney(46.0f, -84.0f, 30.0f);

    // water tower between the east wall and the houses
    for (float x : {53.0f, 57.0f})
        for (float z : {34.0f, 38.0f}) b.Deco(x - 0.2f, 0.0f, z - 0.2f, x + 0.2f, 11.0f, z + 0.2f, kSteel);
    for (float y : {4.0f, 8.0f}) {
        b.Deco(53.0f, y, 33.9f, 57.0f, y + 0.18f, 34.1f, kSteel);
        b.Deco(53.0f, y, 37.9f, 57.0f, y + 0.18f, 38.1f, kSteel);
    }
    b.Post(55.0f, 36.0f, 2.8f, 11.0f, 14.6f, {0.52f, 0.54f, 0.52f}, 0.12f, 1.0f, render::kSurfRibbed);
    b.Post(55.0f, 36.0f, 2.95f, 14.6f, 15.8f, roof, 0.0f, 0.08f);  // conical cap

    // power poles and sagging-free wires along both sides
    for (float x : {-44.0f, 44.0f}) {
        for (float z = -32.0f; z <= 32.1f; z += 16.0f) {
            b.Post(x, z, 0.15f, 0.0f, 9.4f, {0.28f, 0.20f, 0.13f}, 0.02f, 0.72f, render::kSurfWood);
            b.Deco(x - 0.9f, 8.8f, z - 0.07f, x + 0.9f, 8.95f, z + 0.07f, {0.28f, 0.20f, 0.13f}, render::kSurfWood);
        }
        for (float o : {-0.75f, 0.0f, 0.75f}) b.Deco(x + o, 9.0f, -32.0f, x + o + 0.035f, 9.035f, 32.0f, kBlack);
    }
}

// The two free standing cover walls on the sites: coping, plinth, pilasters, a conduit with
// junction boxes and paper on both faces.
void SiteWalls(Builder& b) {
    const Float3 pilaster{kWallTone.x * 0.86f, kWallTone.y * 0.86f, kWallTone.z * 0.86f};
    for (const float x0 : {-38.0f, 26.0f}) {
        const float x1 = x0 == -38.0f ? -30.0f : 38.0f;
        const Side front{true, 10.0f, -1.0f}, back{true, 10.6f, 1.0f};
        b.Deco(x0 - 0.07f, 3.0f, 9.91f, x1 + 0.07f, 3.11f, 10.69f, kSill);
        b.Deco(x0 - 0.03f, 3.11f, 9.97f, x1 + 0.03f, 3.15f, 10.63f, kConcrete);
        for (const Side& w : {front, back}) {
            b.On(w, x0, x1, 0.0f, 0.24f, 0.0f, 0.05f, kDarkTone);
            const float len = x1 - x0;
            const int bays = static_cast<int>(len / 4.0f);
            for (int i = 0; i <= bays; ++i) {
                const float u = x0 + len * static_cast<float>(i) / static_cast<float>(bays);
                const float c = std::clamp(u, x0 + 0.17f, x1 - 0.17f);
                b.On(w, c - 0.17f, c + 0.17f, 0.24f, 3.0f, 0.0f, 0.07f, pilaster);
            }
            b.On(w, x0 + 0.1f, x1 - 0.1f, 2.80f, 2.84f, 0.07f, 0.11f, kZinc);  // conduit
            for (float u = x0 + 1.4f; u < x1 - 1.0f; u += 3.1f) {
                b.On(w, u - 0.11f, u + 0.11f, 2.74f, 2.92f, 0.0f, 0.13f, kSteel);
                b.On(w, u - 0.02f, u + 0.02f, 2.80f, 2.84f, 0.13f, 0.14f, kYellow);
            }
            const float drop = w.in < 0 ? x0 + 1.4f : x1 - 1.7f;
            b.On(w, drop - 0.02f, drop + 0.02f, 1.55f, 2.74f, 0.0f, 0.035f, kBlack);
            b.On(w, drop - 0.16f, drop + 0.16f, 1.10f, 1.55f, 0.0f, 0.12f, {0.50f, 0.52f, 0.50f});
            b.On(w, drop - 0.08f, drop + 0.08f, 1.30f, 1.42f, 0.12f, 0.126f, kYellow);
        }
        const bool west = x0 < 0;
        Notice(b, front, x0 + (west ? 3.0f : 5.0f), 2.25f, west ? 3 : 6);
        Notice(b, front, x0 + (west ? 5.3f : 6.6f), 2.12f, west ? 0 : 4);
        Notice(b, back, x0 + (west ? 4.6f : 3.2f), 2.20f, west ? 5 : 1);
    }
}

// Steel nosing with warning stripes, handrails and a framed edge for both raised walkways.
void Walkways(Builder& b) {
    for (const float dir : {1.0f, -1.0f}) {  // +1 east, -1 west: mirrored in x
        auto box = [&](float u0, float y0, float z0, float u1, float y1, float z1, Float3 c, int surface = 0) {
            b.Deco(std::min(u0 * dir, u1 * dir), y0, z0, std::max(u0 * dir, u1 * dir), y1, z1, c, surface);
        };
        for (int step = 0; step < 4; ++step) {
            const float u = 27.0f + static_cast<float>(step), h = 0.35f * static_cast<float>(step + 1);
            const float top = step == 3 ? 1.5f : h;
            box(u - 0.025f, top - 0.045f, -6.0f, u + 0.09f, top + 0.012f, -2.0f, kSteel);
            for (float z = -5.8f; z < -2.3f; z += 0.8f) box(u - 0.028f, top - 0.043f, z, u + 0.06f, top + 0.015f, z + 0.4f, kYellow);
            box(u - 0.004f, top - 0.30f, -5.7f, u, top - 0.27f, -2.3f, kDarkTone);  // shadow gap under the nosing
        }
        for (const float z : {-5.93f, -2.07f}) {  // handrails at both sides of the stairs
            auto rail = [](float u) { return 1.32f + (std::clamp(u, 27.16f, 30.16f) - 27.16f) * 0.385f; };
            for (const float u : {27.16f, 28.16f, 29.16f, 30.16f}) {
                const float h = u > 30.0f ? 1.5f : 0.35f * (std::floor(u - 27.0f) + 1.0f);
                box(u - 0.028f, h, z - 0.028f, u + 0.028f, rail(u), z + 0.028f, kSteel);
                box(u - 0.06f, h, z - 0.06f, u + 0.06f, h + 0.012f, z + 0.06f, kZinc);
            }
            // the sloped tubes, in slices short enough to read as straight
            for (float u = 27.06f; u < 30.25f; u += 0.1f) {
                const float y = rail(u + 0.05f);
                box(u, y - 0.01f, z - 0.033f, u + 0.102f, y + 0.055f, z + 0.033f, kYellow);
                box(u, y - 0.47f, z - 0.016f, u + 0.102f, y - 0.435f, z + 0.016f, kSteel);
            }
        }
        // framed edge and braced sides of the deck
        box(29.96f, 1.27f, -8.04f, 30.0f, 1.40f, -6.0f, kSteel);
        box(29.96f, 1.27f, -2.0f, 30.0f, 1.40f, 0.04f, kSteel);
        for (const float z : {-8.0f, 0.0f}) {
            const float out = z < -4.0f ? -0.045f : 0.045f;
            const float za = std::min(z, z + out), zb = std::max(z, z + out);
            box(30.0f, 1.27f, za, 38.0f, 1.40f, zb, kSteel);
            box(30.0f, 0.0f, za, 38.0f, 0.10f, zb, kSteel);
            for (float u = 30.0f; u < 38.01f; u += 1.6f) {
                const float c = std::min(u, 37.92f);
                box(c, 0.10f, za, c + 0.08f, 1.27f, zb, kSteel);
                for (float y : {0.16f, 1.21f}) box(c + 0.025f, y, z + out * 1.2f, c + 0.055f, y + 0.03f, z + out * 0.2f, kZinc);
            }
            for (float u : {31.0f, 34.2f}) {  // vent grilles
                box(u, 0.34f, za, u + 0.7f, 0.90f, zb, kBlack);
                for (float y = 0.40f; y < 0.86f; y += 0.10f) box(u + 0.04f, y, z + out * 1.3f, u + 0.66f, y + 0.035f, z, kZinc);
            }
        }
    }
}

// Angle irons and stencils on the wooden cover, straps round the pallet stacks (the planks themselves
// are drawn by the wood material).
void CrateFittings(Builder& b) {
    const size_t count = b.m.boxes.size();
    const Float3 iron{0.24f, 0.24f, 0.25f}, stencil{0.09f, 0.08f, 0.07f}, pallet{0.58f, 0.50f, 0.36f};
    for (size_t n = 0; n < count; ++n) {
        const MapBox c = b.m.boxes[n];  // a copy: the list grows below
        const bool stack = Near(c.color, pallet);
        if (!c.solid || c.invisible || (!Near(c.color, kWood) && !stack)) continue;
        const Aabb& a = c.b;
        const float h = a.y1 - a.y0;
        if (h < 0.3f || a.x1 - a.x0 < 0.7f) continue;
        const Side faces[4] = {{true, a.z0, -1.0f}, {true, a.z1, 1.0f}, {false, a.x0, -1.0f}, {false, a.x1, 1.0f}};
        for (int f = 0; f < 4; ++f) {
            const Side& w = faces[f];
            const float u0 = w.alongX ? a.x0 : a.z0, u1 = w.alongX ? a.x1 : a.z1;
            if (stack) {
                for (float k : {0.22f, 0.78f}) {
                    const float u = u0 + (u1 - u0) * k;
                    b.On(w, u - 0.022f, u + 0.022f, a.y0, a.y1, 0.0f, 0.008f, kBlack);
                }
                continue;
            }
            for (float y : {a.y0 + 0.02f, a.y1 - 0.11f})  // corner irons
                for (float u : {u0 - 0.026f, u1 - 0.094f}) b.On(w, u, u + 0.12f, y, y + 0.09f, 0.0f, 0.027f, iron);
            if (h < 0.9f || f != static_cast<int>(n % 2)) continue;
            // two rows of stencilled lettering between the planks
            const float mid = 0.5f * (u0 + u1);
            for (int row = 0; row < 2; ++row) {
                float u = mid - 0.36f + 0.09f * static_cast<float>(row);
                const float y = a.y0 + h * 0.74f - 0.15f * static_cast<float>(row);
                for (int ch = 0; ch < 7 - 3 * row; ++ch) {
                    b.On(w, u, u + 0.055f, y, y + 0.018f, 0.0f, 0.005f, stencil);
                    b.On(w, u, u + 0.055f, y + 0.074f, y + 0.092f, 0.0f, 0.005f, stencil);
                    const float side = (ch * 5 + row + static_cast<int>(n)) % 3 == 0 ? 0.037f : 0.0f;
                    b.On(w, u + side, u + side + 0.018f, y + 0.018f, y + 0.074f, 0.0f, 0.005f, stencil);
                    u += 0.082f;
                }
            }
        }
    }
}

// The small ironwork of a working yard: gas bottles, posts, cameras, vents, a dish, pipe stock.
void Fittings(Builder& b) {
    const Float3 bottle[3] = {{0.14f, 0.26f, 0.52f}, {0.55f, 0.11f, 0.08f}, {0.45f, 0.47f, 0.47f}};
    for (int i = 0; i < 4; ++i) {  // gas bottles chained to the warehouse wall
        const float x = 9.05f + 0.31f * static_cast<float>(i), z = 16.79f;
        const Float3 c = bottle[(i * 2 + 1) % 3];
        b.Post(x, z, 0.125f, 0.0f, 1.22f, c, 0.02f);
        b.Post(x, z, 0.125f, 1.22f, 1.34f, c, 0.0f, 0.34f);  // shoulder
        b.Post(x, z, 0.038f, 1.34f, 1.42f, kZinc, 0.006f);   // valve
        b.Deco(x - 0.065f, 1.39f, z - 0.012f, x + 0.065f, 1.41f, z + 0.012f, kBlack);
    }
    b.Deco(8.9f, 0.86f, 16.90f, 10.14f, 0.88f, 16.93f, kBlack);
    b.Block(8.9f, 0.0f, 16.62f, 10.14f, 1.35f, 16.93f);

    for (float x : {-2.75f, 2.75f}) {  // striped posts guarding the warehouse door
        b.Post(x, 15.72f, 0.09f, 0.0f, 0.95f, kYellow, 0.04f);
        for (float y : {0.34f, 0.66f}) b.Post(x, 15.72f, 0.094f, y, y + 0.12f, kBlack);
        b.Block(x - 0.08f, 0.0f, 15.64f, x + 0.08f, 0.95f, 15.80f);
    }

    // security cameras looking into the yard
    auto camera = [&](const Side& w, float u) {
        b.On(w, u - 0.05f, u + 0.05f, 3.56f, 3.68f, 0.0f, 0.03f, kSteel);
        b.On(w, u - 0.022f, u + 0.022f, 3.56f, 3.61f, 0.03f, 0.20f, kSteel);
        b.On(w, u - 0.07f, u + 0.07f, 3.44f, 3.57f, 0.12f, 0.40f, kWhite);
        MakeSoft(b.m.boxes.back(), 0.035f);
        b.On(w, u - 0.085f, u + 0.085f, 3.565f, 3.59f, 0.10f, 0.45f, kWhite);  // hood
        const Float3 p = b.At(w, u, 3.505f, 0.41f);
        b.Cyl(w.alongX ? 2 : 0, p.x - 0.042f, p.y - 0.042f, p.z - 0.042f, p.x + 0.042f, p.y + 0.042f, p.z + 0.042f, kBlack, 0.01f);
    };
    camera({true, -16.0f, -1.0f}, -18.2f);
    camera({true, -15.0f, 1.0f}, 18.2f);
    camera({true, -30.0f, 1.0f}, 0.6f);
    camera({true, 16.0f, -1.0f}, 10.9f);
    camera({false, -40.0f, 1.0f}, 15.2f);
    camera({false, 40.0f, -1.0f}, 15.2f);

    auto vent = [&](float x, float z, float y, float h) {  // a flue with its little roof
        b.Post(x, z, 0.11f, y, y + h, kZinc);
        b.Post(x, z, 0.13f, y, y + 0.06f, kSteel, 0.01f);
        b.Post(x, z, 0.19f, y + h + 0.03f, y + h + 0.12f, kSteel, 0.0f, 0.3f);
    };
    vent(36.4f, 5.6f, 3.06f, 0.55f);
    vent(-36.2f, 4.1f, 2.9f, 0.45f);
    vent(-8.0f, 20.5f, 4.3f, 0.7f);
    vent(-6.9f, 20.5f, 4.3f, 0.5f);
    vent(6.0f, 25.0f, 4.3f, 0.6f);
    // satellite dish on the warehouse roof
    b.Post(8.0f, 17.6f, 0.04f, 4.3f, 5.0f, kSteel);
    b.Cyl(2, 7.55f, 4.65f, 17.50f, 8.45f, 5.55f, 17.57f, kWhite, 0.025f);
    b.Deco(7.99f, 5.08f, 17.20f, 8.01f, 5.11f, 17.50f, kSteel);
    b.Cyl(2, 7.95f, 5.05f, 17.14f, 8.05f, 5.15f, 17.22f, kBlack, 0.012f);

    // steel pipe stock resting on two timbers, by the west booth
    for (float x : {-37.2f, -34.9f}) b.Deco(x, 0.0f, 7.55f, x + 0.16f, 0.09f, 8.55f, kWood);
    auto length = [&](float z, float y, float shift) {
        b.Cyl(0, -37.6f + shift, y, z, -34.4f + shift, y + 0.28f, z + 0.28f, {0.34f, 0.29f, 0.26f}, 0.008f, 0.82f);
    };
    for (int i = 0; i < 3; ++i) length(7.60f + 0.29f * static_cast<float>(i), 0.09f, i == 1 ? 0.22f : 0.0f);
    length(7.745f, 0.335f, -0.1f);
    length(8.035f, 0.335f, 0.12f);
    b.Block(-37.6f, 0.0f, 7.58f, -34.3f, 0.60f, 8.46f);

    // a fire hydrant at the foot of the divider
    const float hx = 17.4f, hz = -14.62f;
    b.Post(hx, hz, 0.19f, 0.0f, 0.07f, kRed, 0.02f);
    b.Post(hx, hz, 0.13f, 0.07f, 0.60f, kRed, 0.02f);
    b.Post(hx, hz, 0.16f, 0.52f, 0.60f, kRed, 0.02f);
    b.Post(hx, hz, 0.14f, 0.60f, 0.74f, kRed, 0.0f, 0.35f);
    b.Post(hx, hz, 0.035f, 0.73f, 0.79f, kZinc, 0.008f);
    b.Cyl(0, hx - 0.21f, 0.36f, hz - 0.07f, hx + 0.21f, 0.50f, hz + 0.07f, kRed, 0.015f);
    b.Cyl(2, hx - 0.085f, 0.30f, hz - 0.02f, hx + 0.085f, 0.47f, hz + 0.20f, kRed, 0.015f);
    b.Block(hx - 0.17f, 0.0f, hz - 0.17f, hx + 0.17f, 0.76f, hz + 0.17f);

    // an empty drum knocked over near site A
    b.Cyl(0, -24.6f, 0.0f, 11.2f, -23.65f, 0.58f, 11.78f, {0.14f, 0.26f, 0.52f}, 0.025f);
    for (float x : {-24.6f, -24.34f, -23.95f, -23.70f}) b.Cyl(0, x, -0.005f, 11.185f, x + 0.05f, 0.595f, 11.795f, {0.10f, 0.19f, 0.39f}, 0.012f);
    b.Block(-24.6f, 0.0f, 11.24f, -23.65f, 0.55f, 11.74f);
}

// Drain grates in the yard, and hanging chains and a hose reel in the warehouse.
void Grates(Builder& b) {
    for (const Float3& p : {Float3{-12.0f, 0.0f, -13.9f}, Float3{12.0f, 0.0f, -13.9f}, Float3{-30.0f, 0.0f, -14.3f},
                            Float3{30.0f, 0.0f, -14.3f}, Float3{-20.0f, 0.0f, 8.5f}, Float3{20.0f, 0.0f, 8.5f},
                            Float3{-6.0f, 0.0f, 14.2f}, Float3{6.0f, 0.0f, 14.2f}, Float3{-9.0f, 0.0f, -18.5f}}) {
        b.Deco(p.x - 0.42f, 0.0f, p.z - 0.24f, p.x + 0.42f, 0.014f, p.z + 0.24f, kSteel);
        b.Deco(p.x - 0.36f, 0.0f, p.z - 0.19f, p.x + 0.36f, 0.018f, p.z + 0.19f, kBlack);
        for (float x = p.x - 0.33f; x < p.x + 0.32f; x += 0.082f) b.Deco(x, 0.0f, p.z - 0.19f, x + 0.026f, 0.023f, p.z + 0.19f, kSteel);
    }
    for (const Float3& p : {Float3{-3.6f, 3.55f, 19.2f}, Float3{4.4f, 3.55f, 21.4f}}) {  // chains off the roof beams
        float y = p.y;
        for (int i = 0; i < 17; ++i, y -= 0.062f) {
            const bool turned = i % 2;
            b.Deco(p.x - (turned ? 0.008f : 0.022f), y - 0.075f, p.z - (turned ? 0.022f : 0.008f), p.x + (turned ? 0.008f : 0.022f), y,
                   p.z + (turned ? 0.022f : 0.008f), kZinc);
        }
        b.Deco(p.x - 0.07f, y - 0.12f, p.z - 0.04f, p.x + 0.07f, y - 0.01f, p.z + 0.04f, kYellow);
        b.Deco(p.x - 0.015f, y - 0.22f, p.z - 0.015f, p.x + 0.015f, y - 0.12f, p.z + 0.015f, kSteel);
        b.Deco(p.x - 0.015f, y - 0.22f, p.z - 0.015f, p.x + 0.09f, y - 0.19f, p.z + 0.015f, kSteel);
    }
    const Side inner{true, 16.6f, 1.0f};
    // fire hose reel
    auto disc = [&](float radius, float d0, float d1, Float3 c) {
        b.On(inner, -8.9f - radius, -8.9f + radius, 1.25f - radius, 1.25f + radius, d0, d1, c);
        MakeRound(b.m.boxes.back(), 2, 0.012f);
    };
    disc(0.40f, 0.0f, 0.04f, kRed);
    disc(0.32f, 0.04f, 0.09f, {0.55f, 0.48f, 0.36f});
    disc(0.22f, 0.09f, 0.11f, {0.42f, 0.36f, 0.26f});
    disc(0.12f, 0.11f, 0.13f, kRed);
    b.On(inner, -8.93f, -8.87f, 1.22f, 1.28f, 0.13f, 0.18f, kZinc);
    b.On(inner, -8.61f, -8.57f, 0.45f, 1.20f, 0.04f, 0.09f, {0.55f, 0.48f, 0.36f});  // the loose end
    b.On(inner, -8.63f, -8.55f, 0.34f, 0.46f, 0.035f, 0.095f, kZinc);
    Notice(b, inner, -6.2f, 2.20f, 1);
    Notice(b, inner, 7.9f, 2.25f, 5);
}

bool Near(const Float3& a, const Float3& b) {
    return std::fabs(a.x - b.x) < 0.006f && std::fabs(a.y - b.y) < 0.006f && std::fabs(a.z - b.z) < 0.006f;
}

Float3 Scale(const Float3& c, float k) { return {c.x * k, c.y * k, c.z * k}; }

// Boxes without an explicit material get one from their colour.
int SurfaceFor(const Float3& c) {
    const Float3 table{0.36f, 0.30f, 0.24f}, sand{0.66f, 0.58f, 0.40f};
    const Float3 concrete[] = {kWallTone, Scale(kWallTone, 0.86f), kDarkTone, Scale(kDarkTone, 1.3f), kConcrete, Scale(kConcrete, 0.8f),
                               Scale(kConcrete, 0.85f), kSill, {0.58f, 0.58f, 0.57f}, {0.46f, 0.48f, 0.44f}};
    const Float3 brick[] = {{0.55f, 0.30f, 0.22f}, {0.58f, 0.36f, 0.27f}};
    const Float3 wood[] = {kWood, Scale(kWood, 0.62f), Scale(kWood, 0.9f), {0.58f, 0.50f, 0.36f}, table, Scale(table, 1.35f),
                           {0.28f, 0.20f, 0.12f}};
    const Float3 cloth[] = {sand, Scale(sand, 0.72f), {0.08f, 0.08f, 0.09f}};
    const Float3 glass[] = {{0.10f, 0.15f, 0.22f}, {0.12f, 0.17f, 0.24f}, {0.10f, 0.14f, 0.19f}, {0.25f, 0.38f, 0.50f}};
    for (const Float3& k : concrete)
        if (Near(c, k)) return render::kSurfConcrete;
    for (const Float3& k : brick)
        if (Near(c, k)) return render::kSurfBrick;
    for (const Float3& k : wood)
        if (Near(c, k)) return render::kSurfWood;
    for (const Float3& k : cloth)
        if (Near(c, k)) return render::kSurfCloth;
    for (const Float3& k : glass)
        if (Near(c, k)) return render::kSurfGlass;
    return render::kSurfPaint;
}

void Classify(Map& m) {
    for (MapBox& b : m.boxes) {
        if (Near(b.color, kLamp) || Near(b.color, {1.0f, 0.95f, 0.78f})) {
            b.surface = render::kSurfGlow;
            b.glow = true;
            continue;
        }
        if (b.surface) continue;
        const bool ground = b.b.x1 - b.b.x0 > 100.0f && b.b.y1 <= 0.001f;
        const bool mark = b.b.y1 <= 0.055f && b.b.y0 >= -0.001f;
        b.surface = (ground || mark) ? render::kSurfGround : SurfaceFor(b.color);
    }
}

}  // namespace

void DressYard(Map& m) {
    Builder b{m};
    Rng rng;
    OuterWalls(b);
    Divider(b);
    Warehouse(b, rng);
    Sheds(b);
    ContainerFittings(b);
    Scatter(b, rng);
    Props(b);
    SiteWalls(b);
    Walkways(b);
    CrateFittings(b);
    Grates(b);
    Fittings(b);
    Backdrop(b, rng);
    GantryCrane(b);
    Classify(m);
}

}  // namespace game
