// "sound" declarations: which recordings a named sound can use and how it is played.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/formats/decl.h"

namespace rage {

// Small, fast and repeatable random numbers.
class SoundRandom {
public:
    explicit SoundRandom(uint32_t seed = 1) : state_(seed ? seed : 1) {}
    uint32_t next() {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        return state_ ^= state_ << 5;
    }
    uint32_t below(uint32_t n) { return n ? uint32_t(uint64_t(next()) * n >> 32) : 0; }
    float unit() { return float(next() >> 8) * (1.0f / 16777216.0f); }  // [0, 1)

private:
    uint32_t state_;
};

struct SoundRange {
    float min = 0, max = 0;
    float granularity = 0;  // above 0: only min, min + granularity, ...

    float pick(SoundRandom& random) const;
};

// Volume against distance: 1 up to the minimum distance, 0 from the maximum on, and in between a
// smooth curve through these points. Empty means the built-in curve.
class SoundFalloff {
public:
    // Reads a "table" declaration, { spline clamp ... {0:1, 0.5:0.4, 1:0} }.
    bool parse(const DeclNode& body);
    void setPoints(std::vector<std::pair<float, float>> points);
    float at(float x) const;  // x in 0..1

private:
    std::vector<std::pair<float, float>> points_;
    std::vector<float> slopes_;
};

enum class SoundGroup : uint8_t { Effects, Ambient, Music, Voice, Interface, Count };

struct SoundParms {
    enum Flag : uint32_t {
        Looping = 1 << 0,
        Global = 1 << 1,           // the same everywhere, no position
        Omnidirectional = 1 << 2,  // fades with distance but has no direction
        NoOcclusion = 1 << 3,
        NoRandomOffset = 1 << 4,  // loops start at the beginning instead of anywhere
        Sequential = 1 << 5,      // recordings in order instead of at random
        DistanceLowPass = 1 << 6,
        Private = 1 << 7,  // only for the player it belongs to
        NoEffects = 1 << 8,
        AutoRestart = 1 << 9,
        PlayOnce = 1 << 10,
        Environmental = 1 << 11,
    };

    float minDistance = 128, maxDistance = 1024;  // world units
    SoundRange volume;                            // decibels
    SoundRange pitch;                             // semitones
    uint32_t flags = 0;
    SoundGroup group = SoundGroup::Effects;
    std::string channel;  // a new sound replaces the owner's last one on the same channel
    std::string falloffName;
    std::shared_ptr<const SoundFalloff> falloff;  // filled in by the SoundLibrary
    float lowPassMinDistance = 0, lowPassStrength = 1;

    bool has(Flag f) const { return (flags & f) != 0; }
    // Overwrites whatever a "parms" block mentions. A range given without min or max gets 0 for it.
    void apply(const DeclNode& parms);
};

struct SoundDecl {
    std::string name;
    SoundParms parms;
    std::vector<std::string> samples;
    std::string before, after;  // sounds played around this one, such as a radio click

    bool parse(const DeclNode& body);
};

// Chooses recordings: at random but never the same one twice in a row, or in order.
class SoundPicker {
public:
    size_t pick(size_t count, bool sequential, SoundRandom& random);

private:
    size_t last_ = SIZE_MAX;
};

inline constexpr float kSilenceDb = -90.0f;
float decibelsToGain(float db);
float semitonesToRatio(float semitones);

}  // namespace rage
