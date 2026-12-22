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

// Gunshot: a sharp crack, a pitch-dropping body, a rumbling tail and slap-back echoes off the surroundings, softly clipped for punch.
std::vector<float> Gun(float seconds, float bodyHz, float bodyAmt, float crackAmt, float tailTau, float tailAmt, float echoAmt, float bright) {
    const int n = static_cast<int>(seconds * Mixer::kRate);
    std::vector<float> o(static_cast<size_t>(n));
    Rng rng;
    float a = 0.0f, lpB = 0.0f, lpT = 0.0f, ph = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / Mixer::kRate;
        const float x = rng.Next();
        a += (x - a) * (0.15f + 0.35f * bright);
        const float hp = x - a;                                    // high-passed noise = the crack
        lpB += (x - lpB) * 0.16f;
        lpT += (x - lpT) * 0.045f;
        const float attack = std::min(1.0f, t / 0.0007f);
        const float crack = hp * std::exp(-t / (0.0025f + 0.0025f * bright)) * crackAmt * attack;
        const float blast = lpB * std::exp(-t / 0.028f) * 1.5f * attack;
        ph += 2.0f * kPi * bodyHz * (1.0f + 1.7f * std::exp(-t / 0.035f)) / Mixer::kRate;
        const float boom = std::sin(ph) * std::exp(-t / 0.10f) * bodyAmt * attack;
        const float tail = lpT * std::exp(-t / tailTau) * tailAmt * 2.0f;
        o[static_cast<size_t>(i)] = crack + blast + boom + tail;
    }
    // echoes: softened copies of the shot arriving a little later
    std::vector<float> soft(o.size());
    float lp = 0.0f;
    for (size_t i = 0; i < o.size(); ++i) {
        lp += (o[i] - lp) * 0.10f;
        soft[i] = lp;
    }
    const float taps[4] = {0.038f, 0.083f, 0.141f, 0.230f};
    for (int k = 0; k < 4; ++k) {
        const size_t d = static_cast<size_t>(taps[k] * Mixer::kRate);
        const float g = echoAmt * std::pow(0.55f, static_cast<float>(k));
        for (size_t i = d; i < o.size(); ++i) o[i] += soft[i - d] * g;
    }
    for (float& v : o) v = std::tanh(v * 1.5f);
    return o;
}

// Metal part knocking: inharmonic partials that ring and die away fast, with a tiny noise tick at the start.
std::vector<float> Metal(float ms, float f0, float amp) {
    const int n = static_cast<int>(ms * 0.001f * Mixer::kRate);
    std::vector<float> o(static_cast<size_t>(n));
    Rng rng;
    static const float mul[5] = {1.0f, 2.41f, 3.98f, 5.62f, 8.3f};
    static const float am[5] = {1.0f, 0.70f, 0.45f, 0.28f, 0.15f};
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / Mixer::kRate;
        float v = 0.0f;
        for (int k = 0; k < 5; ++k) v += am[k] * std::sin(2.0f * kPi * f0 * mul[k] * t) * std::exp(-t / (ms * 0.001f * (0.30f - 0.04f * static_cast<float>(k))));
        v += 0.8f * rng.Next() * std::exp(-t / 0.0012f);
        o[static_cast<size_t>(i)] = amp * v * 0.35f;
    }
    return o;
}

// Dull knock of metal / plastic seating: low body plus a short noise puff.
std::vector<float> Thunk(float hz, float ms, float amp) {
    const int n = static_cast<int>(ms * 0.001f * Mixer::kRate);
    std::vector<float> o(static_cast<size_t>(n));
    Rng rng;
    float lp = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / Mixer::kRate;
        lp += (rng.Next() - lp) * 0.2f;
        o[static_cast<size_t>(i)] = amp * (0.9f * std::sin(2.0f * kPi * hz * (1.0f + 0.5f * std::exp(-t / 0.01f)) * t) + 0.7f * lp) * std::exp(-t / (ms * 0.001f * 0.3f));
    }
    return o;
}

