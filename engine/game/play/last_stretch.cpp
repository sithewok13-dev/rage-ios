#include "engine/game/play/last_stretch.h"

#include <cmath>

namespace rage::game {

namespace {
constexpr float kShort = 600, kLong = 5000;  // what is shorter others see to; what is longer is no last stretch
constexpr float kSame = 120;
constexpr float kInside = 150;  // the goal may be in the middle of something
}  // namespace

std::vector<Vec3> LastStretch::look(const SolidWorld& world, const LevelSolids* things, const Traces& trace, const std::vector<Vec3>& line, Vec3 feet, Vec3 goal, const FloorWay::Links& links) {
    if (known_ && length(goal - goal_) > kSame) clear();
    if (line.size() < 2 || std::hypot(goal.x - feet.x, goal.y - feet.y) > kLong) return {};
    if (!needed_) {
        const Vec3 from = line[line.size() - 2];
        const float far = std::hypot(goal.x - from.x, goal.y - from.y);
        if (far < kShort || far > kLong || length(line.back() - goal) > kSame) return {};
        // That takes a thousand traces, so not again from the same place.
        if (known_ && length(from - from_) < kShort) return {};
        known_ = true, goal_ = goal, from_ = from;
        Vec3 before = lerp(goal, from, kInside / far);
        needed_ = !walksTo(trace, from, before) || std::fabs(before.z - goal.z) > kInside;
        if (!needed_) return {};
    }
    way_.seek(world, goal_, links, {}, FloorWay::To::There, things);
    std::vector<Vec3> way = way_.way(feet);
    if (way.empty()) way = way_.meanwhile(feet);
    // At the foot of what is too steep he may stand where no way begins: then from the nearest place that he walks to.
    for (int i = 0; i < 24 && way.empty(); ++i) {
        const float turn = 0.7853982f * float(i % 8), far = 60.0f + 70.0f * float(i / 8);
        Vec3 beside = feet + Vec3{std::cos(turn), std::sin(turn), 0} * far;
        if (!walksTo(trace, feet, beside)) continue;
        way = way_.way(beside);
        if (!way.empty()) way.insert(way.begin(), feet);
    }
    return way;
}

void LastStretch::step(Vec3 feet, int work) {
    if (seeking()) way_.step(feet, work);
}

}  // namespace rage::game
