// What the bots see, hear and decide: patrols, searching, fire fights from cover, flanking, getting away from grenades.
#include <algorithm>
#include <cmath>

#include "game/Game.h"

namespace game {

namespace {

constexpr int kMagazine = 30;

float SmoothStep(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float Approach(float v, float target, float rate) { return v + std::clamp(target - v, -rate, rate); }

float Wrap(float a) {
    while (a > gm::kPi) a -= 2.0f * gm::kPi;
    while (a < -gm::kPi) a += 2.0f * gm::kPi;
    return a;
}

float Flat(Float3 a, Float3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z)); }

void Turn(Bot& b, float target, float rate, float dt) { b.yaw += std::clamp(Wrap(target - b.yaw), -rate * dt, rate * dt); }

}  // namespace

// Something loud happened at `p`: everybody in earshot wants to know what it was.
void Game::MakeNoise(Float3 p, float radius) {
    for (Bot& b : bots_) {
        if (!b.alive) continue;
        const float d = Flat(p, {b.x, 0.0f, b.z});
        if (d > radius) continue;
        if (b.guard) {  // a shot close by is all it takes
            if (d < 12.0f) b.startled = true;
            continue;
        }
        BotMind& m = b.mind;
        if (m.hearIn < 0.0f) m.hearIn = 0.25f + Rand() * 0.55f;
        const float off = d * 0.07f;  // the further away, the vaguer the direction
        m.heard = {p.x + (Rand() - 0.5f) * off * 2.0f, 0.0f, p.z + (Rand() - 0.5f) * off * 2.0f};
    }
}

// Sets a new destination; the route is searched again only when the goal has moved or time has passed.
void Game::BotGoTo(Bot& b, Float3 goal) {
    BotMind& m = b.mind;
    goal.z = std::max(goal.z, kBotMinZ + 0.4f);  // as far as the edge of the spawn yard, no further
    if ((m.hasGoal || m.noRoute) && m.repath > 0.0f && Flat(goal, m.goal) < 0.8f) return;
    m.goal = goal;
    m.at = 0;
    m.repath = 1.2f + Rand() * 0.5f;
    m.hasGoal = nav_.FindPath({b.x, 0.0f, b.z}, goal, m.route);
    m.noRoute = !m.hasGoal;
}

// Walks the route. `look` >= 0 keeps that heading (strafing while aiming). False once there (or stuck).
bool Game::BotWalk(Bot& b, float dt, float speed, float look) {
    BotMind& m = b.mind;
    if (!m.hasGoal || b.path < 0) return false;  // a sentry keeps its post
    while (m.at < m.route.size() && Flat(m.route[m.at], {b.x, 0.0f, b.z}) < 0.3f) ++m.at;
    if (m.at >= m.route.size()) {
        m.hasGoal = false;
        return false;
    }
    if (b.limp > 0.0f) speed *= 0.45f;
    const float ang = std::atan2(m.route[m.at].x - b.x, m.route[m.at].z - b.z);
    if (look < 0.0f) {
        Turn(b, ang, 7.0f, dt);
        if (std::fabs(Wrap(ang - b.yaw)) > 1.2f) return true;  // turn first
    } else {
        Turn(b, look, 7.0f, dt);
    }
    if (!BotStep(b, ang, speed * dt)) {
        // brushing a corner: try to slide past it
        if (!BotStep(b, ang + 0.8f, speed * dt) && !BotStep(b, ang - 0.8f, speed * dt)) {
            m.stuck += dt;
            if (m.stuck > 0.6f) {  // wedged: give this route up and let the caller plan again
                m.stuck = 0.0f;
                m.repath = 0.0f;
                m.hasGoal = false;
                return false;
            }
        }
    } else {
        m.stuck = 0.0f;
    }
    return true;
}

