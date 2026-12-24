#pragma once
// Level data. "Harbor Yard" is built from axis-aligned boxes, so collision, rendering and the minimap
// all use the same list.
#include <array>
#include <vector>

#include "game/Physics.h"

namespace game {

struct MapBox {
    Aabb b;
    Float3 color;
    bool solid = true;   // false: flat marker painted on the floor
    bool grid = false;   // panel lines and grit in the shader
    bool detail = false; // decoration only: no collision, not on the minimap
    int surface = 0;     // render::Surface: which procedural material the shader draws
    bool glow = false;   // lamp glass: lights itself and casts no shadow
    bool invisible = false;  // collision only, never drawn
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
