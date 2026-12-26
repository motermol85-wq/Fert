#include "game/Audio.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace game {

const char* Mixer::SampleName(Snd id) {
    switch (id) {
        case Snd::Pistol: return "shot_pistol";
        case Snd::HeavyPistol: return "shot_heavy";
        case Snd::Smg: return "shot_smg";
        case Snd::Rifle: return "shot_rifle";
        case Snd::Carbine: return "shot_carbine";
        case Snd::Silenced: return "shot_silenced";
        case Snd::Sniper: return "shot_sniper";
        case Snd::Shotgun: return "shot_shotgun";
        case Snd::Lmg: return "shot_lmg";
        case Snd::BotShot: return "shot_far";
        case Snd::Knife: return "knife";
        case Snd::Hit: return "hit";
        case Snd::Kill: return "kill";
        case Snd::Reload: return "reload";
        case Snd::ReloadPistol: return "reload_pistol";
        case Snd::Pickup: return "pickup";
        case Snd::Buy: return "buy";
        case Snd::Empty: return "empty";
        case Snd::Draw: return "draw";
        case Snd::Hurt: return "hurt";
        case Snd::Step: return "step";
        case Snd::Land: return "land";
        case Snd::Splat: return "splat";
        case Snd::Heart: return "heart";
        case Snd::Boom: return "boom";
        case Snd::Casing: return "casing";
        case Snd::Pin: return "pin";
        case Snd::Help: return "help";
        case Snd::Help2: return "help2";
        case Snd::StopPlease: return "stopplease";
        case Snd::StopPlease2: return "stopplease2";
        case Snd::NoNo: return "nono";
        case Snd::NoNo2: return "nono2";
        case Snd::Scream: return "scream";
        case Snd::Scream2: return "scream2";
        case Snd::CryNo: return "cryno";
        case Snd::Yelp: return "yelp";
        case Snd::Groan: return "groan";
        case Snd::Gurgle: return "gurgle";
        case Snd::Count: break;
    }
    return nullptr;
}

void Mixer::Load(const Reader& read) {
    for (int i = 0; i < kSndCount; ++i) {
        const auto id = static_cast<Snd>(i);
        const std::string name = SampleName(id);
        bank_[i].clear();
        for (int take = 0; take < 12; ++take) {
            std::vector<uint8_t> raw;
            if (!read("sounds/" + name + (take ? "_" + std::to_string(take) : std::string()) + ".pcm", raw)) break;
            std::vector<int16_t> pcm(raw.size() / 2);
            if (!pcm.empty()) std::memcpy(pcm.data(), raw.data(), pcm.size() * 2);
            AddSample(id, std::move(pcm));
        }
    }
}

void Mixer::AddSample(Snd id, std::vector<int16_t> pcm) {
    if (!pcm.empty()) bank_[static_cast<int>(id)].push_back(std::move(pcm));
}

const std::vector<int16_t>& Mixer::Bank(Snd id, int take) const {
    static const std::vector<int16_t> none;
    const auto& b = bank_[static_cast<int>(id)];
    return take >= 0 && take < static_cast<int>(b.size()) ? b[static_cast<size_t>(take)] : none;
}

void Mixer::Play(Snd id, float gain) {
    const int idx = static_cast<int>(id);
    if (idx < 0 || idx >= kSndCount || bank_[idx].empty()) return;
    auto random = [&]() {
        seed_ ^= seed_ << 13;
        seed_ ^= seed_ >> 17;
        seed_ ^= seed_ << 5;
        return seed_;
    };
    // never the same take twice in a row, and a slightly different pitch every time
    const int takes = static_cast<int>(bank_[idx].size());
    const int take = takes > 1 ? (last_[idx] + 1 + static_cast<int>(random() % static_cast<uint32_t>(takes - 1))) % takes : 0;
    last_[idx] = take;
    const bool steady = id == Snd::Reload || id == Snd::ReloadPistol || id == Snd::Heart;
    const double jitter = steady ? 0.0 : (static_cast<double>(random() % 2001u) / 1000.0 - 1.0) * 0.045;

    while (lock_.test_and_set(std::memory_order_acquire)) {}
    Voice* slot = nullptr;
    for (Voice& v : voices_)
        if (!v.data) {
            slot = &v;
            break;
        }
    if (!slot) {  // steal the voice that is furthest along
        slot = &voices_[0];
        for (Voice& v : voices_)
            if (v.pos > slot->pos) slot = &v;
    }
    slot->data = &bank_[idx][static_cast<size_t>(take)];
    slot->pos = 0;
    slot->rate = 1.0 + jitter;
    slot->gain = std::clamp(gain, 0.0f, 1.5f) * volume_;
    lock_.clear(std::memory_order_release);
}

void Mixer::Render(int16_t* out, int frames) {
    constexpr int kBlock = 256;
    constexpr float kMaster = 1.25f;    // phone speakers are quiet; the limiter keeps the peaks legal
    constexpr float kCeiling = 32000.0f;
    float bus[kBlock];
    while (lock_.test_and_set(std::memory_order_acquire)) {}
    for (int start = 0; start < frames; start += kBlock) {
        const int count = std::min(kBlock, frames - start);
        std::fill(bus, bus + count, 0.0f);
        for (Voice& v : voices_) {
            if (!v.data) continue;
            const std::vector<int16_t>& d = *v.data;
            for (int i = 0; i < count; ++i) {
                const size_t at = static_cast<size_t>(v.pos);
                if (at >= d.size()) break;
                const float f = static_cast<float>(v.pos - static_cast<double>(at));
                const float a = static_cast<float>(d[at]), b = at + 1 < d.size() ? static_cast<float>(d[at + 1]) : 0.0f;
                bus[i] += (a + (b - a) * f) * v.gain;
                v.pos += v.rate;
            }
            if (v.pos >= static_cast<double>(d.size())) v.data = nullptr;
        }
        // limiter: ducks at once when a peak would clip, lets go over about a tenth of a second
        for (int i = 0; i < count; ++i) {
            const float s = bus[i] * kMaster, peak = std::fabs(s);
            const float wanted = peak > kCeiling ? kCeiling / peak : 1.0f;
            duck_ = wanted < duck_ ? wanted : duck_ + (wanted - duck_) * 0.0002f;
            out[start + i] = static_cast<int16_t>(std::clamp(s * duck_, -32767.0f, 32767.0f));
        }
    }
    lock_.clear(std::memory_order_release);
}

}  // namespace game
