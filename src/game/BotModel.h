#pragma once
// Procedural humanoid made of oriented boxes, posed with simple inverse kinematics (walk cycle, rifle hold).
// Local space: feet at the origin, facing +Z, +Y up. Used for drawing and for locating bullet wounds.
#include <vector>

#include "game/Math.h"
#include "game/Physics.h"

namespace game {

using render::Float3;
using render::Mat4;

enum BotSeg { kSegTorso = 0, kSegHead, kSegThighL, kSegShinL, kSegThighR, kSegShinR, kSegArmUL, kSegArmFL, kSegArmUR, kSegArmFR, kSegPelvis, kSegGear };

struct BotPoseIn {
    float phase = 0;   // walk cycle, radians
    float speed = 0;   // m/s
    float aim = 0;     // 0 rifle low, 1 rifle shouldered
    float flinch = 0;  // 0..1 right after being hit
    int team = 0;      // 0 terrorist look, 1 special forces look, 2 the security guard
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
    bool backOpen = false;  // the back is blown open: no back plate or pack, the spine is drawn there
    // the guard (all 0..1 except `plead`, which is a running time in seconds)
    float chair = 0;  // sitting on a chair with the hands on the keyboard
    float hands = 0;  // hands up, open
    float kneel = 0;  // down on both knees
    float plead = 0;  // drives the trembling, the bowing and the shaking head
    float talk = 0;   // mouth open
};

struct BotBox {
    Mat4 world;
    Float3 color;
    int seg = 0;
    Float3 center{};
    Float3 ax[3]{};   // unit axes of the box
    Float3 half{};
    bool wound = false;  // blood patch, drawn in the blood colour
    int bone = 0;        // skeleton bone the box hangs on (see kBone*)
    render::BoxShape shape = render::BoxShape::Cube;
    bool detail = false;  // small trim: never carries a wound and is left out far away
    bool helmet = false;  // goes with the helmet when that is knocked off
    int eye = 0;          // 1 / 2: white of the left / right eye; 3 / 4: its iris and pupil
};

enum Joint { kJPelvis, kJChest, kJHead, kJShL, kJShR, kJElL, kJElR, kJHaL, kJHaR, kJHipL, kJHipR, kJKnL, kJKnR, kJAnL, kJAnR, kJointCount };
enum Bone { kBonePelvis, kBoneTorso, kBoneHead, kBoneUaL, kBoneFaL, kBoneUaR, kBoneFaR, kBoneThL, kBoneShinL, kBoneThR, kBoneShinR, kBoneCount };

struct BotRig {
    std::vector<BotBox> boxes;
    Mat4 gun;  // weapon origin (the right hand on the grip), bot-local
    Mat4 neck; // torso frame: its +Y is up the spine, neck top is at (0, 0.575, 0) in it
    Float3 joint[kJointCount]{};
};

// Physics body of a dead bot: point masses (world space) tied by sticks, colliding with the floor and the map.
struct Ragdoll {
    bool on = false;
    BotPoseIn pose;                 // pose at the moment of death; the boxes are skinned from it
    Float3 p[kJointCount]{}, q[kJointCount]{};  // current and previous positions
    Float3 prev[kJointCount]{};     // positions one physics step ago, drawn in between
    float acc = 0;                  // time not yet simulated (the physics always steps 1/64 s)
    float len[40]{};                // rest length of each stick
    float still = 0;                // time at rest; asleep after a while
};

// How a figure moves at a given speed: walking keeps a foot down, running has both in the air between steps.
struct Gait {
    float run = 0;     // 0 walk .. 1 run
    float stance = 0;  // share of the cycle a foot stays on the ground
    float amp = 0;     // how far a foot travels in front of and behind the hip, m
    float lift = 0;    // how high a swinging foot rises, m
    float rate = 0;    // cycles (two steps) per second; a planted foot then moves back exactly as fast as the body goes on
};
Gait GaitOf(float speed, float crouch);

// The white of an eye (side 0 left, 1 right) in the rig, or null (far away the face is not built).
const BotBox* EyeOf(const BotRig& rig, int side);
// Where an eye that has come out hangs, measured from its socket: down under its own weight, never back into the head.
Float3 EyeHang(Float3 facing);

// How much a Taper or Chest box is narrowed at the box-local point u (each in [-0.5, 0.5]).
float ShapeNarrow(render::BoxShape shape, const float u[3]);

// Starts the ragdoll from `rig` (bot-local, posed by r.pose) placed by `place`.
void StartRagdoll(Ragdoll& r, const BotRig& rig, const Mat4& place);
void StepRagdoll(Ragdoll& r, const std::vector<Aabb>& solids, float dt);
// Adds velocity (m/s) to the joints near `at`, a bit to all the others.
void PushRagdoll(Ragdoll& r, Float3 at, Float3 vel, float dt);
// Moves every box of `rig` (bot-local) to where the ragdoll's bones are; `place` is the bot's current placement.
void ApplyRagdoll(const Ragdoll& r, const Mat4& place, BotRig& rig);

void BuildBot(const BotPoseIn& in, BotRig& out);

// Box matrix for a limb between two points (w x d cross-section), usable with any parent frame.
Mat4 LimbMatrix(Float3 p0, Float3 p1, float w, float d, Float3 hint);

// First box a bot-local ray meets (gear excluded). `unit` as in LocateOnBot.
bool CastOnBot(const BotRig& rig, Float3 origin, Float3 dir, int& boxIndex, Float3& unit);

// Nearest box to a bot-local point. `unit` is the point in the box's own [-0.5, 0.5] coordinates.
bool LocateOnBot(const BotRig& rig, Float3 p, int& boxIndex, Float3& unit);

}  // namespace game