// A spot nearby where a crouching body cannot be seen from `eye`, with a place beside it to shoot from.
bool Game::FindCover(Bot& b, Float3 eye, float reach) {
    BotMind& m = b.mind;
    const Float3 here{b.x, 0.0f, b.z};
    float best = 1e9f;
    bool found = false;
    for (int i = 0; i < 40; ++i) {
        const float a = (static_cast<float>(i) + Rand()) * 2.39996f, r = 1.0f + reach * std::sqrt((static_cast<float>(i) + Rand()) / 40.0f);
        const Float3 p{b.x + std::sin(a) * r, 0.0f, b.z + std::cos(a) * r};
        if (!nav_.Walkable(p.x, p.z) || LineOfSight(map_.solids, eye, {p.x, 1.05f, p.z})) continue;
        Float3 peek = p;
        bool can = false;
        for (int k = 0; k < 8 && !can; ++k) {
            const float pa = static_cast<float>(k) * 0.7853982f;
            for (float step : {0.8f, 1.4f}) {
                const Float3 q{p.x + std::sin(pa) * step, 0.0f, p.z + std::cos(pa) * step};
                if (nav_.Walkable(q.x, q.z) && LineOfSight(map_.solids, eye, {q.x, 1.55f, q.z})) {
                    peek = q;
                    can = true;
                    break;
                }
            }
        }
        float crowd = 0.0f;
        for (const Bot& o : bots_)
            if (&o != &b && o.alive && o.mind.hasCover && Flat(o.mind.cover, p) < 1.6f) crowd = 8.0f;
        const float score = Flat(here, p) + 0.25f * std::fabs(Flat(eye, p) - 13.0f) + (can ? 0.0f : 5.0f) + crowd;
        if (score < best) {
            best = score;
            m.cover = p;
            m.peek = peek;
            found = true;
        }
    }
    m.hasCover = found;
    return found;
}

void Game::BotShoot(Bot& b, float dist) {
    Emit(Snd::BotShot, std::clamp(1.1f - dist / 38.0f, 0.18f, 1.0f));
    BotMind& m = b.mind;
    float chance = std::clamp(0.44f - dist * 0.009f, 0.07f, 0.42f);
    chance *= 0.55f + 0.45f * std::min(1.0f, m.tracking / 1.1f);  // the sights settle the longer it can see
    if (speedMs_ > 3.2f) chance *= 0.65f;
    if (b.speed > 0.7f) chance *= 0.55f;
    if (b.hp < 40) chance *= 0.75f;
    chance *= 1.0f - 0.18f * SmoothStep(crouchT_);
    // a near miss still rattles the camera
    if (dist < 24.0f) trauma_ = std::min(1.0f, trauma_ + 0.012f);
    if (Rand() < chance) {
        const float toBot = std::atan2(b.x - body_.x, b.z - body_.z);
        DamagePlayer(4 + static_cast<int>(Rand() * 4.0f), Wrap(toBot - yaw_));
    }
}

// Running for it: somewhere out of sight and away from the player.
void Game::BotFlee(Bot& b, float dt) {
    BotMind& m = b.mind;
    if (!m.hasGoal || m.tactic != kTacEvade) {
        const Float3 eye = Eye();
        Float3 goal{b.x, 0.0f, b.z};
        float best = -1e9f;
        for (int i = 0; i < 24; ++i) {
            const float a = static_cast<float>(i) * 0.2618f, r = 5.0f + Rand() * 11.0f;
            const Float3 p{b.x + std::sin(a) * r, 0.0f, b.z + std::cos(a) * r};
            if (!nav_.Walkable(p.x, p.z)) continue;
            const float score = Flat(p, eye) - 0.6f * r + (LineOfSight(map_.solids, eye, {p.x, 1.1f, p.z}) ? 0.0f : 9.0f);
            if (score > best) {
                best = score;
                goal = p;
            }
        }
        m.tactic = kTacEvade;
        m.repath = 0.0f;
        BotGoTo(b, goal);
    }
    if (!BotWalk(b, dt, 4.8f, -1.0f)) b.stateT = 0.0f;
}

