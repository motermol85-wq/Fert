#pragma once
// Walkable grid of the map and A* routes over it, for the bots.
#include <cstdint>
#include <vector>

#include "game/Physics.h"

namespace game {

class NavGrid {
public:
    static constexpr float kCell = 0.5f;

    void Build(const std::vector<Aabb>& solids, float minX, float maxX, float minZ, float maxZ);
    bool Ready() const { return w_ > 0; }
    // closes everything below this z: no way point and no route goes there
    void Forbid(float belowZ);
    bool Walkable(float x, float z) const;
    // a straight walk from a to b stays on walkable ground
    bool Straight(Float3 a, Float3 b) const;
    // way points from `from` to `to` (or to the closest walkable spot); false when there is no way
    bool FindPath(Float3 from, Float3 to, std::vector<Float3>& out);

private:
    int Index(float x, float z) const;  // -1 outside
    Float3 Centre(int cell) const;
    int NearestOpen(float x, float z) const;

    float minX_ = 0, minZ_ = 0;
    int w_ = 0, h_ = 0;
    std::vector<uint8_t> cost_;  // 0 blocked, 1 open, more next to walls
    // search scratch, reused between calls
    std::vector<float> g_;
    std::vector<int> from_;
    std::vector<uint32_t> seen_;
    std::vector<std::pair<float, int>> heap_;
    uint32_t stamp_ = 0;
};

}  // namespace game
