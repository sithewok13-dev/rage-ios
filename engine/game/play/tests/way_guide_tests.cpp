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
// Two rooms side by side with a wall between them, which their floors do not cross.
NavMesh twoRooms(const std::vector<AasReach>& reaches = {}) {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250;
    f.planes = {{}, {1, 0, 0, 0}};
    f.vertices = {{-1000, -500, 0}, {-1000, 500, 0}, {-30, 500, 0}, {-30, -500, 0}, {30, -500, 0}, {30, 500, 0}, {1000, 500, 0}, {1000, -500, 0}};
    f.edges.resize(1), f.edgeRefs.push_back(0);
    for (uint32_t i = 0; i < 8; ++i) {
        AasEdge e;
        e.v[0] = i, e.v[1] = i % 4 == 3 ? i - 3 : i + 1, e.flags = 1;
        f.edges.push_back(e), f.edgeRefs.push_back(int32_t(i + 1));
    }
    f.areas.resize(3);
    for (uint32_t a = 1; a < 3; ++a) f.areas[a].contents = 8, f.areas[a].flags = 2, f.areas[a].firstEdge = a * 4 - 3, f.areas[a].numEdges = 4;
    f.nodes.resize(2);
    f.nodes[1].plane = 1, f.nodes[1].child[0] = -2, f.nodes[1].child[1] = -1;
    f.reaches = reaches;
    NavMesh out;
    std::string error;
    CHECK(out.build(f, error));
    return out;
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

TEST(who_drives_fast_is_shown_the_road_further_ahead) {
    WayGuide g;
    CHECK(length(g.aheadOnRoad({1, 2, 3}, 1100, 2600) - Vec3{1, 2, 3}) < 1);
    g.plan(bend(), NavMesh(), {0, 100, 0}, {10300, 100, 0}, true, flat);
    CHECK(std::fabs(length(g.aheadOnRoad({0, 2000, 0}, 1100, 2600) - Vec3{0, 4600, 0})) < 2);
    CHECK(length(g.aheadOnRoad({0, 2000, 0}, 1100, 1100) - g.ahead({0, 2000, 0}, 1100)) < 1);
    // Before a corner it stays with the road, but never comes nearer than it would for somebody slow.
    float before = 0;
    for (float y = 6000; y < 9900; y += 50) {
        const Vec3 from{0, y, 0};
        g.plan(bend(), NavMesh(), from, {10300, 100, 0}, true, flat);
        const Vec3 to = g.aheadOnRoad(from, 1100, 2600);
        const Vec3 near = g.ahead(from, 1100);
        // Further than that only while the corner is hardly cut.
        const Vec3 d = to - from;
        CHECK(length(to - near) < 1 || to.x < 1 || std::fabs(d.x * (10000 - y)) / length(d) < 221);
        const float turn = std::atan2(to.x, to.y - y);
        CHECK(turn > before - 0.02f && turn - before < 0.25f);
        before = turn;
    }
    g.plan(bend(), NavMesh(), {10000, 500, 0}, {10300, 100, 0}, true, flat);
    CHECK(length(g.aheadOnRoad({10000, 500, 0}, 1100, 2600) - Vec3{10300, 100, 0}) < 1);
}

// The marks change before an edge that one has to leap over, and only for whoever is in a hurry.
TEST(the_marks_warn_of_a_leap) {
    RoadNetwork roads;
    roads.build({{"up", {{{0, 0, 1000}, 300}, {{6000, 0, 1000}, 300}}}, {"round", {{{0, 0, 1000}, 300}, {{0, 9000, 500}, 300}, {{9000, 9000, 0}, 300}, {{9000, 0, 0}, 300}}}});
    roads.add({"leap", {{{6000, 0, 1000}}, {{7000, 0, 900}}, {{8800, 0, 0}}}, false, 0, true});
    const Vec3 to{9000, 100, 0};
    WayGuide g;
    g.plan(roads, NavMesh(), {3500, 0, 1000}, to, true, flat);
    CHECK(g.warnings() == 0);
    WayGuide h;
    h.hurry(true);
    h.plan(roads, NavMesh(), {1000, 0, 1000}, to, true, flat);
    CHECK(h.warnings() > 0 && h.warnings() < 6);
    h.plan(roads, NavMesh(), {4500, 0, 1000}, to, true, flat);
    CHECK(h.warnings() >= 7);
    h.plan(roads, NavMesh(), {8900, 0, 0}, to, true, flat);
    CHECK(h.warnings() == 0);
}

// He stands on a bridge with something beside him; the only other road starts far away on the other side.
TEST(a_thing_beside_a_bridge_does_not_send_him_across_the_ravine) {
    RoadNetwork n;
    n.build({{"road", {{{-1100, 0, 0}}, {{-1700, 0, 0}}, {{-1700, -900, 0}}, {{-4000, -900, 0}}, {{-4000, 100, 0}}, {{-4000, 700, 0}}}}});
    WayGuide g;
    g.plan(n, NavMesh(), {0, 0, 0}, {-4000, 700, 0}, false, flat, {}, {{{-600, -400, -20}, {-500, 1, 60}}});
    CHECK(g.known() && g.length() > 6000);
}

TEST(a_driver_is_told_where_the_path_begins) {
    RoadNetwork n;
    n.build({{"road", {{{0, 0, 0}}, {{5000, 0, 0}}, {{10000, 0, 0}}}}, {"path", {{{5000, 0, 0}}, {{5000, 6000, 900}}}, true}});
    WayGuide g;
    g.plan(n, NavMesh(), {100, 0, 0}, {5100, 6050, 900}, true, flat);
    CHECK(g.known() && length(g.roadEnd() - Vec3{5000, 0, 0}) < 1 && g.length() > 10000);
    CHECK(length(g.line().back() - Vec3{5100, 6050, 900}) < 1);
    // On foot the path is as good as the road, all the way to its end.
    g.plan(n, NavMesh(), {4900, 0, 0}, {5100, 6050, 900}, false, flat);
    CHECK(g.known() && length(g.roadEnd() - Vec3{5000, 6000, 900}) < 1);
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

TEST(where_a_road_climbs_a_cliff_the_ladder_beside_it_is_taken) {
    RoadNetwork n;
    n.build({{"road", {{{0, 0, 0}}, {{5000, 0, 0}}, {{5200, 0, 200}}, {{9000, 0, 200}}}}});
    const std::vector<Ladder> ladders = {{{{5095, 80, 0}, {5105, 120, 200}}, {5070, 100, 0}, {5130, 100, 200}}, {{{7000, 0, 0}, {7010, 40, 200}}, {6970, 20, 0}, {7040, 20, 200}}};
    WayGuide g;
    const auto at = [&](Vec3 p) {
        const auto i = std::find_if(g.line().begin(), g.line().end(), [&](Vec3 q) { return length(p - q) < 1; });
        return i == g.line().end() ? -1 : int(i - g.line().begin());
    };
    g.plan(n, NavMesh(), {100, 0, 0}, {8900, 0, 200}, false, flat, ladders);
    CHECK(at({5070, 100, 0}) > 0 && at({5130, 100, 200}) == at({5070, 100, 0}) + 3 && at({7040, 20, 200}) < 0);
    CHECK(length(g.line().back() - Vec3{8900, 0, 200}) < 1);
    g.plan(n, NavMesh(), {8900, 0, 200}, {100, 0, 0}, false, flat, ladders);
    CHECK(at({5130, 100, 200}) > 0 && at({5070, 100, 0}) == at({5130, 100, 200}) + 3);
    // On it already: on to the end that the way leads to.
    g.plan(n, NavMesh(), {5080, 100, 90}, {8900, 0, 200}, false, flat, ladders);
    CHECK(at({5100, 100, 200}) == 1 && at({5130, 100, 200}) == 2);
    g.plan(n, NavMesh(), {5080, 100, 90}, {100, 0, 0}, false, flat, ladders);
    CHECK(at({5100, 100, 0}) == 1);
    // Steep up and down again and again, with the same ladder near all of it.
    RoadNetwork waves;
    waves.build({{"road", {{{0, 0, 0}}, {{100, 0, 200}}, {{200, 0, 0}}, {{300, 0, 200}}, {{400, 0, 0}}, {{500, 0, 200}}, {{5000, 0, 200}}}}});
    g.plan(waves, NavMesh(), {0, 0, 0}, {4900, 0, 200}, false, flat, {{{{245, 50, 0}, {255, 90, 200}}, {220, 70, 0}, {280, 70, 200}}});
    CHECK(g.line().size() > 3 && g.line().size() < 40 && length(g.line().back() - Vec3{4900, 0, 200}) < 1);
    // A vehicle climbs none.
    g.plan(n, NavMesh(), {100, 0, 0}, {8900, 0, 200}, true, flat, ladders);
    CHECK(at({5070, 100, 0}) < 0);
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

// Left close to walls, there may be room on one side only, and first away from it.
TEST(past_a_vehicle_that_was_left_by_a_wall) {
    const Aabb car{{400, -60, -10}, {500, 40, 80}};
    struct Case {
        Vec3 from;
        std::vector<Aabb> walls;
        bool north;
    };
    const std::vector<Case> cases{
        {{380, 0, 0}, {{{300, -900, 0}, {700, -70, 200}}}, true},  // by the wall of a hut
        {{380, 0, 0}, {{{300, 50, 0}, {700, 900, 200}}}, false},
        // Between it and a pipe, that ends behind him.
        {{380, 0, 0}, {{{300, -900, 0}, {700, -70, 200}}, {{330, -70, 0}, {350, 160, 200}}}, true},
        {{450, 57, 0}, {{{360, 75, 0}, {900, 90, 200}}, {{510, -900, 0}, {520, 75, 200}}}, true},
    };
    for (const Case& c : cases) {
        WayGuide g;
        g.legs([&](Vec3 from, Vec3& to) {
            return std::none_of(c.walls.begin(), c.walls.end(), [&](Aabb w) {
                w.min = w.min - Vec3{12, 12, 0}, w.max = w.max + Vec3{12, 12, 0};
                return RoadNetwork::crosses(w, from, to);
            });
        });
        g.plan(RoadNetwork(), NavMesh(), c.from, {900, 0, 0}, false, flat, {}, {}, {car});
        CHECK(g.line().size() > 2);
        float most = -1e9f, least = 1e9f;
        for (size_t i = 1; i < g.line().size(); ++i) {
            CHECK(!RoadNetwork::crosses(car, g.line()[i - 1], g.line()[i]));
            for (const Aabb& w : c.walls) CHECK(i + 1 == g.line().size() || !RoadNetwork::crosses(w, g.line()[i - 1], g.line()[i]));
            most = std::max(most, g.line()[i].y), least = std::min(least, g.line()[i].y);
        }
        CHECK(c.north ? most > 40 : least < -60);
    }
}

// All in one step: where nothing leads round it, that has to end.
TEST(the_search_round_a_vehicle_ends_where_there_is_no_way) {
    float walked = 0;
    WayGuide g;
    // Up to the walls of a yard he gets everywhere.
    g.legs([&](Vec3 from, Vec3& to) { return walked += length(to - from), to.x < 390; });
    g.plan(RoadNetwork(), NavMesh(), {380, 0, 0}, {3000, 0, 0}, false, flat, {}, {}, {{{400, -900, -10}, {1500, 900, 80}}});
    CHECK(walked > 0 && walked < 40000);
}

// Looking for a way takes long, so one that still holds is taken again: but not for long, nor off it, nor once something is shut.
TEST(the_way_is_not_looked_for_every_time) {
    int looks = 0;
    const NavMesh none;
    WayGuide g;
    g.legs([&](Vec3, Vec3&) { return ++looks, true; });
    std::vector<Aabb> car{{{400, -60, -10}, {500, 40, 80}}};
    const auto plan = [&](Vec3 from) {
        const int before = looks;
        g.plan(RoadNetwork(), none, from, {900, 0, 0}, false, flat, {}, {}, car);
        CHECK(length(g.line().front() - from) < 1 && g.line().back().x == 900);
        return looks > before;
    };
    CHECK(plan({0, 0, 0}));
    const Vec3 corner = g.line()[1];
    CHECK(!plan(corner * 0.1f) && !plan(corner * 0.2f));
    CHECK(length(g.line()[1] - corner) < 1);
    CHECK(plan(corner * 0.2f - Vec3{0, 50, 0}) || plan(corner * 0.2f + Vec3{0, 50, 0}));
    int found = 0;
    for (int i = 0; i < 20; ++i) found += plan({0, 0, 0});
    CHECK(found > 2 && found < 10);
    car[0].max.y = 90;
    CHECK(plan({0, 0, 0}));
    // Nor each time if two goals take turns, but for each one.
    const auto turns = [&](float y) { g.plan(RoadNetwork(), none, {}, {900, y, 0}, false, flat, {}, {}, car); };
    turns(-30), turns(30), looks = 0;
    turns(-30), turns(30), turns(-30), turns(30);
    CHECK(looks == 0 && g.line().back().y == 30);
}

// Beside a vehicle each way round is the shorter one from its own side: the arrow must not change with every step.
TEST(it_does_not_lead_to_and_fro_before_a_vehicle) {
    const Aabb car{{400, -200, -10}, {500, 200, 80}};
    const auto plan = [&](WayGuide& g, float y) { g.plan(RoadNetwork(), NavMesh(), {380, y, 0}, {900, 0, 0}, false, flat, {}, {}, {car}); };
    const auto north = [](const WayGuide& g) { return g.line().size() > 2 && g.line()[1].y > 0; };
    WayGuide g, fresh;
    plan(g, 20), plan(fresh, -20);
    CHECK(north(g) && !north(fresh));
    plan(g, -20);
    CHECK(north(g) && length(g.line().front() - Vec3{380, -20, 0}) < 1 && g.line().back().x == 900);
    // Whoever goes the other way all the same is led on that way.
    plan(g, -120);
    CHECK(!north(g));
    // Nor is it kept for another goal, or once the vehicle is gone.
    plan(g, -20);
    g.plan(RoadNetwork(), NavMesh(), {380, 20, 0}, {900, 50, 0}, false, flat, {}, {}, {car});
    CHECK(north(g));
    g.plan(RoadNetwork(), NavMesh(), {380, 20, 0}, {900, 50, 0}, false, flat);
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

TEST(the_arrow_waits_at_the_end_of_a_railing) {
    WayGuide guide;
    guide.follow({{0, 0, 0}, {100, 0, 0}, {-200, 40, 0}}, nullptr);
    // Not across the railing between the two stretches.
    const Vec3 before = guide.ahead({40, 0, 0}, 90), at = guide.ahead({90, 0, 0}, 90);
    CHECK(before.x > 99 && before.y < 1);
    CHECK(at.x < 40 && at.y > 5);
    // An ordinary corner is cut as ever.
    guide.follow({{0, 0, 0}, {100, 0, 0}, {100, 200, 0}}, nullptr);
    CHECK(guide.ahead({40, 0, 0}, 90).y > 25);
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

TEST(stairs_are_better_than_a_railing) {
    AasReach over, stairs;
    over.type = AasReach::kBarrierUp, over.from = 1, over.to = 2, over.start = {-30, -300, 0}, over.end = {30, -300, 0};
    stairs.type = AasReach::kWalk, stairs.from = 1, stairs.to = 2, stairs.start = {-30, 400, 0}, stairs.end = {30, 400, 0};
    const Vec3 from{-500, -300, 0}, to{600, -300, 0};
    WayGuide g;
    g.plan(RoadNetwork(), twoRooms({over, stairs}), from, to, false, flat);
    CHECK(g.known() && g.length() > 1500);
    g.clear();
    g.plan(RoadNetwork(), twoRooms({over}), from, to, false, flat);
    CHECK(g.known() && g.length() < 1200);
}

// Round a locked door it is the same way as without one, and does not take longer to find.
TEST(a_locked_door_elsewhere_changes_nothing) {
    AasReach over, stairs;
    over.type = AasReach::kBarrierUp, over.from = 1, over.to = 2, over.start = {-30, -300, 0}, over.end = {30, -300, 0};
    stairs.type = AasReach::kWalk, stairs.from = 1, stairs.to = 2, stairs.start = {-30, 400, 0}, stairs.end = {30, 400, 0};
    const Aabb corner{{900, 400, 0}, {950, 450, 90}}, atStairs{{-60, 350, 0}, {60, 450, 90}};
    const auto plan = [&](WayGuide& g, const std::vector<AasReach>& reaches, const std::vector<Aabb>& locked) {
        g.locked(locked, locked.size());
        g.plan(RoadNetwork(), twoRooms(reaches), {-500, -300, 0}, {600, -300, 0}, false, flat);
        CHECK(g.known());
        return g.length();
    };
    WayGuide plain, round, climbs, blocked;
    const float far = plan(plain, {stairs}, {});
    CHECK(far > 1500 && plan(round, {stairs}, {corner}) == far && round.work() == plain.work());
    CHECK(plan(round, {over, stairs}, {corner}) > 1500);
    CHECK(plan(climbs, {over}, {corner}) < 1200);
    CHECK(plan(blocked, {over, stairs}, {atStairs}) < 1200);
}

TEST(who_is_on_the_stairs_does_not_go_back_to_their_foot) {
    AasReach stairs;
    stairs.type = AasReach::kBarrierUp, stairs.from = 1, stairs.to = 2, stairs.start = {-30, 400, 0}, stairs.end = {30, 400, 0};
    WayGuide g;
    const auto back = [&](Vec3 from) {
        g.plan(RoadNetwork(), twoRooms({stairs}), from, {600, -300, 0}, false, flat);
        return std::any_of(g.line().begin() + 1, g.line().end(), [&](Vec3 p) { return p.x < from.x; });
    };
    CHECK(!back({-10, 405, 5}) && !back({0, 395, 20}));
    CHECK(back({-10, 300, 0}));  // beside them, he has to
}

TEST(a_way_found_is_not_looked_for_anew_by_who_cuts_a_corner) {
    AasReach gap;
    gap.type = AasReach::kWalk, gap.from = 1, gap.to = 2, gap.start = {-30, 400, 0}, gap.end = {30, 400, 0};
    const NavMesh nav = twoRooms({gap});
    const Vec3 to{600, -300, 0}, first{-60, -400, 0}, beside{-240, 0, 0};
    const auto plan = [&](WayGuide& g, Vec3 from, Vec3 goal, const std::vector<Aabb>& shut) { g.plan(RoadNetwork(), nav, from, goal, false, flat, {}, shut); };
    WayGuide g;
    plan(g, first, to, {});
    const uint64_t once = g.work();
    CHECK(g.known() && once > 0);
    plan(g, beside, to, {});
    CHECK(g.known() && g.work() == once && length(g.line().front() - beside) < 1 && length(g.line().back() - to) < 1);
    for (const Vec3& p : g.line()) CHECK(p.y > -1 || p.x > 0);  // not back to where it began
    // With a wall in between he does not get back onto it just so.
    const std::vector<Aabb> wall{{{-160, -450, -10}, {-150, 450, 100}}};
    WayGuide walled;
    plan(walled, first, to, wall);
    const uint64_t before = walled.work();
    CHECK(walled.known());
    plan(walled, beside, to, wall);
    CHECK(walled.work() > before);
}

TEST(who_stands_beside_the_floor_does_not_have_the_way_looked_for_anew) {
    AasReach gap;
    gap.type = AasReach::kWalk, gap.from = 1, gap.to = 2, gap.start = {-30, 400, 0}, gap.end = {30, 400, 0};
    const NavMesh nav = twoRooms({gap});
    WayGuide g;
    const Vec3 off{-500, -600, 0};  // 100 beside it
    g.plan(RoadNetwork(), nav, off, {600, -300, 0}, false, flat);
    const uint64_t once = g.work();
    CHECK(g.known() && once > 0);
    for (int i = 0; i < 3; ++i) g.plan(RoadNetwork(), nav, off, {600, -300, 0}, false, flat), CHECK(g.known() && g.work() == once && length(g.line().front() - off) < 1);
}

TEST(ways_to_several_goals_are_kept_while_nothing_is_shown) {
    AasReach gap;
    gap.type = AasReach::kWalk, gap.from = 1, gap.to = 2, gap.start = {-30, 400, 0}, gap.end = {30, 400, 0};
    const NavMesh nav = twoRooms({gap});
    WayGuide g;
    const auto all = [&] {
        for (const float y : {-300.0f, -100.0f, 100.0f, 300.0f}) g.plan(RoadNetwork(), nav, {-500, 0, 0}, {600, y, 0}, false, flat), CHECK(g.known());
    };
    all();
    const uint64_t once = g.work();
    all();
    CHECK(g.work() == once);
    g.hide();
    CHECK(!g.known() && g.line().empty());
    all();
    CHECK(g.work() == once);
    // Not for ever, but then one after the other.
    uint64_t most = 0;
    for (int i = 0; i < 12; ++i) {
        const uint64_t was = g.work();
        all(), most = std::max(most, g.work() - was);
    }
    CHECK(most > 0 && most < once);
    g.clear();
    const uint64_t was = g.work();
    all();
    CHECK(g.work() - was == once);
}

TEST(it_does_not_begin_behind_who_stands_beside_the_floor) {
    AasReach over;
    over.type = AasReach::kWalk, over.from = 1, over.to = 2, over.start = {-30, 0, 0}, over.end = {30, 0, 0};
    WayGuide g;
    g.plan(RoadNetwork(), twoRooms({over}), {-10, 5, 0}, {600, 0, 0}, false, flat);
    CHECK(g.known() && g.line().size() >= 2);
    for (const Vec3& p : g.line()) CHECK(p.x > -11);
}

// Two floors 500 apart: off the edge right here, or down the stairs at the other end.
TEST(it_does_not_send_anyone_down_a_deep_fall) {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250;
    f.planes = {{}, {1, 0, 0, 0}};
    f.vertices = {{-1000, -500, 500}, {-1000, 500, 500}, {-30, 500, 500}, {-30, -500, 500}, {30, -500, 0}, {30, 500, 0}, {1000, 500, 0}, {1000, -500, 0}};
    f.edges.resize(1), f.edgeRefs.push_back(0);
    for (uint32_t i = 0; i < 8; ++i) {
        AasEdge e;
        e.v[0] = i, e.v[1] = i % 4 == 3 ? i - 3 : i + 1, e.flags = 1;
        f.edges.push_back(e), f.edgeRefs.push_back(int32_t(i + 1));
    }
    f.areas.resize(3);
    for (uint32_t a = 1; a < 3; ++a) f.areas[a].contents = 8, f.areas[a].flags = 2, f.areas[a].firstEdge = a * 4 - 3, f.areas[a].numEdges = 4;
    f.nodes.resize(2);
    f.nodes[1].plane = 1, f.nodes[1].child[0] = -2, f.nodes[1].child[1] = -1;
    AasReach fall, stairs;
    fall.type = AasReach::kDrop, fall.from = 1, fall.to = 2, fall.start = {-30, -300, 500}, fall.end = {30, -300, 0};
    stairs.type = AasReach::kWalk, stairs.from = 1, stairs.to = 2, stairs.start = {-30, 400, 500}, stairs.end = {30, 400, 0};
    std::string error;
    WayGuide g;
    for (const bool both : {true, false}) {
        f.reaches = both ? std::vector<AasReach>{fall, stairs} : std::vector<AasReach>{fall};
        NavMesh nav;
        CHECK(nav.build(f, error));
        g.clear();
        g.plan(RoadNetwork(), nav, {-300, -300, 500}, {300, -300, 0}, false, [](Vec3 p, float& z) { return z = p.x < 0 ? 500.f : 0.f, true; });
        CHECK(g.known() && std::any_of(g.line().begin(), g.line().end(), [](Vec3 p) { return p.y > 300; }) == both);
        if (both) continue;
        const Ladder ladder{{{-10, 380, 0}, {10, 420, 500}}, {40, 400, 0}, {-60, 400, 500}};
        g.plan(RoadNetwork(), nav, {-300, -300, 500}, {300, -300, 0}, false, [](Vec3 p, float& z) { return z = p.x < 0 ? 500.f : 0.f, true; }, {ladder});
        CHECK(std::any_of(g.line().begin(), g.line().end(), [](Vec3 p) { return p.y > 390; }));
    }
}

TEST(of_closed_gates_it_goes_through_no_more_than_it_has_to) {
    AasReach near, far;
    near.type = far.type = AasReach::kWalk, near.from = far.from = 1, near.to = far.to = 2;
    near.start = {-30, -300, 0}, near.end = {30, -300, 0}, far.start = {-30, 400, 0}, far.end = {30, 400, 0};
    const Aabb nearGate{{-20, -380, 0}, {20, -220, 100}}, last{{400, -500, 0}, {420, 500, 100}};  // the last bars every way
    WayGuide g;
    const auto goesFar = [&](const std::vector<Aabb>& closed) {
        g.plan(RoadNetwork(), twoRooms({near, far}), {-500, -300, 0}, {600, -300, 0}, false, flat, {}, closed, {}, closed);
        CHECK(g.known());
        return std::any_of(g.line().begin(), g.line().end(), [](Vec3 p) { return p.y > 300; });
    };
    CHECK(!goesFar({}) && goesFar({nearGate}));
    CHECK(!goesFar({last}) && goesFar({nearGate, last}));
}

TEST(the_way_leads_through_a_door_that_the_floor_does_not_cross) {
    const NavMesh nav = twoRooms();
    WayGuide g;
    g.plan(RoadNetwork(), nav, {-500, -300, 0}, {600, -300, 0}, false, flat);
    CHECK(!g.known());
    g.doors({{0, 5000, 0}, {0, 400, 0}, {0, 100, 0}});  // the first is somewhere else, the second a detour
    g.plan(RoadNetwork(), nav, {-500, -300, 0}, {600, -300, 0}, false, flat);
    CHECK(g.known() && std::any_of(g.line().begin(), g.line().end(), [](Vec3 p) { return length(p - Vec3{0, 100, 0}) < 1; }) && g.length() < 1500);
    CHECK(length(g.line().back() - Vec3{600, -300, 0}) < 1);
    // In the same room no door is needed.
    g.plan(RoadNetwork(), nav, {500, 300, 0}, {600, -300, 0}, false, flat);
    CHECK(g.known() && g.length() < 700);
}

TEST(the_way_tells_what_it_is_closed_by) {
    AasReach r;
    r.type = AasReach::kWalk, r.from = 1, r.to = 2, r.start = {-30, 0, 0}, r.end = {30, 0, 0};
    const NavMesh rooms = twoRooms({r});
    const Aabb gate{{-10, -500, 0}, {10, 500, 128}}, step{{-10, -500, 0}, {10, 500, 16}}, lintel{{-10, -500, 100}, {10, 500, 200}}, around{{200, -500, 0}, {900, 500, 300}};
    WayGuide g;
    const auto closed = [&](const std::vector<Aabb>& boxes) {
        g.plan(RoadNetwork(), rooms, {-600, 0, 0}, {600, 0, 0}, false, flat, {}, boxes);
        CHECK(g.known());
        return g.closed();
    };
    CHECK(closed({}).empty());
    // Neither a step, nor what hangs high, nor the pieces among which the goal lies.
    CHECK(closed({step, lintel, around}).empty());
    const std::vector<Aabb> c = closed({step, gate, around});
    CHECK(c.size() == 1 && c[0].max.z == 128);
    g.clear();
    CHECK(g.closed().empty());
}

TEST(what_is_closed_counts_only_once_it_stays_so) {
    StaysShut stays;
    const Aabb gate{{0, -50, 0}, {10, 50, 200}}, other{{500, -50, 0}, {510, 50, 200}};
    const std::vector<Aabb> way{gate}, all{gate, other};
    const Vec3 goal{1000, 0, 0};
    // From afar, or passing by, one cannot tell: it may open for whoever comes.
    for (int i = 0; i < 40; ++i) CHECK(stays.look(way, all, goal, {-600, 0, 0}, 0.5f).empty());
    for (int i = 0; i < 6; ++i) CHECK(stays.look(way, all, goal, {-60, 0, 0}, 0.5f).empty());
    CHECK(stays.look(way, all, goal, {-600, 0, 0}, 0.5f).empty());
    CHECK(stays.look(way, all, goal, {-60, 0, 0}, 0.5f).empty());
    // Nor on another floor.
    for (int i = 0; i < 40; ++i) CHECK(stays.look(way, all, goal, {-60, 0, 400}, 0.5f).empty());
    for (int i = 0; i < 10; ++i) stays.look(way, all, goal, {-60, 0, 0}, 0.5f);
    CHECK(stays.look(way, all, goal, {-60, 0, 0}, 0.5f).size() == 1);
    // It is remembered on the way round, until it opens or the goal is another.
    CHECK(stays.look({}, all, goal, {-600, 300, 0}, 0.5f).size() == 1);
    CHECK(stays.look({}, all, {2000, 0, 0}, {-600, 300, 0}, 0.5f).empty());
    for (int i = 0; i < 10; ++i) stays.look(way, all, goal, {-60, 0, 0}, 0.5f);
    CHECK(stays.look({}, {other}, goal, {-600, 300, 0}, 0.5f).empty());
    // Whoever fell before it and wakes up elsewhere is led there again.
    for (int i = 0; i < 10; ++i) stays.look(way, all, goal, {-60, 0, 0}, 0.5f);
    stays.forget();
    CHECK(stays.look({}, all, goal, {-600, 300, 0}, 0.5f).empty());
}

TEST(what_is_closed_is_so_also_for_whoever_hops_before_it) {
    StaysShut stays;
    const Aabb gate{{0, -50, 0}, {10, 50, 200}};
    const Vec3 goal{1000, 0, 0};
    size_t found = 0;
    // Each third time he is in the air, or has turned away.
    for (int i = 0; i < 24; ++i) found = stays.look(i % 3 == 2 ? std::vector<Aabb>() : std::vector<Aabb>{gate}, {gate}, goal, {-60, 0, 0}, 0.5f).size();
    CHECK(found == 1);
}

// The road comes down into the gorge further on; up to its edge right above nobody walks, nor to where it is still half way up.
TEST(out_of_a_gorge_one_walks_to_where_the_road_can_be_reached) {
    RoadNetwork n;
    n.build({{"down", {{{-3000, 300, 400}}, {{0, 300, 400}}, {{900, 100, 300}}, {{2400, 0, 0}}}}});
    const auto floor = [](Vec3 at, float& z) { return z = at.y > 200 ? 400 : 0, true; };
    const Vec3 car{0, 320, 400};
    for (const bool walks : {false, true}) {
        WayGuide g;
        g.legs([&](Vec3, Vec3& to) { return walks && to.z < 100; });
        g.plan(n, NavMesh(), {0, 0, 0}, car, false, floor);
        const std::vector<Vec3>& line = g.line();
        const float right = std::max_element(line.begin(), line.end(), [](Vec3 a, Vec3 b) { return a.x < b.x; })->x;
        CHECK(g.known() && length(line.back() - car) < 1);
        CHECK(walks ? right > 2300 && line[1].z < 50 : right < 1500);
        // And back down the same way.
        WayGuide back;
        back.legs([&](Vec3 from, Vec3&) { return walks && from.z < 100; });
        back.plan(n, NavMesh(), {-2500, 300, 400}, {0, 0, 0}, false, floor);
        const float far = std::max_element(back.line().begin(), back.line().end(), [](Vec3 a, Vec3 b) { return a.x < b.x; })->x;
        CHECK(back.known() && length(back.line().back()) < 1 && (walks ? far > 2300 : far < 1500));
    }
}

TEST(the_corners_of_the_way_keep_off_an_edge) {
    AasReach stairs;
    stairs.type = AasReach::kWalk, stairs.from = 1, stairs.to = 2, stairs.start = {-30, 400, 0}, stairs.end = {30, 400, 0};
    // Beyond y = 410 it goes down.
    const auto ledge = [](Vec3 p, float& z) { return z = p.y > 410 ? -100.0f : 0.0f, true; };
    for (const bool edge : {true, false}) {
        WayGuide g;
        g.plan(RoadNetwork(), twoRooms({stairs}), {-500, -300, 0}, {600, -300, 0}, false, edge ? WayGuide::Floor(ledge) : WayGuide::Floor(flat));
        CHECK(g.known() && g.line().size() > 2);
        for (size_t i = 1; i + 1 < g.line().size(); ++i) CHECK((g.line()[i].y < 385) == edge);
    }
}
