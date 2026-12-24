#pragma once
// Turns the level boxes into a few merged meshes and bakes their lighting once:
// ray traced sun shadows, ambient occlusion and the lamps, stored in one lightmap atlas.
#include <cstdint>
#include <vector>

#include "game/Map.h"
#include "render/IRenderer.h"

namespace game {

struct LevelBatch {
    Float3 color{};
    int surface = 0;
    std::vector<render::MeshVertex> vertices;  // mat = lightmap texel (u + 2048 * v)
    std::vector<uint32_t> indices;
};

struct LevelGeometry {
    std::vector<LevelBatch> batches;
    std::vector<uint8_t> lightmap;  // RGBA8: sun visibility, ambient occlusion, lamp light
    int width = 0, height = 0;
};

// The boxes that throw shadows, for lighting moving objects the same way the yard was baked.
std::vector<Aabb> SunBlockers(const Map& map);
// 0..1: how much of the sun reaches point `p`.
float SunVisibility(const std::vector<Aabb>& blockers, const Float3& p);

// density: lightmap texels per metre (lowered automatically if the atlas would overflow).
LevelGeometry BuildLevelGeometry(const Map& map, float density = 7.0f);

}  // namespace game
