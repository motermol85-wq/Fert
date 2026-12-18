#include "game/Audio.h"

#include <algorithm>
#include <cmath>

namespace game {

namespace {

constexpr float kPi = 3.14159265f;

struct Rng {
    uint32_t s = 0x9e3779b9u;
    float Next() {  // -1..1
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<float>(static_cast<int32_t>(s)) / 2147483648.0f;
    }
};

// Gunshot: filtered noise crack with an exponential decay plus a low "thump" sine.
std::vector<float> Shot(float seconds, float noiseTau, float lp, float thump, float thumpHz, float tail, float tailTau) {
    const int n = static_cast<int>(seconds * Mixer::kRate);
    std::vector<float> o(static_cast<size_t>(n));
    Rng rng;
    float f = 0.0f, f2 = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / Mixer::kRate;
        float noise = rng.Next();
        f += (noise - f) * lp;  // one-pole low-pass
        f2 += (f - f2) * lp;
        const float crack = f2 * std::exp(-t / noiseTau) * 1.8f;
        const float body = thump * std::sin(2.0f * kPi * (thumpHz + 90.0f * std::exp(-t / 0.02f)) * t) * std::exp(-t / 0.045f);
        const float rumble = tail * f2 * std::exp(-t / tailTau);
        o[static_cast<size_t>(i)] = crack + body + rumble;
    }
    return o;
}

std::vector<float> Click(float hz, float ms, float amp) {
    const int n = static_cast<int>(ms * 0.001f * Mixer::kRate);
    std::vector<float> o(static_cast<size_t>(n));
    Rng rng;
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / Mixer::kRate;
        o[static_cast<size_t>(i)] = amp * (0.6f * std::sin(2.0f * kPi * hz * t) + 0.4f * rng.Next()) * std::exp(-t / (ms * 0.001f * 0.3f));
    }
    return o;
}

void Append(std::vector<float>& dst, const std::vector<float>& src, float delaySec) {
    const size_t off = static_cast<size_t>(delaySec * Mixer::kRate);
    if (dst.size() < off + src.size()) dst.resize(off + src.size(), 0.0f);
    for (size_t i = 0; i < src.size(); ++i) dst[off + i] += src[i];
}

std::vector<int16_t> Finish(std::vector<float> v, float peak) {
    float m = 1e-6f;
    for (float x : v) m = std::max(m, std::fabs(x));
    const float k = peak / m;
    std::vector<int16_t> out(v.size());
    const size_t fade = std::min<size_t>(64, v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        float g = 1.0f;
        if (i + fade > v.size()) g = static_cast<float>(v.size() - i) / static_cast<float>(fade);  // no click at the end
        out[i] = static_cast<int16_t>(std::clamp(v[i] * k * g, -1.0f, 1.0f) * 32000.0f);
    }
    return out;
}

}  // namespace

