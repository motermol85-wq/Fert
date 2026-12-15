#include "render/RendererFactory.h"

#include "core/Log.h"

#if defined(_WIN32)
#include "render/d3d11/D3D11Renderer.h"
#endif
#if defined(__ANDROID__)
#include "render/gles/GLESRenderer.h"
#endif

namespace render {

Backend DefaultBackend() {
#if defined(__ANDROID__)
    return Backend::GLES3;  // Vulkan backend comes later (stage 13); GLES3 runs on every Android 8+ phone
#else
    return Backend::D3D11;
#endif
}

std::unique_ptr<IRenderer> CreateRenderer(Backend backend) {
    switch (backend) {
#if defined(_WIN32)
        case Backend::D3D11:
            return std::make_unique<D3D11Renderer>();
#endif
#if defined(__ANDROID__)
        case Backend::GLES3:
            return std::make_unique<GLESRenderer>();
#endif
        default:
            break;
    }
    core::Log("Renderer backend '%s' is not available in this build", BackendName(backend));
    return nullptr;
}

}  // namespace render
