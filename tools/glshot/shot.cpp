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
    const bool maxq = std::getenv("MAXQ") != nullptr;  // every graphics setting on its highest
    auto apply = [&](game::Game& gm) {
        if (!maxq) return;
        gm.Cfg().quality = 2; gm.Cfg().rt = 2; gm.Cfg().shadows = true; gm.Cfg().bodycam = 2;
    };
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
    apply(g);
    if (const char* views = std::getenv("VIEWS")) {  // free camera: "name,x,y,z,yaw,pitch;..."
        std::string all(views);
        size_t at = 0;
        game::InputState in;
        in.flyEdge = true;
        g.Update(1.0f / 64.0f, in);
        in.flyEdge = false;
        while (at < all.size()) {
            const size_t end = all.find(';', at) == std::string::npos ? all.size() : all.find(';', at);
            char name[64];
            float x, y, z, yaw, pitch;
            if (std::sscanf(all.substr(at, end - at).c_str(), "%63[^,],%f,%f,%f,%f,%f", name, &x, &y, &z, &yaw, &pitch) == 6) {
                game::Body& b = g.TestBody();
                b.x = x; b.y = y - 1.65f; b.z = z; b.vy = 0;
                g.TestSetView(yaw, pitch);
                g.TestSnapEye();
                g.Render(r, static_cast<float>(W), static_cast<float>(H));
                std::vector<unsigned char> px(static_cast<size_t>(W) * H * 4);
                glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
                std::ofstream f(out + "/" + name + ".ppm", std::ios::binary);
                f << "P6\n" << W << " " << H << "\n255\n";
                for (int row = H - 1; row >= 0; --row)
                    for (int col = 0; col < W; ++col) f.write(reinterpret_cast<const char*>(&px[(static_cast<size_t>(row) * W + col) * 4]), 3);
            }
            at = end + 1;
        }
        return 0;
    }
    struct Shot { const char* name; float x, z, yaw, pitch; };
    const Shot shots[] = {
        {"spawn", -2, -26, 0.0f, 0.0f},        {"armory", -6, -19, 0.35f, -0.08f},
        {"mid", 0, -12, 0.0f, 0.0f},           {"midL", -14, -10, 0.9f, 0.0f},
        {"siteA", -26, 8, -0.5f, 0.0f},        {"siteB", 28, 6, 0.6f, 0.0f},
        {"ware", 0, 14, 0.0f, 0.0f},           {"wareIn", 0, 18, 0.2f, -0.05f},
        {"plat", 24, -4, 1.5708f, 0.0f},       {"north", 0, 4, 3.14159f, 0.0f},
        {"fuel", 31, 15, 0.0f, 0.0f},          {"arch1", -6.2f, 10.0f, -0.05f, -0.42f}, {"arch2", 8.8f, 10.0f, 0.05f, -0.42f}, {"arch3", 27.6f, -13.6f, 1.45f, -0.22f},
        {"arch4", -3.9f, 10.9f, -0.95f, -0.42f}, {"in1", -7.55f, 11.05f, 0.0f, -0.45f}, {"in2", -4.45f, 12.45f, -1.52f, -0.42f}, {"in3", -7.5f, 14.15f, 3.14f, -0.45f}, {"in4", 12.85f, 12.5f, -1.57f, -0.36f},
        {"arch5", -3.9f, 11.15f, -1.38f, -0.36f}, {"arch6", 6.6f, 11.15f, 1.38f, -0.36f}, {"arch7", 30.0f, -7.9f, 3.05f, -0.22f},
        {"car1", -3.3f, 10.6f, -0.82f, -0.25f},  {"car2", 14.2f, 10.4f, -0.82f, -0.25f},
        {"car3", -7.4f, 9.6f, 0.0f, -0.24f},   {"truck", 27.4f, -7.6f, 2.32f, -0.04f}, {"lift", -27.6f, 9.4f, -2.55f, -0.18f},          {"bridge", -2, -1, 0.1f, 0.15f},
        {"deck", 33, -12.5f, 0.0f, -0.08f},    {"hose", -7.5f, 20.2f, 3.3f, 0.0f},
        {"sky", 0, -26, 0.3f, 0.45f},          {"sky2", 0, -26, 3.2f, 0.25f},   {"pole", -9.5f, -3, 3.1416f, 0.12f},   {"pole2", 20, 5, 1.5708f, 0.1f},
        {"jersey", -3.0f, -12.3f, -1.0f, -0.28f}, {"drums", -28.2f, 0.6f, 0.75f, -0.30f}, {"bags", -13.0f, -5.0f, -0.75f, -0.30f}, {"pipes", 13.0f, 11.2f, 0.95f, -0.28f},
        {"tanks", 29.5f, 18.5f, 0.25f, -0.02f}, {"tyres", -17.6f, 9.4f, -0.55f, -0.30f}, {"stock", -33.0f, 9.4f, -2.0f, -0.35f},
        {"gas", 8.4f, 19.0f, 2.64f, -0.30f}, {"hydrant", 19.6f, -12.4f, -2.4f, -0.30f}, {"reel", -15.2f, 29.3f, -2.11f, -0.28f},
    };
    {   // gore scenes: a bot shot dead with limbs torn off, then a few ticks of physics
        auto& bots = g.TestBots();
        for (size_t i = 1; i < bots.size(); ++i) { bots[i].x = 200; bots[i].z = 200; bots[i].path = -1; }
        struct Gore { const char* name; unsigned mask; float t; float kill; };
        const Gore gore[] = {{"gore0", 1u, 0.25f, 0}, {"gore1", 1u | 4u, 0.9f, 0}, {"gore2", 1u | 2u | 16u, 2.5f, 0},
                             {"die0", 0, 0.15f, 1}, {"die1", 0, 0.35f, 1}, {"die2", 0, 0.60f, 1}, {"die3", 0, 1.3f, 1},
                             {"die4", 0, 0.45f, -1}, {"die5", 0, 1.3f, -1},
                             {"boom0", 0, 0.12f, 100}, {"boom1", 0, 0.5f, 100}, {"boom2", 0, 1.4f, 100}, {"boom3", 0, 3.5f, 100},
                             {"neck0", 0, 0.7f, 101}, {"neck1", 0, 2.2f, 101}, {"neck2", 0, 5.8f, 101},
                             {"drop", 0, 2.2f, 108}, {"splat", 0, 0.5f, 109}, {"hs0", 0, 0.05f, 105}, {"live", 0, 0.1f, 106}, {"hsc", 0, 0.12f, 107}, {"hs1", 0, 0.5f, 105}, {"hs2", 0, 2.0f, 105}, {"hs3", 0, 4.0f, 105}, {"hs4", 0, 0.14f, 105}, {"hs5", 0, 0.28f, 105}, {"hs6", 0, 0.46f, 105}, {"muzzle", 0, 0.03f, 102}, {"medkit", 0, 0.3f, 103}, {"burst", 0, 0.3f, 104}, {"sitA", 0, 1.6f, 110}, {"sitB", 0, 0.5f, 110}, {"sitC", 0, 5.0f, 110}, {"dragA", 0, 0.3f, 111}, {"ragA", 0, 0.25f, 112}, {"ragB", 0, 0.6f, 112}, {"ragC", 0, 4.0f, 112}, {"feet", 0, 0.1f, 113}, {"spineA", 0, 0.05f, 114}, {"spineB", 0, 4.0f, 114}, {"gush", 0, 0.12f, 115}, {"gashT", 0, 0.03f, 120}, {"gashC", 0, 0.03f, 121}, {"gashG", 0, 3.0f, 122}, {"gashS", 0, 3.0f, 123}, {"half0", 0, 0.03f, 140}, {"half1", 0, 0.03f, 141}, {"half2", 0, 0.03f, 142}, {"half3", 0, 0.03f, 143}, {"brass0", 0, 0.01f, 150}, {"brass1", 0, 0.01f, 151}, {"cutA", 0, 0.05f, 130}, {"cutB", 0, 1.5f, 131},
            {"face0", 0, 0, 160}, {"face1", 0, 0, 161}, {"body0", 0, 0, 162}, {"body1", 0, 0, 163},
            {"eyeA", 0, 0.8f, 180}, {"eyeB", 0, 0.8f, 181}, {"eyeC", 0, 1.5f, 182}, {"back5", 0, 0.8f, 183}, {"walk0", 0, 0, 170}, {"walk1", 0, 0, 171}, {"walk2", 0, 0, 172}, {"walk3", 0, 0, 173}, {"run0", 0, 0, 174}, {"run1", 0, 0, 175}};
        for (const Gore& gr : gore) {
            if (!(std::getenv("SHOTS") && std::strstr(std::getenv("SHOTS"), gr.name))) continue;
            game::Game gg;
            gg.AttachRenderer(r, [&](const std::string& p, std::vector<uint8_t>& o) {
                std::ifstream f(assets + "/" + p, std::ios::binary);
                if (!f) return false;
                o.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
                return true;
            });
            apply(gg);
            auto& bb = gg.TestBots();
            for (size_t i = 1; i < bb.size(); ++i) { bb[i].x = 200; bb[i].z = 200; bb[i].path = -1; }
            bb[0].x = 0; bb[0].z = -20; bb[0].yaw = 3.14159f; bb[0].path = -1; bb[0].alert = 0;
            game::Body& body = gg.TestBody();
            body.x = 0.5f; body.y = 0; body.z = -22.3f;
            gg.TestSetView(-0.10f, -0.50f);
            if (gr.kill == 100) { gg.TestBots().clear(); gg.TestExplode({1.5f, 0.2f, -17.0f}); }
            else if (gr.kill == 101) { gg.TestCast({0.0f, 1.50f, -22.3f}, {0.0f, 0.0f, 1.0f}, 28); }
            else if (gr.kill == 102) { gg.TestSetView(0.0f, 0.0f); for (int i = 0; i < 90; ++i) { game::InputState c0; gg.Update(1.0f / 64.0f, c0); } game::InputState fi; fi.fireEdge = true; gg.Update(1.0f / 64.0f, fi); }
            else if (gr.kill == 103) { body.x = -10.0f; body.z = -21.0f; gg.TestSetView(0.0f, -0.25f); }
            else if (gr.kill == 105) { body.z = -21.4f; body.y = 0; gg.TestSetView(0.0f, -0.12f); gg.TestCast({0.0f, 1.70f, -21.4f}, {0.0f, 0.0f, 1.0f}, 50); }
            else if (gr.kill == 106) { body.x = 0.0f; body.z = -22.2f; gg.TestSetView(3.14159f, 0.0f); body.x = 0.3f; body.z = -22.0f; gg.TestSetView(-0.1f, 0.10f); }
            else if (gr.kill == 107) { body.x = 0.0f; body.z = -22.2f; gg.TestSetView(0.0f, 0.12f); gg.TestCast({0.0f, 1.70f, -22.2f}, {0.0f, 0.0f, 1.0f}, 50); }
            else if (gr.kill == 108) { body.x = 0.4f; body.z = -23.0f; gg.TestSetView(0.0f, -0.42f); gg.TestKill(0, 1.0f); }
            else if (gr.kill == 109) {
                body.x = 0.0f; body.z = -26.0f;
                gg.TestBots().clear();
                for (int i = 0; i < 9; ++i) {
                    const float yaw = 3.14159f + (i % 3 - 1) * 0.12f, pit = -0.02f - (i / 3) * 0.10f;
                    const float cp = std::cos(pit);
                    gg.TestBloodRay({0.0f, 1.5f, -26.0f}, {std::sin(yaw) * cp, std::sin(pit), std::cos(yaw) * cp}, 0.28f, false);
                }
                for (int i = 0; i < 7; ++i) gg.TestBloodRay({0.0f, 1.5f, -26.0f}, {0.12f * (i - 3), -0.55f, -0.5f}, 0.2f + 0.05f * (i % 3), false);
                gg.TestBloodRay({0.0f, 1.5f, -26.0f}, {0.0f, -0.6f, -0.5f}, 0.7f, true);
                gg.TestSetView(3.14159f, -0.75f); for (const auto& dd : gg.TestDecals()) if (dd.axis == 1) std::fprintf(stderr, "floor decal %.2f %.3f %.2f sx %.2f\n", dd.pos.x, dd.pos.y, dd.pos.z, dd.sx);
            }
            else if (gr.kill == 110) {
                const game::Map& mp = gg.GetMap();
                const game::Aabb* wall = nullptr;
                for (const game::Aabb& bx : mp.solids)
                    if (bx.y0 <= 0.1f && bx.y1 >= 2.0f && bx.z1 - bx.z0 > 3.0f && bx.x1 - bx.x0 > 0.15f) {
                        bool clear = true;
                        for (float k = 0.5f; k <= 6.0f; k += 0.5f)
                            for (float dz = -0.6f; dz <= 0.6f; dz += 0.6f)
                                if (game::Blocked(mp.solids, bx.x1 + k, 0.5f, (bx.z0 + bx.z1) * 0.5f + dz)) clear = false;
                        if (clear) { wall = &bx; break; }
                    }
                if (wall) {
                    const float wz = (wall->z0 + wall->z1) * 0.5f;
                    for (int tr = 0; tr < 20 && !bb[0].slump; ++tr) {
                        bb[0].x = wall->x1 + 0.8f; bb[0].z = wz; bb[0].yaw = 1.5708f;
                        gg.TestSlumpKill(0);
                    }
                    if (gr.t > 4.0f) { body.x = wall->x1 + 1.0f; body.z = wz - 2.4f; gg.TestSetView(0.12f, -0.22f); }  // profile view
                    else { body.x = wall->x1 + 3.6f; body.z = wz - 1.8f; gg.TestSetView(-1.0f, -0.16f); }
                    std::fprintf(stderr, "sit scene wall x1=%.2f z=%.2f slump=%d\n", wall->x1, wz, bb[0].slump ? 1 : 0);
                }
            }
            else if (gr.kill == 111) {
                gg.TestKill(0, 1.0f);
                for (int i = 0; i < 90; ++i) { game::InputState c; gg.Update(1.0f / 64.0f, c); }
                body.x = 0.0f; body.z = -21.5f;
                for (int i = 0; i < 64 * 3; ++i) {
                    game::InputState c;
                    c.dragHeld = true; c.moveZ = 1.0f;
                    gg.TestSetView(3.14159f, 0.0f);
                    gg.Update(1.0f / 64.0f, c);
                }
                gg.TestSetView(0.0f, -0.55f);
                std::fprintf(stderr, "drag scene: bot %.2f %.2f player %.2f %.2f dragging %d decals %zu\n", bb[0].x, bb[0].z, body.x, body.z, gg.TestDragging(), gg.TestBloodDecals());
            }
            else if (gr.kill == 112) { body.x = 2.2f; body.z = -21.0f; gg.TestSetView(-1.0f, -0.35f); gg.TestCast({0.0f, 1.2f, -24.0f}, {0.0f, 0.0f, 1.0f}, 120); }
            else if (gr.kill == 113) {
                gg.TestBots().clear();
                body.x = 0.0f; body.z = -24.0f; gg.TestSetView(0.0f, 0.0f);
                gg.TestPool(0.0f, -23.0f, 1.1f);
                for (int i = 0; i < 64 * 2; ++i) { game::InputState c; c.moveZ = 1.0f; gg.Update(1.0f / 64.0f, c); }
                gg.TestSetView(3.14159f, -0.65f);
            }
            else if (gr.kill == 114) {
                bb[0].yaw = 0.0f;  // back toward the camera
                body.x = 0.0f; body.z = -21.3f;
                gg.TestSetView(0.0f, -0.38f);
                gg.TestCast({0.0f, 1.20f, -23.0f}, {0.0f, 0.0f, 1.0f}, gr.t > 1.0f ? 115 : 72);
                if (gr.t > 1.0f) { body.z = -20.2f; gg.TestSetView(0.0f, -0.85f); }
                std::fprintf(stderr, "spine %d hp %d\n", bb[0].spine ? 1 : 0, bb[0].hp);
            }
            else if (gr.kill == 115) { bb[0].yaw = 0.0f; bb[0].z = -20.0f; body.x = 1.8f; body.z = -21.2f; gg.TestSetView(-0.95f, -0.25f); gg.TestCast({0.0f, 1.25f, -23.0f}, {0.0f, 0.0f, 1.0f}, 115); }
            else if (gr.kill == 120 || gr.kill == 121) { bb[0].team = gr.kill - 120; body.x = 0.22f; body.z = -20.75f; gg.TestSetView(-0.28f, 0.02f); gg.TestCast({0.0f, 1.70f, -22.2f}, {0.0f, 0.0f, 1.0f}, 28); std::fprintf(stderr, "half hp %d side %d\n", bb[0].hp, bb[0].headBroke); }
            else if (gr.kill >= 140 && gr.kill <= 143) {  // the broken head close up on a standing figure
                bb[0].team = gr.kill == 141 || gr.kill == 142 ? 1 : 0; bb[0].headBroke = 1; bb[0].helmetOff = true;
                const float ang = gr.kill == 142 ? 0.70f : gr.kill == 143 ? 1.40f : -0.10f;  // round to the broken side
                body.x = -0.62f * std::sin(ang); body.z = -20.0f - 0.62f * std::cos(ang); body.y = 0; gg.TestSetView(ang, 0.04f);
                for (int i = 0; i < 40; ++i) { gg.TestSetView(ang, 0.04f); game::InputState c; gg.Update(1.0f / 64.0f, c); bb[0].x = 0; bb[0].z = -20; bb[0].yaw = 3.14159f; }
            }
            else if (gr.kill == 150 || gr.kill == 151) {  // cases from four kinds of gun: flying, then lying
                gg.TestBots().clear(); body.x = 0.0f; body.z = -24.0f; gg.TestSetView(0.0f, -0.55f);
                const char* guns[] = {"sentinel_9", "kodiak_7", "osprey", "breaker_auto"};
                for (int g2 = 0; g2 < (gr.kill == 150 ? 2 : 4); ++g2) {
                    gg.TestView(guns[g2], 10, -1.0f, -1.0f);
                    for (int i = 0; i < 90; ++i) { game::InputState c; gg.Update(1.0f / 64.0f, c); gg.Render(r, static_cast<float>(W), static_cast<float>(H)); }
                    for (int k = 0; k < 3; ++k) {
                        game::InputState fi; fi.fireEdge = true; fi.fireHeld = true; gg.Update(1.0f / 64.0f, fi);
                        for (int i = 0; i < (gr.kill == 150 && k == 2 && g2 == 1 ? 7 : 80); ++i) { game::InputState c; gg.Update(1.0f / 64.0f, c); gg.Render(r, static_cast<float>(W), static_cast<float>(H)); }
                    }
                }
                if (gr.kill == 151) { body.x = 1.45f; body.z = -24.45f; gg.TestSetView(0.0f, -1.05f); for (int i = 0; i < 40; ++i) { game::InputState c; gg.Update(1.0f / 64.0f, c); } }
            }
            else if (gr.kill == 130 || gr.kill == 131) {
                body.x = 0.0f; body.z = -21.25f; gg.TestSetView(0.0f, -0.27f); gg.TestSelect(2);
                const int swings = gr.kill == 130 ? 2 : 3;
                for (int k = 0; k < swings; ++k) {
                    gg.TestSetView(k == 0 ? -0.04f : k == 1 ? 0.05f : 0.0f, k == 2 ? -0.02f : -0.24f - 0.08f * k);
                    game::InputState a; a.fireHeld = true; gg.Update(1.0f / 64.0f, a);
                    for (int i = 0; i < 40; ++i) { game::InputState c; gg.Update(1.0f / 64.0f, c); }
                    std::fprintf(stderr, "swing %d hp %d wounds %zu severed %u\n", k, bb[0].hp, bb[0].wounds.size(), bb[0].severed);
                }
                gg.TestSelect(1);
                gg.TestSetView(0.0f, gr.kill == 130 ? -0.30f : -0.75f);
            }
            else if (gr.kill >= 160 && gr.kill <= 163) {  // a figure standing, facing the camera
                bb[0].team = static_cast<int>(gr.kill - 160) & 1; bb[0].x = 0; bb[0].z = -20; bb[0].yaw = 3.14159f; bb[0].speed = 0;
                if (gr.kill < 162) { body.x = 0.05f; body.z = -20.62f; gg.TestSetView(-0.08f, 0.04f); }
                else { body.x = 0.5f; body.z = -21.75f; gg.TestSetView(-0.27f, -0.33f); }
            }
            else if (gr.kill >= 180 && gr.kill <= 182) {  // eyes: shot out, hanging, gone, and one rolling on the floor
                bb[0].team = gr.kill == 181 ? 1 : 0; bb[0].x = 0; bb[0].z = -20; bb[0].yaw = 3.14159f; bb[0].speed = 0;
                body.x = 0.03f; body.z = -20.48f; gg.TestSetView(-0.06f, 0.03f);
                if (gr.kill == 180) { gg.TestPopEye(0, 0, 3); gg.TestPopEye(0, 1, 1); }
                if (gr.kill == 181) { gg.TestPopEye(0, 0, 1); gg.TestPopEye(0, 1, 3); }
                if (gr.kill == 182) { bb[0].path = -1; body.x = 0.0f; body.z = -21.2f; gg.TestSetView(0.0f, -1.0f); gg.TestPopEye(0, 0, 2); }
            }
            else if (gr.kill == 183) {  // five pistol rounds in the back
                bb[0].yaw = 0.0f; bb[0].path = -1; body.x = 0.0f; body.z = -21.3f; gg.TestSetView(0.0f, -0.38f);
                for (int i = 0; i < 5; ++i) { gg.TestNextShot(); gg.TestCast({0.0f, 1.20f, -23.0f}, {0.0f, 0.0f, 1.0f}, 15); }
                std::fprintf(stderr, "spine %d hp %d\n", bb[0].spine ? 1 : 0, bb[0].hp);
                body.z = -20.75f; gg.TestSetView(0.0f, -0.62f);
            }
            else if (gr.kill >= 170) {  // side view, four moments of a walking stride and two of a run
                bb[0].x = 0; bb[0].z = -20; bb[0].yaw = 1.5708f; bb[0].team = 1;
                bb[0].speed = gr.kill >= 174 ? 4.8f : 2.0f;
                bb[0].phase = 6.2832f * (gr.kill >= 174 ? (gr.kill - 174) * 0.27f + 0.02f : (gr.kill - 170) * 0.14f);
                body.x = 0.0f; body.z = -22.1f; gg.TestSetView(0.0f, -0.33f);
            }
            else if (gr.kill == 104) { gg.TestBurst(0); }
            else if (gr.kill != 0) gg.TestKill(0, gr.kill);
            if (gr.mask) gg.TestSever(0, gr.mask);
            if (gr.kill == 182) {  // look at the eyeball wherever it came to rest
                for (int i = 0; i < 96; ++i) { game::InputState c; gg.Update(1.0f / 64.0f, c); }
                for (const auto& gb : gg.TestGibList()) if (gb.eye) { body.x = gb.p.x; body.z = gb.p.z - 0.22f; body.y = 0; std::fprintf(stderr, "eye at %.2f %.3f %.2f\n", gb.p.x, gb.p.y, gb.p.z); }
                gg.TestSetView(0.0f, -1.42f);
            }
            else for (int i = 0; i < static_cast<int>(gr.t * 64); ++i) { game::InputState c; gg.Update(1.0f / 64.0f, c); }
            if (gr.kill == 122 || gr.kill == 123) { const auto h = bb[0].rag.on ? bb[0].rag.p[game::kJHead] : render::Float3{bb[0].x, 0.2f, bb[0].z}; body.x = h.x; body.z = h.z - 0.75f; body.y = 0; gg.TestSetView(0.0f, -1.08f); }
            gg.TestSnapEye();
            gg.Render(r, static_cast<float>(W), static_cast<float>(H));
            gg.Render(r, static_cast<float>(W), static_cast<float>(H));
            std::vector<unsigned char> px(static_cast<size_t>(W) * H * 4);
            glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            std::ofstream f(out + "/" + gr.name + ".ppm", std::ios::binary);
            f << "P6\n" << W << " " << H << "\n255\n";
            for (int y = H - 1; y >= 0; --y)
                for (int x = 0; x < W; ++x) f.write(reinterpret_cast<const char*>(&px[(static_cast<size_t>(y) * W + x) * 4]), 3);
        }
    }
    {   // knife poses
        struct K { const char* name; int kind; float t, draw, blood; };
        const K ks[] = {{"k0_idle", -1, 0, 0, 0}, {"k1_bloody", -1, 0, 0, 1}, {"k2_draw", -1, 0, 0.55f, 0}, {"k3_wind", 0, 0.20f, 0, 0},
                        {"k4_slash", 0, 0.40f, 0, 0.6f}, {"k5_back", 1, 0.40f, 0, 0}, {"k6_stabback", 2, 0.26f, 0, 0}, {"k7_stab", 2, 0.45f, 0, 1}};
        for (const K& k : ks) {
            if (!(std::getenv("SHOTS") && std::strstr(std::getenv("SHOTS"), k.name))) continue;
            game::Body& b = g.TestBody();
            b.x = 0; b.y = 0; b.z = -24; b.vy = 0;
            g.TestSetView(0.0f, -0.05f);
            for (int i = 0; i < 40; ++i) { game::InputState c; g.Update(1.0f / 64.0f, c); }
            g.TestKnife(k.kind, k.t, k.draw, k.blood);
            g.TestSnapEye();
            g.Render(r, static_cast<float>(W), static_cast<float>(H));
            g.Render(r, static_cast<float>(W), static_cast<float>(H));
            std::vector<unsigned char> px(static_cast<size_t>(W) * H * 4);
            glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            std::ofstream f(out + "/" + k.name + ".ppm", std::ios::binary);
            f << "P6\n" << W << " " << H << "\n255\n";
            for (int y = H - 1; y >= 0; --y)
                for (int x = 0; x < W; ++x) f.write(reinterpret_cast<const char*>(&px[(static_cast<size_t>(y) * W + x) * 4]), 3);
        }
    }
    {   // viewmodel poses
        struct VM { const char* name; const char* weapon; int ammo; float reload, shot; float draw = -1.0f, look = -1.0f; };
        const VM vms[] = {{"vA_idle", "kodiak_7", 30, -1, -1}, {"vB_magout", "kodiak_7", 0, 0.36f, -1}, {"vC_rack", "kodiak_7", 0, 0.84f, -1},
                          {"vD_pistol", "sentinel_9", 12, -1, -1}, {"vE_bolt", "osprey", 4, -1, 0.5f}, {"vF_pump", "breaker_pump", 5, -1, 0.5f},
                          {"vG_pistolrl", "sentinel_9", 0, 0.36f, -1}, {"vH_m4", "eagle_4", 30, -1, -1},
                          {"vI_wasp", "wasp_9", 30, -1, -1}, {"vJ_hornet", "hornet", 30, -1, -1}, {"vK_badger", "badger_45", 25, -1, -1},
                          {"vL_lynx", "lynx_pdw", 50, -1, -1}, {"vM_mantis", "mantis", 30, -1, -1}, {"vN_aegis", "aegis", 30, -1, -1},
                          {"vO_lynxrl", "lynx_pdw", 0, 0.36f, -1}, {"vQ_lynxrl2", "lynx_pdw", 0, 0.52f, -1}, {"vP_wasprl", "wasp_9", 0, 0.36f, -1},
                          {"dA0", "kodiak_7", 30, -1, -1, 0.15f, -1.0f},
                          {"dA1", "kodiak_7", 30, -1, -1, 0.45f, -1.0f},
                          {"dA2", "kodiak_7", 30, -1, -1, 0.62f, -1.0f},
                          {"dA3", "kodiak_7", 30, -1, -1, 0.85f, -1.0f},
                          {"dB0", "sentinel_9", 12, -1, -1, 0.15f, -1.0f},
                          {"dB1", "sentinel_9", 12, -1, -1, 0.62f, -1.0f},
                          {"iA0", "kodiak_7", 30, -1, -1, -1.0f, 0.20f},
                          {"iA1", "kodiak_7", 30, -1, -1, -1.0f, 0.34f},
                          {"iA2", "kodiak_7", 30, -1, -1, -1.0f, 0.46f},
                          {"iA3", "kodiak_7", 30, -1, -1, -1.0f, 0.60f},
                          {"iA4", "kodiak_7", 30, -1, -1, -1.0f, 0.72f},
                          {"iA5", "kodiak_7", 30, -1, -1, -1.0f, 0.87f},
                          {"iB0", "sentinel_9", 12, -1, -1, -1.0f, 0.20f},
                          {"iB1", "sentinel_9", 12, -1, -1, -1.0f, 0.45f},
                          {"iB2", "sentinel_9", 12, -1, -1, -1.0f, 0.66f},
                          {"iB3", "sentinel_9", 12, -1, -1, -1.0f, 0.87f},
                          {"iK0", "combat_knife", 0, -1, -1, -1.0f, 0.20f},
                          {"iK1", "combat_knife", 0, -1, -1, -1.0f, 0.50f},
                          {"iK2", "combat_knife", 0, -1, -1, -1.0f, 0.75f},
                          {"iK3", "combat_knife", 0, -1, -1, -1.0f, 0.90f}};
        for (const VM& v : vms) {
            if (!(std::getenv("SHOTS") && std::strstr(std::getenv("SHOTS"), v.name))) continue;
            game::Body& b = g.TestBody();
            b.x = 0; b.y = 0; b.z = -24; b.vy = 0;
            g.TestSetView(0.0f, -0.05f);
            for (int i = 0; i < 40; ++i) { game::InputState c; g.Update(1.0f / 64.0f, c); }
            g.TestView(v.weapon, v.ammo, v.reload, v.shot);
            g.TestAnim(v.draw, v.look);
            g.TestSnapEye();
            g.Render(r, static_cast<float>(W), static_cast<float>(H));
            std::vector<unsigned char> px(static_cast<size_t>(W) * H * 4);
            glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            std::ofstream f(out + "/" + v.name + ".ppm", std::ios::binary);
            f << "P6\n" << W << " " << H << "\n255\n";
            for (int y = H - 1; y >= 0; --y)
                for (int x = 0; x < W; ++x) f.write(reinterpret_cast<const char*>(&px[(static_cast<size_t>(y) * W + x) * 4]), 3);
        }
    }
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
    {   // the guard booth: unseen first (fly mode), then as he notices you, then shot
        struct Booth { const char* name; float x, z, yaw, pitch; bool fly; float wait; int shoot; };
        const Booth booth[] = {
            {"b_out", 35.3f, -0.8f, 0.0f, -0.03f, true, 0.3f, 0},   {"b_side", 39.6f, 0.4f, -0.75f, -0.08f, true, 0.3f, 0},
            {"b_in", 36.7f, 3.45f, -0.75f, -0.28f, true, 0.3f, 0},  {"b_desk", 34.5f, 4.3f, -0.15f, -0.55f, true, 0.3f, 0},
            {"b_shelf", 35.2f, 3.4f, 0.55f, -0.10f, true, 0.3f, 0}, {"b_cam0", 34.3f, 5.15f, 0.0f, -0.55f, true, 0.3f, 0},
            {"b_cam1", 34.3f, 5.15f, 0.0f, -0.55f, true, 4.6f, 0},  {"b_cam2", 34.3f, 5.15f, 0.0f, -0.55f, true, 9.1f, 0},
            {"b_cam3", 34.3f, 5.15f, 0.0f, -0.55f, true, 13.6f, 0}, {"b_cam4", 34.3f, 5.15f, 0.0f, -0.55f, true, 18.1f, 0},
            {"b_window", 34.6f, 1.2f, 0.12f, -0.10f, false, 0.25f, 0}, {"b_up", 36.5f, 3.4f, -0.55f, -0.22f, false, 0.65f, 0},
            {"b_kneel", 36.5f, 3.4f, -0.50f, -0.40f, false, 3.6f, 0}, {"b_face", 36.25f, 3.75f, -0.38f, -0.52f, false, 3.9f, 0},
            {"b_front", 34.9f, 3.6f, 0.90f, -0.45f, false, 3.6f, 0}, {"b_hit", 36.5f, 3.4f, -0.50f, -0.40f, false, 3.6f, 1},
            {"b_dead", 36.5f, 3.4f, -0.45f, -0.65f, false, 3.6f, 2},
            {"b_kside", 36.5f, 3.4f, -0.50f, -0.40f, false, 3.6f, 0}, {"b_kback", 36.5f, 3.4f, -0.50f, -0.40f, false, 3.6f, 0},
        };
        for (const Booth& bo : booth) {
            if (!(only && std::strstr(only, bo.name))) continue;
            game::Game gg;
            gg.AttachRenderer(r, [&](const std::string& p, std::vector<uint8_t>& o) {
                std::ifstream f(assets + "/" + p, std::ios::binary);
                if (!f) return false;
                o.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
                return true;
            });
            apply(gg);
            game::Bot keep = gg.TestBots().back();
            gg.TestBots().assign(1, keep);
            game::Body& b = gg.TestBody();
            game::InputState in;
            if (bo.fly) {  // switch flying on far away, so that the guard has not seen anything
                b.x = 0; b.y = 0; b.z = -30;
                in.flyEdge = true;
                game::InputState c = in;
                gg.Update(1.0f / 64.0f, c);
                in.flyEdge = false;
            }
            b.x = bo.x; b.y = 0; b.z = bo.z; b.vy = 0;
            gg.TestSetView(bo.yaw, bo.pitch);
            gg.TestSnapEye();
            auto tick = [&](float seconds) {
                for (int i = 0; i < static_cast<int>(seconds * 64.0f); ++i) {
                    game::InputState c = in;
                    gg.Update(1.0f / 64.0f, c);
                }
            };
            tick(bo.wait);
            if (bo.shoot) {
                game::BotRig rig;
                gg.TestRig(0, rig);
                const game::Bot& t = gg.Bots()[0];
                const game::Float3 j = rig.joint[game::kJChest];
                const float cs = std::cos(t.yaw), sn = std::sin(t.yaw);
                const game::Float3 o{b.x, gg.TestEyeY(), b.z};
                const game::Float3 d{t.x + j.x * cs + j.z * sn - o.x, j.y - 0.08f - o.y, t.z - j.x * sn + j.z * cs - o.z};
                const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                gg.TestCast(o, {d.x / len, d.y / len, d.z / len}, bo.shoot == 2 ? 300 : 25);
                tick(bo.shoot == 2 ? 3.0f : 0.25f);
            }
            gg.TestSetView(bo.yaw, bo.pitch);
            gg.TestSnapEye();
            if (std::strstr(bo.name, "b_kside") || std::strstr(bo.name, "b_kback")) {  // step aside to see the pose
                const bool back = std::strstr(bo.name, "b_kback") != nullptr;
                b.x = back ? 36.75f : 34.15f;
                b.z = back ? 5.35f : 4.35f;
                gg.TestSetView(back ? -2.35f : 1.57f, -0.52f);
                gg.TestSnapEye();
            }
            for (int i = 0; i < 4; ++i) gg.Render(r, static_cast<float>(W), static_cast<float>(H));
            std::vector<unsigned char> px(static_cast<size_t>(W) * H * 4);
            glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            const std::string path = out + "/" + bo.name + ".ppm";
            std::ofstream f(path, std::ios::binary);
            f << "P6\n" << W << " " << H << "\n255\n";
            for (int y = H - 1; y >= 0; --y)
                for (int x = 0; x < W; ++x) f.write(reinterpret_cast<const char*>(&px[(static_cast<size_t>(y) * W + x) * 4]), 3);
            std::printf("wrote %s\n", path.c_str());
        }
    }
    return 0;
}
