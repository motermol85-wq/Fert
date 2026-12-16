#pragma once
// Reader for the compact .wmesh files written by tools/weaponlib.py (export_wmesh).
#include <cstdint>
#include <cstring>
#include <vector>

#include "render/IRenderer.h"

namespace game {

struct WeaponMesh {
    std::vector<render::MeshVertex> vertices;
    std::vector<uint32_t> indices;
    render::Float3 colors[3]{};  // metal, body, accent (sRGB)
    render::Float3 muzzle{0, 0.04f, 0.5f};
    render::Float3 ejector{-0.02f, 0.05f, 0.0f};
};

inline bool ParseWeaponMesh(const uint8_t* d, size_t size, WeaponMesh& out) {
    if (size < 52 || std::memcmp(d, "WMS1", 4) != 0) return false;
    uint32_t nv, ni, ns;
    std::memcpy(&nv, d + 4, 4);
    std::memcpy(&ni, d + 8, 4);
    std::memcpy(&ns, d + 12, 4);
    const size_t need = 16 + 36 + static_cast<size_t>(nv) * 28 + static_cast<size_t>(ni) * 4 + static_cast<size_t>(ns) * 20;
    if (nv == 0 || nv > 65535 || ni == 0 || ni % 3 != 0 || ns > 16 || size < need) return false;

    size_t off = 16;
    for (auto& c : out.colors) {
        std::memcpy(&c, d + off, 12);
        off += 12;
    }
    out.vertices.resize(nv);
    std::memcpy(out.vertices.data(), d + off, static_cast<size_t>(nv) * 28);
    off += static_cast<size_t>(nv) * 28;
    out.indices.resize(ni);
    std::memcpy(out.indices.data(), d + off, static_cast<size_t>(ni) * 4);
    off += static_cast<size_t>(ni) * 4;
    for (uint32_t k = 0; k < ni; ++k)
        if (out.indices[k] >= nv) return false;
    for (uint32_t s = 0; s < ns; ++s) {
        char name[9] = {};
        float p[3];
        std::memcpy(name, d + off, 8);
        std::memcpy(p, d + off + 8, 12);
        off += 20;
        if (std::strcmp(name, "muzzle") == 0) out.muzzle = {p[0], p[1], p[2]};
        if (std::strcmp(name, "ejector") == 0) out.ejector = {p[0], p[1], p[2]};
    }
    return true;
}

}  // namespace game
