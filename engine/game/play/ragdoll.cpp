#include "engine/game/play/ragdoll.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

enum { Hips, Chest, Neck, Head, ArmL, ArmR, ElbowL, ElbowR, HandL, HandR, LegL, LegR, KneeL, KneeR, FootL, FootR, Joints };
// The sizes are about those of the bodies that the game's own "human/base" figure gives these joints.
struct Part {
    const char* joint;
    float radius, mass;
};
constexpr Part kParts[Joints] = {{"hips", 6, 4}, {"spine2", 6, 4}, {"neck", 4, 2}, {"head", 5, 2}, {"leftarm", 4, 2}, {"rightarm", 4, 2}, {"leftforearm", 3, 1}, {"rightforearm", 3, 1},
                                 {"lefthand", 3, 0.7f}, {"righthand", 3, 0.7f}, {"leftupleg", 5, 3}, {"rightupleg", 5, 3}, {"leftleg", 3.5f, 1.5f}, {"rightleg", 3.5f, 1.5f}, {"leftfoot", 3.5f, 1}, {"rightfoot", 3.5f, 1}};

constexpr float kThigh = 23.2f;  // how long that of a person is
constexpr float kGravity = 1066, kFastest = 700;
constexpr float kLongest = 7;              // seconds after which it stops whatever it is doing
constexpr float kStill = 9, kStillFor = 0.35f;
constexpr float kTrembles = 1.2f, kTremblesFor = 0.6f;  // moves, but does not get anywhere
constexpr int kRounds = 10;
constexpr float kRoom = 6;  // so far round a ball it is known what is there

Vec3 at(const JointMatrix& m) { return {m.m[3], m.m[7], m.m[11]}; }
bool finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
Vec3 across(Vec3 v, Vec3 unit) { return v - unit * dot(v, unit); }

Quat between(Vec3 a, Vec3 b) {  // unit vectors
    const Vec3 axis = cross(a, b);
    const float s = length(axis), c = dot(a, b);
    if (s > 1e-5f) return axisAngle(axis * (1 / s), std::atan2(s, c));
    if (c > 0) return {};
    const Vec3 any = std::fabs(a.x) < 0.7f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    return axisAngle(normalize(cross(a, any)), kPi);
}

}  // namespace

bool Ragdoll::fits(const Skeleton& s) {
    for (const Part& p : kParts)
        if (s.find(p.joint) < 0) return false;
    return true;
}

