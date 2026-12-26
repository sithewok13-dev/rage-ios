// Tests of the way to the goal. Roads and floors here are made up.
#include "tests/check.h"

#include <algorithm>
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

TEST(a_driver_is_told_where_the_path_begins) {
    RoadNetwork n;
    n.build({{"road", {{{0, 0, 0}}, {{5000, 0, 0}}, {{10000, 0, 0}}}}, {"path", {{{5000, 0, 0}}, {{5000, 6000, 900}}}, true}});
    WayGuide g;
    g.plan(n, NavMesh(), {100, 0, 0}, {5100, 6050, 900}, true, flat);
    CHECK(g.known() && length(g.roadEnd() - Vec3{5000, 0, 0}) < 1 && g.length() > 10000);
    CHECK(length(g.line().back() - Vec3{5100, 6050, 900}) < 1);
}

TEST(a_ladder_is_part_of_the_way) {
    WayGuide g;
    const std::vector<Ladder> ladders = {{{{990, -20, 0}, {1000, 20, 300}}, {970, 0, 0}, {1040, 0, 300}}};
    const auto passes = [&](Vec3 p) { return std::any_of(g.line().begin(), g.line().end(), [&](Vec3 q) { return length(p - q) < 1; }); };
    g.plan(RoadNetwork(), NavMesh(), {0, 0, 0}, {1300, 0, 300}, false, flat, ladders);
    CHECK(passes({970, 0, 0}) && passes({995, 0, 300}) && passes({1040, 0, 300}) && length(g.line().back() - Vec3{1300, 0, 300}) < 1);
    CHECK(g.ahead({970, 0, 0}, 150).z > 60);
    // Halfway up it only goes on.
    g.plan(RoadNetwork(), NavMesh(), {974, 0, 150}, {1300, 0, 300}, false, flat, ladders);
    CHECK(!passes({970, 0, 0}) && passes({995, 0, 300}));
    // Down again.
    g.plan(RoadNetwork(), NavMesh(), {1300, 0, 300}, {700, 0, 0}, false, flat, ladders);
    CHECK(passes({1040, 0, 300}) && passes({970, 0, 0}));
    // On one floor it is of no use.
    g.plan(RoadNetwork(), NavMesh(), {0, 0, 0}, {300, 0, 0}, false, flat, ladders);
    CHECK(!passes({995, 0, 300}));
}

TEST(past_a_parked_vehicle) {
    WayGuide g;
    const Aabb car{{400, -60, -10}, {500, 40, 80}};
    const auto near = [&] {
        float least = 1e9f;
        for (size_t i = 1; i < g.line().size(); ++i)
            for (int k = 0; k <= 50; ++k) {
                const Vec3 p = g.line()[i - 1] + (g.line()[i] - g.line()[i - 1]) * (float(k) / 50);
                least = std::min(least, std::max(std::max(car.min.x - p.x, p.x - car.max.x), std::max(car.min.y - p.y, p.y - car.max.y)));
            }
        return least;
    };
    // From everywhere about it, also from close by, and never first away from the goal.
    for (const Vec3 from : {Vec3{0, 0, 0}, Vec3{385, 0, 0}, Vec3{385, -50, 0}, Vec3{420, 55, 0}, Vec3{300, 300, 0}, Vec3{380, 60, 0}}) {
        g.plan(RoadNetwork(), NavMesh(), from, {900, 0, 0}, false, flat, {}, {}, {car});
        CHECK(near() > 12);
        CHECK(length(g.ahead(from, 60) - from) > 40);
        CHECK(g.line().size() < 6 && g.line().back().x == 900);
    }
    g.plan(RoadNetwork(), NavMesh(), {0, 200, 0}, {900, 200, 0}, false, flat, {}, {}, {car});
    CHECK(g.line().size() == 2);
}

TEST(on_foot_it_neither_turns_back_nor_goes_through_gates) {
    WayGuide g;
    RoadNetwork n;
    n.build({{"to the gate", {{{0, 0, 0}}, {{0, 3000, 0}}}}, {"round", {{{0, 0, 0}}, {{2000, 0, 0}}, {{2000, 3000, 0}}, {{0, 3000, 0}}}}});
    const auto passes = [&](float x) { return std::any_of(g.line().begin(), g.line().end(), [&](Vec3 q) { return std::fabs(q.x - x) < 1; }); };
    g.plan(n, NavMesh(), {10, 10, 0}, {0, 2900, 0}, false, flat);
    CHECK(g.known() && !passes(2000));
    const std::vector<Aabb> gate{{{-200, 1400, 0}, {200, 1450, 200}}};
    g.plan(n, NavMesh(), {10, 10, 0}, {0, 2900, 0}, false, flat, {}, gate);
    CHECK(g.known() && passes(2000));
    // With no other way it leads there all the same.
    g.plan(n, NavMesh(), {10, 10, 0}, {0, 2900, 0}, false, flat, {}, {{{-200, 1400, 0}, {2200, 1450, 200}}});
    CHECK(g.known() && !passes(2000));
    // Past the end of the road, on to what stands beside it.
    g.plan(n, NavMesh(), {-150, 3100, 0}, {-400, 3300, 0}, false, flat);
    CHECK(length(g.ahead({-150, 3100, 0}, 100) - Vec3{-400, 3300, 0}) < length(Vec3{-150, 3100, 0} - Vec3{-400, 3300, 0}));
    CHECK(g.line().size() == 2);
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
