#pragma once
// Paper notices and signs on the walls with real lettering. Loose sheets are subdivided so the
// vertex shader can let them flutter in the wind.
#include <cstdint>
#include <vector>

#include "game/Map.h"
#include "render/IRenderer.h"

namespace game {

// The sheet in its own space: x across (+x is the reader's left), y from 0 at the top to -h, +z out of
// the wall. Vertex material 0 = paper, 1 = ink, 2 = tape / headline accent.
void BuildPoster(const Poster& p, std::vector<render::MeshVertex>& vertices, std::vector<uint32_t>& indices);

}  // namespace game
