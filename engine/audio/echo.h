// The echo of a room: a few early reflections and a tail that dies away, for the send bus of the Mixer. Mono in, stereo
// out. Cheap: one delay line with taps in front, two diffusers and a network of eight delay lines behind.
//
// Threads as in mixer.h: set() is for the control thread, process() for the audio thread, which never locks, allocates or
// waits. They share only atomics, and each value by itself is good, so it does no harm that a set is not read as a whole.
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

namespace rage {

// The units are those of I3DL2, which the names of the game's data come from. Any value is safe: the echo clamps them.
struct EchoParams {
    float roomDb = -100;         // of all of it, against a sound right at the ear; -100 is no echo
    float roomHighDb = -1;       // more or less of that above highHz
    float decay = 1.49f;         // seconds until the tail is down by 60 dB
    float highRatio = 0.83f;     // how much of that time what is above highHz takes
    float reflectionsDb = -26;   // the energy of the early reflections, on top of roomDb
    float reflectionsDelay = 0.007f;  // seconds after the sound
    float reverbDb = 2;          // the energy of the tail, on top of roomDb
    float reverbDelay = 0.011f;  // seconds after the first reflection
    float diffusion = 1;         // 0..1: how fast single echoes run together
    float density = 1;           // 0..1: how many tones the tail has room for
    float highHz = 5000;

    bool silent() const { return !(roomDb > -60); }
};

class Echo {
public:
    explicit Echo(uint32_t sampleRate);

    // Control thread.
    void set(const EchoParams& params);  // a silent one lets what is in the air die away
    void setLevel(float level);  // 0..1; 0 switches it off

    // Audio thread. Whether what is sent now would be heard; if not, there is no need to gather it.
    bool wanted() const { return goal_.level.load(std::memory_order_relaxed) > 0 && goal_.audible.load(std::memory_order_relaxed); }
    // True while there is nothing in it: process() may be left out.
    bool asleep() const { return asleep_; }
    static constexpr int kChunk = 64;
    // Adds the echo of kChunk frames to left and right.
    void process(const float* in, float* left, float* right);

private:
    static constexpr size_t kValues = 10;
    static constexpr int kLines = 8, kEarly = 4;  // reflections for each ear
    using AtomicFloat = std::atomic<float>;

    // Where the delay lines are read, in frames. When a room has other ones, both are heard for a moment.
    struct Taps {
        int early[2][kEarly];
        int late;
        int line[kLines];
    };
    struct Coefficients {
        float early, late;     // levels
        float inPole;          // of the low pass for what goes in
        float diffusion;
        float gain[kLines], pole[kLines];  // of the lines for one time round
    };
    void work();  // out what the parameters mean
    int frames(float seconds, int least, int most) const;

    // Shared.
    struct {
        AtomicFloat value[kValues];
        std::atomic<uint32_t> version{0};
        AtomicFloat level{1};
        std::atomic<bool> audible{false};
    } goal_;

    // Audio thread only.
    const float rate_;
    uint32_t worked_ = 0;
    bool asleep_ = true;
    int quiet_ = 0, longest_;  // frames without a sound; when that many went by there is nothing left
    Taps taps_, next_;
    float turn_ = -1;  // 0..1 from taps_ to next_; negative: next_ is not in use
    Taps wanted_;      // what they are to be in the end
    Coefficients now_, target_;
    float levelNow_ = 1;
    float slow_, fast_, turnStep_;  // how much of the way to a new value goes by in one chunk
    float inState_ = 0;
    float state_[kLines] = {};
    std::vector<float> front_, lines_, diffusers_;
    uint32_t frontMask_, lineMask_, diffuserMask_;
    uint32_t at_ = 0;
};

}  // namespace rage
