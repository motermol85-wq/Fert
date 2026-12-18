// Renders the real game through the real GLES renderer on Mesa llvmpipe and writes PPM screenshots.
//   shot <assets/runtime> <outdir> [W H]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "game/Game.h"
#include "render/gles/GLESRenderer.h"

extern int g_shim_w, g_shim_h;

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    const std::string assets = argv[1], out = argv[2];
    const int W = argc > 3 ? std::atoi(argv[3]) : 1280, H = argc > 4 ? std::atoi(argv[4]) : 576;
    g_shim_w = W;
    g_shim_h = H;
    render::GLESRenderer r;
    render::NativeWindow nw;
    nw.handle = reinterpret_cast<void*>(1);
    if (!r.Init(nw, W, H, false)) { std::puts("renderer init failed"); return 1; }
    game::Game g;
    g.AttachRenderer(r, [&](const std::string& p, std::vector<uint8_t>& o) {
        std::ifstream f(assets + "/" + p, std::ios::binary);
        if (!f) return false;
        o.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        return true;
    });
    struct Shot { const char* name; float x, z, yaw, pitch; };
    const Shot shots[] = {
        {"spawn", -2, -26, 0.0f, 0.0f},        {"armory", -6, -19, 0.35f, -0.08f},
        {"mid", 0, -12, 0.0f, 0.0f},           {"midL", -14, -10, 0.9f, 0.0f},
        {"siteA", -26, 8, -0.5f, 0.0f},        {"siteB", 28, 6, 0.6f, 0.0f},
        {"ware", 0, 14, 0.0f, 0.0f},           {"wareIn", 0, 18, 0.2f, -0.05f},
        {"plat", 24, -4, 1.5708f, 0.0f},       {"north", 0, 4, 3.14159f, 0.0f},
    };
    const char* only = std::getenv("SHOTS");  // comma separated names, default all
    for (const Shot& s : shots) {
        if (only && !std::strstr(only, s.name)) continue;
        game::Body& b = g.TestBody();
        b.x = s.x; b.y = 0; b.z = s.z; b.vy = 0;
        g.TestSetView(s.yaw, s.pitch);
        g.TestSnapEye();
        game::InputState in;
        for (int i = 0; i < 12; ++i) { game::InputState c = in; g.Update(1.0f / 64.0f, c); }
        g.TestSnapEye();
        g.Render(r, static_cast<float>(W), static_cast<float>(H));
        std::vector<unsigned char> px(static_cast<size_t>(W) * H * 4);
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        const std::string path = out + "/" + s.name + ".ppm";
        std::ofstream f(path, std::ios::binary);
        f << "P6\n" << W << " " << H << "\n255\n";
        for (int y = H - 1; y >= 0; --y)
            for (int x = 0; x < W; ++x) f.write(reinterpret_cast<const char*>(&px[(static_cast<size_t>(y) * W + x) * 4]), 3);
        std::printf("wrote %s\n", path.c_str());
    }
    return 0;
}
