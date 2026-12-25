// Tests of the way to the goal. Roads and floors here are made up.
#include "tests/check.h"

#include <cmath>

#include "engine/game/play/way_guide.h"

using namespace rage;
using namespace rage::game;

namespace {
// A road that goes round a mountain: 10000 north, 10000 east, 10000 south.
RoadNetwork bend() {
    RoadNetwork n;
    n.build({{"up", {{{0, 0, 0}}, {{0, 5000, 0}}, {{0, 10000, 0}}}}, {"over", {{{0, 10000, 0}}, {{10000, 10000, 0}}}}, {"down", {{{10000, 10000, 0}}, {{10000, 0, 0}}}}});
    return n;
}
bool flat(Vec3, float& z) { return z = 3, true; }
}  // namespace

TEST(the_way_follows_the_road) {
    WayGuide g;
    g.plan(bend(), NavMesh(), {100, 200, 0}, {10300, 100, 0}, true, flat);
    CHECK(g.known() && g.length() > 28000 && g.length() < 32000);
    const Vec3 a = g.ahead({100, 200, 0}, 1000);
    CHECK(a.y > 1000 && std::fabs(a.x) < 110);  // north, not east where the goal is
    CHECK(length(g.ahead({100, 200, 0}, 1e6f) - Vec3{10300, 100, 0}) < 1);
    // From the middle of it, ahead is on, not back.
    g.plan(bend(), NavMesh(), {4000, 10050, 0}, {10300, 100, 0}, true, flat);
    CHECK(g.ahead({4000, 10050, 0}, 500).x > 4400);
    DynamicFrame f;
    g.draw(f, 0, {100, 200, 80}, 0);
    CHECK(f.world.size() > 5);
    for (const DynamicInstance& i : f.world) CHECK(i.transform.at(2, 3) > 3 && i.transform.at(1, 3) > 200);
}

TEST(marks_stay_where_they_are) {
    WayGuide g;
    const auto first = [&](float y) {
        g.plan(bend(), NavMesh(), {0, y, 0}, {10000, 0, 0}, true, flat);
        DynamicFrame f;
        g.draw(f, 0, {0, y, 80}, 0);
        return f.world.at(1).transform.at(1, 3);
    };
    const float a = first(1000), b = first(1100), apart = std::fabs(a - b);
    CHECK(apart < 1 || std::fabs(apart - 260) < 1);
}

TEST(no_way_is_said_to_be_none) {
    WayGuide g;
    g.plan(RoadNetwork(), NavMesh(), {0, 0, 0}, {5000, 0, 0}, false, flat);
    CHECK(!g.known() && g.line().size() == 2);
    g.plan(bend(), NavMesh(), {0, 0, 0}, {50000, 0, 0}, true, flat);  // nowhere near the road
    CHECK(!g.known() && length(g.line().back() - Vec3{50000, 0, 0}) < 1);
    // Close by, the road does not matter.
    g.plan(bend(), NavMesh(), {200, 300, 0}, {500, 300, 0}, false, flat);
    CHECK(length(g.ahead({200, 300, 0}, 200) - Vec3{400, 300, 0}) < 1);
    g.clear();
    CHECK(g.line().empty() && length(g.ahead({1, 2, 3}, 5) - Vec3{1, 2, 3}) < 1e-3f);
}
