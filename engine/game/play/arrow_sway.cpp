#include "engine/game/play/arrow_sway.h"

#include <cmath>

namespace rage::game {
namespace {
constexpr float kAbout = 350;     // who gets further than that from where it began gets on
constexpr float kLook = 0.5f;     // seconds between two looks
constexpr float kInVain = 10;     // seconds of walking
constexpr int kTurns = 5;         // so often to another side
constexpr int kHoldsAfter = 3;     // turns, each within kForgets of the one before
constexpr float kForgets = 3, kHeld = 10;  // seconds; the second of walking along a way that is held to
constexpr float kThere = 40;       // from the end of it, or from where the arrow points: nearer than that it may point anywhere
constexpr float kNearer = 50;     // so much nearer to a thing is progress
constexpr float kAway = 1500;     // who goes so far from it again does something else, or has found another way
constexpr float kTried = 20;      // seconds of walking towards it
constexpr float kPause = 30;      // seconds, for what was found afresh to show whether it is better
}  // namespace

float lengthOf(const std::vector<Vec3>& line) {
    float far = 0;
    for (size_t i = 1; i < line.size(); ++i) far += length(line[i] - line[i - 1]);
    return far;
}

// What is left of a way from there.
std::vector<Vec3> restOf(const std::vector<Vec3>& line, Vec3 feet) {
    size_t at = 0;
    float best = 1e30f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const Vec3 e = line[i + 1] - line[i];
        const float l = lengthSq(e), t = l > 0 ? clampf(dot(feet - line[i], e) / l, 0, 1) : 0;
        if (const float d = lengthSq(line[i] + e * t - feet); d < best) best = d, at = i;
    }
    std::vector<Vec3> rest{feet};
    rest.insert(rest.end(), line.begin() + std::ptrdiff_t(at) + 1, line.end());
    if (rest.size() > 2 && std::hypot(rest[1].x - feet.x, rest[1].y - feet.y) < kThere && std::fabs(rest[1].z - feet.z) < 60) rest.erase(rest.begin() + 1);
    return rest;
}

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

void ArrowHold::begin(Vec3 feet, Vec3 goal) {
    const float pause = pause_;
    *this = {};
    begun_ = true, from_ = feet, goal_ = goal, pause_ = pause;
}

std::vector<Vec3> ArrowHold::look(Vec3 feet, Vec3 target, Vec3 goal, const std::vector<Vec3>& line, bool walks) {
    pause_ = std::fmax(0.f, pause_ - kLook);
    if (!begun_ || length(feet - from_) > kAbout || length(goal - goal_) > 60) begin(feet, goal);
    if (holds()) {
        const std::vector<Vec3> rest = restOf(held_, feet);
        if (walks) tried_ += kLook;
        const bool there = rest.size() < 2 || (rest.size() == 2 && length(rest[1] - feet) < kThere);
        if (!there && tried_ < kHeld) return rest;
        held_ = there ? std::vector<Vec3>() : std::move(other_), other_.clear(), tried_ = 0;
        if (holds()) return restOf(held_, feet);
        begin(feet, goal), pause_ = kPause;
        return {};
    }
    Vec3 to = target - feet;
    to.z = 0;
    const float far = length(to);
    if (line.size() < 2 || far < kThere) return {};
    to = to * (1 / far);
    if ((since_ += kLook) > kForgets) turns_ = 0;
    if (dot(to, last_) < -0.2f) {
        ++turns_, since_ = 0;
        if (turns_ >= kHoldsAfter && pause_ == 0 && before_.size() > 1) {
            const bool longer = lengthOf(before_) > lengthOf(line);
            held_ = longer ? before_ : line, other_ = longer ? line : before_, tried_ = 0;
            return restOf(held_, feet);
        }
    }
    last_ = to, before_ = line;
    return {};
}

bool OutOfReach::look(Vec3 feet, Vec3 thing, Vec3 wish) {
    const Vec3 to = thing - feet;
    const float away = length(to), flat = std::hypot(to.x, to.y), speed = std::hypot(wish.x, wish.y);
    if (away < nearest_ - kNearer || away > nearest_ + kAway) return nearest_ = away, tried_ = 0, false;
    if (speed > 0.3f && to.x * wish.x + to.y * wish.y > 0.3f * flat * speed) tried_ += kLook;
    if (tried_ < kTried) return false;
    return drop(), true;
}

}  // namespace rage::game
