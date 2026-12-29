// How far loading is, as one number that only grows, although it consists of parts that know little of each other.
#pragma once
#include <algorithm>
#include <cmath>

namespace rage::app {

class LoadProgress {
public:
    enum class Part : int { Unpacking, Mission, Level, Graphics, Collision, Count };

    // How far a part is, 0..1. Those before it are over. Some never say more than that they have begun.
    void set(Part part, float done) {
        const int p = int(part);
        if (p < part_) return;
        if (p > part_) part_ = p, sincePart_ = 0;
        known_ = std::max(known_, start(p) + share(p) * std::clamp(std::isfinite(done) ? done : 0.0f, 0.0f, 1.0f));
    }
    void finish() { known_ = 1, part_ = int(Part::Count) - 1; }

    // What to show now, `dt` seconds after the last call: it follows smoothly, and while a part has nothing to say it
    // creeps on, slower and slower, never past the end of that part.
    float shown(float dt) {
        sincePart_ += dt;
        const float end = known_ >= 1 ? 1 : start(part_) + share(part_) * 0.95f;
        const float creep = start(part_) + (end - start(part_)) * (1 - std::exp(-sincePart_ / kUsual[part_]));
        const float goal = std::max(known_, std::min(creep, end));
        shown_ += std::max(0.0f, goal - shown_) * std::min(1.0f, dt * 6);
        return shown_;
    }
    float known() const { return known_; }

private:
    // Shares of the time, by rage_load over all levels of the story with two and four cores (Graphics are its walls and
    // pages), and the seconds that a part may take on a phone, which are a guess.
    static constexpr float kShare[5] = {0, 0.20f, 0.38f, 0.37f, 0.05f};
    static constexpr float kUsual[5] = {1, 5, 6, 5, 2};
    static float share(int p) { return kShare[p]; }
    static float start(int p) {
        float s = 0;
        for (int i = 0; i < p; ++i) s += kShare[i];
        return s;
    }
    int part_ = 0;
    float known_ = 0, shown_ = 0, sincePart_ = 0;
};

}  // namespace rage::app
