#pragma once
// Procedurally synthesised sound effects and a tiny mixer. Portable; the platform backend only has to
// call Mixer::Render() from its audio callback (Android: AAudio).
#include <atomic>
#include <cstdint>
#include <vector>

namespace game {

enum class Snd : uint8_t {
    Pistol, Smg, Rifle, Sniper, Shotgun, Lmg, Knife, BotShot, Hit, Kill, Reload, Pickup, Empty, Hurt, Step, Buy, Splat, Heart, Land, Draw, Scream, Groan, Gurgle, Yelp, Boom, Casing, Pin, ReloadPistol, Scream2, Help, Help2, NoNo, NoNo2, StopPlease, StopPlease2, CryNo, Count
};
constexpr int kSndCount = static_cast<int>(Snd::Count);

struct SoundEvent {
    Snd id;
    float gain;
};

class Mixer {
public:
    static constexpr int kRate = 48000;
    Mixer();

    void Play(Snd id, float gain = 1.0f);                // main thread
    void SetSample(Snd id, std::vector<int16_t> pcm);    // recorded sound (mono, kRate); call before audio starts
    static const char* SampleName(Snd id);               // file name under sounds/, or nullptr if synthesised
    void SetVolume(float v) { volume_ = v < 0 ? 0 : (v > 1 ? 1 : v); }
    void Render(int16_t* out, int frames);               // audio thread, mono
    const std::vector<int16_t>& Bank(Snd id) const { return bank_[static_cast<int>(id)]; }

private:
    struct Voice {
        const std::vector<int16_t>* data = nullptr;
        size_t pos = 0;
        float gain = 0;
    };
    std::vector<int16_t> bank_[kSndCount];
    Voice voices_[16];
    std::atomic_flag lock_ = ATOMIC_FLAG_INIT;
    float volume_ = 1.0f;
};

}  // namespace game
