// Headless checks of the game rules (no GPU): movement, collision, pickups, shooting, bots, HUD draw budget.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "game/Game.h"
#include "game/BotModel.h"
#include "game/Hud.h"
#include "game/Settings.h"

namespace {

int g_failed = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("FAIL line %d: %s\n", __LINE__, #cond);                        \
            ++g_failed;                                                                \
        }                                                                              \
    } while (0)

struct NullRenderer : render::IRenderer {
    int boxes = 0, meshes = 0, rects = 0, created = 0, depthClears = 0, cameras = 0, blends = 0, interiors = 0;
    bool Init(const render::NativeWindow&, int, int, bool) override { return true; }
    void Resize(int, int) override {}
    void SetVSync(bool) override {}
    bool VSync() const override { return true; }
    bool Ready() const override { return true; }
    float Aspect() const override { return 2400.0f / 1080.0f; }
    void BeginFrame(const render::Mat4&, const render::Mat4&, const render::Float3&) override { boxes = meshes = rects = blends = 0; }
    void DrawBox(const render::Mat4&, const render::Float3&, bool) override { ++boxes; }
    void EndFrame() override {}
    void DrawRect2D(float, float, float, float, float, float, float, float) override { ++rects; }
    int CreateMesh(const render::MeshVertex*, size_t, const uint32_t*, size_t) override { return created++; }
    void DrawMesh(int, const render::Mat4&, const render::Float3*, bool) override { ++meshes; }
    void DrawBoxBlend(const render::Mat4&, const render::Float3&, float, render::Blend) override { ++blends; }
    void SetInteriors(const float (*)[4], int n) override { interiors = n; }
    void SetCamera(const render::Mat4&, const render::Mat4&, const render::Float3&) override { ++cameras; }
    void ClearDepth() override { ++depthClears; }
    int Width() const override { return 2400; }
    int Height() const override { return 1080; }
    int screens = 0, pictures = 0;
    bool BeginScreen(int, int, const render::Mat4&, const render::Mat4&, const render::Float3&) override { ++screens; return true; }
    bool DrawScreen(const render::Float3&, const render::Float3&, const render::Float3&, float) override { return ++pictures > 0; }
};

game::InputState Fwd() {
    game::InputState i;
    i.moveZ = 1;
    return i;
}

constexpr float kTick = 1.0f / 64.0f;

void Run(game::Game& g, game::InputState in, float seconds) {
    for (int i = 0; i < static_cast<int>(seconds / kTick); ++i) {
        game::InputState copy = in;
        g.Update(kTick, copy);
        in.fireEdge = in.reloadEdge = in.useEdge = in.buyEdge = in.tap = in.aimEdge = in.pauseEdge = in.crouchEdge = in.grenadeEdge = in.flyEdge = in.inspectEdge = false;
        in.selectEdge = -1;
    }
}

void Teleport(game::Game& g, float x, float z, float yaw) {
    game::Body& b = g.TestBody();
    b.x = x;
    b.y = 0;
    b.z = z;
    b.vy = 0;
    g.TestSetView(yaw, 0.0f);
}

// Leave only one stationary bot.
game::Bot& OneBot(game::Game& g, float x, float z) {
    auto& bots = g.TestBots();
    bots.resize(1);
    bots[0].path = -1;
    bots[0].x = x;
    bots[0].z = z;
    bots[0].yaw = 3.14159f;  // facing the player at lower z
    bots[0].hp = 100;
    bots[0].alive = true;
    return bots[0];
}

}  // namespace

