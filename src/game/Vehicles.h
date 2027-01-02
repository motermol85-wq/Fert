#pragma once
// Parked vehicles as smooth meshes: lofted bodywork, round wheels, glass and lamps.
// Their collision stays a couple of plain (invisible) blocks in the map.
#include <cstdint>
#include <vector>

#include "game/Map.h"
#include "render/IRenderer.h"

namespace game {

// Mesh space: the vehicle faces +z, stands on y = 0, centred in x and z.
// Vertex material: 0 paint, 1 bright metal, 2 red lens, 3 rubber / black plastic, 4 glass,
// 5 headlamp lens, 6 amber lens, 7 the see-through windows of a cab, 8..15 its inside trim, 16 panel gaps.
constexpr int kVehicleGlass = 7;
constexpr int kVehicleShut = 16;  // the shaded gap between two body panels (paint, drawn darker)
void BuildVehicle(VehicleKind kind, std::vector<render::MeshVertex>& vertices, std::vector<uint32_t>& indices);
// Moves the window panes out of a vehicle mesh: they are drawn last, see-through.
void SplitVehicleGlass(std::vector<render::MeshVertex>& vertices, std::vector<uint32_t>& indices,
                       std::vector<render::MeshVertex>& glassVertices, std::vector<uint32_t>& glassIndices);

}  // namespace game
