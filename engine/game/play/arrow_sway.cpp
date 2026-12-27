#include "engine/game/play/arrow_sway.h"

#include <cmath>

namespace rage::game {
namespace {
constexpr float kAbout = 350;     // who gets further than that from where it began gets on
constexpr float kLook = 0.5f;     // seconds between two looks
constexpr float kInVain = 10;     // seconds of walking
constexpr int kTurns = 5;         // so often to another side
constexpr float kPause = 30;      // seconds, for what was found afresh to show whether it is better
}  // namespace

bool ArrowSway::look(Vec3 feet, Vec3 target, Vec3 goal, bool walks) {
    pause_ = std::fmax(0.f, pause_ - kLook);
    Vec3 to = target - feet;
    to.z = 0;
    const float far = length(to);
    if (!begun_ || length(feet - from_) > kAbout || length(goal - goal_) > 60) {
        begun_ = true, from_ = feet, goal_ = goal, walked_ = 0, turns_ = 0;
        last_ = far > 1 ? to * (1 / far) : Vec3{};
        return false;
    }
    if (!walks || far < 1) return false;
    walked_ += kLook;
    to = to * (1 / far);
    // From a third of a turn on it is another way, and not the next corner of the same.
    if (dot(to, last_) < -0.5f) ++turns_;
    last_ = to;
    if (walked_ < kInVain || turns_ < kTurns || pause_ > 0) return false;
    walked_ = 0, turns_ = 0, from_ = feet, pause_ = kPause;
    return true;
}

}  // namespace rage::game