bool Ragdoll::start(const Skeleton& skeleton, const std::vector<JointMatrix>& joints, const std::function<Vec3(int)>& speed, Vec3 inside, const LevelSolids& solids) {
    if (!fits(skeleton) || joints.size() != skeleton.size()) return false;
    std::vector<Ball> balls(Joints);
    int joint[Joints];
    for (size_t i = 0; i < Joints; ++i) {
        joint[i] = skeleton.find(kParts[i].joint);
        const Vec3 p = at(joints[size_t(joint[i])]);
        Vec3 v = speed ? speed(joint[i]) : Vec3{};
        if (!finite(p) || !finite(v)) return false;
        if (const float l = length(v); l > kFastest) v = v * (kFastest / l);
        balls[i].at = p, balls[i].before = p - v * (1 / 60.0f);
        balls[i].radius = kParts[i].radius, balls[i].mass = kParts[i].mass;
    }
    // Some mutants are twice as big.
    const float size = clampf(length(balls[KneeL].at - balls[LegL].at) / kThigh, 0.6f, 2.5f);
    for (Ball& b : balls) b.radius *= size;
    // The joint of the head is where it sits on the neck.
    const Vec3 up = normalize(balls[Head].at - balls[Neck].at, {0, 0, 1}) * (4.0f * size);
    balls[Head].at += up, balls[Head].before += up;
    balls_ = std::move(balls);
    started_ = joints;

    bones_.clear();
    const auto bone = [&](int from, int to, int sideA, int sideB, int parent) {
        Bone b{from, to, sideA, sideB, parent, balls_[size_t(from)].at, {}, {}, {}};
        b.way = normalize(balls_[size_t(to)].at - b.origin, {0, 0, 1});
        if (sideA >= 0) b.side = normalize(across(balls_[size_t(sideB)].at - balls_[size_t(sideA)].at, b.way), {1, 0, 0});
        bones_.push_back(b);
    };
    enum { BHips, BChest, BHead, BArm, BFore = BArm + 2, BThigh = BFore + 2, BCalf = BThigh + 2 };
    bone(Hips, Chest, LegL, LegR, -1), bone(Chest, Neck, ArmL, ArmR, BHips), bone(Neck, Head, -1, -1, BChest);
    for (int s = 0; s < 2; ++s) bone(ArmL + s, ElbowL + s, -1, -1, BChest);
    for (int s = 0; s < 2; ++s) bone(ElbowL + s, HandL + s, -1, -1, BArm + s);
    for (int s = 0; s < 2; ++s) bone(LegL + s, KneeL + s, -1, -1, BHips);
    for (int s = 0; s < 2; ++s) bone(KneeL + s, FootL + s, -1, -1, BThigh + s);
    owner_.assign(skeleton.size(), int(BHips));
    for (size_t j = 0; j < skeleton.size(); ++j) {
        if (const int p = skeleton.parents[j]; p >= 0 && size_t(p) < j) owner_[j] = owner_[size_t(p)];
        const auto starts = [&](int part, int b) { if (joint[part] == int(j)) owner_[j] = b; };
        starts(Hips, BHips), starts(Chest, BChest), starts(Neck, BHead);
        for (int s = 0; s < 2; ++s) starts(ArmL + s, BArm + s), starts(ElbowL + s, BFore + s), starts(LegL + s, BThigh + s), starts(KneeL + s, BCalf + s);
    }

    links_.clear();
    const auto far = [&](int a, int b) { return length(balls_[size_t(a)].at - balls_[size_t(b)].at); };
    const auto stiff = [&](int a, int b) { links_.push_back({a, b, far(a, b), far(a, b)}); };
    const auto loose = [&](int a, int b, float least, float most) { links_.push_back({a, b, least, most}); };
    for (const auto& p : {std::pair<int, int>{Hips, LegL}, {Hips, LegR}, {LegL, LegR}, {Hips, Chest}, {Chest, Neck}, {Neck, Head}, {Chest, ArmL}, {Chest, ArmR}, {Neck, ArmL}, {Neck, ArmR}, {ArmL, ArmR},
                          {ArmL, ElbowL}, {ArmR, ElbowR}, {ElbowL, HandL}, {ElbowR, HandR}, {LegL, KneeL}, {LegR, KneeR}, {KneeL, FootL}, {KneeR, FootR}})
        stiff(p.first, p.second);
    // Bending and twisting of the trunk, by how far its corners may get from each other. How it lies now is always allowed.
    const float trunk = far(Hips, Chest), high = far(Hips, Neck);
    for (int s = 0; s < 2; ++s)
        for (int t = 0; t < 2; ++t) loose(LegL + s, ArmL + t, std::min(far(LegL + s, ArmL + t), 0.75f * trunk), std::max(far(LegL + s, ArmL + t), 1.45f * trunk));
    loose(Hips, Neck, std::min(high, 0.8f * (trunk + far(Chest, Neck))), 1e9f);
    loose(Chest, Head, std::min(far(Chest, Head), 0.75f * (far(Chest, Neck) + far(Neck, Head))), 1e9f);
    loose(KneeL, KneeR, std::min(far(KneeL, KneeR), 9.0f), 1e9f);
    loose(FootL, FootR, std::min(far(FootL, FootR), 8.0f), 1e9f);
    for (int s = 0; s < 2; ++s) {
        // Knees and elbows fold, but not flat, and thighs not into the chest.
        loose(LegL + s, FootL + s, std::min(far(LegL + s, FootL + s), 0.55f * (far(LegL + s, KneeL + s) + far(KneeL + s, FootL + s))), 1e9f);
        loose(ArmL + s, HandL + s, std::min(far(ArmL + s, HandL + s), 0.45f * (far(ArmL + s, ElbowL + s) + far(ElbowL + s, HandL + s))), 1e9f);
        loose(KneeL + s, Chest, std::min(far(KneeL + s, Chest), 0.8f * trunk), 1e9f);
        loose(ElbowL + s, Hips, std::min(far(ElbowL + s, Hips), 9.0f), 1e9f);
        loose(HandL + s, Hips, std::min(far(HandL + s, Hips), 9.0f), 1e9f);
        loose(HandL + s, Chest, std::min(far(HandL + s, Chest), 9.0f), 1e9f);
    }

    // What the animation had put into a wall comes out on the side where the rest of the body is.
    for (Ball& b : balls_) {
        TraceHit hit;
        if (!solids.trace(inside, b.at, kContentsSolid, hit)) continue;
        const Vec3 v = b.at - b.before;
        b.at = hit.position + hit.normal * b.radius;
        b.before = b.at - v * 0.2f;
    }
    turnBones();
    wake();
    return true;
}

