#pragma once
// Level data. "Harbor Yard" is built from axis-aligned boxes, so collision, rendering and the minimap
// all use the same list.
#include <vector>

#include "game/Physics.h"

namespace game {

struct MapBox {
    Aabb b;
    Float3 color;
    bool solid = true;   // false: flat marker painted on the floor
    bool grid = false;
};

struct PatrolPath {
    std::vector<Float3> points;
};

struct Map {
    std::vector<MapBox> boxes;
    std::vector<Aabb> solids;  // filled by Finish()
    Float3 spawn{0, 0, -27};
    float spawnYaw = 0.0f;
    std::vector<Float3> pickupSpots;
    std::vector<PatrolPath> patrols;
    Float3 siteA{-26, 0, 18}, siteB{28, 0, 18};
    float minX = -41, maxX = 41, minZ = -31, maxZ = 31;

    void Finish() {
        solids.clear();
        for (const MapBox& m : boxes)
            if (m.solid) solids.push_back(m.b);
    }
};

Map BuildHarborYard();

}  // namespace game
