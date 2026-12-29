#include "engine/game/race/race_driver.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

// All of this is ours; the data gives the paths and how wide they are.
constexpr float kDt = Vehicle::kStep;
constexpr float kGrip = 900, kBraking = 700;  // units per second squared
constexpr float kHalf = 60;                   // of a vehicle's width, with some room
constexpr float kMoves = 100;                // units per second
constexpr float kJump = 120;
constexpr float kRunUp = 3500;               // before a gap in the road

float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

}  // namespace

DriveInput RaceDriver::step(const Vehicle& v, const std::vector<const Vehicle*>& others, float pace) {
    DriveInput in;
    in.engine = true;
    if (line_.empty()) return in;
    const Vec3 p = v.position();
    const float now = v.speed();
    const float before = s_;
    s_ = line_.project(p, s_, 900, v.forward());
    // Nobody gets this far in a step: he counts as being elsewhere on the line, not as having got along.
    const float gone = std::remainder(s_ - before, line_.length());
    if (before < 0 || std::fabs(gone) > kJump) best_ = 0;
    else best_ += gone;

    // He waits for nobody where the road has a gap: whoever takes his time there falls short of the far side.
    float tries = skill_ * pace, grip = tries * pace;
    for (const float at : leaps_)
        if (std::fmod(at - s_ + line_.length(), line_.length()) < kRunUp) pace = std::max(pace, 1.0f), tries = std::max(tries, 1.0f), grip = std::max(grip, 1.0f);

    const RaceLine::Place here = line_.at(s_);
    const Vec3 left{-here.ahead.y, here.ahead.x, 0};
    // Where he would like to be, and past those ahead of him.
    float want = side_ * std::max(0.0f, here.width * 0.5f - kHalf) * 0.5f;
    const float mine = dot(p - here.at, left);
    for (const Vehicle* o : others) {
        const Vec3 d = o->position() - p;
        const float ahead = dot(d, here.ahead), aside = dot(d, left);
        if (ahead < -60 || ahead > 220 + std::max(0.0f, now - o->speed()) * 1.2f || std::fabs(aside) > 150 || std::fabs(d.z) > 120) continue;
        const float his = mine + aside, room = here.width * 0.5f;
        const bool byLeft = aside > 20 ? room + his < 2.2f * kHalf : aside < -20 || his < 0;
        want = his + (byLeft ? 1 : -1) * 2.1f * kHalf;
    }
    offset_ += clampf(want - offset_, -260 * kDt, 260 * kDt);

    const float look = 150 + 0.42f * std::fabs(now);
    const RaceLine::Place goal = line_.at(s_ + look);
    const float most = std::max(0.0f, goal.width * 0.5f - kHalf);
    const Vec3 to = goal.at + Vec3{-goal.ahead.y, goal.ahead.x, 0} * clampf(offset_, -most, most) - p;
    const float turn = std::remainder(std::atan2(to.y, to.x) - v.yaw(), 2 * kPi);
    in.steer = clampf(-turn * 2.1f, -1, 1);

    const float top = v.spec().maxSpeed;
    const float bends = line_.speedAt(s_, kGrip * grip, kBraking);
    float speed = std::min(bends, top * 1.4f) * (1 - 0.5f * clampf(std::fabs(turn) - 0.4f, 0, 1));
    speed = std::min(speed, top * tries * (v.boosting() ? v.spec().boostSpeed : 1));
    in.throttle = now > speed + 170 ? -0.8f : now > speed + 40 ? 0.0f : clampf(0.4f + (speed - now) / 200, 0, 1);
    in.boost = bends > std::max(top, now) * 1.05f && std::fabs(turn) < 0.2f && now > top * 0.3f && pace > 0.97f && v.boostLeft() > (v.boosting() ? 0.02f : 0.4f);

    // Held up by something: back, with the wheels turned the other way.
    if (best_ > 90) best_ = still_ = 0, tries_ = 0;
    // Who goes round the outside of a hairpin does not get far along the line either, but he does move.
    else still_ += std::fabs(now) > kMoves ? 0.35f * kDt : kDt;
    if (back_ <= 0 && still_ > 1.6f) back_ = 0.9f, still_ = 0, ++tries_, backTurn_ = turn > 0 ? 0.8f : -0.8f;
    if (back_ > 0) {
        back_ -= kDt;
        in.throttle = -0.9f, in.steer = tries_ % 3 == 0 ? 0 : backTurn_, in.boost = false;
    }
    // Quite the wrong way round.
    else if (std::fabs(turn) > 2.0f && std::fabs(now) < 200 && flat(to) > 60)
        in.throttle = -0.7f, in.steer = turn > 0 ? 0.9f : -0.9f;
    return in;
}

std::vector<float> findLeaps(const RaceLine& line, const std::function<bool(Vec3)>& ground) {
    constexpr float kEvery = 100;
    constexpr int kLeast = 4;
    std::vector<float> out;
    const int n = int(line.length() / kEvery);
    std::vector<bool> solid;
    for (int i = 0; i < n; ++i) solid.push_back(ground(line.at(float(i) * kEvery).at));
    // Once round, from where there is a road.
    const int first = int(std::find(solid.begin(), solid.end(), true) - solid.begin());
    for (int i = first, bare = 0; first < n && i < first + n; ++i) {
        bare = solid[size_t(i % n)] ? 0 : bare + 1;
        if (bare == kLeast) out.push_back(float((i - kLeast + 1) % n) * kEvery);
    }
    return out;
}

}  // namespace rage::game
