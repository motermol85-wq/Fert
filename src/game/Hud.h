#pragma once
// Touch layout, bitmap text and the in-game HUD. Everything is drawn with flat 2D rectangles.
#include <array>

#include "render/IRenderer.h"

namespace game {

class Game;

enum class Btn { Fire, Jump, Reload, Use, Slot0, Slot1, Slot2, Buy, Count };
constexpr int kBtnCount = static_cast<int>(Btn::Count);

struct HudButton {
    Btn id;
    float cx, cy, hw, hh;  // centre and half size in screen pixels
    bool round;
};

// Layout in screen pixels (touch coordinates). u = screen height.
std::array<HudButton, kBtnCount> HudButtons(float screenW, float screenH);
bool HitButton(const HudButton& b, float x, float y, float slop = 1.0f);

// Buy menu (opened with the BUY button).
struct MenuRect {
    float x, y, w, h;
    bool Hit(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};
constexpr int kMenuTabs = 5;
constexpr int kMenuItems = 6;
struct MenuLayout {
    MenuRect panel, close, tabs[kMenuTabs], items[kMenuItems];
};
MenuLayout BuyMenuLayout(float screenW, float screenH);
// Weapon (index into kWeaponStats), game::kBuyArmor, or -1 for an empty cell.
int BuyMenuItem(int tab, int cell);
const char* BuyMenuTabName(int tab);

// Draws one frame of HUD. `screenW/H` are in the same pixel space as the touch layout.
void DrawHud(render::IRenderer& r, const Game& g, float screenW, float screenH);

}  // namespace game
