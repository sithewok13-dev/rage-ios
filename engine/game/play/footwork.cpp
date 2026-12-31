#include "engine/game/play/footwork.h"

#include <algorithm>
#include <cmath>

namespace rage::game {

namespace {

constexpr float kGoes = 25, kStops = 14;       // units per second
constexpr float kSettles = 0.06f;              // seconds in which the speed is followed
constexpr float kLeap = 700;                   // faster than anybody runs: he was put there
constexpr float kOther = 0.12f;                // seconds in which he may go another way without another gait

float turnOf(const RigidTransform& t) { return 2 * std::atan2(t.rotation.z, t.rotation.w); }

// The first step of the right foot as a share of the clip; below 0 if there is none, or several.
float stepOf(const Md6Def& def, const AnimClip& clip) {
    const AnimEvents* const list = def.eventsOf(clip.name());
    if (!list || clip.lastFrame() < 2) return -1;
    float at[2] = {-1, -1};
    for (const AnimEvent& e : list->events) {
        const bool right = e.type == "ae_rightFoot";
        if (!right && e.type != "ae_leftFoot") continue;
        float& first = at[right];
        const float share = float(e.frame) / clip.lastFrame();
        if (first >= 0 && share - first > 0.1f) return -1;  // several rounds in one clip
        if (first < 0) first = share;
    }
    return at[1] >= 0 ? at[1] : at[0] >= 0 ? std::fmod(at[0] + 0.5f, 1.0f) : -1;
}

}  // namespace

const char* Footwork::nameOf(Way way) {
    static const char* const names[] = {"forward", "left", "back", "right"};
    return names[size_t(way) & 3];
}

void Footwork::step(Vec3 moved, float yaw, float turned, float dt) {
    if (!(dt > 0)) return;
    moved.z = 0;
    if (length(moved) > kLeap * dt) moved = velocity_ * dt;
    velocity_ += (moved * (1 / dt) - velocity_) * (1 - std::exp(-dt / kSettles));
    speed_ = length(velocity_);
    const bool went = goes_;
    goes_ = speed_ > (goes_ ? kStops : kGoes);
    twist_ = std::remainder(twist_ - turned, 2 * kPi);
    if (goes_) {
        still_ = 0;
        const float to = std::remainder(std::atan2(velocity_.y, velocity_.x) - yaw, 2 * kPi);
        const auto off = [&](Way w) { return std::remainder(to - float(w) * kPi / 2, 2 * kPi); };
        Way best = Way::Forward;
        for (const Way w : {Way::Left, Way::Back, Way::Right})
            if (std::fabs(off(w)) < std::fabs(off(best))) best = w;
        other_ = std::fabs(off(way_)) > radians(58) ? other_ + dt : 0;
        if (!went || other_ > kOther) way_ = best, other_ = 0;
        const float want = clampf(off(way_), -kMostTwist, kMostTwist);
        twist_ += (want - twist_) * (1 - std::exp(-10 * dt));
    } else {
        still_ = std::fabs(turned) < 0.1f * dt ? still_ + dt : 0;
        runs_ = false;
    }
    twist_ = clampf(twist_, -kMostTwist, kMostTwist);
}

void Footwork::rest(float dt) {
    velocity_ = {}, speed_ = still_ = 0, goes_ = runs_ = false;
    twist_ *= std::exp(-9 * dt);
}

int Footwork::due() const {
    if (goes_ || (std::fabs(twist_) < kMostStill && !(still_ > 0.8f && std::fabs(twist_) > 0.2f))) return 0;
    return twist_ > 0 ? -1 : 1;  // back towards where he looks
}

void Footwork::bring(const AnimClip& clip, float before, float now) {
    const float all = turnOf(clip.endRoot());
    if (std::fabs(all) < 0.1f || now >= clip.lastFrame()) return void(twist_ = 0);
    const float a = clampf(turnOf(clip.root(before)) / all, 0, 1), b = clampf(turnOf(clip.root(now)) / all, 0, 1);
    if (b > a) twist_ *= 1 - (b - a) / std::max(1e-3f, 1 - a);
}

float inStep(const Md6Def& def, const AnimClip& from, float frame, const AnimClip& to) {
    if (from.lastFrame() < 2) return 0;
    const float a = stepOf(def, from), b = stepOf(def, to);
    if (a < 0 || b < 0) return 0;
    const float at = frame / from.lastFrame() - a + b;
    return (at - std::floor(at)) * to.lastFrame();
}

void twistLegs(const Skeleton& skeleton, Pose& pose, float twist) {
    const int hips = skeleton.find("hips");
    std::vector<JointShare> spine;
    for (const char* name : {"spine", "spine1", "spine2"})
        if (const int j = skeleton.find(name); j >= 0) spine.push_back({j, 1});
    if (hips < 0 || spine.empty()) return;
    for (JointShare& s : spine) s.weight = 1 / float(spine.size());
    turnJoints(skeleton, pose, {{hips, 1}}, axisAngle({0, 0, 1}, twist));
    turnJoints(skeleton, pose, spine, axisAngle({0, 0, 1}, -twist));
}

}  // namespace rage::game
