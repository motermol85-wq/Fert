#pragma once
// Procedural humanoid made of oriented boxes, posed with simple inverse kinematics (walk cycle, rifle hold).
// Local space: feet at the origin, facing +Z, +Y up. Used for drawing and for locating bullet wounds.
#include <vector>

#include "game/Math.h"

namespace game {

using render::Float3;
using render::Mat4;

enum BotSeg { kSegTorso = 0, kSegHead, kSegThighL, kSegShinL, kSegThighR, kSegShinR, kSegArmUL, kSegArmFL, kSegArmUR, kSegArmFR, kSegPelvis, kSegGear };

struct BotPoseIn {
    float phase = 0;   // walk cycle, radians
    float speed = 0;   // m/s
    float aim = 0;     // 0 rifle low, 1 rifle shouldered
    float flinch = 0;  // 0..1 right after being hit
    int team = 0;      // 0 terrorist look, 1 special forces look
    bool lod = false;  // far away: fewer boxes
    float death = 0;     // 0 alive .. 1 lying on the ground: knees buckle, the body goes limp and drops
    float deathDir = 1;  // +1 falls forward onto the chest, -1 onto the back
    float crouch = 0;    // 0 standing .. 1 low crouch
    int grab = 0;        // 0 none, 1 neck (both hands), 2 wounded arm, 3 wounded leg, 4 belly
    int grabSide = 1;    // which side the wounded arm / leg is on (-1 left, +1 right)
    float grabAmt = 0;   // 0..1 how far the hands have moved to the wound
    float writhe = 0;    // 0..1 amplitude of twitching limbs while lying down
    float writhePhase = 0;
    float sit = 0;       // 0..1 slumped sitting against a wall behind it (legs out in front) instead of lying flat
};

struct BotBox {
    Mat4 world;
    Float3 color;
    int seg = 0;
    Float3 center{};
    Float3 ax[3]{};   // unit axes of the box
    Float3 half{};
    bool wound = false;  // blood patch, drawn in the blood colour
};

struct BotRig {
    std::vector<BotBox> boxes;
    Mat4 gun;  // weapon origin (the right hand on the grip), bot-local
    Mat4 neck; // torso frame: its +Y is up the spine, neck top is at (0, 0.575, 0) in it
};

void BuildBot(const BotPoseIn& in, BotRig& out);

// Box matrix for a limb between two points (w x d cross-section), usable with any parent frame.
Mat4 LimbMatrix(Float3 p0, Float3 p1, float w, float d, Float3 hint);

// Nearest box to a bot-local point. `unit` is the point in the box's own [-0.5, 0.5] coordinates.
bool LocateOnBot(const BotRig& rig, Float3 p, int& boxIndex, Float3& unit);

}  // namespace game