// Sliding / scraping friction: band noise with a ratcheting amplitude.
std::vector<float> Scrape(float seconds, float amp, float tone, float ratchetHz) {
    const int n = static_cast<int>(seconds * Mixer::kRate);
    std::vector<float> o(static_cast<size_t>(n));
    Rng rng;
    float lp = 0.0f, lp2 = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / Mixer::kRate, u = static_cast<float>(i) / static_cast<float>(n);
        lp += (rng.Next() - lp) * tone;
        lp2 += (lp - lp2) * tone;
        const float band = lp - lp2;
        const float env = std::sin(kPi * u);
        const float rat = ratchetHz > 0.0f ? 0.55f + 0.45f * std::fabs(std::sin(2.0f * kPi * ratchetHz * t)) : 1.0f;
        o[static_cast<size_t>(i)] = amp * band * 4.0f * env * rat;
    }
    return o;
}

// Human-ish voice: a glottal sawtooth with vibrato run through two formant filters plus breath noise.
std::vector<float> SynthVoice(float seconds, float f0a, float f0b, float vibHz, float vibDepth, float f1, float f2, float breath,
                         float attack, float release, float rasp) {
    const int n = static_cast<int>(seconds * Mixer::kRate);
    std::vector<float> o(static_cast<size_t>(n));
    Rng rng;
    float ph = 0.0f;
    float lp1 = 0, bp1 = 0, lp2 = 0, bp2 = 0;
    const float k1 = 2.0f * std::sin(kPi * f1 / Mixer::kRate), k2 = 2.0f * std::sin(kPi * f2 / Mixer::kRate);
    for (int i = 0; i < n; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(n);
        const float t = u * seconds;
        const float f0 = (f0a + (f0b - f0a) * u) * (1.0f + vibDepth * std::sin(2.0f * kPi * vibHz * t));
        ph += f0 / Mixer::kRate;
        ph -= std::floor(ph);
        float src = (2.0f * ph - 1.0f) * (1.0f - 0.35f * ph);  // sawtooth
        src += rasp * rng.Next() * (0.5f + 0.5f * std::sin(2.0f * kPi * 31.0f * t));
        src += breath * rng.Next();
        // state-variable band-pass filters (two formants)
        lp1 += k1 * bp1; const float hp1 = src - lp1 - 0.25f * bp1; bp1 += k1 * hp1;
        lp2 += k2 * bp2; const float hp2 = src - lp2 - 0.25f * bp2; bp2 += k2 * hp2;
        float env = std::min(1.0f, t / attack) * std::min(1.0f, (seconds - t) / release);
        env *= env;
        o[static_cast<size_t>(i)] = (bp1 * 1.0f + bp2 * 0.6f) * env;
    }
    return o;
}

// Formant speech: a glottal pulse train filtered by moving vocal-tract resonances (a small Klatt-style synthesiser). Used for the bots'
// screams and pleas ("help", "no no no", "stop please"). Parameters glide between neighbouring segments, so vowels run into each other.
struct Ph {
    float dur;                  // seconds
    float f0;                   // pitch (Hz, before the voice scale)
    float f1, f2, f3;           // formants (Hz)
    float av;                   // voicing amplitude
    float an;                   // breath / aspiration amplitude
    float fr, frHz;             // frication amplitude and centre frequency
};

struct Reson {
    float y1 = 0, y2 = 0;
    float Run(float x, float f, float bw) {
        const float r = std::exp(-kPi * bw / Mixer::kRate);
        const float b = 2.0f * r * std::cos(2.0f * kPi * f / Mixer::kRate), c = -r * r, a = 1.0f - b - c;
        const float y = a * x + b * y1 + c * y2;
        y2 = y1;
        y1 = y;
        return y;
    }
};