void Ragdoll::push(Vec3 v) {
    for (Ball& b : balls_) b.before -= v * (1 / 60.0f);
}

void Ragdoll::collide(size_t ball, const LevelSolids& solids, bool rub) {
    Ball& b = balls_[ball];
    const float skin = rub ? 0.6f : 0;  // what lies on something counts as touching it
    const Capsule round{b.radius + skin, 2 * (b.radius + skin)};
    // Knows what is round the ball, and between it and `also`.
    const auto look = [&](Vec3 also) {
        const float r = round.radius + 0.1f;  // the sums below are rounded otherwise
        const Vec3 room{kRoom, kRoom, kRoom};
        Aabb needs{b.at - Vec3{r, r, r}, b.at + Vec3{r, r, r}};
        needs.add(also);
        if (!around_[ball].box.holds(needs)) solids.around({needs.min - room, needs.max + room}, around_[ball]);
        if (!thingsIn_.holds(needs)) thingsIn_.add({needs.min - room, needs.max + room}), solids.things(thingsIn_, things_);
    };
    // Not through anything thin.
    TraceHit hit;
    if (lengthSq(b.at - b.before) > 0.25f * b.radius * b.radius) {
        look(b.before);
        if (solids.trace(around_[ball], things_, b.before, b.at, kContentsSolid, hit)) {
            b.at = hit.position + hit.normal * (dot(hit.normal, b.before - hit.position) >= 0 ? b.radius : -b.radius);
            b.touches = true;
        }
    }
    // Gratings and catwalks are only there for characters to walk on; a body lies on them all the same, but their
    // sides do not hold it up.
    const Vec3 top{b.at.x, b.at.y, std::max(b.at.z, b.before.z) + b.radius};
    look(top);
    if (solids.trace(around_[ball], things_, top, b.at - Vec3{0, 0, b.radius}, kContentsMonsterClip, hit) && std::fabs(hit.normal.z) > 0.6f) {
        b.at.z = hit.position.z + b.radius;
        b.touches = true;
        if (rub) b.before = {b.before.x + (b.at.x - b.before.x) * 0.45f, b.before.y + (b.at.y - b.before.y) * 0.45f, b.at.z};
    }
    for (int i = 0; i < 2; ++i) {
        Contact c;
        look(b.at);
        if (!solids.deepest(around_[ball], things_, round, b.at - Vec3{0, 0, b.radius + skin}, 0.01f, c)) break;
        b.at += c.normal * clampf(c.depth - skin, 0, 2 * b.radius);
        b.touches = true;
        if (!rub) continue;
        // Bodies do not slide, and they do not bounce.
        const Vec3 way = b.at - b.before;
        b.before += across(way, c.normal) * 0.45f + c.normal * dot(way, c.normal);
    }
}

