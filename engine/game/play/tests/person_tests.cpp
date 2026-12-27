#include "tests/check.h"
#include "engine/game/play/cli/person.h"

using namespace rage;
using namespace rage::game;

namespace {
constexpr float kStep = 1.0f / 60;
}

TEST(a_thumb_turns_no_faster_than_it_can_and_a_little_too_far) {
    const PhonePlayer p;
    LookThumb t;
    float at = 0, fastest = 0, furthest = 0, there = 0;
    const float to = radians(90.0f);
    for (int i = 0; i < 180; ++i) {
        const float by = t.step(p, to - at, p.turn, kStep);
        at += by, fastest = std::max(fastest, by / kStep), furthest = std::max(furthest, at);
        if (there == 0 && at >= to) there = float(i) * kStep;
    }
    CHECK(fastest <= p.turn * 1.001f && there > 0.5f && there < 0.9f);
    CHECK(furthest > to + radians(0.5f) && furthest < to + radians(20.0f));
    CHECK(std::fabs(at - to) < radians(0.5f));
}

TEST(it_aims_better_while_it_stands) {
    const PhonePlayer p;
    std::mt19937 rng(3);
    Unsteady a;
    a.begin(p);
    CHECK(a.size() == p.firstError);
    for (int i = 0; i < 120; ++i) a.step(p, false, kStep, rng);
    CHECK(a.size() < 1.2f * p.bestError);
    for (int i = 0; i < 120; ++i) a.step(p, true, kStep, rng);
    CHECK(a.size() > 1.8f * p.bestError);
}

TEST(somebody_has_to_be_in_the_picture_for_a_moment) {
    const PhonePlayer p;
    Noticed n;
    for (int i = 0; i < 15; ++i) n.step(p, true, kStep);
    CHECK(!n.known(p));
    for (int i = 0; i < 10; ++i) n.step(p, true, kStep);
    CHECK(n.known(p));
    for (int i = 0; i < 120; ++i) n.step(p, false, kStep);
    CHECK(n.known(p));
    for (int i = 0; i < 120; ++i) n.step(p, false, kStep);
    CHECK(!n.known(p));
}
