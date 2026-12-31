// Strum. The banjo player plays a few notes; whoever plays the same after him wins the round. Then one may take what there
// is or go on for more: the same tune from its beginning with a few notes added, and faster. A single wrong note ends it.
#pragma once
#include <cstdint>
#include <random>
#include <vector>

namespace rage::game {

class Strum {
public:
    static constexpr int kNotes = 4, kRounds = 5;
    enum class Phase : uint8_t { Betting, Listening, Playing, Choice, Won, Lost };
    enum class Hit : uint8_t { None, Right, Wrong, RoundOver };

    void start(std::mt19937& rng);
    void again() { *this = {}; }
    // The note that the banjo player strikes just now, -1 for none. Whoever waits too long for his own loses.
    int step(float dt);
    Hit play(int note);
    void ride(std::mt19937& rng);  // the next round
    void take();                   // enough

    Phase phase() const { return phase_; }
    int round() const { return round_; }  // from 1
    int length() const { return int(tune_.size()); }
    int done() const { return done_; }  // notes heard, or played, so far
    int sounding() const;               // while he plays: the note that is to be seen, -1 between them
    int next() const { return phase_ == Phase::Playing ? tune_[size_t(done_)] : -1; }
    float left() const;                 // of the time for a note, 1 to 0
    // What the bet has come to, itself included.
    int64_t pot(int bet) const;
    int64_t next(int bet) const;  // after the round that comes

private:
    void begin(std::mt19937& rng);
    float beat() const;  // seconds from note to note
    Phase phase_ = Phase::Betting;
    int round_ = 0, done_ = 0;
    float time_ = 0;  // while he plays: until the next note; then: since the last one
    std::vector<int> tune_;
};

}  // namespace rage::game