void Ragdoll::step(float dt, const LevelSolids& solids) {
    if (!active() || resting_ || dt <= 0) return;
    age_ += dt;
    if (around_.size() != balls_.size() || of_ != &solids) around_.assign(balls_.size(), {}), of_ = &solids;
    thingsIn_ = {};
    std::vector<Vec3> was(balls_.size());
    for (size_t i = 0; i < balls_.size(); ++i) {
        Ball& b = balls_[i];
        was[i] = b.at;
        Vec3 v = (b.at - b.before) * (b.touches ? 0.93f : 0.995f);
        if (const float l = length(v), most = kFastest * dt; l > most) v = v * (most / l);
        b.before = b.at;
        b.at += v - Vec3{0, 0, kGravity * dt * dt};
        b.touches = false;
    }
    for (int round = 0; round < kRounds; ++round) {
        for (const Link& l : links_) {
            Ball &a = balls_[size_t(l.a)], &b = balls_[size_t(l.b)];
            const Vec3 d = b.at - a.at;
            const float far = length(d);
            if (far < 1e-4f || (far >= l.least && far <= l.most)) continue;
            const Vec3 off = d * ((far - (far < l.least ? l.least : l.most)) / far / (a.mass + b.mass));
            a.at += off * b.mass, b.at -= off * a.mass;
        }
        // Knees only bend one way: they stay in front of the line from the hip to the foot.
        const Vec3 up = balls_[Chest].at - balls_[Hips].at, left = balls_[LegL].at - balls_[LegR].at;
        const Vec3 front = normalize(cross(left, up), {});
        for (int s = 0; s < 2; ++s) {
            Ball &hip = balls_[size_t(LegL + s)], &knee = balls_[size_t(KneeL + s)], &foot = balls_[size_t(FootL + s)];
            const Vec3 line = normalize(foot.at - hip.at, {0, 0, -1});
            const float behind = -dot(across(knee.at - hip.at, line), front) * (std::fabs(dot(line, front)) < 0.8f ? 1.0f : 0.0f);
            if (behind <= 1) continue;
            const Vec3 push = front * ((behind - 1) * 0.25f);
            knee.at += push, foot.at -= push, hip.at -= push * 0.5f;
        }
        if (round % 3 == 2 || round == kRounds - 1)
            for (size_t i = 0; i < balls_.size(); ++i) collide(i, solids, round == kRounds - 1);
    }
    float fastest = 0;
    for (size_t i = 0; i < balls_.size(); ++i) {
        if (!finite(balls_[i].at)) {  // cannot happen, and must not be seen if it does
            for (size_t k = 0; k < balls_.size(); ++k) balls_[k].at = balls_[k].before = was[k];
            resting_ = true;
            break;
        }
        fastest = std::max(fastest, length(balls_[i].at - was[i]) / dt);
    }
    quiet_ = fastest < kStill ? quiet_ + dt : 0;
    // A foot between two edges, or an arm under the body, may tremble for ever.
    bool stays = stood_.size() == balls_.size();
    for (size_t i = 0; stays && i < balls_.size(); ++i) stays = lengthSq(balls_[i].at - stood_[i]) < kTrembles * kTrembles;
    stays_ = stays ? stays_ + dt : 0;
    if (!stays) {
        stood_.resize(balls_.size());
        for (size_t i = 0; i < balls_.size(); ++i) stood_[i] = balls_[i].at;
    }
    if (quiet_ > kStillFor || stays_ > kTremblesFor || age_ > kLongest) resting_ = true;
    if (resting_) around_ = {};
    turnBones();
}

bool Ragdoll::supported(const LevelSolids& solids) const {
    for (const Ball& b : balls_) {
        TraceHit hit;
        if (solids.trace(b.at, b.at - Vec3{0, 0, b.radius + 4}, kContentsSolid | kContentsMonsterClip, hit)) return true;
    }
    return balls_.empty();
}

float Ragdoll::lowest() const {
    float z = 1e9f;
    for (const Ball& b : balls_) z = std::min(z, b.at.z - b.radius);
    return active() ? z : 0;
}

void Ragdoll::turnBones() {
    for (Bone& b : bones_) {
        const Vec3 way = normalize(balls_[size_t(b.to)].at - balls_[size_t(b.from)].at, b.way);
        if (b.sideA < 0) {
            // Limbs turn about themselves with what they hang on.
            const Quat with = b.parent >= 0 ? bones_[size_t(b.parent)].turn : Quat{};
            b.turn = normalize(between(rotate(with, b.way), way) * with);
            continue;
        }
        const Quat first = between(b.way, way);
        const Vec3 had = rotate(first, b.side), has = normalize(across(balls_[size_t(b.sideB)].at - balls_[size_t(b.sideA)].at, way), had);
        b.turn = normalize(axisAngle(way, std::atan2(dot(cross(had, has), way), dot(had, has))) * first);
    }
}

void Ragdoll::pose(std::vector<JointMatrix>& joints) const {
    joints.resize(started_.size());
    std::vector<JointMatrix> moved(bones_.size());
    for (size_t i = 0; i < bones_.size(); ++i) {
        const Bone& b = bones_[i];
        moved[i] = toMatrix(RigidTransform{b.turn, balls_[size_t(b.from)].at - rotate(b.turn, b.origin)});
    }
    for (size_t j = 0; j < joints.size(); ++j) joints[j] = moved[size_t(owner_[j])] * started_[j];
}

}  // namespace rage::game