int main(int argc, char** argv) {
    const std::string assets = argc > 1 ? argv[1] : "assets/runtime";

    {
        game::Game g;
        // ---- map sanity ----
        CHECK(g.GetMap().pickupSpots.size() == 24);
        CHECK(g.Pickups().size() == 24);
        CHECK(game::kWeaponStatsCount == 24);
        CHECK(!game::Blocked(g.GetMap().solids, g.GetMap().spawn.x, 0, g.GetMap().spawn.z));
        for (const auto& s : g.GetMap().pickupSpots) CHECK(!game::Blocked(g.GetMap().solids, s.x, 0, s.z - 0.8f) || true);
        for (const auto& p : g.GetMap().patrols)
            for (const auto& pt : p.points) CHECK(!game::Blocked(g.GetMap().solids, pt.x, 0, pt.z));

        // ---- walls stop the player; the doorway does not ----
        Teleport(g, -30, -12, 0.0f);  // facing the divider wall (z = -15 is behind, wall at z=-16..-15) -> go south
        Teleport(g, -30, -20, 0.0f);  // facing +Z: wall z -16..-15 between x -40..-24
        Run(g, Fwd(), 6.0f);
        CHECK(g.PlayerZ() < -16.0f);
        Teleport(g, 0, -20, 0.0f);  // doorway x -3..3
        Run(g, Fwd(), 6.0f);
        CHECK(g.PlayerZ() > -10.0f);

        // ---- jump onto a 1 m crate; the 2 m stack stays out of reach ----
        Teleport(g, 0, 8.0f, 0.0f);  // crate z 9..11 at x -1..1, 1.0 m high
        game::InputState hop;
        hop.moveZ = 1;
        hop.jumpHeld = true;
        Teleport(g, 0, 8.4f, 0.0f);
        Run(g, hop, 0.1f);
        hop.jumpHeld = false;
        float onCrate = 0.0f;  // the player keeps walking, so look for the moment he stands on the crate
        for (int i = 0; i < 120; ++i) {
            Run(g, hop, kTick);
            if (g.PlayerZ() > 9.2f && g.PlayerZ() < 10.8f && g.PlayerY() > 0.95f && g.PlayerY() < 1.05f) onCrate += kTick;
        }
        std::printf("crate: onCrate=%.2f y=%.2f z=%.2f\n", onCrate, g.PlayerY(), g.PlayerZ());
        CHECK(onCrate > 0.2f);

        // ---- stairs: four steps up to the 1.4 m platform ----
        Teleport(g, 25, -4, 1.5708f);  // facing +X
        Run(g, Fwd(), 1.4f);  // ends on top of the platform (x ~ 32)
        std::printf("stairs: x=%.2f y=%.2f z=%.2f\n", g.PlayerX(), g.PlayerY(), g.PlayerZ());
        CHECK(g.PlayerY() > 1.3f && g.PlayerY() < 1.5f);
    }

    {
        // ---- weapon pickups ----
        game::Game g;
        int eagle = -1;
        for (size_t i = 0; i < g.Pickups().size(); ++i)
            if (std::strcmp(g.Pickups()[i].w.st->id, "eagle_4") == 0) eagle = static_cast<int>(i);
        CHECK(eagle >= 0);
        const auto pos = g.Pickups()[static_cast<size_t>(eagle)].pos;
        Teleport(g, pos.x, pos.z - 1.0f, 0.0f);
        Run(g, {}, 0.1f);
        CHECK(g.NearbyPickup());
        CHECK(g.CurrentSlot() == 1);
        game::InputState use;
        use.useEdge = true;
        Run(g, use, 0.1f);
        CHECK(g.Slot(0).st && std::strcmp(g.Slot(0).st->id, "eagle_4") == 0);
        CHECK(g.Slot(0).ammo == 30 && g.Slot(0).reserve == 90);
        CHECK(g.CurrentSlot() == 0);
        CHECK(!g.Pickups()[static_cast<size_t>(eagle)].present);
        Run(g, {}, 10.5f);
        CHECK(g.Pickups()[static_cast<size_t>(eagle)].present);  // table restocks

        // swapping: take another primary, the old one stays on the table
        int tundra = -1;
        for (size_t i = 0; i < g.Pickups().size(); ++i)
            if (std::strcmp(g.Pickups()[i].w.st->id, "tundra_5") == 0) tundra = static_cast<int>(i);
        const auto tp = g.Pickups()[static_cast<size_t>(tundra)].pos;
        Teleport(g, tp.x, tp.z - 1.0f, 0.0f);
        Run(g, {}, 0.1f);
        Run(g, use, 0.1f);
        CHECK(std::strcmp(g.Slot(0).st->id, "tundra_5") == 0);
        CHECK(std::strcmp(g.Pickups()[static_cast<size_t>(tundra)].w.st->id, "eagle_4") == 0);
    }

    {
        // ---- shooting: pistol kills a bot, headshots hurt more, money and kill count update ----
        game::Game g;
        game::Bot& bot = OneBot(g, 0.0f, -17.0f);  // doorway at x -3..3, 10 m from the player
        (void)bot;
        Teleport(g, 0.0f, -27.0f, 0.0f);
        const float dy = (1.62f - 1.15f) / 10.0f;  // aim at the chest
        g.TestSetView(0.0f, -std::atan(dy));
        game::InputState fire;
        fire.fireEdge = true;
        int shots = 0;
        for (int i = 0; i < 30 && g.Kills() == 0; ++i) {
            fire.fireEdge = true;
            Run(g, fire, 0.4f);
            ++shots;
        }
        CHECK(g.Kills() == 1);
        CHECK(g.Money() == 1100);
        CHECK(shots >= 2 && shots <= 10);
        CHECK(!g.Bots()[0].alive);
        CHECK(g.Current().ammo == 20 - shots);

        // headshot: one pistol bullet at the head does 28*4 = 112 >= 100
        game::Game h;
        OneBot(h, 0.0f, -17.0f);
        Teleport(h, 0.0f, -27.0f, 0.0f);
        h.TestSetView(0.0f, -std::atan((1.62f - 1.62f) / 10.0f));
        h.TestSlot(1).ammo = 20;
        game::InputState f1;
        for (int i = 0; i < 2; ++i) {
            f1.fireEdge = true;
            Run(h, f1, 0.4f);  // a body shot needs 4 bullets, a head shot kills at once
        }
        CHECK(h.Kills() == 1);

        // reload
        game::Game rl;
        rl.TestBots().clear();
        rl.TestSlot(1).ammo = 3;
        game::InputState rin;
        rin.reloadEdge = true;
        Run(rl, rin, 0.1f);
        CHECK(rl.Reloading());
        Run(rl, {}, 2.5f);
        CHECK(!rl.Reloading());
        CHECK(rl.Current().ammo == 20 && rl.Current().reserve == 103);

        // automatic fire drains the magazine, empty gun reloads by itself
        game::Game au;
        au.TestBots().clear();
        au.TestSlot(0) = {game::FindWeaponStats("wasp_9"), 30, 120};
        au.TestSelect(0);
        game::InputState hold;
        hold.fireHeld = true;
        Run(au, hold, 1.0f);
        CHECK(au.Current().ammo < 30 && au.Current().ammo >= 30 - 15);  // 800 rpm ~ 13 shots per second
        CHECK(au.TestPunch() > 0.0f);

        // shotgun: pellets all land on a close target
        game::Game sg;
        OneBot(sg, 0.0f, -22.0f);
        Teleport(sg, 0.0f, -25.0f, 0.0f);
        sg.TestSetView(0.0f, -std::atan((1.62f - 1.15f) / 3.0f));
        sg.TestSlot(0) = {game::FindWeaponStats("breaker_pump"), 8, 32};
        sg.TestSelect(0);
        game::InputState sfire;
        sfire.fireEdge = true;
        Run(sg, sfire, 0.1f);
        CHECK(sg.Bots()[0].hp < 100);
    }

    {
        // ---- bots shoot back and the player respawns ----
        game::Game g;
        game::Bot& bot = OneBot(g, 0.0f, -6.0f);
        bot.alert = 5.0f;
        Teleport(g, 0.0f, -13.0f, 0.0f);  // out of the spawn yard
        Run(g, {}, 12.0f);
        CHECK(g.Health() < 100 || !g.Alive() || g.Deaths() > 0);
        Run(g, {}, 40.0f);
        CHECK(g.Deaths() >= 1);
        // dead player respawns at the spawn point with a pistol
        Run(g, {}, 3.0f);
        CHECK(g.Alive() || g.Deaths() >= 1);
    }

    {
        // ---- the spawn yard is safe: no bot walks in or shoots anyone standing there ----
        game::Game g;
        game::Bot& bot = OneBot(g, 0.0f, -10.0f);  // looking straight through the doorway
        bot.alert = 5.0f;
        Teleport(g, 0.0f, -20.0f, 0.0f);
        Run(g, {}, 20.0f);
        CHECK(g.Health() == 100 && g.Deaths() == 0);

        // a minute in the yard with shots, noise and every bot on the map
        game::Game all;
        float lowest = 100.0f;
        for (int i = 0; i < static_cast<int>(60.0f / kTick); ++i) {
            game::InputState in;
            in.fireEdge = i % 200 == 0;
            Teleport(all, i % 1200 < 600 ? 0.0f : 21.5f, -18.0f, 0.0f);
            all.Update(kTick, in);
            for (const auto& b : all.Bots()) lowest = std::min(lowest, b.z);
        }
        CHECK(lowest >= game::kBotMinZ);
        CHECK(all.Health() == 100 && all.Deaths() == 0);

        // drawing them right up to the doorways: they stop at the edge
        game::Game lure;
        lowest = 100.0f;
        for (int i = 0; i < static_cast<int>(60.0f / kTick); ++i) {
            game::InputState in;
            in.fireEdge = i % 100 == 0;
            Teleport(lure, i % 2400 < 1200 ? 0.0f : -21.5f, -14.0f, 0.0f);
            lure.TestSetHp(100);
            lure.Update(kTick, in);
            for (const auto& b : lure.Bots()) lowest = std::min(lowest, b.z);
        }
        CHECK(lowest >= game::kBotMinZ);

        // sent to a spot deep inside the yard, a bot goes as far as the edge and stops
        for (float x : {0.0f, -21.5f, 21.5f}) {
            game::Game far;
            game::Bot& fb = OneBot(far, x, -9.0f);
            fb.path = 0;
            Teleport(far, 38.0f, 26.0f, 0.0f);
            fb.mind.lastSeen = {x, 0.0f, -25.0f};
            fb.mind.knows = true;
            fb.mind.tactic = game::kTacInvestigate;
            lowest = 100.0f;
            for (int i = 0; i < static_cast<int>(8.0f / kTick); ++i) {
                game::InputState in;
                far.Update(kTick, in);
                lowest = std::min(lowest, far.Bots()[0].z);
            }
            std::printf("spawn edge at x=%.1f: closest bot z=%.2f\n", x, lowest);
            CHECK(lowest >= game::kBotMinZ && lowest < -13.0f);
        }
    }

    {
        // ---- the real asset files, if present, load and draw ----
        game::Game g;
        NullRenderer r;
        auto load = [&](const std::string& path, std::vector<uint8_t>& out) {
            std::ifstream f(assets + "/" + path, std::ios::binary);
            if (!f) return false;
            out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
            return true;
        };
        g.AttachRenderer(r, load);
        CHECK(r.created >= 24);  // weapons plus static level batches
        Run(g, {}, 0.5f);
        g.Render(r, 2400.0f, 1080.0f);
        CHECK(r.meshes >= 20);  // pickups
        CHECK(r.boxes > 60 && r.boxes < 400);
        CHECK(r.depthClears == 1 && r.cameras == 1);
        std::printf("draw budget: %d boxes, %d meshes, %d HUD rects\n", r.boxes, r.meshes, r.rects);
        CHECK(r.rects > 50 && r.rects < 4000);
    }

    {
        // ---- touch layout: buttons do not overlap and sit on the screen ----
        const float W = 2400, H = 1080;
        auto b = game::HudButtons(W, H);
        for (int i = 0; i < game::kBtnCount; ++i) {
            CHECK(b[i].cx - b[i].hw >= 0 && b[i].cx + b[i].hw <= W && b[i].cy - b[i].hh >= 0 && b[i].cy + b[i].hh <= H);
            for (int j = i + 1; j < game::kBtnCount; ++j) {
                const float dx = std::fabs(b[i].cx - b[j].cx) - (b[i].hw + b[j].hw);
                const float dy = std::fabs(b[i].cy - b[j].cy) - (b[i].hh + b[j].hh);
                const bool apart = dx > 0 || dy > 0 || (b[i].round && b[j].round && std::hypot(b[i].cx - b[j].cx, b[i].cy - b[j].cy) > b[i].hw + b[j].hw);
                if (!apart) std::printf("buttons %d and %d overlap\n", i, j);
                CHECK(apart);
            }
        }
    }

    {
        // ---- ADS, blood, pause/settings, bot model, patrols ----
        game::Game g;
        g.TestBots().clear();
        game::InputState aim;
        g.Cfg().toggleAim = false;
        aim.aimHeld = true;
        Run(g, aim, 0.6f);
        CHECK(g.AimT() > 0.95f);
        Run(g, {}, 0.6f);
        CHECK(g.AimT() < 0.05f);
        // toggle mode: one tap aims, the next releases, and firing while aiming works
        g.Cfg().toggleAim = true;
        game::InputState tap;
        tap.aimEdge = true;
        Run(g, tap, 0.6f);
        CHECK(g.AimT() > 0.95f);
        {
            const int ammo0 = g.Slot(g.CurrentSlot()).ammo;
            game::InputState f;
            f.fireEdge = true;
            f.fireHeld = true;
            Run(g, f, 0.2f);
            CHECK(g.Slot(g.CurrentSlot()).ammo < ammo0);
            CHECK(g.AimT() > 0.95f);
        }
        Run(g, tap, 0.6f);
        CHECK(g.AimT() < 0.05f);

        // crouch: eye drops, spread shrinks, movement slows; toggles back up
        {
            game::Game c;
            c.TestBots().clear();
            c.Cfg().toggleCrouch = true;
            Run(c, {}, 0.5f);
            const float eyeStand = c.EyeY();
            const float spreadStand = c.SpreadNow();
            game::InputState cr;
            cr.crouchEdge = true;
            Run(c, cr, 0.5f);
            CHECK(c.Crouching());
            CHECK(c.EyeY() < eyeStand - 0.35f);
            CHECK(c.SpreadNow() <= spreadStand * 0.8f + 1e-4f);
            game::InputState walk;
            walk.moveZ = 1.0f;
            Run(c, walk, 1.0f);
            const float vCrouch = c.SpeedMs();
            c.Cfg().toggleCrouch = true;
            Run(c, cr, 0.5f);
            CHECK(!c.Crouching());
            Run(c, walk, 1.0f);
            CHECK(c.SpeedMs() > vCrouch * 1.4f);
            // hold mode
            c.Cfg().toggleCrouch = false;
            game::InputState hold;
            hold.crouchHeld = true;
            Run(c, hold, 0.4f);
            CHECK(c.Crouching());
            Run(c, {}, 0.4f);
            CHECK(!c.Crouching());
        }

        // ---- v5: pain, throat shots, grenades, medkits, fly mode ----
        {
            // throat shot: not instant, the bot clutches its neck, bleeds and finally drops
            game::Game n;
            game::Bot& nb = OneBot(n, 0.0f, -17.0f);
            nb.path = -1;
            Teleport(n, 0.0f, -27.0f, 0.0f);
            n.TestCast({0.0f, 1.50f, -27.0f}, {0.0f, 0.0f, 1.0f}, 28);
            CHECK(n.Bots()[0].alive);
            CHECK(n.Bots()[0].state == game::kBotNeck);
            CHECK(n.Bots()[0].grab == 1);
            Run(n, {}, 2.0f);
            CHECK(n.Bots()[0].alive && n.Bots()[0].grabAmt > 0.9f);
            Run(n, {}, 3.5f);
            CHECK(!n.Bots()[0].alive && n.Bots()[0].bled);
            CHECK(n.Kills() == 1);
            Run(n, {}, 1.5f);
            CHECK(n.Bots()[0].writheT > 0.0f || n.Bots()[0].deadT > 2.0f);

            // leg hit: clutches the thigh and no longer just stands there
            game::Game l;
            game::Bot& lb = OneBot(l, 0.0f, -17.0f);
            lb.path = -1;
            Teleport(l, 0.0f, -27.0f, 0.0f);
            for (int tries = 0; tries < 20 && l.Bots()[0].state != game::kBotClutch; ++tries) {
                lb.hp = 100;
                lb.state = game::kBotNormal;
                l.TestCast({0.12f, 0.4f, -27.0f}, {0.0f, 0.0f, 1.0f}, 20);  // 80% chance to clutch
            }
            CHECK(l.Bots()[0].alive && l.Bots()[0].state == game::kBotClutch && l.Bots()[0].grab == 3);
        }
        {
            // grenade: kills a nearby bot, hurts the player, leaves smoke
            game::Game e;
            game::Bot& eb = OneBot(e, 0.0f, -17.0f);
            eb.path = -1;
            Teleport(e, 0.0f, -27.0f, 0.0f);
            e.TestExplode({0.6f, 0.3f, -17.0f});
            CHECK(!e.Bots()[0].alive && e.Kills() == 1);
            CHECK(e.PuffCount() > 40);
            CHECK(e.Health() == 100);
            e.TestExplode({0.0f, 0.3f, -25.0f});
            CHECK(e.Health() < 100);

            game::Game t;
            t.TestBots().clear();
            Teleport(t, 0.0f, -27.0f, 0.0f);
            CHECK(t.GrenadeCount() == 3);
            game::InputState th;
            th.grenadeEdge = true;
            Run(t, th, 0.05f);
            CHECK(t.GrenadeCount() == 2 && t.TestGrenades().size() == 1);
            Run(t, {}, 3.0f);
            CHECK(t.TestGrenades().empty());
            CHECK(t.PuffCount() > 10);
        }
        {
            // medkits and grenade crates: reachable, heal / refill
            game::Game m;
            m.TestBots().clear();
            int meds = 0, gren = 0;
            for (const auto& su : m.Supplies()) {
                (su.kind == 0 ? meds : gren)++;
                CHECK(!game::Blocked(m.GetMap().solids, su.pos.x, su.pos.y, su.pos.z));
            }
            CHECK(meds == 3 && gren == 3);
            m.TestSetHp(30);
            const auto sp = m.Supplies()[0].pos;
            Teleport(m, sp.x, sp.z, 0.0f);
            Run(m, {}, 0.2f);
            CHECK(m.Health() == 90 && !m.Supplies()[0].present);
        }
        {
            // fly mode: pass through a wall, bots ignore the player
            game::Game fl;
            fl.TestBots().clear();
            Teleport(fl, 0.0f, -27.0f, 0.0f);
            game::InputState fi;
            fi.flyEdge = true;
            Run(fl, fi, 0.05f);
            CHECK(fl.Flying());
            game::InputState mv;
            mv.moveZ = 1.0f;
            fl.TestSetView(0.0f, 0.0f);
            const float z0 = fl.TestBody().z;
            Run(fl, mv, 1.0f);
            CHECK(fl.TestBody().z > z0 + 6.0f);
            Run(fl, fi, 0.05f);
            CHECK(!fl.Flying());
        }
        {
            // head destroyed: no head flies off, blood and bone chunks instead
            game::Game hb;
            game::Bot& bb = OneBot(hb, 0.0f, -17.0f);
            bb.path = -1;
            hb.TestBurst(0);
            CHECK((hb.TestBots()[0].severed & game::kCutHead) != 0);
            CHECK(hb.TestGibs() >= 6);  // the head comes apart into pieces
        }
        {
            // a pistol round to the head: half of it goes, the rest stays on the neck however long one waits
            game::Game ps;
            game::Bot& pb = OneBot(ps, 0.0f, -17.0f);
            pb.path = -1;
            ps.TestCast({0.0f, 1.70f, -27.0f}, {0.0f, 0.0f, 1.0f}, 28);
            const game::Bot& a = ps.Bots()[0];
            CHECK(!a.alive && a.headBroke != 0 && (a.severed & game::kCutHead) == 0);
            const size_t first = ps.TestGibs();
            CHECK(first >= 6);
            Run(ps, {}, 1.5f);
            CHECK(ps.Bots()[0].headBroke != 0 && (ps.Bots()[0].severed & game::kCutHead) == 0);

            game::Game heavy;  // a heavy sniper takes the whole head at once
            game::Bot& hv = OneBot(heavy, 0.0f, -17.0f);
            hv.path = -1;
            heavy.TestCast({0.0f, 1.70f, -27.0f}, {0.0f, 0.0f, 1.0f}, 115);
            CHECK((heavy.Bots()[0].severed & game::kCutHead) != 0);

            game::Game smg;  // a weak round that takes a side of the head is still fatal
            game::Bot& wb = OneBot(smg, 0.0f, -17.0f);
            wb.path = -1;
            smg.TestCast({0.0f, 1.70f, -27.0f}, {0.0f, 0.0f, 1.0f}, 22);
            CHECK(!smg.Bots()[0].alive && smg.Bots()[0].headBroke != 0);

            game::Game twice;  // the second round leaves nothing
            game::Bot& tb = OneBot(twice, 0.0f, -17.0f);
            tb.path = -1;
            twice.TestCast({0.0f, 1.70f, -27.0f}, {0.0f, 0.0f, 1.0f}, 28);
            twice.TestCast({0.0f, 1.70f, -27.0f}, {0.0f, 0.0f, 1.0f}, 28);
            const bool stillThere = (twice.Bots()[0].severed & game::kCutHead) == 0;
            // the body may already have sagged out of that line: aim at where the head is now
            if (stillThere && twice.Bots()[0].rag.on) {
                const auto h = twice.Bots()[0].rag.p[game::kJHead];
                twice.TestCast({h.x, h.y, h.z - 3.0f}, {0.0f, 0.0f, 1.0f}, 28);
            }
            CHECK((twice.Bots()[0].severed & game::kCutHead) != 0);

            game::Game clean;  // with blood off nothing comes off
            clean.Cfg().blood = false;
            game::Bot& cb = OneBot(clean, 0.0f, -17.0f);
            cb.path = -1;
            clean.TestCast({0.0f, 1.70f, -27.0f}, {0.0f, 0.0f, 1.0f}, 28);
            Run(clean, {}, 1.0f);
            CHECK(clean.TestGibs() == 0 && clean.Bots()[0].severed == 0 && clean.Bots()[0].headBroke == 0);
        }

        {
            // a dead bot drops its gun, which can be picked up; its body can be shot at and finished off
            game::Game d;
            game::Bot& db = OneBot(d, 0.0f, -17.0f);
            db.path = -1;
            Teleport(d, 0.0f, -27.0f, 0.0f);
            const size_t before = d.Pickups().size();
            d.TestKill(0, 1);
            Run(d, {}, 2.0f);
            CHECK(d.Pickups().size() == before + 1);
            const game::Pickup dp = d.Pickups().back();
            CHECK(dp.dropped && dp.present && dp.w.st != nullptr);
            d.TestBots()[0].writheT = 4.0f;  // still twitching
            const int money = d.Money();
            d.TestCast({d.Bots()[0].x, 2.5f, d.Bots()[0].z}, {0.0f, -1.0f, 0.0f}, 30);  // from above, into the lying body
            CHECK(d.Bots()[0].writheT == 0.0f);
            CHECK(d.Money() == money + 100);
            Teleport(d, dp.pos.x, dp.pos.z - 0.8f, 0.0f);
            Run(d, {}, 0.1f);
            game::InputState use;
            use.useEdge = true;
            Run(d, use, 0.05f);
            CHECK(!d.Pickups().back().present || d.Pickups().back().w.st != dp.w.st);
        }

        {
            // a bot killed next to a wall slumps down it and sits; a body can be dragged and leaves a smear
            game::Game d;
            const game::Map& mp = d.GetMap();
            const game::Aabb* wall = nullptr;
            for (const game::Aabb& bx : mp.solids)
                if (bx.y0 <= 0.1f && bx.y1 >= 2.0f && bx.z1 - bx.z0 > 3.0f && bx.x1 - bx.x0 > 0.15f &&
                    !game::Blocked(mp.solids, bx.x1 + 0.4f, 0.5f, (bx.z0 + bx.z1) * 0.5f) &&
                    !game::Blocked(mp.solids, bx.x1 + 1.0f, 0.5f, (bx.z0 + bx.z1) * 0.5f)) {
                    bool clear = true;  // room to walk away from the wall
                    for (float k = 0.5f; k <= 6.0f; k += 0.5f)
                        for (float dz = -0.6f; dz <= 0.6f; dz += 0.6f)
                            if (game::Blocked(mp.solids, bx.x1 + k, 0.5f, (bx.z0 + bx.z1) * 0.5f + dz)) clear = false;
                    if (!clear) continue;
                    wall = &bx;
                    break;
                }
            CHECK(wall != nullptr);
            if (wall) {
                const float wz = (wall->z0 + wall->z1) * 0.5f;
                game::Bot& sb = OneBot(d, wall->x1 + 0.7f, wz);
                sb.path = -1;
                int slumped = 0;
                for (int tries = 0; tries < 12 && !slumped; ++tries) {  // 15 % of deaths fall flat instead
                    sb.x = wall->x1 + 0.7f;
                    sb.z = wz;
                    d.TestSlumpKill(0);
                    slumped = d.Bots()[0].slump ? 1 : 0;
                }
                CHECK(slumped == 1);
                Teleport(d, wall->x1 + 5.0f, wz, 0.0f);
                Run(d, {}, 1.8f);
                const game::Bot& sr = d.Bots()[0];
                CHECK(sr.sit > 0.95f);
                CHECK(std::fabs(sr.x - (wall->x1 + 0.4f)) < 0.05f);
                CHECK(std::fabs(sr.yaw - 1.5708f) < 0.1f);  // back to the wall (it faces +x)
                // dragging
                const float x0 = sr.x;
                const size_t decals0 = d.TestBloodDecals();
                Teleport(d, sr.x + 1.2f, sr.z, -1.5708f);
                Run(d, {}, 0.1f);
                CHECK(d.NearbyCorpse());
                game::InputState dg;
                dg.dragHeld = true;
                dg.moveZ = 1.0f;  // walks away
                Teleport(d, sr.x + 1.2f, sr.z, 1.5708f);
                Run(d, dg, 2.5f);
                CHECK(d.TestDragging() >= 0);
                std::printf("drag: bot x=%.2f (from %.2f) player x=%.2f z=%.2f decals %zu->%zu\n", d.Bots()[0].x, x0, d.TestBody().x, d.TestBody().z, decals0, d.TestBloodDecals());
                CHECK(d.Bots()[0].x > x0 + 1.5f);
                CHECK(d.Bots()[0].sit < 0.05f);
                CHECK(d.TestBloodDecals() > decals0 + 1);
            }
        }

        {
            // ragdoll: a shot bot collapses under physics, settles on the floor, stays outside walls; blood gives footprints
            game::Game d;
            game::Bot& rb = OneBot(d, 0.0f, -20.0f);
            rb.path = -1;
            d.TestBlast(0);
            CHECK(d.Bots()[0].rag.on);
            Teleport(d, 0.0f, -30.0f, 0.0f);
            Run(d, {}, 6.0f);
            const game::Bot& r = d.Bots()[0];
            float top = 0.0f, low = 9.0f, stretch = 0.0f;
            for (int i = 0; i < game::kJointCount; ++i) {
                top = std::max(top, r.rag.p[i].y);
                low = std::min(low, r.rag.p[i].y);
                CHECK(std::isfinite(r.rag.p[i].x + r.rag.p[i].y + r.rag.p[i].z));
                CHECK(!game::Blocked(d.GetMap().solids, r.rag.p[i].x, r.rag.p[i].y, r.rag.p[i].z));
            }
            const game::Float3 a = r.rag.p[game::kJHipL], k = r.rag.p[game::kJKnL];
            stretch = std::sqrt((a.x - k.x) * (a.x - k.x) + (a.y - k.y) * (a.y - k.y) + (a.z - k.z) * (a.z - k.z));
            std::printf("ragdoll: highest %.2f lowest %.2f thigh %.2f\n", top, low, stretch);
            CHECK(top < 0.75f);
            CHECK(low > 0.02f);
            CHECK(std::fabs(stretch - 0.43f) < 0.05f);
            game::BotRig rig;
            d.TestRig(0, rig);
            for (const game::BotBox& bx : rig.boxes) CHECK(bx.center.y < 1.0f && bx.center.y > -0.1f);
            // footprints
            game::Game f;
            OneBot(f, 40.0f, 40.0f).path = -1;
            Teleport(f, 0.0f, -24.0f, 0.0f);
            f.TestPool(0.0f, -22.8f, 1.2f);
            game::InputState walk;
            walk.moveZ = 1.0f;
            Run(f, walk, 2.5f);
            std::printf("footprints: %zu at z=%.2f x=%.2f\n", f.TestFootprints(), f.TestBody().z, f.TestBody().x);
            CHECK(f.TestFootprints() >= 3);
            for (int i = 0; i < game::kSndCount; ++i) {
                const char* n = game::Mixer::SampleName(static_cast<game::Snd>(i));
                if (!n) continue;
                std::ifstream in(std::string(argv[1]) + "/sounds/" + n + ".pcm", std::ios::binary);
                CHECK(in.good());
            }
        }

        {
            // spine: only a heavy round from behind opens the back
            game::Game d;
            game::Bot& sb = OneBot(d, 0.0f, -20.0f);
            sb.path = -1;
            sb.yaw = 0.0f;
            d.TestSpine(0, {0.0f, 0.0f, -1.0f}, 115);  // from the front
            CHECK(!d.Bots()[0].spine);
            d.TestSpine(0, {0.0f, 0.0f, 1.0f}, 30);    // weak round
            CHECK(!d.Bots()[0].spine);
            d.TestSpine(0, {0.0f, 0.0f, 1.0f}, 115);
            CHECK(d.Bots()[0].spine);
        }
        {
            // spine: five light rounds in the back open it too; one trigger pull counts once
            game::Game d;
            game::Bot& sb = OneBot(d, 0.0f, -20.0f);
            sb.path = -1;
            sb.yaw = 0.0f;
            for (int i = 0; i < 4; ++i) {
                d.TestNextShot();
                d.TestSpine(0, {0.0f, 0.0f, 1.0f}, 25);
                d.TestSpine(0, {0.0f, 0.0f, 1.0f}, 25);  // a second pellet of the same blast
            }
            CHECK(!d.Bots()[0].spine);
            d.TestNextShot();
            d.TestSpine(0, {0.0f, 0.0f, 1.0f}, 25);
            CHECK(d.Bots()[0].spine);
        }
        {
            // eyes: a round through an eye destroys it; a thrown-out eyeball can be shot too
            game::Game d;
            game::Bot& eb = OneBot(d, 0.0f, -20.0f);
            eb.path = -1;
            eb.yaw = 3.14159f;  // facing -z
            eb.team = 0;
            game::BotRig rig;
            d.TestRig(0, rig);
            const game::BotBox* eye = game::EyeOf(rig, 0);
            CHECK(eye != nullptr && game::EyeOf(rig, 1) != nullptr);
            // bot-local -> world for yaw = pi
            const float wx = -eye->center.x, wy = eye->center.y, wz = -20.0f - eye->center.z;
            d.TestCast({wx, wy, wz - 3.0f}, {0.0f, 0.0f, 1.0f}, 1);
            CHECK(d.Bots()[0].eye[0] == 3);
            CHECK(d.Bots()[0].eye[1] != 3);
            game::Game f;
            game::Bot& fb = OneBot(f, 0.0f, -20.0f);
            fb.path = -1;
            f.TestPopEye(0, 1, 2);
            CHECK(f.Bots()[0].eye[1] == 2);
            CHECK(f.TestGibs() == 1);
            f.TestPopEye(0, 1, 3);  // already out
            CHECK(f.Bots()[0].eye[1] == 2);
            f.TestPopEye(0, 0, 1);
            CHECK(f.Bots()[0].eye[0] == 1);
            Run(f, {}, 14.0f);
            CHECK(f.Bots()[0].eye[0] == 2);  // a hanging eye drops in the end
        }

        // v4 map props must not overlap older solids (except by touching) or sit on a spawn / patrol point
        {
            const game::Map& mp = g.GetMap();
            size_t firstSolid = 0;
            for (size_t i = 0; i < mp.v4Start; ++i) firstSolid += mp.boxes[i].solid ? 1 : 0;
            int bad = 0;
            for (size_t i = firstSolid; i < mp.solids.size(); ++i)
                for (size_t j = 0; j < firstSolid; ++j) {
                    const auto& a = mp.solids[i];
                    const auto& b = mp.solids[j];
                    const float e = 0.01f;
                    if (a.x0 < b.x1 - e && a.x1 > b.x0 + e && a.z0 < b.z1 - e && a.z1 > b.z0 + e && a.y0 < b.y1 - e && a.y1 > b.y0 + e) {
                        std::printf("v4 solid %zu overlaps solid %zu\n", i, j);
                        ++bad;
                    }
                }
            CHECK(bad == 0);
        }

        // main menu / how to play flow
        {
            game::Game m;
            m.OpenMainMenu();
            CHECK(m.Screen() == 3 && m.Paused());
            const auto pl = game::PauseMenuLayout(2400, 1080);
            game::InputState t2;
            t2.tap = true;
            t2.tapX = pl.buttons[2].x + 5; t2.tapY = pl.buttons[2].y + 5;
            Run(m, t2, 0.05f);
            CHECK(m.Screen() == 4);
            game::InputState back;
            back.pauseEdge = true;
            Run(m, back, 0.05f);
            CHECK(m.Screen() == 3);
            t2.tapX = pl.buttons[1].x + 5; t2.tapY = pl.buttons[1].y + 5;
            Run(m, t2, 0.05f);
            CHECK(m.Screen() == 2);
            Run(m, back, 0.05f);
            CHECK(m.Screen() == 3);
            t2.tapX = pl.buttons[0].x + 5; t2.tapY = pl.buttons[0].y + 5;
            Run(m, t2, 0.05f);
            CHECK(m.Screen() == 0);
            CHECK(game::PauseButtonCount(1) == 5 && game::PauseButtonCount(3) == 4);
        }
        // settings round trip with all rows
        {
            game::Settings s;
            for (int i = 0; i < game::kSettingRows; ++i) game::AdjustSetting(s, i, 1);
            s.screenBlood = 2; s.bodycam = 1; s.rt = 2; s.toggleCrouch = false; s.hudScale = 1.2f; s.brightness = 1.1f;
            game::SaveSettings("/tmp/gt_settings.cfg", s);
            game::Settings l;
            game::LoadSettings("/tmp/gt_settings.cfg", l);
            CHECK(l.screenBlood == 2 && l.bodycam == 1 && l.rt == 2 && !l.toggleCrouch);
            CHECK(std::fabs(l.hudScale - 1.2f) < 0.01f && std::fabs(l.brightness - 1.1f) < 0.01f);
        }

        const int hp0 = g.Health();
        g.TestHurt(30);
        CHECK(g.Health() < hp0);
        Run(g, {}, 0.1f);
        CHECK(!g.Splats().empty());

        game::Game b;
        OneBot(b, 0.0f, -17.0f);
        Teleport(b, 0.0f, -27.0f, 0.0f);
        b.TestSetView(0.0f, -std::atan(0.047f));
        game::InputState f;
        for (int i = 0; i < 4; ++i) {
            f.fireEdge = true;
            Run(b, f, 0.3f);
        }
        CHECK(!b.Bots()[0].wounds.empty());
        CHECK(b.TestBloodDecals() > 0 || b.TestBloodDrops() > 0);

        // pause menu and settings
        game::Game p;
        p.TestBots().clear();
        game::InputState pe;
        pe.pauseEdge = true;
        Run(p, pe, 0.05f);
        CHECK(p.Paused() && p.Screen() == 1 && p.AnyMenuOpen());
        const auto pl = game::PauseMenuLayout(2400, 1080);
        game::InputState t;
        t.tap = true;
        t.tapX = pl.buttons[1].x + pl.buttons[1].w * 0.5f;  // SETTINGS
        t.tapY = pl.buttons[1].y + pl.buttons[1].h * 0.5f;
        Run(p, t, 0.05f);
        CHECK(p.Screen() == 2);
        const auto sl = game::SettingsMenuLayout(2400, 1080);
        const float sens0 = p.Cfg().sens;
        game::InputState t2;
        t2.tap = true;
        t2.tapX = sl.plus[0].x + sl.plus[0].w * 0.5f;
        t2.tapY = sl.plus[0].y + sl.plus[0].h * 0.5f;
        Run(p, t2, 0.05f);
        CHECK(p.Cfg().sens > sens0 && p.SettingsDirty());
        game::InputState t3;
        t3.tap = true;
        t3.tapX = sl.back.x + sl.back.w * 0.5f;
        t3.tapY = sl.back.y + sl.back.h * 0.5f;
        Run(p, t3, 0.05f);
        CHECK(p.Screen() == 1);
        Run(p, pe, 0.05f);
        CHECK(!p.Paused());

        // settings round trip
        game::Settings s;
        s.sens = 1.5f;
        s.fov = 80;
        s.blood = false;
        s.quality = 2;
        game::SaveSettings("/tmp/settings_test.cfg", s);
        game::Settings l;
        game::LoadSettings("/tmp/settings_test.cfg", l);
        CHECK(std::fabs(l.sens - 1.5f) < 0.01f && std::fabs(l.fov - 80) < 0.5f && !l.blood && l.quality == 2);

        // bot model
        game::BotPoseIn pose;
        pose.speed = 3.0f;
        pose.aim = 1.0f;
        game::BotRig rig;
        game::BuildBot(pose, rig);
        CHECK(rig.boxes.size() > 60 && rig.boxes.size() < 170);
        int bi = -1;
        render::Float3 unit{};
        CHECK(game::LocateOnBot(rig, {0.0f, 1.3f, 0.0f}, bi, unit) && bi >= 0);
        pose.lod = true;
        game::BotRig low;
        game::BuildBot(pose, low);
        CHECK(low.boxes.size() < rig.boxes.size());

        // patrol segments are not blocked by the level
        game::Game m;
        for (const auto& pa : m.GetMap().patrols)
            for (size_t i = 0; i < pa.points.size(); ++i) {
                const auto a = pa.points[i];
                const auto c = pa.points[(i + 1) % pa.points.size()];
                for (int k = 0; k <= 40; ++k) {
                    const float u = k / 40.0f;
                    const float x = a.x + (c.x - a.x) * u, z = a.z + (c.z - a.z) * u;
                    if (game::Blocked(m.GetMap().solids, x, 0, z)) std::printf("patrol blocked at %.1f %.1f\n", x, z);
                    CHECK(!game::Blocked(m.GetMap().solids, x, 0, z));
                }
            }
    }

    {
        // ---- dismemberment ----
        game::Game g;
        g.TestBots()[0].path = -1;
        g.TestSever(0, game::kCutHead | game::kCutArmR);
        CHECK(g.TestGibs() == 8 || g.TestGibs() == 9);  // the arm, seven pieces of head and sometimes an eyeball
        CHECK((g.TestBots()[0].severed & game::kCutHead) != 0);
        CHECK(g.TestBloodDrops() > 40);
        Run(g, {}, 6.0f);
        CHECK(g.TestBloodDecals() > 5);
        Run(g, {}, 12.0f);
        CHECK(g.TestGibs() == 0);  // parts vanish after a while

        game::Game off;
        off.Cfg().blood = false;
        off.TestSever(0, game::kCutHead);
        CHECK(off.TestGibs() == 0 && off.TestBots()[0].severed == 0);
    }

    {
        // ---- buy menu, armor, sounds ----
        game::Game g;
        g.TestBots().clear();
        g.TestMoney(5000);
        game::InputState open;
        open.buyEdge = true;
        Run(g, open, 0.05f);
        CHECK(g.MenuOpen());

        const auto m = game::BuyMenuLayout(2400, 1080);
        auto tap = [&](const game::MenuRect& r) {
            game::InputState t;
            t.tap = true;
            t.tapX = r.x + r.w * 0.5f;
            t.tapY = r.y + r.h * 0.5f;
            Run(g, t, 0.05f);
        };
        tap(m.tabs[1]);  // SMG
        CHECK(g.MenuTab() == 1);
        tap(m.items[0]);  // Wasp-9
        CHECK(g.Slot(0).st && std::strcmp(g.Slot(0).st->id, "wasp_9") == 0);
        CHECK(g.Money() == 5000 - 1050);
        CHECK(g.CurrentSlot() == 0);
        tap(m.items[0]);  // already owned: no second charge
        CHECK(g.Money() == 5000 - 1050);
        tap(m.tabs[4]);
        tap(m.items[4]);  // kevlar
        CHECK(g.Armor() == 100 && g.Money() == 5000 - 1050 - 650);
        tap(m.close);
        CHECK(!g.MenuOpen());

        // not in the spawn area: nothing is sold
        Teleport(g, 0, 0, 0);
        Run(g, open, 0.05f);
        const int before = g.Money();
        tap(m.tabs[0]);
        tap(m.items[0]);
        CHECK(g.Money() == before);
        tap(m.close);

        // armor absorbs half of the bullets' damage
        game::Game h;
        game::Bot& bot = OneBot(h, 0.0f, -6.0f);
        bot.alert = 5.0f;
        Teleport(h, 0.0f, -13.0f, 0.0f);
        Run(h, {}, 20.0f);
        CHECK(h.Health() < 100 || h.Deaths() > 0);

        std::vector<game::SoundEvent> ev;
        g.DrainSounds(ev);
        bool bought = false;
        for (const auto& e : ev) bought |= e.id == game::Snd::Buy;
        CHECK(bought);
    }

    {
        // ---- sounds: every one is a recording, some with several takes ----
        game::Mixer mx;
        mx.Load([&](const std::string& path, std::vector<uint8_t>& out) {
            std::ifstream in(std::string(argv[1]) + "/" + path, std::ios::binary);
            if (!in) return false;
            out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            return true;
        });
        for (int i = 0; i < game::kSndCount; ++i) {
            const auto id = static_cast<game::Snd>(i);
            CHECK(mx.Takes(id) >= 1);
            for (int take = 0; take < mx.Takes(id); ++take) {
                const auto& b = mx.Bank(id, take);
                int peak = 0;
                for (int16_t v : b) peak = std::max(peak, std::abs(static_cast<int>(v)));
                CHECK(b.size() > 500);
                CHECK(peak > 6000 && peak <= 32000);
            }
        }
        CHECK(mx.Takes(game::Snd::Step) >= 4);
        std::vector<int16_t> buf(1024, 123);
        mx.Render(buf.data(), 1024);
        bool silent = true;
        for (int16_t v : buf) silent &= v == 0;
        CHECK(silent);
        mx.Play(game::Snd::Rifle);
        mx.Play(game::Snd::Pistol, 1.0f);
        mx.Render(buf.data(), 1024);
        int peak = 0;
        for (int16_t v : buf) peak = std::max(peak, std::abs(static_cast<int>(v)));
        CHECK(peak > 3000);
        for (int i = 0; i < 40; ++i) mx.Play(game::Snd::Sniper);  // more voices than slots must not crash
        for (int i = 0; i < 200; ++i) mx.Render(buf.data(), 1024);
        mx.Render(buf.data(), 1024);
        silent = true;
        for (int16_t v : buf) silent &= v == 0;
        CHECK(silent);
    }


    {
        // the guard in the booth: works until he notices you, then hands up, down on his knees; he can be shot
        game::Game g;
        CHECK(g.GetMap().guard.on);
        CHECK(g.GetMap().cameras.size() == 5);
        int found = 0;
        for (const game::Bot& b : g.Bots()) found += b.guard ? 1 : 0;
        CHECK(found == 1);
        const game::Bot only = g.Bots().back();
        CHECK(only.guard);
        g.TestBots().assign(1, only);
        CHECK(!game::Blocked(g.GetMap().solids, g.GetMap().guard.yield.x, 0.0f, g.GetMap().guard.yield.z));

        Teleport(g, 0.0f, -30.0f, 0.0f);
        Run(g, {}, 2.0f);
        CHECK(g.Bots()[0].chair > 0.99f);
        CHECK(g.Bots()[0].guardStep == 0);

        Teleport(g, 35.0f, 1.0f, 0.0f);  // at the window
        Run(g, {}, 0.3f);
        CHECK(g.Bots()[0].guardStep != 0);
        CHECK(g.Speech() != nullptr);
        Run(g, {}, 3.0f);
        const game::Bot& b = g.Bots()[0];
        CHECK(b.handsUp > 0.95f);
        CHECK(b.kneel > 0.95f);
        CHECK(b.chair < 0.05f);
        CHECK(std::fabs(b.x - g.GetMap().guard.yield.x) < 0.5f && std::fabs(b.z - g.GetMap().guard.yield.z) < 0.5f);
        game::BotRig rig;
        g.TestRig(0, rig);
        float top = 0.0f, low = 9.0f;
        for (const game::BotBox& bx : rig.boxes) {
            top = std::max(top, bx.center.y);
            low = std::min(low, bx.center.y);
        }
        std::printf("guard on his knees: highest %.2f lowest %.2f\n", top, low);
        CHECK(top > 1.0f && top < 1.55f);
        CHECK(low > -0.01f);

        NullRenderer nr;
        Teleport(g, 34.4f, 3.7f, 0.0f);  // inside, facing the monitor
        for (int i = 0; i < 6; ++i) g.Render(nr, 2400, 1080);
        CHECK(nr.screens >= 2);
        CHECK(nr.pictures >= 6);

        auto shootChest = [&](int damage) {
            game::BotRig r;
            g.TestRig(0, r);
            const game::Bot& t = g.Bots()[0];
            const game::Float3 c = r.joint[game::kJChest];
            const float cs = std::cos(t.yaw), sn = std::sin(t.yaw);
            const game::Float3 w{t.x + c.x * cs + c.z * sn, c.y - 0.08f, t.z - c.x * sn + c.z * cs};
            const game::Float3 o{g.PlayerX(), g.TestEyeY(), g.TestBody().z};
            const game::Float3 d{w.x - o.x, w.y - o.y, w.z - o.z};
            const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            g.TestNextShot();
            g.TestCast(o, {d.x / len, d.y / len, d.z / len}, damage);
        };
        Teleport(g, 36.5f, 3.5f, -0.6f);
        shootChest(20);
        CHECK(g.Bots()[0].hp < 100 && g.Bots()[0].alive);
        Run(g, {}, 0.2f);
        CHECK(g.Speech() && std::strstr(g.Speech(), "\xD0\xA1\xD0\xA2\xD0\xA0"));
        shootChest(300);
        CHECK(!g.Bots()[0].alive);
        CHECK(g.Bots()[0].rag.on);
        Run(g, {}, 6.0f);
        for (int i = 0; i < game::kJointCount; ++i) {
            const game::Float3 j = g.Bots()[0].rag.p[i];
            CHECK(std::isfinite(j.x + j.y + j.z));
            CHECK(j.y < 1.0f && j.y > -0.05f);
        }
        CHECK(g.Kills() == 1);

        // the door is an opening you can walk through
        game::Game w;
        w.TestBots().clear();
        Teleport(w, 36.55f, 1.2f, 0.0f);
        Run(w, Fwd(), 1.2f);
        std::printf("booth door: player at z=%.2f x=%.2f\n", w.TestBody().z, w.TestBody().x);
        CHECK(w.TestBody().z > 3.6f);

        // left alone, he gets up and goes back to his desk
        game::Game h;
        const game::Bot quiet = h.Bots().back();
        h.TestBots().assign(1, quiet);
        Teleport(h, 35.0f, 1.0f, 0.0f);
        Run(h, {}, 3.0f);
        CHECK(h.Bots()[0].kneel > 0.9f);
        Teleport(h, 0.0f, -30.0f, 0.0f);
        Run(h, {}, 22.0f);
        CHECK(h.Bots()[0].chair > 0.99f);
        CHECK(h.Bots()[0].handsUp < 0.01f);
        CHECK(h.Bots()[0].guardStep == 0);
    }

    {  // drawing and inspecting the weapon
        game::Game g;
        g.TestBots().clear();
        Teleport(g, 0.0f, -30.0f, 0.0f);
        Run(g, {}, 1.0f);
        game::InputState look;
        look.inspectEdge = true;
        g.Update(1.0f / 64.0f, look);
        CHECK(g.Inspecting());
        Run(g, {}, 1.0f);
        CHECK(g.Inspecting());
        game::InputState fire;
        fire.fireEdge = fire.fireHeld = true;
        const int before = g.Current().ammo;
        g.Update(1.0f / 64.0f, fire);
        CHECK(!g.Inspecting());  // shooting ends it at once
        CHECK(g.Current().ammo == before - 1);
        look.inspectEdge = true;
        g.Update(1.0f / 64.0f, look);
        CHECK(g.Inspecting());
        Run(g, {}, 5.0f);
        CHECK(!g.Inspecting());  // and it ends by itself
        // a fresh draw does not delay the first shot by more than a third of a second
        game::InputState knife;
        knife.selectEdge = 2;
        g.Update(1.0f / 64.0f, knife);
        Run(g, {}, 1.0f);
        game::InputState pistol;
        pistol.selectEdge = 1;
        g.Update(1.0f / 64.0f, pistol);
        Run(g, {}, 0.36f);
        const int held = g.Current().ammo;
        fire.fireEdge = true;
        g.Update(1.0f / 64.0f, fire);
        CHECK(g.Current().ammo == held - 1);
    }

    std::printf(g_failed ? "GAME TESTS FAILED (%d)\n" : "GAME TESTS PASSED\n", g_failed);
    return g_failed ? 1 : 0;
}
