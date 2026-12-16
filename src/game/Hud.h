#pragma once
// Touch layout, bitmap text and the in-game HUD. Everything is drawn with flat 2D rectangles.
#include <array>

#include "render/IRenderer.h"

namespace game {

class Game;

enum class Btn { Fire, Jump, Reload, Use, Slot0, Slot1, Slot2, Count };
constexpr int kBtnCount = static_cast<int>(Btn::Count);

struct HudButton {
    Btn id;
    float cx, cy, hw, hh;  // centre and half size in screen pixels
    bool round;
};

// Layout in screen pixels (touch coordinates). u = screen height.
std::array<HudButton, kBtnCount> HudButtons(float screenW, float screenH);
bool HitButton(const HudButton& b, float x, float y, float slop = 1.0f);

// Draws one frame of HUD. `screenW/H` are in the same pixel space as the touch layout.
void DrawHud(render::IRenderer& r, const Game& g, float screenW, float screenH);

}  // namespace game
