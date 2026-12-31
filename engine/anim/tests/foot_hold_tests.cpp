// Synthetic data only: a body of hips and two legs.
#include "engine/anim/foot_hold.h"

#include <cmath>

#include "engine/anim/character.h"
#include "tests/check.h"

using namespace rage;

namespace {

Skeleton body() {
    Skeleton s;
    const auto add = [&](const char* name, int parent, Vec3 at) {
        s.names.push_back(name), s.parents.push_back(parent), s.nameIds.push_back(int16_t(s.nameIds.size()));
        JointPose p;
        p.translation = at;
        s.bind.push_back(p);
    };
    add("origin", -1, {}), add("hips", 0, {0, 0, 40});
    for (int i = 0; i < 2; ++i) {
        const std::string side = i ? "right" : "left";
        const int first = int(s.size());
        add((side + "upleg").c_str(), 1, {0, i ? -5.0f : 5.0f, 0});
        add((side + "leg").c_str(), first, {4, 0, -18});
        add((side + "foot").c_str(), first + 1, {-4, 0, -19});
        add((side + "toebase").c_str(), first + 2, {6, 0, -2});
    }
    s.inverseBind.resize(s.size());
    return s;
}

Vec3 toeOf(const Skeleton& s, const Pose& pose, int foot, FootHold::Place at) {
    std::vector<JointMatrix> m;
    modelMatrices(s, pose, m);
    const JointMatrix& t = m[size_t(s.find(foot ? "righttoebase" : "lefttoebase"))];
    const float c = std::cos(at.yaw), k = std::sin(at.yaw);
    return at.feet + Vec3{t.m[3] * c - t.m[7] * k, t.m[3] * k + t.m[7] * c, t.m[11]};
}

struct Held {
    Skeleton s = body();
    Legs legs = findLegs(s);
    FootHold hold;
    FootHold::Place at;
    int asked = 0;
    FootHold::Ground ground;
    void step(FootSteps::Down down, bool stands, Vec3 carried = {}) {
        hold.step(legs, s, down, stands, at, carried, 1.0f / 60, [&](Pose& p) { p = s.bind, ++asked; }, ground);
    }
    Vec3 toe(int foot) const {
        Pose p = s.bind;
        hold.apply(legs, s, p, at);
        return toeOf(s, p, foot, at);
    }
};

}  // namespace

TEST(who_falls_lets_go_without_a_jump) {
    Held h;
    h.step({{true, true}}, false);
    for (int i = 0; i < 8; ++i) h.at.feet.x += 1, h.step({{true, true}}, false);
    Vec3 last = h.toe(0);
    for (int i = 0; i < 40; ++i) {
        h.hold.letGo(h.legs, h.s, h.at, 1.0f / 60, [&](Pose& p) { p = h.s.bind; });
        CHECK(length(h.toe(0) - last) < 2.0f);
        last = h.toe(0);
    }
    CHECK(!h.hold.any() && length(last - toeOf(h.s, h.s.bind, 0, h.at)) < 0.01f);
}

TEST(foot_stays_while_it_carries) {
    Held h;
    CHECK(h.legs.whole);
    h.step({{true, false}}, false);
    const Vec3 before = h.toe(0), other = h.toe(1);
    for (int i = 0; i < 8; ++i) h.at.feet.x += 1, h.at.yaw += 0.02f, h.step({{true, false}}, false);
    CHECK(length(h.toe(0) - before) < 0.05f);
    CHECK(4 < h.toe(1).x - other.x);  // the other one goes along with him
    CHECK(h.asked < 3);               // and nobody works out a pose in every step
    // Lifted, it comes back to where the clip has it, without a jump.
    Vec3 last = h.toe(0);
    for (int i = 0; i < 15; ++i) {
        h.step({{false, false}}, false);
        CHECK(length(h.toe(0) - last) < 2.0f);
        last = h.toe(0);
    }
    CHECK(length(last - toeOf(h.s, h.s.bind, 0, h.at)) < 0.01f);
}

