#pragma once
// Level data. "Harbor Yard" is built from axis-aligned boxes, so collision, rendering and the minimap
// all use the same list.
#include <array>
#include <vector>

#include "game/Physics.h"

namespace game {

// How a box is drawn. Collision is always the box itself.
enum class Shape : uint8_t {
    Box,
    Round,    // a drum, pipe or post inside the box, turned about `axis`
    Soft,     // well rounded edges (sandbags, cushions)
    Barrier,  // the sloped cross section of a road barrier, along the longer side
};

struct MapBox {
    Aabb b;
    Float3 color;
    bool solid = true;   // false: flat marker painted on the floor
    bool grid = false;   // panel lines and grit in the shader
    bool detail = false; // decoration only: no collision, not on the minimap
    int surface = 0;     // render::Surface: which procedural material the shader draws
    bool glow = false;   // lamp glass: lights itself and casts no shadow
    bool invisible = false;  // collision only, never drawn
    bool shades = false;     // invisible, but still throws the baked shadow of what stands there
    Shape shape = Shape::Box;
    uint8_t axis = 1;        // Round: 0 = x, 1 = y (upright), 2 = z
    float bevel = 0.0f;      // Round: rim chamfer; Soft: edge radius (metres)
    float hole = 0.0f;       // Round: inner radius as a share of the outer one (tyres, pipes); below 0 = no ends at all
                             // (hoops and collars). Soft: above 0 = the underside is never seen
    float taper = 1.0f;      // Round: radius at the far end as a share of the near one (cones)
};

// A baked point light (wall lamps, warehouse ceiling).
struct Lamp {
    Float3 pos;
    float radius;
    float power;
};

// A sun beam through a roof gap: a sheet `sheetLen` long (along X) and `width` wide, starting at `top`.
struct Shaft {
    Float3 top;
    float sheetLen;
    float width;
};

struct PatrolPath {
    std::vector<Float3> points;
};

// A printed sheet or metal sign on a wall (drawn by Posters.cpp).
struct Poster {
    Float3 pos;    // middle of the top edge, on the wall face
    float yaw;     // the way it faces
    float w, h;
    Float3 paper, ink, accent;
    const char* text;  // UTF-8, lines separated by '\n', the first is the headline
    bool loose;        // paper that moves in the wind
};

enum class VehicleKind { Sedan, Hatchback, Truck, Forklift };

// A parked vehicle: the mesh from Vehicles.cpp; its collision is in Map::boxes.
struct Vehicle {
    VehicleKind kind;
    Float3 pos;  // middle, on the ground
    float yaw;   // the way its nose points
    Float3 paint;
};

// Behind the divider wall is the player's spawn yard: the shop works there, and bots neither walk into it
// nor see or shoot anyone standing in it.
constexpr float kSpawnEdge = -15.5f;  // the painted line in the doorways
constexpr float kBotMinZ = -14.6f;    // the closest to it a bot walks: just clear of the wall

inline void MakeRound(MapBox& b, int axis = 1, float bevel = 0.02f, float hole = 0.0f, float taper = 1.0f) {
    b.shape = Shape::Round;
    b.axis = static_cast<uint8_t>(axis);
    b.bevel = bevel;
    b.hole = hole;
    b.taper = taper;
}
inline void MakeSoft(MapBox& b, float radius) {
    b.shape = Shape::Soft;
    b.bevel = radius;
}

// The guard's booth: where he sits, where he drops to his knees, and the monitor on his desk.
struct GuardPost {
    bool on = false;
    Float3 seat{}, yield{};
    float seatYaw = 0;
    Float3 screen{}, screenR{}, screenU{};  // middle of the picture and half-extents (viewer's right, up)
    std::array<float, 4> room{};            // minX, minZ, maxX, maxZ
};

// A security camera whose picture the monitor shows.
struct SecurityCamera {
    Float3 pos, look;
    const char* label;  // UTF-8
};

struct Map {
    size_t v4Start = 0;  // first box added in the v4 pass (used by the overlap test)
    std::vector<MapBox> boxes;
    std::vector<Aabb> solids;  // filled by Finish()
    Float3 spawn{0, 0, -27};
    float spawnYaw = 0.0f;
    std::vector<Float3> pickupSpots;
    std::vector<PatrolPath> patrols;
    std::vector<Shaft> shafts;
    std::vector<Lamp> lamps;
    GuardPost guard;
    std::vector<SecurityCamera> cameras;
    std::vector<Poster> posters;
    std::vector<Vehicle> vehicles;
    std::vector<std::array<float, 4>> interiors;  // roofed regions: minX, minZ, maxX, maxZ
    Float3 siteA{-26, 0, 18}, siteB{28, 0, 18};
    float minX = -41, maxX = 41, minZ = -31, maxZ = 31;

    void Finish() {
        solids.clear();
        for (const MapBox& m : boxes)
            if (m.solid) solids.push_back(m.b);
    }
};

Map BuildHarborYard();

// Decoration pass (MapDetail.cpp): pipes, wire, shelves, debris, the skyline, and the surface of every box.
void DressYard(Map& m);

}  // namespace game
