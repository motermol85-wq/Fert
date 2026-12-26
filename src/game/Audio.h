#pragma once
// A tiny mixer for recorded sound effects (assets/runtime/sounds, built by tools/gen_sounds.py).
// Portable; the platform backend loads the files and calls Mixer::Render() from its audio callback
// (Android: AAudio).
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace game {

enum class Snd : uint8_t {
    Pistol, Smg, Rifle, Sniper, Shotgun, Lmg, Knife, BotShot, Hit, Kill, Reload, Pickup, Empty, Hurt, Step, Buy, Splat, Heart, Land, Draw, Scream, Groan, Gurgle, Yelp, Boom, Casing, Pin, ReloadPistol, Scream2, Help, Help2, NoNo, NoNo2, StopPlease, StopPlease2, CryNo, HeavyPistol, Carbine, Silenced, Count
};
constexpr int kSndCount = static_cast<int>(Snd::Count);

struct SoundEvent {
    Snd id;
    float gain;
};

class Mixer {
public:
    static constexpr int kRate = 48000;
    // reads "sounds/<name>.pcm" (mono, kRate, int16); false if there is no such file
    using Reader = std::function<bool(const std::string&, std::vector<uint8_t>&)>;

    void Load(const Reader& read);                       // every sound and its variants; call before audio starts
    void AddSample(Snd id, std::vector<int16_t> pcm);    // one more take of a sound
    static const char* SampleName(Snd id);               // file name under sounds/; takes are name, name_1, ...
    void Play(Snd id, float gain = 1.0f);                // main thread
    void SetVolume(float v) { volume_ = v < 0 ? 0 : (v > 1 ? 1 : v); }
    void Render(int16_t* out, int frames);               // audio thread, mono
    int Takes(Snd id) const { return static_cast<int>(bank_[static_cast<int>(id)].size()); }
    const std::vector<int16_t>& Bank(Snd id, int take = 0) const;

private:
    struct Voice {
        const std::vector<int16_t>* data = nullptr;
        double pos = 0, rate = 1;
        float gain = 0;
    };
    std::vector<std::vector<int16_t>> bank_[kSndCount];
    int last_[kSndCount] = {};
    uint32_t seed_ = 0x2545f491u;
    Voice voices_[32];
    std::atomic_flag lock_ = ATOMIC_FLAG_INIT;
    float volume_ = 1.0f;
    float duck_ = 1.0f;  // limiter gain, audio thread only
};

}  // namespace game
