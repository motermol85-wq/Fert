#pragma once
// Procedural meshes for open wounds.
#include <cstdint>
#include <vector>

#include "render/IRenderer.h"

namespace game {

// Vertex colour indices of the gore meshes (surface kSurfGore).
enum GoreMat { kGoreDeep = 0, kGoreMeat = 1, kGoreFlesh = 2, kGorePale = 3, kGoreBone = 4, kGoreSkin = 5, kGoreCover = 6, kGoreClot = 7 };

// A head laid open on one side. Local frame: the face of the head is the square [-0.5, 0.5] in x/y,
// z = 0 is the cut inside the skull and z = 1 the original surface. Faceted flesh, a torn ragged rim
// (skin colour 5 / cover colour 6 outside), bone shards.
void BuildHeadGash(uint32_t seed, std::vector<render::MeshVertex>& verts, std::vector<uint32_t>& indices);

// Half a brain, folds and grooves. Local frame: flat on x = 0, bulging toward +x, about [-1, 1] in y and z.
void BuildHalfBrain(std::vector<render::MeshVertex>& verts, std::vector<uint32_t>& indices);

}  // namespace game