TEST(foot_no_further_than_the_leg_goes) {
    Held h;
    h.step({{true, true}}, false);
    for (int i = 0; i < 60; ++i) h.at.feet.x += 2, h.step({{true, true}}, false);
    CHECK(length(h.toe(0) - toeOf(h.s, h.s.bind, 0, h.at)) < 13.5f);
    Pose p = h.s.bind;
    h.hold.apply(h.legs, h.s, p, h.at);
    for (const JointPose& j : p) CHECK(std::isfinite(j.rotation.x) && std::isfinite(j.rotation.w));
    // Put somewhere else, he does not hold on to where he was.
    h.at.feet.x += 500, h.step({{true, true}}, false);
    CHECK(length(h.toe(0) - toeOf(h.s, h.s.bind, 0, h.at)) < 0.01f);
}

TEST(foot_after_foot_when_he_turns_on_the_spot) {
    Held h;
    h.step({{true, true}}, true);
    int steps = 0;
    bool up[2] = {false, false};
    for (int i = 0; i < 240; ++i) {
        if (i < 120) h.at.yaw += radians(1.5f);
        h.step({{true, true}}, true);
        bool now[2];
        for (int f = 0; f < 2; ++f) now[f] = h.toe(f).z > 1.1f, steps += now[f] && !up[f], up[f] = now[f];
        CHECK(!(now[0] && now[1]));  // he always stands on one of them
    }
    CHECK(steps >= 4);
    for (int f = 0; f < 2; ++f) CHECK(length(h.toe(f) - toeOf(h.s, h.s.bind, f, h.at)) < 3.5f);
    const int asked = h.asked;
    for (int i = 0; i < 120; ++i) h.step({{true, true}}, true);
    CHECK(h.asked == asked);  // all quiet
}

TEST(foot_goes_along_with_what_carries_him) {
    Held h;
    h.step({{true, true}}, true);
    const Vec3 before = h.toe(0);
    for (int i = 0; i < 30; ++i) h.at.feet.x += 5, h.step({{true, true}}, true, {5, 0, 0});
    CHECK(length(h.toe(0) - before - Vec3{150, 0, 0}) < 0.05f);
}

TEST(feet_on_stairs) {
    Held h;
    h.ground = [](Vec3 at, float& z) { return z = at.y > 0 ? 8.0f : 0.0f, true; };  // a step under the left one
    h.at.feet.z = 4;
    for (int i = 0; i < 5; ++i) h.step({{true, true}}, true);
    const float sole = toeOf(h.s, h.s.bind, 0, {}).z;
    CHECK_NEAR(h.toe(0).z, 8 + sole, 0.05f);
    CHECK_NEAR(h.toe(1).z, 0 + sole, 0.05f);
    CHECK_NEAR(h.hold.raised(), -4, 0.05f);  // the hips go down for the lower one
    // All of him on something that he does not walk on by himself.
    Held up;
    up.ground = [](Vec3, float& z) { return z = 6, true; };
    up.step({{true, true}}, true);
    CHECK_NEAR(up.hold.raised(), 6, 0.05f);
    CHECK_NEAR(up.toe(0).z, 6 + sole, 0.05f);
    // Off it, he comes down without a jump.
    float last = up.toe(0).z;
    for (int i = 0; i < 90; ++i) {
        up.hold.letGo(1.0f / 60);
        CHECK(last - up.toe(0).z < 1.2f);
        last = up.toe(0).z;
    }
    CHECK_NEAR(last, sole, 0.01f);
    CHECK(!up.hold.any());
    // A hole is none of his business.
    Held hole;
    hole.ground = [](Vec3, float& z) { return z = -60, true; };
    hole.step({{true, true}}, true);
    CHECK(hole.hold.raised() == 0);
}

TEST(foot_hold_without_legs) {
    Skeleton s;
    s.names = {"origin"}, s.parents.assign(1, -1), s.bind.resize(1), s.inverseBind.resize(1);
    const Legs legs = findLegs(s);
    CHECK(!legs.whole);
    FootHold hold;
    hold.step(legs, s, {{true, true}}, true, {}, {}, 1.0f / 60, [](Pose&) {});
    CHECK(!hold.any());
}