std::vector<float> Speak(const std::vector<Ph>& ph, float pitchScale, float formantScale, float drive, float vibDepth, float rasp) {
    size_t total = 0;
    std::vector<size_t> start;
    for (const Ph& p : ph) {
        start.push_back(total);
        total += static_cast<size_t>(p.dur * Mixer::kRate);
    }
    std::vector<float> o(total + 2000, 0.0f);
    Rng rng;
    Reson r1, r2, r3, r4, rf;
    float phase = 0.0f, gPrev = 0.0f, jit = 0.0f, hp = 0.0f;
    for (size_t k = 0; k < ph.size(); ++k) {
        const Ph& cur = ph[k];
        const Ph& prv = k > 0 ? ph[k - 1] : cur;
        const Ph& nxt = k + 1 < ph.size() ? ph[k + 1] : cur;
        const size_t n = static_cast<size_t>(cur.dur * Mixer::kRate);
        for (size_t i = 0; i < n; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(n);
            const float t = static_cast<float>(start[k] + i) / Mixer::kRate;
            auto key = [&](float Ph::*m) {
                return u < 0.5f ? prv.*m + (cur.*m - prv.*m) * (0.5f + u) : cur.*m + (nxt.*m - cur.*m) * (u - 0.5f);
            };
            const float f0 = key(&Ph::f0), F1 = key(&Ph::f1) * formantScale, F2 = key(&Ph::f2) * formantScale, F3 = key(&Ph::f3) * formantScale;
            const float edge = std::min(1.0f, std::min(static_cast<float>(i), static_cast<float>(n - i)) / (0.003f * Mixer::kRate));
            jit += (rng.Next() - jit) * 0.002f;
            const float vib = 1.0f + vibDepth * std::sin(2.0f * kPi * 5.7f * t) + 0.02f * jit * 30.0f;
            phase += f0 * pitchScale * vib / Mixer::kRate;
            phase -= std::floor(phase);
            const float g = phase < 0.55f ? 0.5f * (1.0f - std::cos(kPi * phase / 0.55f)) : (phase < 0.80f ? std::cos(0.5f * kPi * (phase - 0.55f) / 0.25f) : 0.0f);
            const float dg = (g - gPrev) * 22.0f;  // glottal flow derivative
            gPrev = g;
            const float noise = rng.Next();
            float src = dg * cur.av * edge + (cur.an + rasp * cur.av * (0.6f + 0.4f * std::sin(2.0f * kPi * 37.0f * t))) * noise * 0.6f * edge;
            float y = r1.Run(src, F1, 90.0f);
            y = r2.Run(y, F2, 120.0f);
            y = r3.Run(y, F3, 180.0f);
            y = r4.Run(y, 3400.0f, 280.0f);
            // frication: noise high-passed and resonated around the consonant's centre frequency
            hp += (noise - hp) * 0.35f;
            const float fn = rf.Run(noise - hp, cur.frHz, 1800.0f) * cur.fr * 2.2f * edge;
            o[start[k] + i] += y * 0.35f + fn;
        }
    }
    for (float& v : o) v = std::tanh(v * drive);
    return o;
}

// Phoneme shorthands. Pitch contours are written for a man in a panic (~200 Hz) and moved by the voice scale.
Ph Vw(float dur, float f0, float f1, float f2, float f3, float av = 1.0f) { return {dur, f0, f1, f2, f3, av, 0.02f, 0.0f, 0.0f}; }
Ph Gap(float dur) { return {dur, 200.0f, 500.0f, 1500.0f, 2500.0f, 0.0f, 0.0f, 0.0f, 0.0f}; }
Ph Burst(float hz, float amp) { return {0.014f, 200.0f, 500.0f, 1500.0f, 2500.0f, 0.0f, 0.0f, amp, hz}; }
Ph Aspir(float dur, float f1, float f2, float f3) { return {dur, 200.0f, f1, f2, f3, 0.0f, 0.55f, 0.0f, 0.0f}; }
Ph Fric(float dur, float hz, float amp, float av = 0.0f) { return {dur, 200.0f, 400.0f, 1700.0f, 2600.0f, av, 0.0f, amp, hz}; }
Ph Nasal(float dur, float f0) { return {dur, f0, 260.0f, 1500.0f, 2500.0f, 0.55f, 0.0f, 0.0f, 0.0f}; }
Ph Liquid(float dur, float f0) { return {dur, f0, 380.0f, 1350.0f, 2700.0f, 0.65f, 0.0f, 0.0f, 0.0f}; }

