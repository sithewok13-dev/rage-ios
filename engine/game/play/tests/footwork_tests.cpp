// The feet of who walks and turns: footwork.h.
#include "engine/game/play/footwork.h"

#include "engine/game/play/tests/clips.h"
#include "tests/check.h"

using namespace rage;
using namespace rage::game;

namespace {
constexpr float kDt = 1.0f / 60;
}

TEST(footwork_goes_by_what_he_does) {
    Footwork f;
    for (int i = 0; i < 30; ++i) f.step({}, 0, 0, kDt);  // he wants to, but something is in his way
    CHECK(!f.goes());
    for (int i = 0; i < 30; ++i) f.step({0, 1.5f, 0}, 0, 0, kDt);
    CHECK(f.goes() && f.way() == Footwork::Way::Left);
    CHECK_NEAR(f.speed(), 90, 2);
    CHECK_NEAR(f.twist(), 0, 0.02f);
    // Half to the left: forward, with the legs turned that way.
    for (int i = 0; i < 60; ++i) f.step({1.2f, 0.7f, 0}, 0, 0, kDt);
    CHECK(f.way() == Footwork::Way::Forward);
    CHECK_NEAR(f.twist(), std::atan2(0.7f, 1.2f), 0.05f);
    for (int i = 0; i < 30; ++i) f.step({}, 0, 0, kDt);
    CHECK(!f.goes());
}

TEST(footwork_no_flutter_between_two_ways) {
    Footwork f;
    int changes = 0;
    Footwork::Way last = f.way();
    for (int i = 0; i < 300; ++i) {
        const float a = radians(45 + 6 * std::sin(float(i)));
        f.step(Vec3{std::cos(a), std::sin(a), 0} * 1.5f, 0, 0, kDt);
        changes += f.way() != last, last = f.way();
    }
    CHECK(changes <= 1);
}

TEST(footwork_feet_come_after) {
    Footwork f;
    CHECK(f.due() == 0);
    float yaw = 0;
    while (f.due() == 0 && yaw < 3) yaw += 0.02f, f.step({}, yaw, 0.02f, kDt);
    CHECK_NEAR(yaw, 0.6f, 0.05f);
    CHECK(f.due() == 1);  // he turned to the left, and so do they
    const auto turn = rig::makeClip("turn", 20, {}, {}, axisAngle({0, 0, 1}, kPi / 2), true);
    f.bring(*turn, 0, turn->lastFrame());
    CHECK_NEAR(f.twist(), 0, 1e-4f);
    // A little is left standing for a moment, and then put right too.
    for (int i = 0; i < 15; ++i) f.step({}, 0, -0.02f, kDt);
    CHECK(f.due() == 0);
    for (int i = 0; i < 60; ++i) f.step({}, 0, 0, kDt);
    CHECK(f.due() == -1);
}
