#pragma once
#include <memory>

#include "render/IRenderer.h"

namespace render {

// Returns nullptr (and logs why) when the backend is not available in this build.
std::unique_ptr<IRenderer> CreateRenderer(Backend backend);

// Backend used by default on the current platform.
Backend DefaultBackend();

}  // namespace render