std::vector<float> Plea(int which, float pitch, float fscale) {
    std::vector<Ph> p;
    switch (which) {
        case 0:  // "Help!"
            p = {Aspir(0.07f, 600, 1800, 2550), Vw(0.22f, 250, 600, 1800, 2550), Vw(0.10f, 300, 560, 1750, 2500), Liquid(0.07f, 290),
                 Gap(0.05f), Burst(1600, 0.9f), Gap(0.03f)};
            break;
        case 1:  // "No, no, no-o-o!"
            p = {Nasal(0.07f, 230), Vw(0.17f, 270, 500, 900, 2400), Vw(0.08f, 250, 400, 800, 2400), Gap(0.07f),
                 Nasal(0.07f, 260), Vw(0.17f, 300, 500, 900, 2400), Vw(0.08f, 280, 400, 800, 2400), Gap(0.06f),
                 Nasal(0.08f, 300), Vw(0.30f, 360, 520, 920, 2400), Vw(0.55f, 430, 480, 880, 2400), Vw(0.30f, 380, 400, 800, 2400)};
            break;
        case 2:  // "Stop! Please!"
            p = {Fric(0.11f, 6200, 0.8f), Gap(0.04f), Burst(4000, 0.8f), Vw(0.22f, 250, 750, 1150, 2500), Vw(0.10f, 230, 700, 1100, 2500), Gap(0.05f),
                 Burst(1500, 0.8f), Gap(0.20f), Gap(0.04f), Burst(1400, 0.8f), Liquid(0.06f, 300), Vw(0.30f, 340, 320, 2250, 3000),
                 Vw(0.16f, 300, 300, 2200, 3000), Fric(0.14f, 5200, 0.55f, 0.35f)};
            break;
        default:  // long "Nooooo!"
            p = {Nasal(0.08f, 280), Vw(0.25f, 330, 500, 900, 2400), Vw(0.60f, 440, 500, 880, 2400), Vw(0.45f, 520, 480, 860, 2400),
                 Vw(0.35f, 420, 420, 800, 2400, 0.9f)};
            break;
    }
    return Speak(p, pitch, fscale, which == 3 ? 3.0f : 2.2f, which == 3 ? 0.05f : 0.025f, which == 3 ? 0.30f : 0.12f);
}

// A real-sounding scream: a long open vowel climbing in pitch, strained, with the vocal tract opening and a hoarse edge.
std::vector<float> ScreamVoice(float seconds, float f0a, float f0b, float fscale) {
    const float d = seconds;
    std::vector<Ph> p = {Aspir(0.04f, 800, 1250, 2600),
                         Vw(0.18f * d, f0a * 0.9f, 780, 1180, 2500), Vw(0.35f * d, f0a + (f0b - f0a) * 0.55f, 900, 1350, 2550),
                         Vw(0.30f * d, f0b, 950, 1500, 2600), Vw(0.20f * d, f0b * 0.8f, 780, 1250, 2500, 0.8f)};
    return Speak(p, 1.0f, fscale, 3.4f, 0.045f, 0.55f);
}