Mixer::Mixer() {
    auto set = [&](Snd id, std::vector<float> v, float peak) { bank_[static_cast<int>(id)] = Finish(std::move(v), peak); };

    set(Snd::Pistol, Shot(0.22f, 0.028f, 0.40f, 0.55f, 110.0f, 0.15f, 0.08f), 0.80f);
    set(Snd::Smg, Shot(0.16f, 0.022f, 0.48f, 0.40f, 130.0f, 0.10f, 0.05f), 0.70f);
    set(Snd::Rifle, Shot(0.32f, 0.045f, 0.28f, 0.85f, 90.0f, 0.30f, 0.12f), 0.90f);
    set(Snd::Sniper, Shot(0.80f, 0.10f, 0.16f, 1.10f, 70.0f, 0.55f, 0.28f), 1.00f);
    set(Snd::Shotgun, Shot(0.50f, 0.07f, 0.22f, 1.00f, 80.0f, 0.45f, 0.18f), 0.95f);
    set(Snd::Lmg, Shot(0.24f, 0.035f, 0.32f, 0.75f, 95.0f, 0.22f, 0.09f), 0.85f);
    set(Snd::BotShot, Shot(0.22f, 0.030f, 0.30f, 0.45f, 105.0f, 0.12f, 0.07f), 0.55f);

    {  // knife swish: band of noise that swells and fades
        const int n = static_cast<int>(0.20f * kRate);
        std::vector<float> v(static_cast<size_t>(n));
        Rng rng;
        float lp = 0, hp = 0;
        for (int i = 0; i < n; ++i) {
            const float t = static_cast<float>(i) / n;
            const float env = std::sin(kPi * t);
            const float x = rng.Next();
            lp += (x - lp) * 0.25f;
            hp = lp - 0.0f;
            v[static_cast<size_t>(i)] = (hp - 0.5f * lp) * env * env;
        }
        set(Snd::Knife, v, 0.45f);
    }

    set(Snd::Hit, Click(1800.0f, 35.0f, 1.0f), 0.55f);
    {
        std::vector<float> v;
        Append(v, Click(1300.0f, 40.0f, 1.0f), 0.0f);
        Append(v, Click(900.0f, 70.0f, 1.0f), 0.07f);
        set(Snd::Kill, v, 0.65f);
    }
    {
        std::vector<float> v;
        Append(v, Click(2400.0f, 18.0f, 1.0f), 0.0f);
        Append(v, Click(1500.0f, 30.0f, 1.0f), 0.55f);
        Append(v, Click(2800.0f, 22.0f, 1.0f), 1.30f);
        set(Snd::Reload, v, 0.55f);
    }
    {
        std::vector<float> v;
        Append(v, Click(700.0f, 60.0f, 1.0f), 0.0f);
        Append(v, Click(1100.0f, 80.0f, 1.0f), 0.07f);
        set(Snd::Pickup, v, 0.5f);
        set(Snd::Buy, v, 0.5f);
    }
    set(Snd::Empty, Click(1200.0f, 22.0f, 1.0f), 0.45f);
    set(Snd::Hurt, Shot(0.25f, 0.06f, 0.12f, 0.9f, 60.0f, 0.0f, 0.1f), 0.8f);
    set(Snd::Step, Shot(0.10f, 0.02f, 0.10f, 0.7f, 55.0f, 0.0f, 0.05f), 0.28f);
    set(Snd::Splat, Shot(0.14f, 0.03f, 0.07f, 0.6f, 150.0f, 0.0f, 0.05f), 0.5f);   // wet, dull impact
    {  // heartbeat: two low thumps
        std::vector<float> v;
        Append(v, Shot(0.18f, 0.04f, 0.05f, 1.0f, 48.0f, 0.0f, 0.05f), 0.0f);
        Append(v, Shot(0.18f, 0.04f, 0.05f, 0.8f, 44.0f, 0.0f, 0.05f), 0.22f);
        set(Snd::Heart, v, 0.55f);
    }
    set(Snd::Land, Shot(0.16f, 0.03f, 0.08f, 0.9f, 60.0f, 0.0f, 0.06f), 0.5f);
    {
        std::vector<float> v;
        Append(v, Click(900.0f, 30.0f, 1.0f), 0.0f);
        Append(v, Click(1600.0f, 20.0f, 1.0f), 0.09f);
        set(Snd::Draw, v, 0.4f);
    }
}

void Mixer::Play(Snd id, float gain) {
    const int idx = static_cast<int>(id);
    if (idx < 0 || idx >= kSndCount || bank_[idx].empty()) return;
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
    slot->data = &bank_[idx];
    slot->pos = 0;
    slot->gain = std::clamp(gain, 0.0f, 1.5f) * volume_;
    lock_.clear(std::memory_order_release);
}

void Mixer::Render(int16_t* out, int frames) {
    std::fill(out, out + frames, int16_t{0});
    while (lock_.test_and_set(std::memory_order_acquire)) {}
    for (Voice& v : voices_) {
        if (!v.data) continue;
        const std::vector<int16_t>& d = *v.data;
        const int n = static_cast<int>(std::min<size_t>(static_cast<size_t>(frames), d.size() - v.pos));
        for (int i = 0; i < n; ++i) {
            const int s = out[i] + static_cast<int>(static_cast<float>(d[v.pos + static_cast<size_t>(i)]) * v.gain);
            out[i] = static_cast<int16_t>(std::clamp(s, -32767, 32767));
        }
        v.pos += static_cast<size_t>(n);
        if (v.pos >= d.size()) v.data = nullptr;
    }
    lock_.clear(std::memory_order_release);
}

}  // namespace game
