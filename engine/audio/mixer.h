// The real-time part of the sound engine: resamples, filters, pans and adds up to 64 voices.
//
// Two threads take part. render() runs on the audio thread; it never locks, allocates, frees or waits.
// Everything else is called from one control thread (the game's). They share only atomics: a voice
// belongs to the control thread while Free or Finished and to the audio thread while Playing.
// Parameters are "latest value wins", so nothing can overflow while the audio device is stopped.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "engine/audio/audio_clip.h"
#include "engine/audio/echo.h"

namespace rage {

struct VoiceParams {
    // How much of each clip channel goes to each ear. Mono clips use only the first pair.
    float gain[2][2] = {{0, 0}, {0, 0}};  // gain[clip channel][ear]; ear 0 is left
    float speed = 1;                      // 2 is an octave up
    float lowPassHz = 0;                  // 0 is off
    float send = 0;                       // how much of it the room echoes; not included in gain
};

class Mixer {
public:
    static constexpr int kVoices = 64;
    static constexpr int kChunk = 64;  // frames per internal step; output is one chunk late
    static constexpr float kMaxSpeed = 8;

    explicit Mixer(uint32_t sampleRate = 48000);
    ~Mixer();
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    uint32_t sampleRate() const { return rate_; }

    // Audio thread. Buffers are overwritten.
    void render(float* left, float* right, int frames);
    void renderInterleaved(float* out, int frames);

    // Control thread. Returns a voice or -1 when all are taken. The voice fades in over fadeIn
    // seconds; with 0 it starts at full level.
    int start(std::shared_ptr<const AudioClip> clip, const VoiceParams& params, bool loop, uint32_t startFrame = 0,
              float fadeIn = 0);
    void setParams(int voice, const VoiceParams& params);
    void setPaused(int voice, bool paused);
    void stop(int voice, float fade = 0.01f);  // the voice still has to be released
    // Stops the voice and gives it back; its number must not be used any more.
    void discard(int voice, float fade = 0.01f);
    bool finished(int voice) const;
    // Frame of the clip that is being played.
    uint32_t playFrame(int voice) const;
    // Gives back a finished voice, and with it its clip.
    void release(int voice);
    // Does that for discarded voices that have faded out. start() also does it when it needs to.
    void collect();
    // The room that voices with a `send` are heard in, and how much of it, 0 to 1.
    void setEcho(const EchoParams& room) { echo_.set(room); }
    void setEchoLevel(float level) { echo_.setLevel(level); }
    void setMasterGain(float gain) { master_.store(gain, std::memory_order_relaxed); }

    // For the tools: the power that each voice had at both ears since the last clear(), before the limiter: all of it, and what
    // is above some 400 Hz, which is what the loudspeaker of a phone gives and words are understood by. Only for who renders
    // on the control thread.
    struct Meter {
        float power[kVoices] = {}, high[kVoices] = {};
        float filter[kVoices][2][2] = {};
        float peak = 0, limiter = 1;  // the most before the limiter, the least that it left
        int chunks = 0;
        void clear() { std::fill(power, power + kVoices, 0.0f), std::fill(high, high + kVoices, 0.0f), peak = 0, limiter = 1, chunks = 0; }
    };
    void setMeter(Meter* meter) { meter_ = meter; }

    // For meters and tests.
    float limiterGain() const { return shownLimiter_.load(std::memory_order_relaxed); }
    float peak() const { return peak_.load(std::memory_order_relaxed); }  // before limiting, last chunk
    int voicesInUse() const;
    uint32_t rendered() const { return rendered_.load(std::memory_order_relaxed); }  // chunks so far: whether anybody asks for sound
    bool echoing() const { return shownEcho_.load(std::memory_order_relaxed); }  // it takes time now

private:
    struct Voice;

    void renderChunk();
    void addVoice(Voice& v);

    uint32_t rate_;
    std::vector<float> kernels_;
    Meter* meter_ = nullptr;
    std::unique_ptr<Voice[]> voices_;
    std::atomic<float> master_{1.0f};
    std::atomic<float> shownLimiter_{1.0f};
    std::atomic<float> peak_{0.0f};
    std::atomic<uint32_t> rendered_{0};
    std::atomic<bool> shownEcho_{false};

    // Audio thread only.
    float smoothing_, pauseStep_;
    float masterNow_ = 1;
    float mix_[2][kChunk] = {};
    Echo echo_;  // but for what its own comment says
    float send_[kChunk] = {};
    bool gathering_ = false, sent_ = false;  // the echo is on; something is in send_
    float held_[2][kChunk] = {};  // the chunk waiting for the limiter's look-ahead
    float ready_[2][kChunk] = {};
    int readyLeft_ = 0;
    float limiter_ = 1, heldNeed_ = 1, limiterRelease_;
};

}  // namespace rage