std::vector<float> Boom(float seconds) {
    const int n = static_cast<int>(seconds * Mixer::kRate);
    std::vector<float> o(static_cast<size_t>(n));
    Rng rng;
    float f = 0, f2 = 0;
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / Mixer::kRate;
        const float lp = 0.03f + 0.25f * std::exp(-t / 0.15f);
        f += (rng.Next() - f) * lp;
        f2 += (f - f2) * lp;
        const float blast = f2 * 2.6f * std::exp(-t / 0.55f);
        const float sub = std::sin(2.0f * kPi * (38.0f + 70.0f * std::exp(-t / 0.12f)) * t) * std::exp(-t / 0.5f) * 1.2f;
        const float crack = rng.Next() * std::exp(-t / 0.012f) * 1.2f;
        o[static_cast<size_t>(i)] = blast + sub + crack;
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

    set(Snd::Pistol, Gun(0.55f, 150.0f, 0.55f, 1.3f, 0.10f, 0.22f, 0.22f, 0.8f), 0.85f);
    set(Snd::Smg, Gun(0.45f, 135.0f, 0.45f, 1.2f, 0.08f, 0.18f, 0.20f, 0.9f), 0.75f);
    set(Snd::Rifle, Gun(0.9f, 95.0f, 0.95f, 1.4f, 0.20f, 0.35f, 0.30f, 0.6f), 0.95f);
    set(Snd::Sniper, Gun(1.8f, 70.0f, 1.20f, 1.6f, 0.45f, 0.50f, 0.42f, 0.5f), 1.00f);
    set(Snd::Shotgun, Gun(1.1f, 80.0f, 1.20f, 1.3f, 0.26f, 0.45f, 0.32f, 0.4f), 0.98f);
    set(Snd::Lmg, Gun(0.7f, 100.0f, 0.85f, 1.3f, 0.16f, 0.30f, 0.26f, 0.6f), 0.88f);
    set(Snd::BotShot, Gun(0.9f, 105.0f, 0.60f, 0.9f, 0.20f, 0.45f, 0.38f, 0.2f), 0.60f);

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

    {
        std::vector<float> v = Thunk(210.0f, 70.0f, 0.8f);
        Append(v, Metal(40.0f, 2600.0f, 0.5f), 0.0f);
        set(Snd::Hit, v, 0.55f);
    }
    {
        std::vector<float> v = Thunk(150.0f, 120.0f, 1.0f);
        Append(v, Metal(70.0f, 1900.0f, 0.5f), 0.0f);
        Append(v, Thunk(90.0f, 160.0f, 0.7f), 0.09f);
        set(Snd::Kill, v, 0.65f);
    }
    {  // rifle / SMG reload: mag release, mag out, mag in, seat, charging handle, bolt release
        std::vector<float> v;
        Append(v, Metal(60.0f, 2900.0f, 0.9f), 0.10f);
        Append(v, Scrape(0.22f, 0.5f, 0.30f, 0.0f), 0.17f);
        Append(v, Thunk(130.0f, 90.0f, 0.5f), 0.50f);
        Append(v, Scrape(0.18f, 0.45f, 0.35f, 0.0f), 0.78f);
        Append(v, Thunk(170.0f, 110.0f, 1.0f), 1.02f);
        Append(v, Metal(90.0f, 1700.0f, 1.0f), 1.02f);
        Append(v, Metal(40.0f, 2500.0f, 0.4f), 1.32f);
        Append(v, Scrape(0.16f, 0.55f, 0.28f, 38.0f), 1.55f);
        Append(v, Metal(70.0f, 2100.0f, 0.8f), 1.70f);
        Append(v, Scrape(0.10f, 0.4f, 0.32f, 0.0f), 1.82f);
        Append(v, Thunk(110.0f, 120.0f, 0.9f), 1.93f);
        Append(v, Metal(120.0f, 1300.0f, 1.1f), 1.93f);
        set(Snd::Reload, v, 0.60f);
    }
    {  // pistol: mag drop, mag in, slide
        std::vector<float> v;
        Append(v, Metal(50.0f, 3100.0f, 0.8f), 0.08f);
        Append(v, Scrape(0.14f, 0.45f, 0.32f, 0.0f), 0.14f);
        Append(v, Thunk(150.0f, 70.0f, 0.5f), 0.40f);
        Append(v, Scrape(0.12f, 0.45f, 0.36f, 0.0f), 0.62f);
        Append(v, Thunk(190.0f, 90.0f, 1.0f), 0.82f);
        Append(v, Metal(80.0f, 2000.0f, 0.9f), 0.82f);
        Append(v, Scrape(0.14f, 0.5f, 0.28f, 34.0f), 1.08f);
        Append(v, Metal(60.0f, 2300.0f, 0.9f), 1.22f);
        Append(v, Metal(100.0f, 1500.0f, 1.0f), 1.30f);
        set(Snd::ReloadPistol, v, 0.58f);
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
    set(Snd::Scream, ScreamVoice(1.25f, 330.0f, 640.0f, 1.0f), 0.85f);
    set(Snd::Scream2, ScreamVoice(1.05f, 420.0f, 780.0f, 1.12f), 0.85f);
    set(Snd::Help, Plea(0, 1.0f, 1.0f), 0.85f);
    set(Snd::Help2, Plea(0, 1.35f, 1.12f), 0.85f);
    set(Snd::NoNo, Plea(1, 1.0f, 1.0f), 0.85f);
    set(Snd::NoNo2, Plea(1, 1.3f, 1.12f), 0.85f);
    set(Snd::StopPlease, Plea(2, 1.0f, 1.0f), 0.85f);
    set(Snd::StopPlease2, Plea(2, 1.3f, 1.12f), 0.85f);
    set(Snd::CryNo, Plea(3, 1.05f, 1.0f), 0.9f);
    set(Snd::Groan, SynthVoice(1.0f, 150.0f, 105.0f, 4.0f, 0.03f, 520.0f, 1000.0f, 0.12f, 0.15f, 0.5f, 0.25f), 0.6f);
    set(Snd::Yelp, SynthVoice(0.32f, 520.0f, 400.0f, 9.0f, 0.03f, 900.0f, 1700.0f, 0.06f, 0.015f, 0.12f, 0.2f), 0.7f);
    {  // gurgle: voiced rattle chopped by a wet low-frequency flutter
        std::vector<float> v = SynthVoice(1.4f, 120.0f, 95.0f, 3.0f, 0.04f, 420.0f, 900.0f, 0.30f, 0.1f, 0.5f, 0.6f);
        for (size_t i = 0; i < v.size(); ++i) {
            const float t = static_cast<float>(i) / kRate;
            v[i] *= 0.55f + 0.45f * std::sin(2.0f * kPi * 13.0f * t + 2.0f * std::sin(2.0f * kPi * 2.1f * t));
        }
        set(Snd::Gurgle, v, 0.55f);
    }
    set(Snd::Boom, Boom(2.6f), 1.0f);
    {  // brass bouncing on concrete
        std::vector<float> v;
        Append(v, Metal(90.0f, 4300.0f, 1.0f), 0.0f);
        Append(v, Metal(70.0f, 3700.0f, 0.55f), 0.075f);
        Append(v, Metal(50.0f, 4800.0f, 0.30f), 0.135f);
        set(Snd::Casing, v, 0.30f);
    }
    {  // grenade pin pulled
        std::vector<float> v;
        Append(v, Metal(35.0f, 3300.0f, 1.0f), 0.0f);
        Append(v, Metal(140.0f, 2100.0f, 0.7f), 0.045f);
        set(Snd::Pin, v, 0.5f);
    }
}

const char* Mixer::SampleName(Snd id) {
    switch (id) {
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
        default: return nullptr;
    }
}

void Mixer::SetSample(Snd id, std::vector<int16_t> pcm) {
    if (!pcm.empty()) bank_[static_cast<int>(id)] = std::move(pcm);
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
