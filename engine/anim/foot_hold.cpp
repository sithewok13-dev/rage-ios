#include "engine/anim/foot_hold.h"

#include <algorithm>
#include <cmath>

namespace rage {

namespace {

constexpr float kFar = 13, kFarTurn = 0.9f;        // units and radians: no leg is bent further than that
constexpr float kStepsAt = 6, kStepsTurn = 0.45f;  // who stands sets his foot anew from here on
constexpr float kLeaves = 0.16f, kStepTime = 0.26f, kLift = 3;
constexpr float kUneven = 14, kHips = 8;  // how far a foot goes up or down for the ground, and all of him down for it
constexpr float kLow = 3, kSlow = 48;              // units over the ground, and per second: a foot that carries
constexpr float kJump = 14;                        // units in one step: he was put there

Vec3 at(const JointMatrix& m) { return {m.m[3], m.m[7], m.m[11]}; }
Vec3 flat(Vec3 v) { return {v.x, v.y, 0}; }
float near(float a) { return std::remainder(a, 2 * kPi); }
Vec3 turned(Vec3 v, float yaw) {
    const float c = std::cos(yaw), s = std::sin(yaw);
    return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
}
Vec3 limited(Vec3 v, float most) {
    const float l = length(v);
    return l > most ? v * (most / l) : v;
}

// The shortest turn from one direction to another.
Quat between(Vec3 a, Vec3 b) {
    a = normalize(a), b = normalize(b);
    const Vec3 c = cross(a, b);
    const float w = 1 + dot(a, b);
    return w < 1e-4f ? Quat{} : normalize(Quat{c.x, c.y, c.z, w});
}

// Turns a joint in the space of the model.
void turnJoint(const Skeleton& skeleton, Pose& pose, int joint, Quat turn) {
    Quat parent;
    for (int p = skeleton.parents[size_t(joint)]; p >= 0; p = skeleton.parents[size_t(p)]) parent = pose[size_t(p)].rotation * parent;
    Quat& r = pose[size_t(joint)].rotation;
    r = normalize(conjugate(parent) * turn * parent * r);
}

}  // namespace

Legs findLegs(const Skeleton& skeleton) {
    Legs legs;
    std::vector<JointMatrix> bind;
    modelMatrices(skeleton, skeleton.bind, bind);
    legs.whole = !bind.empty();
    for (int i = 0; i < 2; ++i) {
        const std::string side = i ? "right" : "left";
        Legs::Leg& l = legs.leg[i];
        l = {skeleton.find(side + "upleg"), skeleton.find(side + "leg"), skeleton.find(side + "foot"), skeleton.find(side + "toebase")};
        const auto under = [&](int j, int of) {
            for (; j >= 0; j = skeleton.parents[size_t(j)])
                if (j == of) return true;
            return false;
        };
        if (l.hip < 0 || l.knee < 0 || l.ankle < 0 || l.toe < 0 || !under(l.knee, l.hip) || !under(l.ankle, l.knee) || !under(l.toe, l.ankle)) legs.whole = false;
        else if (legs.whole) legs.toeHeight[i] = at(bind[size_t(l.toe)]).z;
    }
    return legs;
}

const Legs& FootSteps::legs(const Skeleton& skeleton) {
    const auto it = legs_.find(&skeleton);
    return it != legs_.end() ? it->second : legs_.emplace(&skeleton, findLegs(skeleton)).first->second;
}

FootSteps::Down FootSteps::at(const AnimClip& clip, const Skeleton& skeleton, float frame) {
    const Legs& l = legs(skeleton);
    const int last = int(clip.lastFrame());
    if (!l.whole) return {};
    if (last < 1) return {{true, true}};
    std::vector<uint8_t>& known = known_[{&skeleton, &clip}];
    known.resize(size_t(last), 0);
    const int i = std::clamp(int(frame), 0, last - 1);
    uint8_t& k = known[size_t(i)];
    if (!k) {
        k = 4;
        Vec3 toe[2][2];
        Pose pose;
        std::vector<JointMatrix> joints;
        for (int n = 0; n < 2; ++n) {
            clip.sample(float(i + n), skeleton, pose);
            modelMatrices(skeleton, pose, joints);
            for (int f = 0; f < 2; ++f) toe[n][f] = rage::at(joints[size_t(l.leg[f].toe)]);  // goes along with the clip
        }
        for (int f = 0; f < 2; ++f)
            if (toe[0][f].z - l.toeHeight[f] < kLow && length(flat(toe[1][f] - toe[0][f])) * float(clip.framesPerSecond()) < kSlow) k = uint8_t(k | (1 << f));
    }
    return {{(k & 1) != 0, (k & 2) != 0}};
}

FootHold::Own FootHold::own(const Legs::Leg& leg, const std::vector<JointMatrix>& joints, Place now) {
    const Vec3 toe = at(joints[size_t(leg.toe)]), way = toe - at(joints[size_t(leg.ankle)]);
    return {now.feet + turned(toe, now.yaw), near(now.yaw + std::atan2(way.y, way.x))};
}

void FootHold::leave(Foot& f, const Own& o, bool steps) const {
    f.off = limited(flat(f.at - o.toe), kFar), f.turn = clampf(near(f.yaw - o.yaw), -kFarTurn, kFarTurn);
    f.what = What::Leaves, f.age = 0, f.steps = steps;
}

// The feet go to the ground where it is known, and back to the flat where it is not.
void FootHold::follow(float feet, float dt) {
    const auto ease = [&](float& x, float rate) {
        x *= std::exp(-rate * dt);
        if (std::fabs(x) < 0.02f) x = 0;
    };
    for (Foot& f : foot_) {
        if (f.what == What::Down && f.knows && std::fabs(f.ground - feet) <= kUneven) {
            ease(f.late, 18);
            f.rise = clampf(f.ground - feet + f.late, -kUneven, kUneven);
        } else {
            ease(f.rise, 6);
        }
    }
    float off = raised_ - std::max(std::min(foot_[0].rise, foot_[1].rise), -kHips);
    ease(off, 10);
    raised_ = off + std::max(std::min(foot_[0].rise, foot_[1].rise), -kHips);
}

void FootHold::step(const Legs& legs, const Skeleton& skeleton, FootSteps::Down down, bool stands, Place now, Vec3 carried, float dt, const std::function<void(Pose&)>& pose, const Ground& ground) {
    if (!legs.whole) return;
    const Vec3 moved = flat(now.feet - last_);
    const float turn = std::fabs(near(now.yaw - lastYaw_));
    if (!begun_ || length(moved) > kJump) foot_[0] = foot_[1] = {}, still_ = raised_ = 0;
    const bool fresh = !begun_ || length(moved) > kJump;
    begun_ = true, last_ = now.feet, lastYaw_ = now.yaw;
    still_ = turn > 0.05f * dt || length(moved - flat(carried)) > 1 * dt ? 0 : still_ + dt;
    bool asked = false;
    std::vector<JointMatrix> joints;
    const auto ownOf = [&](int i) {
        if (!asked) {
            Pose p;
            pose(p);
            modelMatrices(skeleton, p, joints);
            asked = true;
        }
        return own(legs.leg[i], joints, now);
    };
    if (any()) ++changes_;
    for (int i = 0; i < 2; ++i) {
        Foot& f = foot_[i];
        f.at += flat(carried), f.ground += carried.z;
        if (f.what == What::Leaves && (f.age += dt) >= (f.steps ? kStepTime : kLeaves)) f.what = What::Free;
        if (f.what == What::Down && !down.foot[i]) leave(f, ownOf(i), false);
        else if (f.what == What::Free && down.foot[i]) {
            const Own o = ownOf(i);
            const float rise = f.rise;
            f = {}, f.what = What::Down, f.at = o.toe, f.yaw = o.yaw, f.rise = rise;
            float z = 0;
            if (ground && ground({o.toe.x, o.toe.y, now.feet.z}, z) && std::fabs(z - now.feet.z) <= kUneven) f.knows = true, f.ground = z, f.late = rise - (z - now.feet.z);
        }
    }
    if (fresh) foot_[0].late = foot_[1].late = 0;
    follow(now.feet.z, fresh ? 100 : dt);
    // One foot after the other, the one that is further off first. Looked at now and then, and no more once all is quiet.
    if (!stands || --wait_ > 0 || foot_[0].what != What::Down || foot_[1].what != What::Down || still_ > 1.5f) return;
    wait_ = 5;
    const bool quiet = still_ > 0.35f;
    int which = -1;
    float most = quiet ? 0.45f : 1;
    for (int i = 0; i < 2; ++i) {
        const Own o = ownOf(i);
        const float off = std::max(length(flat(foot_[i].at - o.toe)) / kStepsAt, std::fabs(near(foot_[i].yaw - o.yaw)) / kStepsTurn);
        if (off > most) most = off, which = i;
    }
    if (which >= 0) leave(foot_[which], ownOf(which), true);
}

void FootHold::letGo(float dt) {
    if (!any()) return;
    ++changes_, begun_ = false;
    for (Foot& f : foot_)
        if (f.what == What::Leaves && (f.age += dt) >= (f.steps ? kStepTime : kLeaves)) f.what = What::Free;
        else if (f.what == What::Down) f.what = What::Free;
    follow(0, dt);
}

void FootHold::letGo(const Legs& legs, const Skeleton& skeleton, Place now, float dt, const std::function<void(Pose&)>& pose) {
    if (legs.whole && (foot_[0].what == What::Down || foot_[1].what == What::Down)) {
        Pose p;
        std::vector<JointMatrix> joints;
        pose(p);
        modelMatrices(skeleton, p, joints);
        for (int i = 0; i < 2; ++i)
            if (foot_[i].what == What::Down) leave(foot_[i], own(legs.leg[i], joints, now), false);
    }
    letGo(dt);
}

void FootHold::apply(const Legs& legs, const Skeleton& skeleton, Pose& pose, Place now) const {
    if (!legs.whole || !any() || pose.size() != skeleton.size()) return;
    pose[0].translation.z += raised_;
    std::vector<JointMatrix> joints;
    modelMatrices(skeleton, pose, joints);
    for (int i = 0; i < 2; ++i) {
        const Foot& f = foot_[i];
        if (f.what == What::Free && f.rise == raised_) continue;
        const Legs::Leg& l = legs.leg[i];
        const Own o = own(l, joints, now);
        Vec3 off;
        float turn = 0, lift = f.rise - raised_;
        if (f.what == What::Down) {
            off = limited(flat(f.at - o.toe), kFar), turn = clampf(near(f.yaw - o.yaw), -kFarTurn, kFarTurn);
        } else if (f.what == What::Leaves) {
            const float t = clampf(f.age / (f.steps ? kStepTime : kLeaves), 0, 1), left = 1 - t * t * (3 - 2 * t);
            off = f.off * left, turn = f.turn * left;
            if (f.steps) lift += kLift * std::sin(kPi * t);
        }
        if (length(off) < 0.02f && std::fabs(turn) < 0.002f && std::fabs(lift) < 0.02f) continue;
        off = turned(off, -now.yaw), off.z = lift;
        const Vec3 hip = at(joints[size_t(l.hip)]), knee = at(joints[size_t(l.knee)]), ankle = at(joints[size_t(l.ankle)]), toe = at(joints[size_t(l.toe)]);
        const Vec3 to = toe + off - turned(toe - ankle, turn);
        const float upper = length(knee - hip), lower = length(ankle - knee);
        if (upper < 1 || lower < 1) continue;
        // The knee first, for the length, about the axis that it is bent about; then all of it, for the direction.
        const float far = clampf(length(to - hip), std::fabs(upper - lower) + 0.5f, (upper + lower) * 0.998f);
        Vec3 axis = cross(knee - hip, ankle - knee);
        if (length(axis) < 0.02f * upper * lower) axis = {0, 1, 0};
        axis = normalize(axis);
        const float bent = std::acos(clampf(dot(knee - hip, ankle - knee) / (upper * lower), -1, 1));
        const float bend = std::acos(clampf((far * far - upper * upper - lower * lower) / (2 * upper * lower), -1, 1));
        const Quat knees = axisAngle(axis, bend - bent);
        const Quat all = between(knee + rotate(knees, ankle - knee) - hip, to - hip);
        const Quat whole = all * knees;
        turnJoint(skeleton, pose, l.knee, knees);
        turnJoint(skeleton, pose, l.hip, all);
        turnJoint(skeleton, pose, l.ankle, axisAngle({0, 0, 1}, turn) * conjugate(whole));
    }
}

}  // namespace rage