void Game::ThinkBot(Bot& b, float dt) {
    BotMind& m = b.mind;
    const Float3 eye = Eye();
    const Float3 me{b.x, 0.0f, b.z};
    const float dist = Flat(me, eye);
    const float toPlayer = std::atan2(eye.x - b.x, eye.z - b.z);
    const float diff = Wrap(toPlayer - b.yaw);
    const Float3 myEye{b.x, 1.55f - 0.45f * b.crouchT, b.z};

    // ---- eyes ----
    const bool alerted = m.knows && m.sinceSeen < 8.0f;
    const bool safe = InSpawn();  // the player is in the spawn yard: as good as not there
    bool sees = false;
    if (alive_ && !fly_ && !safe && dist < 45.0f && (std::fabs(diff) < (alerted || b.alert > 0.0f ? 2.0f : 1.25f) || dist < 2.5f))
        sees = LineOfSight(map_.solids, myEye, {eye.x, eye.y - 0.1f, eye.z}) || LineOfSight(map_.solids, myEye, {eye.x, eye.y - 0.55f, eye.z});
    if (sees) {
        const float need = 0.14f + dist * 0.005f + std::fabs(diff) * 0.10f + (alerted || b.alert > 0.0f ? 0.0f : 0.22f);
        m.react += dt;
        if (m.react >= need) m.spotted = true;
        else Turn(b, toPlayer, 3.0f, dt);
    } else {
        m.react = std::max(0.0f, m.react - dt * 0.6f);
    }
    const bool engaged = sees && m.spotted;
    m.sinceSeen += dt;
    if (engaged) {
        if (m.sinceSeen > 6.0f) m.callIn = 0.5f + Rand() * 0.5f;  // shouts the others over
        m.sinceSeen = 0.0f;
        m.lastSeen = {eye.x, 0.0f, eye.z};
        m.knows = true;
        b.alert = 4.0f;
        m.tracking += dt;
    } else {
        m.tracking = std::max(0.0f, m.tracking - dt * 1.5f);
        if (m.sinceSeen > 0.8f) m.spotted = false;
    }
    if (!alive_ || safe) {  // nothing to look for
        m.knows = m.spotted = false;
        if (safe) m.callIn = m.hearIn = -1.0f;
        const bool hiding = safe && alive_ && (m.tactic == kTacCover || m.tactic == kTacEvade);
        if (m.tactic != kTacPatrol && !hiding) {
            m.tactic = kTacPatrol;
            m.hasGoal = false;
        }
    }

    // ---- the call to the others ----
    if (m.callIn >= 0.0f) {
        m.callIn -= dt;
        if (m.callIn < 0.0f) {
            for (Bot& o : bots_) {
                if (&o == &b || !o.alive || o.guard || Flat(me, {o.x, 0.0f, o.z}) > 32.0f || o.mind.sinceSeen < 2.0f) continue;
                o.mind.lastSeen = m.lastSeen;
                o.mind.knows = true;
                o.mind.sinceSeen = 1.0f;
                if (o.mind.tactic == kTacPatrol || o.mind.tactic == kTacInvestigate) {
                    o.mind.tactic = o.id % 3 == 0 ? kTacFlank : o.id % 3 == 1 ? kTacPush : kTacInvestigate;
                    o.mind.hasGoal = false;
                    o.mind.tacticT = 0.0f;
                }
            }
        }
    }
    // ---- ears ----
    if (m.hearIn >= 0.0f) {
        m.hearIn -= dt;
        if (m.hearIn < 0.0f && !engaged && alive_) {
            m.lastSeen = m.heard;
            m.knows = true;
            m.sinceSeen = std::min(m.sinceSeen, 2.0f);
            b.alert = 4.0f;
            if (m.tactic == kTacPatrol || m.tactic == kTacInvestigate) {
                m.tactic = kTacInvestigate;
                m.hasGoal = false;
                m.tacticT = 0.0f;
                m.searches = 0;
            }
        }
    }
    // ---- a friend on the floor is a reason to look around ----
    if (!m.knows && m.tactic == kTacPatrol)
        for (const Bot& o : bots_)
            if (&o != &b && !o.alive && o.deadT < 6.0f && Flat(me, {o.x, 0.0f, o.z}) < 9.0f &&
                LineOfSight(map_.solids, myEye, {o.x, 0.3f, o.z})) {
                m.lastSeen = {o.x, 0.0f, o.z};
                m.knows = true;
                m.sinceSeen = 3.0f;
                m.tactic = kTacInvestigate;
                m.hasGoal = false;
                break;
            }

    // ---- grenade! ----
    for (const Grenade& g : thrown_) {
        const Float3 at{g.p.x, 0.0f, g.p.z};
        const float d = Flat(me, at);
        if (d > 6.0f || m.tactic == kTacEvade || !LineOfSight(map_.solids, myEye, {g.p.x, g.p.y + 0.15f, g.p.z})) continue;
        const float inv = 1.0f / std::max(0.2f, d);
        Float3 away{b.x + (b.x - at.x) * inv * 8.0f, 0.0f, b.z + (b.z - at.z) * inv * 8.0f};
        if (!nav_.Walkable(away.x, away.z)) away = {b.x - (b.z - at.z) * inv * 6.0f, 0.0f, b.z + (b.x - at.x) * inv * 6.0f};
        m.tactic = kTacEvade;
        m.tacticT = 2.2f;
        m.repath = 0.0f;
        BotGoTo(b, away);
        Emit(Snd::NoNo, VoiceGain(b) * 0.8f);
    }

    // ---- hit or shot at ----
    const bool hurt = b.hp < m.lastHp;
    m.lastHp = b.hp;
    const bool pinned = m.suppressed > 0.0f;
    m.suppressed = std::max(0.0f, m.suppressed - dt);
    if (hurt && alive_ && !safe) {  // it knows where that came from
        m.lastSeen = {eye.x, 0.0f, eye.z};
        m.knows = true;
        m.sinceSeen = std::min(m.sinceSeen, 0.2f);
        b.alert = 5.0f;
        if (m.tactic == kTacPatrol || m.tactic == kTacInvestigate) {
            m.tactic = kTacEngage;
            m.hasGoal = false;
        }
    }
    if (m.reload > 0.0f) {
        m.reload -= dt;
        if (m.reload <= 0.0f) m.ammo = kMagazine;
    }
    m.repath -= dt;
    m.tacticT -= dt;

    auto takeCover = [&](float reach) {
        if (!FindCover(b, eye, reach)) return false;
        m.tactic = kTacCover;
        m.tacticT = 6.0f;
        m.waiting = -1.0f;
        m.repath = 0.0f;
        BotGoTo(b, m.cover);
        return true;
    };
    // shot from the spawn yard: it cannot answer, so it gets out of the line of fire
    if (safe && alive_ && hurt && m.tactic != kTacCover) takeCover(14.0f);
    float aimWant = 0.6f, crouchWant = 0.0f;
    bool canShoot = false;

    switch (m.tactic) {
        case kTacPatrol: {
            aimWant = b.alert > 0.0f ? 0.6f : 0.0f;
            if (engaged) {
                m.tactic = kTacEngage;
                break;
            }
            if (b.path >= 0 && b.path < static_cast<int>(map_.patrols.size())) {
                const auto& pts = map_.patrols[static_cast<size_t>(b.path)].points;
                if (!m.hasGoal) BotGoTo(b, pts[static_cast<size_t>(b.wp)]);
                // on to the next point once there (or as close as one can get)
                if (!BotWalk(b, dt, 1.9f, -1.0f) || Flat(pts[static_cast<size_t>(b.wp)], me) < 0.6f) {
                    int next = b.wp + b.dir;
                    if (next < 0 || next >= static_cast<int>(pts.size())) {
                        b.dir = -b.dir;
                        next = b.wp + b.dir;
                    }
                    b.wp = std::clamp(next, 0, static_cast<int>(pts.size()) - 1);
                    m.hasGoal = false;
                }
            }
            break;
        }
        case kTacInvestigate: {
            aimWant = 0.9f;
            if (engaged) {
                m.tactic = kTacEngage;
                break;
            }
            if (m.tacticT > 0.0f) {  // standing at the spot, looking round
                Turn(b, m.lookYaw + std::sin(m.tacticT * 2.4f) * 1.4f, 3.0f, dt);
                break;
            }
            if (!m.hasGoal) BotGoTo(b, m.lastSeen);
            if (!BotWalk(b, dt, m.sinceSeen < 4.0f ? 3.2f : 2.2f, -1.0f)) {
                if (m.searches >= 3) {
                    m.tactic = kTacPatrol;
                    m.knows = false;
                    m.searches = 0;
                    break;
                }
                m.tacticT = 1.6f + Rand();
                m.lookYaw = b.yaw;
                ++m.searches;
                for (int i = 0; i < 6; ++i) {  // then tries another corner nearby
                    const float a = Rand() * 2.0f * gm::kPi, r = 3.0f + Rand() * 6.0f;
                    const Float3 p{m.lastSeen.x + std::sin(a) * r, 0.0f, m.lastSeen.z + std::cos(a) * r};
                    if (!nav_.Walkable(p.x, p.z)) continue;
                    m.lastSeen = p;
                    break;
                }
            }
            break;
        }
        case kTacEngage: {
            aimWant = 1.0f;
            if (!engaged) {
                if (sees) {
                    Turn(b, toPlayer, 6.0f, dt);
                    break;
                }
                Turn(b, std::atan2(m.lastSeen.x - b.x, m.lastSeen.z - b.z), 6.0f, dt);
                if (m.sinceSeen > 0.9f) {  // lost: go and get them, or come round the side
                    const float r = Rand();
                    m.tactic = b.brave > 0.6f && r < 0.7f ? kTacPush : r < 0.55f ? kTacFlank : kTacInvestigate;
                    m.tacticT = 0.0f;
                    m.searches = 0;
                    m.hasGoal = false;
                }
                break;
            }
            canShoot = true;
            if (b.crouchShooter) crouchWant = 1.0f;
            Turn(b, toPlayer, 6.0f, dt);
            // hurt, shot at or dry: get behind something
            const bool dry = m.ammo <= 0 || m.reload > 0.0f;
            if (dry || (hurt && Rand() < 0.75f) || (pinned && Rand() < dt * 3.0f) || (m.bursts >= 3 && Rand() < 0.5f)) {
                m.bursts = 0;
                if (takeCover(b.hp < 40 ? 14.0f : 9.0f)) break;
            }
            m.strafeT -= dt;
            if (m.strafeT <= 0.0f) {
                m.strafeT = 0.45f + Rand() * 0.9f;
                m.strafe = Rand() < 0.4f ? 0 : Rand() < 0.5f ? -1 : 1;
                b.crouchShooter = m.strafe == 0 && Rand() < 0.35f;
            }
            if (b.path < 0) break;
            if (m.strafe && !b.crouchShooter && !BotStep(b, toPlayer + 1.5708f * static_cast<float>(m.strafe), 1.6f * dt)) m.strafe = -m.strafe;
            if (dist < 4.5f) BotStep(b, toPlayer + gm::kPi, 1.8f * dt);
            else if (dist > 18.0f && b.brave > 0.55f) BotStep(b, toPlayer, 1.7f * dt);
            break;
        }
        case kTacCover: {
            aimWant = 0.7f;
            if (m.waiting < 0.0f) {  // on the way there
                crouchWant = Flat(me, m.cover) < 1.2f ? 1.0f : 0.0f;
                if (!BotWalk(b, dt, 4.4f, -1.0f) || m.tacticT <= 0.0f) m.waiting = 0.9f + Rand() * 1.4f + (b.hp < 40 ? 1.5f : 0.0f);
            } else {  // down behind it: reload, breathe, then look out
                crouchWant = 1.0f;
                Turn(b, m.knows ? std::atan2(m.lastSeen.x - b.x, m.lastSeen.z - b.z) : toPlayer, 4.0f, dt);
                if (m.ammo < kMagazine / 2 && m.reload <= 0.0f) m.reload = 2.2f;
                m.waiting = std::max(0.0f, m.waiting - dt);
                if (m.waiting <= 0.0f && m.reload <= 0.0f) {
                    m.tactic = kTacPeek;
                    m.tacticT = 2.5f;
                    m.repath = 0.0f;
                    m.hasCover = false;
                    BotGoTo(b, m.peek);
                }
            }
            break;
        }
        case kTacPeek: {
            aimWant = 1.0f;
            if (engaged) {
                m.tactic = kTacEngage;
                m.hasGoal = false;
                break;
            }
            const float look = std::atan2(m.lastSeen.x - b.x, m.lastSeen.z - b.z);
            if (!BotWalk(b, dt, 2.4f, look < 0.0f ? look + 2.0f * gm::kPi : look)) Turn(b, look, 5.0f, dt);
            if (m.tacticT <= 0.0f) {
                m.tactic = b.brave > 0.45f ? kTacFlank : kTacInvestigate;
                m.hasGoal = false;
                m.tacticT = 0.0f;
                m.searches = 0;
            }
            break;
        }
        case kTacFlank: {
            aimWant = 0.8f;
            if (engaged && (dist < 16.0f || m.tacticT <= 0.0f)) {
                m.tactic = kTacEngage;
                m.hasGoal = false;
                break;
            }
            if (!m.hasGoal) {  // a point off to one side of where the player was
                const float base = std::atan2(b.x - m.lastSeen.x, b.z - m.lastSeen.z);
                Float3 goal = m.lastSeen;
                for (int i = 0; i < 8; ++i) {
                    const float side = (b.id + i) % 2 ? 1.0f : -1.0f;
                    const float a = base + side * (1.1f + Rand() * 0.7f), r = 6.0f + Rand() * 7.0f;
                    const Float3 p{m.lastSeen.x + std::sin(a) * r, 0.0f, m.lastSeen.z + std::cos(a) * r};
                    if (!nav_.Walkable(p.x, p.z) || !LineOfSight(map_.solids, {p.x, 1.55f, p.z}, {m.lastSeen.x, 1.3f, m.lastSeen.z})) continue;
                    goal = p;
                    break;
                }
                m.tacticT = 2.0f;
                m.repath = 0.0f;
                BotGoTo(b, goal);
            }
            m.repath = 1.0f;  // stays with the chosen way round
            if (!BotWalk(b, dt, 3.6f, -1.0f)) {
                m.tactic = engaged ? kTacEngage : kTacInvestigate;
                m.tacticT = 0.0f;
                m.searches = 0;
                m.hasGoal = false;
            }
            break;
        }
        case kTacPush: {
            aimWant = 1.0f;
            if (engaged && dist < 14.0f) {
                m.tactic = kTacEngage;
                m.hasGoal = false;
                break;
            }
            canShoot = engaged;
            BotGoTo(b, m.lastSeen);
            if (!BotWalk(b, dt, engaged ? 1.8f : 3.4f, engaged ? toPlayer + (toPlayer < 0.0f ? 2.0f * gm::kPi : 0.0f) : -1.0f)) {
                m.tactic = engaged ? kTacEngage : kTacInvestigate;
                m.tacticT = 0.0f;
                m.searches = 0;
            }
            break;
        }
        case kTacEvade: {
            aimWant = 0.3f;
            if (!BotWalk(b, dt, 5.0f, -1.0f) || m.tacticT <= 0.0f) {
                m.tactic = m.knows ? kTacInvestigate : kTacPatrol;
                m.tacticT = 0.0f;
                m.hasGoal = false;
            }
            break;
        }
    }

    b.crouchWant = crouchWant;
    b.aimT = Approach(b.aimT, aimWant, dt * 5.0f);

    // ---- trigger: short bursts, a breath between them ----
    if (canShoot && m.reload <= 0.0f && std::fabs(Wrap(toPlayer - b.yaw)) < 0.3f && b.aimT > 0.8f) {
        if (m.pause > 0.0f) {
            m.pause -= dt;
        } else if (b.shootCd <= 0.0f) {
            b.shootCd = 0.11f;
            b.flash = 0.05f;
            --m.ammo;
            BotShoot(b, dist);
            if (--m.burst <= 0) {
                m.burst = 2 + static_cast<int>(Rand() * 3.99f);
                m.pause = 0.30f + dist * 0.012f + Rand() * 0.45f;
                ++m.bursts;
            }
            if (m.ammo <= 0) m.reload = 2.4f;
        }
    }
    b.aim = engaged ? b.aim + dt : 0.0f;

    // two of them cannot stand in the same place
    for (const Bot& o : bots_) {
        if (&o == &b || !o.alive) continue;
        const float d = Flat({b.x, 0.0f, b.z}, {o.x, 0.0f, o.z});
        if (d < 0.7f && d > 0.01f) BotStep(b, std::atan2(b.x - o.x, b.z - o.z), (0.7f - d) * std::min(1.0f, dt * 6.0f));
    }
}

}  // namespace game
