#include "game/Hud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "game/Font.h"
#include "game/Game.h"

namespace game {

namespace {

struct Ui {
    render::IRenderer* r;
    float sx, sy;  // screen pixels -> render buffer pixels
    void Rect(float x, float y, float w, float h, float R, float G, float B, float A) const {
        r->DrawRect2D(x * sx, y * sy, w * sx, h * sy, R, G, B, A);
    }
    void Grad(float x, float y, float w, float h, const float (*c)[4]) const {
        r->DrawGradient2D(x * sx, y * sy, w * sx, h * sy, c);
    }
    // Filled circle made from horizontal strips.
    void Disc(float cx, float cy, float rad, float R, float G, float B, float A) const {
        constexpr int kStrips = 24;
        for (int i = 0; i < kStrips; ++i) {
            const float y0 = -1.0f + 2.0f * static_cast<float>(i) / kStrips;
            const float y1 = -1.0f + 2.0f * static_cast<float>(i + 1) / kStrips;
            const float ym = 0.5f * (y0 + y1);
            const float half = std::sqrt(std::max(0.0f, 1.0f - ym * ym)) * rad;
            Rect(cx - half, cy + y0 * rad, half * 2.0f, (y1 - y0) * rad, R, G, B, A);
        }
    }
};

// 5x7 font, one string of 35 characters per glyph (rows top to bottom).
struct Glyph {
    char ch;
    const char* rows;
};

constexpr Glyph kFont[] = {
    {'0', "01110100011001110101100111000101110"}, {'1', "00100011000010000100001000010001110"},
    {'2', "01110100010000100010001000100011111"}, {'3', "11110000010000101110000010000111110"},
    {'4', "00010001100101010010111110001000010"}, {'5', "11111100001111000001000011000101110"},
    {'6', "00110010001000011110100011000101110"}, {'7', "11111000010001000100010000100001000"},
    {'8', "01110100011000101110100011000101110"}, {'9', "01110100011000101111000010001001100"},
    {'A', "01110100011000111111100011000110001"}, {'B', "11110100011000111110100011000111110"},
    {'C', "01110100011000010000100001000101110"}, {'D', "11100100101000110001100011001011100"},
    {'E', "11111100001000011110100001000011111"}, {'F', "11111100001000011110100001000010000"},
    {'G', "01110100011000010111100011000101111"}, {'H', "10001100011000111111100011000110001"},
    {'I', "01110001000010000100001000010001110"}, {'J', "00111000100001000010100101001001100"},
    {'K', "10001100101010011000101001001010001"}, {'L', "10000100001000010000100001000011111"},
    {'M', "10001110111010110101100011000110001"}, {'N', "10001100011100110101100111000110001"},
    {'O', "01110100011000110001100011000101110"}, {'P', "11110100011000111110100001000010000"},
    {'Q', "01110100011000110001101011001001101"}, {'R', "11110100011000111110101001001010001"},
    {'S', "01111100001000001110000010000111110"}, {'T', "11111001000010000100001000010000100"},
    {'U', "10001100011000110001100011000101110"}, {'V', "10001100011000110001100010101000100"},
    {'W', "10001100011000110101101011010101010"}, {'X', "10001100010101000100010101000110001"},
    {'Y', "10001100010101000100001000010000100"}, {'Z', "11111000010001000100010001000011111"},
    {'$', "00100011111010001110001011111000100"}, {'/', "00001000010001000100010001000010000"},
    {':', "00000001000010000000001000010000000"}, {'-', "00000000000000011111000000000000000"},
    {'.', "00000000000000000000000000110001100"}, {'+', "00000001000010011111001000010000000"},
    {'!', "00100001000010000100001000000000100"}, {'%', "11001110010001000100010011001100110"},
};

const char* FindGlyph(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    for (const Glyph& g : kFont)
        if (g.ch == c) return g.rows;
    return nullptr;
}

float TextWidth(const char* s, float px) {
    int n = 0;  // characters, not bytes: subtitles are in Russian
    for (const char* p = s; *p; ++p)
        if ((static_cast<unsigned char>(*p) & 0xC0) != 0x80) ++n;
    return static_cast<float>(n) * 6.0f * px - px;
}

// align: 0 left, 1 centre, 2 right (relative to x)
void Text(const Ui& ui, const char* s, float x, float y, float px, int align, float R, float G, float B, float A,
          bool shadow = true) {
    const float w = TextWidth(s, px);
    if (align == 1) x -= w * 0.5f;
    if (align == 2) x -= w;
    for (int pass = shadow ? 0 : 1; pass < 2; ++pass) {
        const float off = pass == 0 ? px * 0.35f : 0.0f;
        const float cr = pass == 0 ? 0.0f : R, cg = pass == 0 ? 0.0f : G, cb = pass == 0 ? 0.0f : B,
                    ca = pass == 0 ? A * 0.6f : A;
        float cx = x;
        for (const char* p = s; *p; p += Utf8Len(static_cast<unsigned char>(*p)), cx += 6.0f * px) {
            const char* rows = static_cast<unsigned char>(*p) < 0x80 ? FindGlyph(*p) : Utf8Rows(p);
            if (!rows) continue;
            for (int row = 0; row < 7; ++row) {
                int col = 0;
                while (col < 5) {
                    if (rows[row * 5 + col] != '1') {
                        ++col;
                        continue;
                    }
                    int end = col;
                    while (end < 5 && rows[row * 5 + end] == '1') ++end;
                    ui.Rect(cx + col * px + off, y + row * px + off, (end - col) * px, px, cr, cg, cb, ca);
                    col = end;
                }
            }
        }
    }
}

// Darkened screen edges: nested frames that fade towards the centre.
void Vignette(const Ui& ui, float W, float H, float R, float G, float B, float strength) {
    if (strength <= 0.01f) return;
    const float m = std::min(W, H);
    const float d = 0.30f * m;  // fade distance
    const float a = std::min(1.0f, strength * 0.42f);
    const float top[4][4] = {{R, G, B, a}, {R, G, B, a}, {R, G, B, 0}, {R, G, B, 0}};
    const float bot[4][4] = {{R, G, B, 0}, {R, G, B, 0}, {R, G, B, a}, {R, G, B, a}};
    const float lef[4][4] = {{R, G, B, a}, {R, G, B, 0}, {R, G, B, 0}, {R, G, B, a}};
    const float rig[4][4] = {{R, G, B, 0}, {R, G, B, a}, {R, G, B, a}, {R, G, B, 0}};
    ui.Grad(0, 0, W, d, top);
    ui.Grad(0, H - d, W, d, bot);
    ui.Grad(0, 0, d, H, lef);
    ui.Grad(W - d, 0, d, H, rig);
}

void Shorten(const char* name, char* out, size_t n) {
    std::snprintf(out, n, "%s", name);
}

}  // namespace

std::array<HudButton, kBtnCount> HudButtons(float W, float H, float scale) {
    const float u = H;
    const float k = scale;
    std::array<HudButton, kBtnCount> b{};
    b[0] = {Btn::Fire, W - 0.20f * u, H - 0.24f * u, 0.13f * u * k, 0.13f * u * k, true};
    b[1] = {Btn::Jump, W - 0.085f * u, H - 0.52f * u, 0.075f * u * k, 0.075f * u * k, true};
    b[2] = {Btn::Reload, W - 0.455f * u, H - 0.12f * u, 0.065f * u * k, 0.065f * u * k, true};
    b[3] = {Btn::Use, W - 0.43f * u, H - 0.58f * u, 0.065f * u * k, 0.065f * u * k, true};
    b[7] = {Btn::Buy, W - 0.09f * u, H - 0.72f * u, 0.06f * u, 0.06f * u, true};
    b[8] = {Btn::Aim, W - 0.455f * u, H - 0.30f * u, 0.085f * u * k, 0.085f * u * k, true};
    b[9] = {Btn::Pause, W - 0.76f * u, 0.09f * u, 0.045f * u, 0.045f * u, true};
    b[11] = {Btn::Grenade, W - 0.255f * u, H - 0.77f * u, 0.058f * u * k, 0.058f * u * k, true};
    b[12] = {Btn::Fly, W - 0.86f * u, 0.09f * u, 0.045f * u, 0.045f * u, true};
    b[13] = {Btn::Drag, W - 0.63f * u, H - 0.42f * u, 0.065f * u * k, 0.065f * u * k, true};
    b[14] = {Btn::Inspect, W - 0.43f * u, H - 0.76f * u, 0.048f * u * k, 0.048f * u * k, true};
    b[10] = {Btn::Crouch, W - 0.255f * u, H - 0.55f * u, 0.07f * u * k, 0.07f * u * k, true};
    const float hw = 0.10f * u, hh = 0.05f * u, gap = 0.02f * u;
    for (int i = 0; i < 3; ++i)
        b[4 + i] = {static_cast<Btn>(static_cast<int>(Btn::Slot0) + i),
                    W - 0.05f * u - hw - static_cast<float>(2 - i) * (2.0f * hw + gap), 0.04f * u + hh, hw, hh, false};
    return b;
}

MenuLayout BuyMenuLayout(float W, float H) {
    const float u = H;
    MenuLayout m{};
    const float pw = 1.6f * u, ph = 0.88f * u;
    m.panel = {(W - pw) * 0.5f, 0.06f * u, pw, ph};
    m.close = {m.panel.x + pw - 0.10f * u, m.panel.y + 0.01f * u, 0.09f * u, 0.09f * u};
    const float tabW = (pw - 0.04f * u - 0.12f * u - 4.0f * 0.01f * u) / static_cast<float>(kMenuTabs);
    for (int i = 0; i < kMenuTabs; ++i)
        m.tabs[i] = {m.panel.x + 0.02f * u + static_cast<float>(i) * (tabW + 0.01f * u), m.panel.y + 0.01f * u, tabW, 0.09f * u};
    const float gridW = pw - 0.04f * u, gap = 0.015f * u;
    const float iw = (gridW - 2.0f * gap) / 3.0f, ih = 0.30f * u;
    for (int i = 0; i < kMenuItems; ++i)
        m.items[i] = {m.panel.x + 0.02f * u + static_cast<float>(i % 3) * (iw + gap),
                      m.panel.y + 0.14f * u + static_cast<float>(i / 3) * (ih + gap), iw, ih};
    return m;
}

int BuyMenuItem(int tab, int cell) {
    // indices into kWeaponStats: 1-5 pistols, 6-10 SMGs, 11-16 rifles, 17-19 snipers, 20-22 shotguns, 23 machine gun
    static const int first[kMenuTabs] = {1, 6, 11, 17, 20};
    static const int count[kMenuTabs] = {5, 5, 6, 3, 3};
    if (tab < 0 || tab >= kMenuTabs || cell < 0) return -1;
    if (cell < count[tab]) return first[tab] + cell;
    if (tab == 4 && cell == 3) return 23;
    if (tab == 4 && cell == 4) return kBuyArmor;
    return -1;
}

const char* BuyMenuTabName(int tab) {
    static const char* names[kMenuTabs] = {"PISTOLS", "SMG", "RIFLES", "SNIPERS", "HEAVY"};
    return tab >= 0 && tab < kMenuTabs ? names[tab] : "";
}

PauseLayout PauseMenuLayout(float W, float H) {
    const float u = H;
    PauseLayout m{};
    const float pw = 0.9f * u, ph = 0.86f * u;
    m.panel = {(W - pw) * 0.5f, (H - ph) * 0.5f, pw, ph};
    for (int i = 0; i < kPauseButtons; ++i)
        m.buttons[i] = {m.panel.x + 0.06f * u, m.panel.y + 0.16f * u + static_cast<float>(i) * 0.14f * u, pw - 0.12f * u, 0.11f * u};
    return m;
}

int PauseButtonCount(int screen) { return screen == 3 ? 4 : 5; }

const char* PauseButtonName(int i, int screen) {
    static const char* pause[5] = {"RESUME", "SETTINGS", "HOW TO PLAY", "RESTART MATCH", "QUIT GAME"};
    static const char* main[4] = {"PLAY", "SETTINGS", "HOW TO PLAY", "QUIT GAME"};
    if (i < 0 || i >= PauseButtonCount(screen)) return "";
    return screen == 3 ? main[i] : pause[i];
}

SettingsLayout SettingsMenuLayout(float W, float H) {
    const float u = H;
    SettingsLayout m{};
    const float pw = 1.78f * u, ph = 0.92f * u;
    m.panel = {(W - pw) * 0.5f, (H - ph) * 0.5f, pw, ph};
    m.back = {m.panel.x + pw - 0.30f * u, m.panel.y + 0.02f * u, 0.28f * u, 0.09f * u};
    const float colW = (pw - 0.06f * u) * 0.5f;
    for (int i = 0; i < kSettingRowsUi; ++i) {
        const int col = i / 8, r = i % 8;
        const float x = m.panel.x + 0.02f * u + static_cast<float>(col) * (colW + 0.02f * u);
        const float y = m.panel.y + 0.125f * u + static_cast<float>(r) * 0.0975f * u;
        m.row[i] = {x, y, colW, 0.085f * u};
        m.minus[i] = {x + colW - 0.33f * u, y + 0.0075f * u, 0.07f * u, 0.07f * u};
        m.plus[i] = {x + colW - 0.08f * u, y + 0.0075f * u, 0.07f * u, 0.07f * u};
    }
    return m;
}

bool HitButton(const HudButton& b, float x, float y, float slop) {
    const float dx = std::fabs(x - b.cx), dy = std::fabs(y - b.cy);
    if (b.round) return dx * dx + dy * dy <= (b.hw * slop) * (b.hw * slop);
    return dx <= b.hw * slop && dy <= b.hh * slop;
}

void DrawHud(render::IRenderer& r, const Game& g, float W, float H) {
    Ui ui{&r, static_cast<float>(r.Width()) / W, static_cast<float>(r.Height()) / H};
    const float u = H;
    const float margin = 0.07f * u;
    const InputState& in = g.LastInput();

    const Settings& cfg = g.Cfg();
    const bool playing = g.Alive() && !g.AnyMenuOpen();

    // ---- grenade blast: white-out that fades slowly ----
    if (g.BlastFlash() > 0.02f) ui.Rect(0, 0, W, H, 1.0f, 0.96f, 0.88f, std::min(0.9f, g.BlastFlash() * 0.9f));

    // ---- scope (snipers) ----
    if (g.ScopeT() > 0.02f) {
        const float a = std::min(1.0f, g.ScopeT() * 1.2f);
        const float cx = W * 0.5f, cy = H * 0.5f, R = 0.47f * u;
        constexpr int kRows = 48;
        for (int i = 0; i < kRows; ++i) {
            const float y0 = H * static_cast<float>(i) / kRows, y1 = H * static_cast<float>(i + 1) / kRows;
            const float dy = std::max(std::fabs(y0 - cy), std::fabs(y1 - cy));
            const float half = dy >= R ? 0.0f : std::sqrt(R * R - dy * dy);
            ui.Rect(0, y0, cx - half, y1 - y0 + 1.0f, 0, 0, 0, a);
            ui.Rect(cx + half, y0, W - cx - half, y1 - y0 + 1.0f, 0, 0, 0, a);
        }
        if (g.Scoped()) {
            const float th = 0.0025f * u;
            ui.Rect(cx - R, cy - th * 0.5f, 2.0f * R, th, 0, 0, 0, 0.85f);
            ui.Rect(cx - th * 0.5f, cy - R, th, 2.0f * R, 0, 0, 0, 0.85f);
            ui.Rect(cx - 0.004f * u, cy - 0.004f * u, 0.008f * u, 0.008f * u, 0.9f, 0.1f, 0.1f, 0.9f);
        }
    }

    // ---- wounds: red flash, tunnel vision at low health, blood running down the screen ----
    if (g.HurtFlash() > 0.0f) ui.Rect(0, 0, W, H, 0.8f, 0.0f, 0.0f, std::min(0.45f, g.HurtFlash() * 0.5f));
    if (g.Alive()) {
        const float low = std::clamp((45.0f - static_cast<float>(g.Health())) / 45.0f, 0.0f, 1.0f);
        if (low > 0.0f) {
            Vignette(ui, W, H, 0.35f, 0.0f, 0.0f, low * (0.9f + 0.6f * g.Heartbeat()));
            ui.Rect(0, 0, W, H, 0.0f, 0.0f, 0.0f, low * 0.16f);
        }
    }
    for (const ScreenSplat& sp : g.Splats()) {  // irregular blots on the lens with a thinning trickle
        const float a = std::min(0.80f, sp.life / sp.maxLife * 1.5f);
        const float cx = sp.x * W, cy = sp.y * H, rad = sp.size * u * 0.85f;
        const float seed = sp.x * 91.7f + sp.y * 47.3f;
        auto rnd = [&](int k) {
            const float v = std::sin(seed + static_cast<float>(k) * 12.9898f) * 43758.547f;
            return v - std::floor(v);
        };
        for (int k = 0; k < 7; ++k) {  // the body of the blot: overlapping lumps
            const float ang = rnd(k) * 6.2832f, far = rnd(k + 20) * rad * 0.55f;
            ui.Disc(cx + std::cos(ang) * far, cy + std::sin(ang) * far * 0.8f, rad * (0.28f + 0.34f * rnd(k + 40)), 0.34f, 0.012f, 0.014f, a * 0.55f);
        }
        for (int k = 0; k < 8; ++k) {  // flecks thrown around it
            const float ang = rnd(k + 60) * 6.2832f, far = rad * (0.9f + 1.5f * rnd(k + 70));
            ui.Disc(cx + std::cos(ang) * far, cy + std::sin(ang) * far, rad * (0.04f + 0.10f * rnd(k + 80) * rnd(k + 81)), 0.36f, 0.015f, 0.018f, a * 0.8f);
        }
        const float run = rad * (0.6f + (1.0f - sp.life / sp.maxLife) * 5.0f) * (0.4f + rnd(90));
        const float x = cx + (rnd(91) - 0.5f) * rad * 0.5f;
        constexpr int kBeads = 14;
        for (int k = 0; k < kBeads; ++k) {
            const float t = static_cast<float>(k) / (kBeads - 1);
            const float w = rad * (0.14f - 0.09f * t) + (k == kBeads - 1 ? rad * 0.07f : 0.0f);
            ui.Disc(x + std::sin(t * 5.0f + seed) * rad * 0.04f, cy + rad * 0.3f + run * t, w, 0.34f, 0.012f, 0.014f, a * 0.5f);
        }
    }
    if (playing) {
        // where the shots came from
        const float cx = W * 0.5f, cy = H * 0.5f, ring = 0.24f * u;
        for (const HitDir& h : g.HitDirs()) {
            if (h.life <= 0.0f) continue;
            for (int t = -3; t <= 3; ++t) {
                const float ang = h.angle + static_cast<float>(t) * 0.07f;
                const float s = 0.014f * u * (1.0f - std::fabs(static_cast<float>(t)) * 0.12f);
                ui.Rect(cx + std::sin(ang) * ring - s * 0.5f, cy - std::cos(ang) * ring - s * 0.5f, s, s, 0.9f, 0.05f, 0.05f,
                        std::min(1.0f, h.life / 0.8f));
            }
        }
    }

    // ---- crosshair (gap follows spread; shrinks to a dot while aiming) ----
    if (!g.Scoped() && playing) {
        const float cx = W * 0.5f, cy = H * 0.5f;
        const float adsK = 1.0f - g.AimT();
        const float gap = (0.008f + g.SpreadDeg() * 0.0035f) * u, len = 0.016f * u * adsK, th = 0.003f * u;
        if (g.AimT() > 0.3f) ui.Rect(cx - 0.0025f * u, cy - 0.0025f * u, 0.005f * u, 0.005f * u, 1.0f, 0.35f, 0.25f, 0.9f);
        float cr = 1, cg = 1, cb = 1;
        if (g.HitMarker() > 0.0f) {
            cg = g.LastHitKill() ? 0.2f : 1.0f;
            cb = 0.2f;
        }
        ui.Rect(cx - th * 0.5f, cy - gap - len, th, len, cr, cg, cb, 0.95f);
        ui.Rect(cx - th * 0.5f, cy + gap, th, len, cr, cg, cb, 0.95f);
        ui.Rect(cx - gap - len, cy - th * 0.5f, len, th, cr, cg, cb, 0.95f);
        ui.Rect(cx + gap, cy - th * 0.5f, len, th, cr, cg, cb, 0.95f);
        if (g.HitMarker() > 0.0f) {
            const float d = 0.022f * u, s = 0.004f * u;
            for (int k = -3; k <= 3; ++k) {
                const float o = k * d / 3.0f;
                ui.Rect(cx + o - s * 0.5f, cy + o - s * 0.5f, s, s, 1.0f, cg, cb, 0.9f);
                ui.Rect(cx + o - s * 0.5f, cy - o - s * 0.5f, s, s, 1.0f, cg, cb, 0.9f);
            }
        }
    }

    // ---- minimap (top left) ----
    {
        const Map& m = g.GetMap();
        const float S = 0.36f * u;
        const float x0 = margin, y0 = 0.05f * u;
        const float scale = S / 84.0f;
        auto mx = [&](float wx) { return x0 + S * 0.5f + wx * scale; };
        auto my = [&](float wz) { return y0 + S * 0.5f - wz * scale; };
        ui.Rect(x0, y0, S, S, 0.0f, 0.0f, 0.0f, 0.45f);
        for (const MapBox& b : m.boxes) {
            if (b.detail || !b.b.y1 || b.b.x1 - b.b.x0 > 100.0f) continue;
            const bool tall = b.b.y1 > 2.5f;
            const float a = !b.solid ? 0.35f : (tall ? 0.85f : 0.45f);
            const float gray = tall ? 0.75f : 0.5f;
            const float rx = mx(b.b.x0), ry = my(b.b.z1);
            ui.Rect(rx, ry, (b.b.x1 - b.b.x0) * scale, (b.b.z1 - b.b.z0) * scale, b.solid ? gray : 0.9f,
                    b.solid ? gray : 0.3f, b.solid ? gray : 0.2f, a);
        }
        Text(ui, "A", mx(m.siteA.x), my(m.siteA.z) - 0.01f * u, 0.0035f * u, 1, 1, 0.9f, 0.4f, 0.9f, false);
        Text(ui, "B", mx(m.siteB.x), my(m.siteB.z) - 0.01f * u, 0.0035f * u, 1, 1, 0.9f, 0.4f, 0.9f, false);
        for (const Bot& b : g.Bots())
            if (b.alive) ui.Rect(mx(b.x) - 0.006f * u, my(b.z) - 0.006f * u, 0.012f * u, 0.012f * u, 1.0f, 0.25f, 0.2f, 1.0f);
        for (const Pickup& p : g.Pickups())
            if (p.present) ui.Rect(mx(p.pos.x) - 0.0025f * u, my(p.pos.z) - 0.0025f * u, 0.005f * u, 0.005f * u, 1, 0.9f, 0.3f, 0.9f);
        const float px = mx(g.PlayerX()), py = my(g.PlayerZ());
        const float fx = std::sin(g.Yaw()), fz = std::cos(g.Yaw());
        for (int k = 1; k <= 4; ++k)
            ui.Rect(px + fx * k * 0.012f * u - 0.003f * u, py - fz * k * 0.012f * u - 0.003f * u, 0.006f * u, 0.006f * u,
                    0.3f, 0.9f, 1.0f, 0.9f);
        ui.Rect(px - 0.008f * u, py - 0.008f * u, 0.016f * u, 0.016f * u, 0.3f, 1.0f, 0.4f, 1.0f);

        char buf[32];
        std::snprintf(buf, sizeof(buf), "$%d", g.Money());
        Text(ui, buf, x0, y0 + S + 0.015f * u, 0.0055f * u, 0, 1.0f, 0.85f, 0.3f, 1.0f);
        std::snprintf(buf, sizeof(buf), "KILLS %d", g.Kills());
        Text(ui, buf, x0, y0 + S + 0.065f * u, 0.0042f * u, 0, 0.9f, 0.9f, 0.9f, 1.0f);
    }

    // ---- health and ammo (bottom centre) ----
    {
        char buf[32];
        const float by = H - 0.15f * u;
        const float hp = static_cast<float>(g.Health());
        std::snprintf(buf, sizeof(buf), "%d", g.Health());
        Text(ui, buf, W * 0.5f - 0.06f * u, by, 0.012f * u, 2, hp > 30 ? 1.0f : 1.0f, hp > 30 ? 1.0f : 0.3f,
             hp > 30 ? 1.0f : 0.3f, 1.0f);
        Text(ui, "HP", W * 0.5f - 0.06f * u, by + 0.015f * u, 0.0045f * u, 0, 0.7f, 0.9f, 0.7f, 1.0f);
        if (g.Armor() > 0) {
            std::snprintf(buf, sizeof(buf), "AR %d", g.Armor());
            Text(ui, buf, W * 0.5f - 0.06f * u, by + 0.065f * u, 0.0045f * u, 0, 0.5f, 0.75f, 1.0f, 1.0f);
        }
        const WeaponInstance& w = g.Current();
        if (w.st && !w.st->melee) {
            std::snprintf(buf, sizeof(buf), "%d", w.ammo);
            Text(ui, buf, W * 0.5f + 0.20f * u, by, 0.012f * u, 2, 1.0f, w.ammo > 0 ? 1.0f : 0.3f, w.ammo > 0 ? 1.0f : 0.3f, 1.0f);
            std::snprintf(buf, sizeof(buf), "%d", w.reserve);
            Text(ui, buf, W * 0.5f + 0.215f * u, by + 0.040f * u, 0.0055f * u, 0, 0.8f, 0.8f, 0.8f, 1.0f);
            if (g.Reloading()) Text(ui, "RELOADING", W * 0.5f, H * 0.62f, 0.0045f * u, 1, 1.0f, 0.9f, 0.4f, 1.0f);
            else if (w.ammo == 0 && w.reserve == 0) Text(ui, "NO AMMO", W * 0.5f, H * 0.62f, 0.0045f * u, 1, 1.0f, 0.4f, 0.3f, 1.0f);
        }
    }

    // ---- weapon slots (top right) ----
    {
        const auto buttons = HudButtons(W, H, cfg.hudScale);
        for (int i = 0; i < 3; ++i) {
            const HudButton& b = buttons[4 + i];
            const bool sel = g.CurrentSlot() == i;
            ui.Rect(b.cx - b.hw, b.cy - b.hh, b.hw * 2, b.hh * 2, sel ? 0.95f : 0.0f, sel ? 0.7f : 0.0f, sel ? 0.2f : 0.0f,
                    sel ? 0.55f : 0.45f);
            const WeaponInstance& w = g.Slot(i);
            char buf[16];
            Shorten(w.st ? g.WeaponName(*w.st) : "-", buf, sizeof(buf));
            if (std::strlen(buf) > 9) buf[9] = 0;
            Text(ui, buf, b.cx, b.cy - 0.012f * u, 0.0030f * u, 1, 1, 1, 1, 1.0f);
        }
    }

    // ---- touch buttons ----
    {
        const auto buttons = HudButtons(W, H, cfg.hudScale);
        const HudButton& fire = buttons[0];
        ui.Disc(fire.cx, fire.cy, fire.hw, 0.95f, 0.25f, 0.2f, in.fireHeld ? 0.75f : 0.42f);
        Text(ui, "FIRE", fire.cx, fire.cy - 0.012f * u, 0.0045f * u, 1, 1, 1, 1, 1.0f);
        const HudButton& jump = buttons[1];
        ui.Disc(jump.cx, jump.cy, jump.hw, 1, 1, 1, in.jumpHeld ? 0.45f : 0.22f);
        Text(ui, "JUMP", jump.cx, jump.cy - 0.008f * u, 0.0030f * u, 1, 1, 1, 1, 1.0f);
        const HudButton& rel = buttons[2];
        ui.Disc(rel.cx, rel.cy, rel.hw, 1, 1, 1, 0.22f);
        Text(ui, "RELOAD", rel.cx, rel.cy - 0.007f * u, 0.0026f * u, 1, 1, 1, 1, 1.0f);
        const HudButton& aim = buttons[8];
        ui.Disc(aim.cx, aim.cy, aim.hw, 0.3f, 0.7f, 1.0f, in.aimHeld || g.AimT() > 0.5f ? 0.55f : 0.25f);
        Text(ui, "AIM", aim.cx, aim.cy - 0.009f * u, 0.0034f * u, 1, 1, 1, 1, 1.0f);
        const HudButton& crouch = buttons[10];
        ui.Disc(crouch.cx, crouch.cy, crouch.hw, 0.55f, 0.85f, 0.55f, (in.crouchHeld || g.Crouching()) ? 0.55f : 0.24f);
        Text(ui, "CROUCH", crouch.cx, crouch.cy - 0.007f * u, 0.0026f * u, 1, 1, 1, 1, 1.0f);
        const HudButton& look = buttons[14];
        ui.Disc(look.cx, look.cy, look.hw, 0.85f, 0.75f, 0.95f, g.Inspecting() ? 0.55f : 0.22f);
        Text(ui, "INSPECT", look.cx, look.cy - 0.006f * u, 0.0019f * u, 1, 1, 1, 1, 1.0f);
        const HudButton& gren = buttons[11];
        ui.Disc(gren.cx, gren.cy, gren.hw, 0.35f, 0.45f, 0.22f, g.GrenadeCount() > 0 ? 0.5f : 0.18f);
        Text(ui, "GRENADE", gren.cx, gren.cy - 0.020f * u, 0.0020f * u, 1, 1, 1, 1, 1.0f);
        char gb[8];
        std::snprintf(gb, sizeof(gb), "x%d", g.GrenadeCount());
        Text(ui, gb, gren.cx, gren.cy + 0.002f * u, 0.0042f * u, 1, 1, 1, 0.8f, 1.0f);
        const HudButton& fly = buttons[12];
        ui.Disc(fly.cx, fly.cy, fly.hw, 0.3f, 0.6f, 0.95f, g.Flying() ? 0.65f : 0.28f);
        Text(ui, g.Flying() ? "FLY ON" : "FLY", fly.cx, fly.cy - 0.008f * u, 0.0024f * u, 1, 1, 1, 1, 1.0f);
        const HudButton& pause = buttons[9];
        ui.Disc(pause.cx, pause.cy, pause.hw, 1, 1, 1, 0.22f);
        ui.Rect(pause.cx - 0.016f * u, pause.cy - 0.018f * u, 0.011f * u, 0.036f * u, 1, 1, 1, 0.95f);
        ui.Rect(pause.cx + 0.005f * u, pause.cy - 0.018f * u, 0.011f * u, 0.036f * u, 1, 1, 1, 0.95f);
        const HudButton& buy = buttons[7];
        ui.Disc(buy.cx, buy.cy, buy.hw, 0.95f, 0.8f, 0.2f, 0.35f);
        Text(ui, "BUY", buy.cx, buy.cy - 0.008f * u, 0.0032f * u, 1, 1, 1, 1, 1.0f);
        if (g.NearbyCorpse()) {
            const HudButton& dr = buttons[13];
            const float pulse = g.Dragging() ? 0.8f : 0.5f + 0.15f * std::sin(g.Time() * 8.0f);
            ui.Disc(dr.cx, dr.cy, dr.hw, 0.75f, 0.12f, 0.10f, pulse);
            Text(ui, "DRAG", dr.cx, dr.cy - 0.008f * u, 0.0030f * u, 1, 1, 1, 1, 1.0f);
        }
        if (g.NearbyPickup()) {
            const HudButton& use = buttons[3];
            const float pulse = 0.55f + 0.2f * std::sin(g.Time() * 8.0f);
            ui.Disc(use.cx, use.cy, use.hw, 0.95f, 0.8f, 0.2f, pulse);
            Text(ui, "TAKE", use.cx, use.cy - 0.010f * u, 0.0036f * u, 1, 0, 0, 0, 1.0f, false);
            char buf[48];
            std::snprintf(buf, sizeof(buf), "%s", g.NearbyPickupName());
            Text(ui, buf, W * 0.5f, H * 0.70f, 0.0048f * u, 1, 1.0f, 0.9f, 0.4f, 1.0f);
        }
    }

    // ---- kill feed ----
    {
        float y = 0.06f * u;
        for (const FeedLine& f : g.Feed()) {
            if (f.life <= 0.0f) continue;
            Text(ui, f.text, W * 0.5f, y, 0.0038f * u, 1, 1.0f, 1.0f, 1.0f, std::min(1.0f, f.life));
            y += 0.055f * u;
        }
    }

    // ---- buy menu ----
    if (g.MenuOpen()) {
        const MenuLayout m = BuyMenuLayout(W, H);
        ui.Rect(0, 0, W, H, 0, 0, 0, 0.6f);
        ui.Rect(m.panel.x, m.panel.y, m.panel.w, m.panel.h, 0.08f, 0.09f, 0.11f, 0.95f);
        for (int i = 0; i < kMenuTabs; ++i) {
            const bool sel = g.MenuTab() == i;
            ui.Rect(m.tabs[i].x, m.tabs[i].y, m.tabs[i].w, m.tabs[i].h, sel ? 0.95f : 0.2f, sel ? 0.7f : 0.22f, sel ? 0.2f : 0.25f, 1.0f);
            Text(ui, BuyMenuTabName(i), m.tabs[i].x + m.tabs[i].w * 0.5f, m.tabs[i].y + 0.026f * u, 0.0042f * u, 1,
                 sel ? 0.0f : 1.0f, sel ? 0.0f : 1.0f, sel ? 0.0f : 1.0f, 1.0f, !sel);
        }
        ui.Rect(m.close.x, m.close.y, m.close.w, m.close.h, 0.7f, 0.2f, 0.2f, 1.0f);
        Text(ui, "X", m.close.x + m.close.w * 0.5f, m.close.y + 0.022f * u, 0.0062f * u, 1, 1, 1, 1, 1.0f);

        for (int i = 0; i < kMenuItems; ++i) {
            const int item = BuyMenuItem(g.MenuTab(), i);
            const MenuRect& r = m.items[i];
            if (item == -1) continue;
            const bool armor = item == kBuyArmor;
            const WeaponStats* ws = armor ? nullptr : &kWeaponStats[item];
            const int price = armor ? kArmorPrice : ws->price;
            const bool owned = ws && g.Owns(ws);
            const bool afford = g.Money() >= price && g.InBuyZone() && !owned && !(armor && g.Armor() >= 100);
            ui.Rect(r.x, r.y, r.w, r.h, afford ? 0.18f : 0.12f, afford ? 0.20f : 0.13f, afford ? 0.24f : 0.15f, 1.0f);
            const float k = afford ? 1.0f : 0.45f;
            Text(ui, armor ? "KEVLAR VEST" : g.WeaponName(*ws), r.x + 0.02f * u, r.y + 0.02f * u, 0.0050f * u, 0, k, k, k, 1.0f);
            char buf[64];
            if (armor) {
                std::snprintf(buf, sizeof(buf), "ABSORBS HALF OF DAMAGE");
                Text(ui, buf, r.x + 0.02f * u, r.y + 0.11f * u, 0.0034f * u, 0, 0.7f, 0.8f, 0.9f, 1.0f);
            } else {
                std::snprintf(buf, sizeof(buf), "DMG %d%s", ws->damage, ws->pellets > 1 ? " X PELLETS" : "");
                Text(ui, buf, r.x + 0.02f * u, r.y + 0.10f * u, 0.0034f * u, 0, 0.7f, 0.8f, 0.9f, 1.0f);
                std::snprintf(buf, sizeof(buf), "RATE %d  MAG %d", ws->rpm, ws->mag);
                Text(ui, buf, r.x + 0.02f * u, r.y + 0.15f * u, 0.0034f * u, 0, 0.7f, 0.8f, 0.9f, 1.0f);
            }
            std::snprintf(buf, sizeof(buf), owned ? "OWNED" : "$%d", price);
            Text(ui, buf, r.x + r.w - 0.02f * u, r.y + r.h - 0.07f * u, 0.0055f * u, 2, owned ? 0.4f : 1.0f * k,
                 owned ? 1.0f : 0.85f * k, owned ? 0.4f : 0.3f * k, 1.0f);
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "$%d", g.Money());
        Text(ui, buf, m.panel.x + 0.02f * u, m.panel.y + m.panel.h - 0.075f * u, 0.0065f * u, 0, 1.0f, 0.85f, 0.3f, 1.0f);
        if (!g.InBuyZone())
            Text(ui, "BUY ONLY IN THE SPAWN AREA", m.panel.x + m.panel.w - 0.02f * u, m.panel.y + m.panel.h - 0.065f * u, 0.0045f * u, 2, 1.0f, 0.4f, 0.3f, 1.0f);
    }

    // ---- bodycam overlay ----
    if (const char* said = g.Speech(); said && g.Screen() < 3) {  // the guard, subtitled
        char line[160];
        std::snprintf(line, sizeof(line), "ОХРАННИК: %s", said);
        int chars = 0;
        for (const char* p = line; *p; p += Utf8Len(static_cast<unsigned char>(*p))) ++chars;
        const float px = 0.0042f * u, tw = 6.0f * px * static_cast<float>(chars);
        ui.Rect(W * 0.5f - tw * 0.5f - 2.0f * px, H * 0.735f - 2.5f * px, tw + 4.0f * px, 12.0f * px, 0.0f, 0.0f, 0.0f, 0.5f);
        Text(ui, line, W * 0.5f, H * 0.735f, px, 1, 1.0f, 0.93f, 0.75f, 1.0f);
    }
    if (cfg.bodycam > 0 && g.Alive() && !g.Scoped() && g.Screen() < 3) {
        const bool drawn = !g.PostActive();  // the renderer's own lens replaces the painted-on imitation
        if (drawn) Vignette(ui, W, H, 0.0f, 0.0f, 0.0f, 0.75f);
        const bool blink = std::fmod(g.Time(), 1.2f) < 0.7f;
        const float bx = margin, by = H - 0.115f * u;
        if (blink) ui.Disc(bx + 0.012f * u, by + 0.014f * u, 0.011f * u, 0.95f, 0.1f, 0.1f, 0.95f);
        Text(ui, "REC", bx + 0.035f * u, by, 0.0038f * u, 0, 1, 1, 1, 0.9f);
        const int secs = static_cast<int>(g.Time());
        char tb[40];
        std::snprintf(tb, sizeof(tb), "CAM 01  %02d:%02d:%02d", secs / 3600, (secs / 60) % 60, secs % 60);
        Text(ui, tb, bx, by + 0.034f * u, 0.0030f * u, 0, 0.9f, 0.9f, 0.9f, 0.8f);
        if (cfg.bodycam >= 2) {
            // battery and signal indicator, top right
            const float tx = W - margin - 0.12f * u, ty = 0.03f * u;
            ui.Rect(tx, ty, 0.07f * u, 0.032f * u, 1, 1, 1, 0.8f);
            ui.Rect(tx + 0.004f * u, ty + 0.004f * u, 0.062f * u, 0.024f * u, 0, 0, 0, 0.85f);
            const float batt = std::clamp(0.85f - g.Time() * 0.0006f, 0.2f, 1.0f);
            ui.Rect(tx + 0.006f * u, ty + 0.006f * u, 0.058f * u * batt, 0.020f * u, batt > 0.3f ? 0.4f : 1.0f, batt > 0.3f ? 1.0f : 0.3f, 0.4f, 0.9f);
            ui.Rect(tx + 0.07f * u, ty + 0.009f * u, 0.005f * u, 0.014f * u, 1, 1, 1, 0.8f);
            for (int i = 0; i < 4; ++i) {
                const float hgt = (0.008f + 0.007f * static_cast<float>(i)) * u;
                ui.Rect(tx - 0.07f * u + static_cast<float>(i) * 0.012f * u, ty + 0.032f * u - hgt, 0.008f * u, hgt, 1, 1, 1, i < 3 ? 0.8f : 0.3f);
            }
            Text(ui, "TACTICAL UNIT 7", W - margin, H - 0.115f * u, 0.0030f * u, 2, 0.9f, 0.9f, 0.9f, 0.8f);
            Text(ui, "2026-12-24  HD 30FPS", W - margin, H - 0.082f * u, 0.0026f * u, 2, 0.8f, 0.8f, 0.8f, 0.7f);

            if (drawn) {
                // scanlines
                const float step = std::max(5.0f, 0.0065f * u);
                for (float y = 0; y < H; y += step) ui.Rect(0, y, W, step * 0.35f, 0, 0, 0, 0.10f);

                // film grain: bright and dark specks that change ~12 times a second
                const unsigned seed = static_cast<unsigned>(g.Time() * 12.0f);
                unsigned hsh = seed * 2654435761u + 12345u;
                for (int i = 0; i < 70; ++i) {
                    hsh = hsh * 1664525u + 1013904223u;
                    const float gx = static_cast<float>((hsh >> 8) & 0xFFFF) / 65535.0f * W;
                    hsh = hsh * 1664525u + 1013904223u;
                    const float gy = static_cast<float>((hsh >> 8) & 0xFFFF) / 65535.0f * H;
                    const float sz = (0.0025f + 0.003f * static_cast<float>((hsh >> 3) & 3)) * u;
                    const float v = (hsh & 1) ? 1.0f : 0.0f;
                    ui.Rect(gx, gy, sz, sz * 0.7f, v, v, v, 0.10f);
                }

                // slow rolling brightness band
                const float bandY = std::fmod(g.Time() * 0.06f, 1.4f) * H - 0.2f * H;
                ui.Rect(0, bandY, W, 0.10f * H, 1, 1, 1, 0.025f);

                // colour fringing at the edges, like a cheap wide lens
                const float fw = 0.035f * u;
                ui.Rect(0, 0, fw, H, 1.0f, 0.1f, 0.1f, 0.06f);
                ui.Rect(W - fw, 0, fw, H, 0.1f, 0.3f, 1.0f, 0.06f);

                // signal glitch right after being hit, or while badly hurt
                const float glitch = std::max(g.HurtFlash(), g.Health() < 30 ? 0.5f * (0.5f + 0.5f * std::sin(g.Time() * 23.0f)) * (std::fmod(g.Time(), 2.3f) < 0.35f ? 1.0f : 0.0f) : 0.0f);
                if (glitch > 0.15f) {
                    unsigned gh = seed * 747796405u + 2891336453u;
                    for (int i = 0; i < 5; ++i) {
                        gh = gh * 1664525u + 1013904223u;
                        const float gy = static_cast<float>((gh >> 8) & 0xFFFF) / 65535.0f * H;
                        gh = gh * 1664525u + 1013904223u;
                        const float gh2 = (0.01f + 0.04f * static_cast<float>((gh >> 8) & 0xFF) / 255.0f) * u;
                        const float off = (static_cast<float>((gh >> 4) & 0xFF) / 255.0f - 0.5f) * 0.06f * u;
                        ui.Rect(off, gy, W, gh2, 1.0f, 1.0f, 1.0f, 0.07f * std::min(1.0f, glitch * 2.0f));
                        ui.Rect(off * 1.7f, gy + gh2 * 0.4f, W, gh2 * 0.3f, 1.0f, 0.1f, 0.2f, 0.10f * std::min(1.0f, glitch * 2.0f));
                    }
                }
            }
        }
        const float c = 0.045f * u, t2 = 0.003f * u, m2 = 0.02f * u;
        const float cr[4][2] = {{m2, m2}, {W - m2 - c, m2}, {m2, H - m2 - t2}, {W - m2 - c, H - m2 - t2}};
        for (int i = 0; i < 4; ++i) {
            ui.Rect(cr[i][0], cr[i][1], c, t2, 1, 1, 1, 0.35f);
            const float vy = (i < 2) ? cr[i][1] : cr[i][1] - c + t2;
            const float vx = (i % 2 == 0) ? cr[i][0] : cr[i][0] + c - t2;
            ui.Rect(vx, vy, t2, c, 1, 1, 1, 0.35f);
        }
    }
    if (cfg.showFps) {
        char fb[48];  // the size the picture is drawn at, too: it tells a slow phone's story
        std::snprintf(fb, sizeof(fb), "FPS %d  %dX%d", static_cast<int>(g.Fps() + 0.5f), r.Width(), r.Height());
        Text(ui, fb, W * 0.5f, 0.012f * u, 0.0034f * u, 1, 0.6f, 1.0f, 0.6f, 0.9f);
    }

    // ---- pause menu and settings ----
    if (g.Screen() == 1 || g.Screen() == 3) {
        const int sc = g.Screen();
        const PauseLayout m = PauseMenuLayout(W, H);
        if (sc == 1) ui.Rect(0, 0, W, H, 0, 0, 0, 0.62f);
        else {
            Vignette(ui, W, H, 0.0f, 0.0f, 0.0f, 1.0f);
            ui.Rect(0, 0, W, H, 0, 0, 0, 0.35f);
            Text(ui, "TACTICAL FPS", W * 0.5f, 0.045f * u, 0.0125f * u, 1, 1.0f, 0.75f, 0.25f, 1.0f);
        }
        ui.Rect(m.panel.x, m.panel.y + (sc == 3 ? 0.06f * u : 0.0f), m.panel.w, m.panel.h - (sc == 3 ? 0.06f * u : 0.0f), 0.08f, 0.09f, 0.11f, 0.94f);
        if (sc == 1) Text(ui, "PAUSED", m.panel.x + m.panel.w * 0.5f, m.panel.y + 0.04f * u, 0.0085f * u, 1, 1, 1, 1, 1.0f);
        const int n = PauseButtonCount(sc);
        for (int i = 0; i < n; ++i) {
            const MenuRect& b = m.buttons[i];
            const bool danger = (sc == 1 && i == 4) || (sc == 3 && i == 3);
            const bool primary = (sc == 3 && i == 0);
            ui.Rect(b.x, b.y, b.w, b.h, danger ? 0.45f : (primary ? 0.85f : 0.20f), danger ? 0.16f : (primary ? 0.60f : 0.23f), danger ? 0.16f : (primary ? 0.15f : 0.27f), 1.0f);
            Text(ui, PauseButtonName(i, sc), b.x + b.w * 0.5f, b.y + b.h * 0.5f - 0.015f * u, 0.0055f * u, 1, primary ? 0 : 1, primary ? 0 : 1, primary ? 0 : 1, 1.0f);
        }
    } else if (g.Screen() == 4) {
        const SettingsLayout m = SettingsMenuLayout(W, H);
        ui.Rect(0, 0, W, H, 0, 0, 0, 0.72f);
        ui.Rect(m.panel.x, m.panel.y, m.panel.w, m.panel.h, 0.08f, 0.09f, 0.11f, 0.97f);
        Text(ui, "HOW TO PLAY", m.panel.x + 0.03f * u, m.panel.y + 0.04f * u, 0.0075f * u, 0, 1, 1, 1, 1.0f);
        ui.Rect(m.back.x, m.back.y, m.back.w, m.back.h, 0.95f, 0.7f, 0.2f, 1.0f);
        Text(ui, "BACK", m.back.x + m.back.w * 0.5f, m.back.y + 0.025f * u, 0.0050f * u, 1, 0, 0, 0, 1.0f, false);
        static const char* lines[] = {
            "LEFT STICK - MOVE.  DRAG ON THE RIGHT SIDE - LOOK.",
            "FIRE - SHOOT (DRAG ON IT TO AIM WHILE SHOOTING).",
            "AIM - ZOOM IN. YOU CAN SHOOT WHILE AIMING. DOUBLE TAP ON THE RIGHT SIDE ALSO AIMS.",
            "CROUCH - LESS RECOIL AND SPREAD, SLOWER MOVEMENT, HARDER TO HIT.",
            "JUMP / RELOAD / USE - CLIMB, RELOAD, INTERACT. SLOTS ON TOP - SWITCH WEAPON.",
            "BUY - OPEN THE SHOP IN THE SPAWN AREA. ARMOR AND WEAPONS COST MONEY.",
            "AIM FOR THE HEAD. SHOTGUNS AND SNIPERS CAN TEAR LIMBS OFF.",
            "SETTINGS HAVE BLOOD, BODYCAM, RAY TRACING AND BUTTON SIZE OPTIONS.",
        };
        for (int i = 0; i < 8; ++i)
            Text(ui, lines[i], m.panel.x + 0.04f * u, m.panel.y + 0.16f * u + static_cast<float>(i) * 0.088f * u, 0.0034f * u, 0, 0.92f, 0.92f, 0.92f, 1.0f);
    } else if (g.Screen() == 2) {
        const SettingsLayout m = SettingsMenuLayout(W, H);
        ui.Rect(0, 0, W, H, 0, 0, 0, 0.7f);
        ui.Rect(m.panel.x, m.panel.y, m.panel.w, m.panel.h, 0.08f, 0.09f, 0.11f, 0.97f);
        Text(ui, "SETTINGS", m.panel.x + 0.03f * u, m.panel.y + 0.04f * u, 0.0075f * u, 0, 1, 1, 1, 1.0f);
        ui.Rect(m.back.x, m.back.y, m.back.w, m.back.h, 0.95f, 0.7f, 0.2f, 1.0f);
        Text(ui, "BACK", m.back.x + m.back.w * 0.5f, m.back.y + 0.025f * u, 0.0050f * u, 1, 0, 0, 0, 1.0f, false);
        for (int i = 0; i < kSettingRows; ++i) {
            const MenuRect& row = m.row[i];
            ui.Rect(row.x, row.y, row.w, row.h, 0.14f, 0.16f, 0.19f, 1.0f);
            Text(ui, SettingName(i), row.x + 0.015f * u, row.y + 0.028f * u, 0.0032f * u, 0, 0.9f, 0.9f, 0.9f, 1.0f);
            ui.Rect(m.minus[i].x, m.minus[i].y, m.minus[i].w, m.minus[i].h, 0.25f, 0.28f, 0.33f, 1.0f);
            ui.Rect(m.plus[i].x, m.plus[i].y, m.plus[i].w, m.plus[i].h, 0.25f, 0.28f, 0.33f, 1.0f);
            Text(ui, "-", m.minus[i].x + m.minus[i].w * 0.5f, m.minus[i].y + 0.018f * u, 0.0055f * u, 1, 1, 1, 1, 1.0f);
            Text(ui, "+", m.plus[i].x + m.plus[i].w * 0.5f, m.plus[i].y + 0.018f * u, 0.0055f * u, 1, 1, 1, 1, 1.0f);
            char vb[24];
            SettingValue(cfg, i, vb, sizeof(vb));
            Text(ui, vb, (m.minus[i].x + m.minus[i].w + m.plus[i].x) * 0.5f, row.y + 0.028f * u, 0.0033f * u, 1, 1.0f, 0.85f, 0.3f, 1.0f);
        }
    }

    // ---- death overlay ----
    if (!g.Alive()) {
        ui.Rect(0, 0, W, H, 0.25f, 0.0f, 0.0f, 0.60f);
        Vignette(ui, W, H, 0.0f, 0.0f, 0.0f, 1.0f);
        Text(ui, "YOU DIED", W * 0.5f, H * 0.42f, 0.014f * u, 1, 1.0f, 0.3f, 0.25f, 1.0f);
    }
}

}  // namespace game
