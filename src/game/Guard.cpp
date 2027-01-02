// The guard in the east booth. He sits at his monitor until he notices the player (through the window or on
// a camera), then gets up with his hands in the air, drops to his knees and begs. He can be shot like anyone.
#include <algorithm>
#include <cmath>

#include "game/Game.h"

namespace game {

namespace {

enum GuardStep { kGuardWorks, kGuardRises, kGuardKneels, kGuardReturns };

struct Plea {
    const char* text;
    Snd voice;
};

const Plea kPleas[] = {
    {"ПОЖАЛУЙСТА, НЕ УБИВАЙТЕ!", Snd::StopPlease2},
    {"У МЕНЯ СЕМЬЯ!", Snd::NoNo},
    {"Я ПРОСТО ОХРАННИК!", Snd::Help2},
    {"Я НИЧЕГО НЕ ВИДЕЛ!", Snd::NoNo2},
    {"ЗАБИРАЙТЕ ВСЁ, ТОЛЬКО НЕ НАДО!", Snd::CryNo},
    {"НЕ НАДО, УМОЛЯЮ!", Snd::StopPlease},
};
constexpr int kPleaCount = static_cast<int>(sizeof(kPleas) / sizeof(kPleas[0]));

float Toward(float v, float target, float step) { return v + std::clamp(target - v, -step, step); }

}  // namespace

void Game::AddGuard() {
    if (!map_.guard.on) return;
    Bot b;
    b.id = static_cast<int>(bots_.size()) + 1;
    b.team = 2;  // its own uniform
    b.guard = true;
    b.path = -1;
    b.x = b.homeX = map_.guard.seat.x;
    b.z = b.homeZ = map_.guard.seat.z;
    b.yaw = map_.guard.seatYaw;
    b.chair = 1.0f;
    bots_.push_back(b);
}

void Game::UpdateGuard(Bot& b, float dt) {
    const GuardPost& post = map_.guard;
    const Float3 pe = Eye();
    const float dx = pe.x - b.x, dz = pe.z - b.z;
    const float dist = std::sqrt(dx * dx + dz * dz);
    const float toPlayer = std::atan2(dx, dz);
    const bool inRoom = pe.x > post.room[0] && pe.x < post.room[2] && pe.z > post.room[1] && pe.z < post.room[3];
    const float eyes = b.kneel > 0.5f ? 1.10f : b.chair > 0.5f ? 1.25f : 1.58f;
    // the cameras are his eyes too: he does not have to be facing you
    const bool sees = alive_ && !fly_ && dist < 9.0f &&
                      (inRoom || LineOfSight(map_.solids, {b.x, eyes, b.z}, {pe.x, pe.y - 0.1f, pe.z}));

    const float px = b.x, pz = b.z;
    auto turnTo = [&](float target, float rate) {
        float w = target - b.yaw;
        while (w > gm::kPi) w -= 2.0f * gm::kPi;
        while (w < -gm::kPi) w += 2.0f * gm::kPi;
        b.yaw += std::clamp(w, -rate * dt, rate * dt);
    };
    auto walk = [&](Float3 to, float speed) {
        const float ex = to.x - b.x, ez = to.z - b.z;
        const float d = std::sqrt(ex * ex + ez * ez);
        if (d < 0.02f) return true;
        const float s = std::min(d, speed * dt);
        b.x += ex / d * s;
        b.z += ez / d * s;
        return d - s < 0.02f;
    };

    if (b.state == kBotClutch) {  // holding where it hurts, still begging
        b.stateT -= dt;
        if (b.stateT <= 0.0f) {
            b.state = kBotNormal;
            b.grab = 0;
        }
    } else {
        b.state = kBotNormal;
    }
    if (b.hp < b.lastHp) {  // hit: the cry itself comes with the wound
        b.lastHp = b.hp;
        b.startled = true;
        speech_ = "А-А-А! НЕ СТРЕЛЯЙТЕ!";
        speechT_ = 2.0f;
        b.sayT = 2.0f;
        b.talkT = 1.4f;
    }

    switch (b.guardStep) {
        case kGuardWorks:
            b.chair = Toward(b.chair, 1.0f, dt * 2.5f);
            b.handsUp = Toward(b.handsUp, 0.0f, dt * 3.0f);
            b.kneel = 0.0f;
            turnTo(post.seatYaw, 2.0f);
            if (sees || b.startled) {
                b.guardStep = kGuardRises;
                b.guardT = 0.0f;
                b.unseen = 0.0f;
                if (b.hp >= 100) {
                    GuardSays(b, "НЕ СТРЕЛЯЙТЕ!", Snd::StopPlease);
                }
            }
            break;
        case kGuardRises:  // off the chair and out to a clear bit of floor, hands up
            b.guardT += dt;
            b.handsUp = Toward(b.handsUp, 1.0f, dt * 4.0f);
            b.chair = Toward(b.chair, 0.0f, dt * 2.6f);
            b.kneel = Toward(b.kneel, 0.0f, dt * 2.0f);
            turnTo(toPlayer, 6.0f);
            if (b.guardT > 0.25f) walk(post.yield, 1.6f);
            if (b.guardT > 1.05f) b.guardStep = kGuardKneels;
            break;
        case kGuardKneels:
            b.handsUp = Toward(b.handsUp, 1.0f, dt * 4.0f);
            b.chair = 0.0f;
            b.kneel = Toward(b.kneel, 1.0f, dt * 1.7f);
            if (b.kneel < 0.6f) walk(post.yield, 1.0f);
            if (sees) turnTo(toPlayer, 2.2f);
            b.unseen = sees ? 0.0f : b.unseen + dt;
            b.sayT -= dt;
            if (b.sayT <= 0.0f && b.unseen < 1.5f) {
                GuardSays(b, kPleas[b.plea % kPleaCount].text, kPleas[b.plea % kPleaCount].voice);
                ++b.plea;
            }
            if (b.unseen > 12.0f) {  // it has gone quiet: back to work
                b.guardStep = kGuardReturns;
                b.guardT = 0.0f;
            }
            break;
        default:
            b.guardT += dt;
            b.kneel = Toward(b.kneel, 0.0f, dt * 1.2f);
            if (b.guardT > 1.0f) b.handsUp = Toward(b.handsUp, 0.0f, dt * 2.0f);
            if (b.kneel <= 0.0f) {
                const float sx = post.seat.x - b.x, sz = post.seat.z - b.z;
                if (walk(post.seat, 0.8f)) {
                    turnTo(post.seatYaw, 4.0f);
                    b.chair = Toward(b.chair, 1.0f, dt * 2.0f);
                    if (b.chair >= 1.0f) b.guardStep = kGuardWorks;
                } else {
                    turnTo(std::atan2(sx, sz), 5.0f);
                }
            }
            if (sees) {
                b.guardStep = kGuardRises;
                b.guardT = 0.0f;
                b.unseen = 0.0f;
                b.sayT = 0.6f;
            }
            break;
    }
    b.startled = false;

    b.talkT = std::max(0.0f, b.talkT - dt);
    b.pleadT += dt;
    const float moved = std::sqrt((b.x - px) * (b.x - px) + (b.z - pz) * (b.z - pz));
    b.speed += ((dt > 0.0f ? moved / dt : 0.0f) - b.speed) * std::min(1.0f, dt * 8.0f);
    if (b.speed > 0.15f) b.phase += dt * 2.0f * gm::kPi * GaitOf(b.speed, 0.0f).rate;
    b.bleedT -= dt;
    if (b.hp < 60 && b.bleedT <= 0.0f) {
        b.bleedT = 0.7f;
        AddBloodDecal({b.x, 0.0f, b.z}, 1, 1.0f, 0.04f + 0.02f * Rand(), false);
    }
}

void Game::GuardSays(Bot& b, const char* text, Snd voice) {
    speech_ = text;
    speechT_ = 2.4f;
    b.sayT = 2.7f + Rand() * 0.9f;
    b.talkT = 1.6f;
    Emit(voice, std::max(0.35f, VoiceGain(b)));
}

void Game::ResetGuard(Bot& b) {
    b.yaw = map_.guard.seatYaw;
    b.chair = 1.0f;
    b.handsUp = b.kneel = 0.0f;
    b.guardStep = kGuardWorks;
    b.guardT = b.sayT = b.talkT = b.unseen = 0.0f;
    b.startled = false;
    b.lastHp = b.hp;
}

}  // namespace game
