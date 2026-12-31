// Five Finger Fillet. The knife goes to and fro over a hand; stab when it is above the marked space between the fingers.
// Three strikes end it. After each round one may take what there is or go on for more, and faster. All rounds but the last
// have an order of their own that is always the same, so it can be learned.
#pragma once
#include <array>
#include <cstdint>
#include <random>

namespace rage::game {

class Fillet {
public:
    static constexpr int kSpaces = 6, kRounds = 5, kStrikes = 3;
    static constexpr std::array<int, kRounds> kStabs = {11, 15, 20, 25, 32};
    enum class Phase : uint8_t { Betting, Warmup, Playing, Choice, Won, Lost };
    enum class Hit : uint8_t { None, Table, Finger, RoundOver };

    void start(std::mt19937& rng);
    void again() { *this = {}; }
    Hit step(float dt, std::mt19937& rng);  // Finger: too slow, which counts as well
    Hit stab(std::mt19937& rng);
    void ride(std::mt19937& rng);  // the next round
    void take();                   // enough

    Phase phase() const { return phase_; }
    int round() const { return round_; }      // from 1
    int stabs() const { return stabs_; }      // done in this round
    int toGo() const { return kStabs[size_t(round_ > 0 ? round_ - 1 : 0)] - stabs_; }
    int strikes() const { return strikes_; }  // in this round
    float knife() const { return knife_; }    // 0 to kSpaces - 1, over the spaces at whole numbers
    int marked() const { return marked_; }
    float warmup() const { return warmup_; }  // seconds
    float left() const { return patience_ / limit(); }  // of the time for this space, 1 to 0
    // What the bet has come to, itself included.
    int64_t pot(int bet) const;
    int64_t next(int bet) const;  // after the round that comes

private:
    void begin(std::mt19937& rng);
    void mark(std::mt19937& rng);
    float speed() const;  // spaces a second
    float limit() const;  // seconds a space stays marked
    Hit strike(std::mt19937& rng);
    Phase phase_ = Phase::Betting;
    int round_ = 0, stabs_ = 0, strikes_ = 0, marked_ = 0;
    float knife_ = 0, warmup_ = 0, patience_ = 1;
    bool back_ = false;
};

}  // namespace rage::game
