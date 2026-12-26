// The time that a player has to pass a number of places. Small on purpose, so that the clock of the races can take
// its place.
#pragma once
#include <algorithm>
#include <cmath>

#include "engine/game/world/state_io.h"

namespace rage::game {

class RunClock {
public:
    void start(float seconds) { left_ = within(seconds), passed_ = 0; }
    // One more step; false once the time is up.
    bool step(float dt) { return (left_ = std::max(0.0f, left_ - dt)) > 0; }
    // One of the places was passed: with how much left.
    float checkpoint() { return ++passed_, left_; }
    // All are done: how much was left. It is up to the owner not to step it any more.
    float finish() const { return left_; }

    float left() const { return left_; }
    int passed() const { return passed_; }  // since the start, or since it was loaded

    void state(StateIo& io) {
        io.io(left_);
        if (io.reading()) left_ = within(left_), passed_ = 0;
    }

private:
    static float within(float s) { return std::isfinite(s) ? std::clamp(s, 0.0f, 3600.0f) : 0; }
    float left_ = 0;
    int passed_ = 0;
};

}  // namespace rage::game
