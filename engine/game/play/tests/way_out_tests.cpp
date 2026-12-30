// Tests of the way out of what the walkable floor knows nothing of.
#include "tests/check.h"

#include <algorithm>

#include "engine/game/play/arrow_sway.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/play/way_out.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {
// One floor, 2000 units square. `other`: and a second one to the east of it that no path leads to.
NavMesh field(bool other = false) {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250;
    f.planes = {{}, {1, 0, 0, 0}};
    f.vertices = {{-1000, -1000, 0}, {-1000, 1000, 0}, {1000, 1000, 0}, {1000, -1000, 0}};
    if (other)
        for (const float x : {1200.0f, 3000.0f})
            for (const float y : {-1000.0f, 1000.0f}) f.vertices.push_back({x, x < 2000 ? y : -y, 0});
    const uint32_t floors = other ? 2 : 1;
    f.edges.resize(1), f.edgeRefs.push_back(0);
    for (uint32_t i = 0; i < 4 * floors; ++i) {
        AasEdge e;
        e.v[0] = i, e.v[1] = i / 4 * 4 + (i + 1) % 4, e.flags = 1;
        f.edges.push_back(e), f.edgeRefs.push_back(int32_t(i + 1));
    }
    f.areas.resize(1 + floors);
    for (uint32_t a = 1; a <= floors; ++a) f.areas[a].contents = 8, f.areas[a].flags = 2, f.areas[a].firstEdge = 4 * a - 3, f.areas[a].numEdges = 4;
    f.nodes.resize(2);
    f.nodes[1].plane = 1, f.nodes[1].child[0] = -1, f.nodes[1].child[1] = -1;
    if (other) f.planes[1] = {1, 0, 0, 1100}, f.nodes[1].child[0] = -2;
    NavMesh out;
    std::string error;
    CHECK(out.build(f, error));
    return out;
}
// A shed around the middle, with or without its wall to the west.
BcmModel shed(bool closed) {
    std::vector<Box> list{{{-1000, -1000, -20}, {1000, 1000, 0}}, {{-200, 100, 0}, {200, 110, 150}}, {{-200, -110, 0}, {200, -100, 150}}, {{190, -110, 0}, {200, 110, 150}}};
    if (closed) list.push_back({{-200, -110, 0}, {-190, 110, 150}});
    return boxes(list);
}
// Step by step to the end, never much more than allowed at once.
bool findWayOut(const BcmModel& solid, const NavMesh& nav, Vec3 from, Vec3 goal, std::vector<Vec3>& out) {
    WayOutSearch s;
    s.begin(from, goal);
    int steps = 0;
    while (s.step(solid, nav, 60) == WayOutSearch::State::Searching) CHECK(++steps < 10000);
    out = s.corners();
    return s.state() == WayOutSearch::State::Found;
}
}  // namespace

TEST(out_of_a_shed_by_its_open_side) {
    const NavMesh nav = field();
    const BcmModel solid = shed(false);
    const Vec3 from{13, 7, 0}, goal{800, 0, 0};
    CHECK(!wayIsFree(solid, {from, goal}));
    std::vector<Vec3> out;
    CHECK(findWayOut(solid, nav, from, goal, out) && !out.empty());
    // West first, and then to where nothing stands between him and the goal for a while.
    CHECK(std::any_of(out.begin(), out.end(), [](Vec3 p) { return p.x < -200; }));
    Vec3 last = from;
    for (const Vec3 p : out) CHECK(wayIsFree(solid, {last, p})), last = p;
    CHECK(wayIsFree(solid, {last, goal}));
    CHECK(wayIsFree(solid, {{0, 500, 0}, goal}));
}

TEST(who_stands_on_the_floor_is_not_cut_off) {
    CHECK(!isCutOff(shed(true), field(), {13, 7, 0}));
    CHECK(!hasRoof(shed(true), {13, 7, 0}) && hasRoof(boxes({{{-100, -100, 150}, {100, 100, 160}}}), {13, 7, 0}));
    CHECK(isCutOff(shed(true), NavMesh(), {13, 7, 0}));
    // The floor ends at 1000, and a wall stands between him and it.
    const BcmModel wall = boxes({{{-1200, -1000, -20}, {1200, 1000, 0}}, {{1010, -500, 0}, {1020, 500, 150}}});
    CHECK(isCutOff(wall, field(), {1060, 0, 0}) && !isCutOff(wall, field(), {1060, 700, 0}));
}

TEST(round_a_wall_back_onto_the_line) {
    // No floor of any paths, and a way that somebody drew right through a wall.
    const BcmModel solid = boxes({{{-1000, -1000, -20}, {1000, 1000, 0}}, {{100, -200, 0}, {120, 150, 150}}});
    WayOutSearch s;
    s.begin({0, 0, 0}, {800, 0, 0}, {{0, 0, 0}, {800, 0, 0}});
    while (s.step(solid, NavMesh()) == WayOutSearch::State::Searching) {}
    CHECK(s.state() == WayOutSearch::State::Found && !s.corners().empty());
    if (s.corners().empty()) return;
    Vec3 last{0, 0, 0};
    for (const Vec3 p : s.corners()) CHECK(wayIsFree(solid, {last, p})), last = p;
    CHECK(last.x > 120 && wayIsFree(solid, {last, {800, 0, 0}}));
}

// Down a mountain it is a long way, and it takes the larger squares to find it.
TEST(a_far_search_gets_to_a_road_that_a_near_one_does_not) {
    std::vector<Box> list{{{-8000, -8000, -700}, {8000, 8000, -600}}, {{-8000, -8000, -600}, {8000, 1000, 0}}};
    for (int i = 1; i < 30; ++i) list.push_back({{-5000, 940 + 60.0f * float(i), -600}, {-4000, 1000 + 60.0f * float(i), -20.0f * float(i)}});
    const BcmModel solid = boxes(list);
    const Vec3 from{0, 850, 0}, road{0, 1500, -600};
    for (const bool far : {false, true}) {
        WayOutSearch s;
        s.onto(from, {road}, {}, {}, false, far);
        int steps = 0;
        while (s.step(solid, NavMesh()) == WayOutSearch::State::Searching) CHECK(++steps < 20000);
        CHECK((s.state() == WayOutSearch::State::Found) == far && !s.shutIn());
        if (!far) continue;
        const std::vector<Vec3>& way = s.corners();
        CHECK(!way.empty() && length(way.back() - road) < 130);
        Vec3 last = from;
        for (const Vec3 p : way) CHECK(walksAlong(solid, {last, p}, 300)), last = p;
    }
}

// The only gap in a railing is narrow, and may lie between the squares of the search wherever it begins.
TEST(a_narrow_gap_is_found_wherever_he_stands) {
    const BcmModel solid = boxes({{{-1000, -1000, -20}, {2000, 1000, 0}}, {{-210, -200, 0}, {-200, 200, 150}}, {{-200, 200, 0}, {200, 210, 150}}, {{-200, -210, 0}, {200, -200, 150}},
                                  {{200, -200, 0}, {210, -30, 150}}, {{200, 30, 0}, {210, 200, 150}}});
    for (float y = -60; y <= 60; y += 10) {
        WayOutSearch s;
        s.onto({0, y, 0}, {{1000, 0, 0}}, {});
        int steps = 0;
        while (s.step(solid, NavMesh()) == WayOutSearch::State::Searching && ++steps < 5000) {}
        CHECK(s.state() == WayOutSearch::State::Found && !s.shutIn());
    }
    // Where there is none it says so all the same.
    const BcmModel shut = boxes({{{-1000, -1000, -20}, {2000, 1000, 0}}, {{-210, -200, 0}, {-200, 200, 150}}, {{-200, 200, 0}, {200, 210, 150}}, {{-200, -210, 0}, {200, -200, 150}}, {{200, -200, 0}, {210, 200, 150}}});
    WayOutSearch s;
    s.onto({0, 10, 0}, {{1000, 0, 0}}, {});
    int steps = 0;
    while (s.step(shut, NavMesh()) == WayOutSearch::State::Searching && ++steps < 5000) {}
    CHECK(steps < 5000 && s.shutIn());
}

// Close to a wall that leans over him he has no room as he stands. That is no reason to find nothing.
TEST(who_leans_on_a_wall_finds_round_it_as_well) {
    const BcmModel solid = boxes({{{-1000, -1000, -20}, {1000, 1000, 0}}, {{100, -200, 0}, {120, 150, 150}}});
    for (const float room : {30.0f, 2000.0f}) {
        const auto fits = [&](Vec3 p) { return p.x < 100 - room || p.x > 140 || p.y < -230 || p.y > 180; };
        WayOutSearch s;
        s.begin({80, 0, 0}, {800, 0, 0}, {{80, 0, 0}, {800, 0, 0}}, fits);
        int steps = 0;
        while (s.step(solid, NavMesh(), 100) == WayOutSearch::State::Searching && ++steps < 10000) {}
        CHECK(steps < 10000 && (s.state() == WayOutSearch::State::Found) == (room < 100));
        CHECK(room > 100 || (!s.corners().empty() && s.corners().back().x > 120));
        // Nor does it show that nothing leads on from there.
        s.onto({80, 0, 0}, {{5000, 0, 0}}, {}, fits, true);
        for (steps = 0; s.step(solid, NavMesh(), 100) == WayOutSearch::State::Searching && ++steps < 10000;) {}
        CHECK(steps < 10000 && (room < 100 || !s.shutIn()));
    }
}

// The way goes along a road behind a long wall, but on this side of it nothing stands between him and the goal.
TEST(beside_a_wall_with_a_road_behind_it_straight_to_the_goal) {
    const BcmModel solid = boxes({{{-1000, -1000, -20}, {1000, 1000, 0}}, {{-900, 100, 0}, {900, 110, 150}}, {{60, -40, 0}, {70, 100, 150}}});
    WayOutSearch s;
    int hot = 0;
    for (const bool burns : {false, true}) {
        s.begin({0, 0, 0}, {800, -200, 0}, {{0, 0, 0}, {0, 200, 0}, {950, 200, 0}, {800, -200, 0}}, [&](Vec3 p) { return !burns || p.x < 500 || p.x > 540 || (++hot, false); });
        while (s.step(solid, NavMesh()) == WayOutSearch::State::Searching) {}
        // Where it burns, at most round behind the wall.
        if (burns) CHECK(s.state() != WayOutSearch::State::Found || s.corners().back().y > 100);
        else CHECK(s.state() == WayOutSearch::State::Found && !s.corners().empty() && s.corners().back().y < -20 && s.corners().back().x < 700);
    }
    CHECK(hot > 0);
}

// Beside the ramp of a bridge that is let down over a gorge. The road runs a little under what one walks on.
TEST(round_a_ramp_and_over_the_bridge) {
    const std::vector<Box> level{{{-2000, -2000, -20}, {150, 2000, 0}}, {{-700, 130, 0}, {150, 150, 150}}};
    std::vector<Box> down = level;
    down.push_back({{140, -100, -10}, {1500, 100, 5}});
    const BcmModel solid = boxes(level), all = boxes(down);
    const Vec3 from{0, 300, 0}, goal{1200, 0, 0};
    const std::vector<Vec3> line{from, {0, 0, -35}, {200, 0, -35}, {400, 0, -35}, {600, 0, -35}, {800, 0, -35}, goal};
    for (const bool there : {true, false}) {
        WayOutSearch s;
        s.begin(from, goal, line, {}, there ? Traces([&](Vec3 a, Vec3 b, TraceHit& hit) { return traceSegment(all, a, b, kContentsSolid, hit); }) : Traces());
        while (s.step(solid, NavMesh()) == WayOutSearch::State::Searching) {}
        CHECK((s.state() == WayOutSearch::State::Found) == there);
        Vec3 last = from;
        for (const Vec3 p : s.corners()) CHECK(wayIsFree(solid, {last, p})), last = p;
    }
}

// To the west he comes to the paths a little sooner than to the line in the east.
TEST(a_way_round_is_first_looked_for_on_all_sides) {
    const BcmModel solid = boxes({{{-1000, -1000, -20}, {1000, 1000, 0}}, {{-400, 100, 0}, {500, 110, 150}}});
    WayOutSearch s;
    s.begin({0, 0, 0}, {0, 800, 0}, {{0, 0, 0}, {0, 300, 0}, {600, 300, 0}, {600, -600, 0}});
    while (s.step(solid, field()) == WayOutSearch::State::Searching) {}
    CHECK(s.state() == WayOutSearch::State::Found && !s.corners().empty());
    for (const Vec3 p : s.corners()) CHECK(p.x < 50);
}

TEST(a_line_too_far_for_that_is_found_by_going_toward_it) {
    const BcmModel solid = boxes({{{-2500, -2500, -20}, {2500, 2500, 0}}, {{-1500, 40, 0}, {1300, 60, 150}}});
    for (const bool line : {true, false}) {
        WayOutSearch s;
        const Vec3 from{0, 0, 0}, goal{1500, 900, 0};  // behind the wall
        s.begin(from, goal, line ? std::vector<Vec3>{from, {1500, 300, 0}, goal} : std::vector<Vec3>());
        while (s.step(solid, NavMesh()) == WayOutSearch::State::Searching) {}
        CHECK((s.state() == WayOutSearch::State::Found) == line);
        CHECK(!line || (!s.corners().empty() && s.corners().back().x > 1300));
    }
}

TEST(a_wall_right_before_him_is_reason_enough_only_twice) {
    WallBefore w;
    CHECK(w.counts({0, 0, 0}));
    w.looked({0, 0, 0});
    CHECK(w.counts({200, 0, 0}));
    w.looked({200, 0, 0});
    CHECK(!w.counts({0, 0, 0}) && !w.counts({300, 0, 0}));
    CHECK(w.counts({500, 0, 0}) && w.counts({0, 0, 0}));  // elsewhere it begins anew
}

// A way round goes out in an arc, meets the line and comes back along it nearly to where he stands.
TEST(a_way_round_that_comes_back_is_cut_short) {
    const std::vector<Vec3> arc{{0, -100, 0}, {200, -100, 0}, {200, 0, 0}, {200, 80, 0}, {60, 80, 0}, {60, 200, 0}};
    std::vector<Vec3> way = arc;
    const BcmModel open = boxes({{{-500, -500, -20}, {500, 500, 0}}});
    cutShort(open, {0, 0, 0}, way, 300);
    CHECK(way.size() == 1 && length(way[0] - arc[5]) == 0);
    // Not through a wall, and not to what is far away.
    way = arc;
    cutShort(boxes({{{-500, -500, -20}, {500, 500, 0}}, {{-300, 30, 0}, {150, 50, 200}}}), {0, 0, 0}, way, 300);
    CHECK(way.size() == 4 && length(way[0] - arc[2]) == 0);
    way = arc;
    cutShort(open, {0, 0, 0}, way, 90);
    CHECK(way.size() == arc.size());
}

TEST(a_line_that_leads_back_to_the_obstacle_is_known) {
    const BcmModel m = boxes({{{-500, -500, -20}, {500, 500, 0}}, {{100, -100, 0}, {120, 100, 200}}});
    Vec3 at;
    CHECK(wayMeets(m, {{0, 0, 0}, {50, 0, 0}, {300, 0, 0}}, 300, at) && std::fabs(at.x - 100) < 1 && std::fabs(at.y) < 1 && std::fabs(at.z) < 1);
    CHECK(!wayMeets(m, {{0, 0, 0}, {50, 0, 0}, {300, 0, 0}}, 80, at) && !wayMeets(m, {{0, 200, 0}, {300, 200, 0}}, 300, at));
    CHECK(comesBy({{100, 400, 0}, {100, -400, 0}}, at, 40) && !comesBy({{200, 400, 0}, {200, -400, 0}}, at, 40) && !comesBy({{100, 400, 300}, {100, -400, 300}}, at, 40));
}

TEST(who_knows_a_way_is_not_sent_into_a_dead_end) {
    // The paths end long before the goal, which the line gets to all the same.
    const BcmModel solid = shed(false);
    const NavMesh nav = field(true);
    const Vec3 from{13, 7, 0}, goal{1900, 0, 0};
    const auto found = [&](std::vector<Vec3> line) {
        WayOutSearch s;
        s.begin(from, goal, std::move(line));
        while (s.step(solid, nav) == WayOutSearch::State::Searching) {}
        return s.state() == WayOutSearch::State::Found;
    };
    CHECK(found({}) && found({from, {900, 0, 0}}));
    CHECK(!found({from, {13, 7, 900}, {1900, 0, 900}, goal}));
}

TEST(a_way_round_that_is_tried_in_vain_is_given_up) {
    const Vec3 feet{0, 0, 0}, corner{100, 0, 0};
    VainTries t;
    const auto walk = [&](Vec3 wish, const Vec3* to, int steps) { while (steps-- > 0) t.step(feet, wish, to); };
    // Neither standing there nor going elsewhere counts.
    walk({}, &corner, 1000), walk({0, 1, 0}, &corner, 1000), walk({-1, 0, 0}, &corner, 1000);
    CHECK(!t.stuck());
    walk({1, 0, 0}, &corner, 100), t.at({200, 0, 0});
    walk({1, 0, 0}, &corner, 100);
    CHECK(!t.stuck());
    walk({1, 0.2f, 0}, &corner, 100);
    CHECK(t.stuck());
    t.giveUp(corner, 1000);
    CHECK(!t.stuck() && t.vain({110, 10, 0}, 1001) && !t.vain({300, 0, 0}, 1001) && !t.vain(corner, 2000));
    walk({0, 1, 0}, nullptr, 200);
    CHECK(t.stuck());
    t.drop();
    CHECK(!t.stuck() && !t.vain(corner, 1001));
}

TEST(who_runs_up_against_a_rock_cannot_reach_what_lies_on_it) {
    const Vec3 car{1000, 0, 400}, on{1, 0, 0};
    OutOfReach r;
    int looks = 0;
    while (looks < 100 && !r.look({600, 0, 0}, car, on)) ++looks;
    CHECK(looks > 35 && looks < 45);
    // Not who gets nearer, who stands, or who walks about elsewhere.
    r.drop();
    for (int i = 0; i < 60; ++i) CHECK(!r.look({-6000.0f + 100 * float(i), 0, 0}, car, on));
    r.drop();
    for (int i = 0; i < 100; ++i) CHECK(!r.look({600, 0, 0}, car, {}) && !r.look({600, 0, 0}, car, {-1, 0, 0}));
    r.drop();
    for (int i = 0; i < 100; ++i) CHECK(!r.look({i / 10 % 2 ? 600.0f : -1600.0f, 0, 0}, car, on));
}

TEST(an_arrow_that_points_to_and_fro_is_looked_for_afresh) {
    const Vec3 goal{5000, 0, 0};
    const auto times = [&](Vec3 stride, float swing, bool walks, int looks) {
        ArrowSway s;
        int n = 0;
        Vec3 feet;
        for (int i = 0; i < looks; ++i) {
            n += s.look(feet, feet + Vec3{100, 0, 0} * (i % 4 < 2 ? 1.f : swing), goal, walks);
            feet = feet + stride * (i % 2 ? 1.f : 0.2f);
        }
        return n;
    };
    CHECK(times({}, -1, true, 40) == 1);         // once within 20 s, and later again
    CHECK(times({}, -1, true, 100) == 2);
    CHECK(times({}, 1, true, 200) == 0);         // it stays: whoever stands before a wall is told nothing else
    CHECK(times({}, -1, false, 200) == 0);       // he only stands there
    CHECK(times({150, 0, 0}, -1, true, 200) == 0);  // he gets on
}

// Left of the middle the long way to the right is the better one, and right of it the short one to the left: that one is shut.
TEST(who_is_sent_to_and_fro_between_two_places_is_told_one_way_in_the_end) {
    const Vec3 goal{5000, 0, 0};
    for (const bool helps : {false, true})
        for (const float shutAt : {-60.f, 160.f}) {
            ArrowHold hold;
            Vec3 feet;
            int turns = 0;
            float before = 1;
            for (int i = 0; i < 120 && std::fabs(feet.x) < 400; ++i) {
                const bool left = feet.x < 50;
                std::vector<Vec3> line = left ? std::vector<Vec3>{feet, {600, 0, 0}, goal} : std::vector<Vec3>{feet, {-600, 0, 0}, {-600, 100, 0}};
                if (std::vector<Vec3> way = hold.look(feet, line[1], goal, line, true); helps && !way.empty()) line = std::move(way);
                const float to = line[1].x > feet.x ? 1.f : -1.f;
                turns += to != before, before = to;
                feet.x += 100 * to;
                feet.x = shutAt < 0 ? std::max(feet.x, shutAt) : std::min(feet.x, shutAt);  // whichever of both it is: he gets out by the other one
            }
            CHECK((std::fabs(feet.x) >= 400) == helps);
            CHECK(helps ? turns < 10 : turns > 50);
        }
    // Two that lead to different places are, and one that is held to is given up as soon as something else is to be done.
    ArrowHold other;
    const auto turns = [&](ArrowHold& hold, int i, Vec3 to) { return !hold.look({}, {i % 2 ? 100.f : -100.f, 0, 0}, to, {{}, {i % 2 ? 600.f : -600.f, 0, 0}, to}, true).empty(); };
    for (int i = 0; i < 100; ++i) CHECK(!turns(other, i, i % 2 ? goal : Vec3{-600, 0, 0}));
    for (int i = 0; i < 10; ++i) turns(other, i, goal);
    CHECK(other.holds() && !turns(other, 0, {0, 900, 0}) && !other.holds());
    // One that only turns now and then is left alone.
    ArrowHold hold;
    for (int i = 0; i < 200; ++i) CHECK(hold.look({}, {i % 20 < 10 ? 100.f : -100.f, 0, 0}, goal, {{}, {i % 20 < 10 ? 100.f : -100.f, 0, 0}}, true).empty());
}

TEST(no_way_out_of_a_closed_shed) {
    std::vector<Vec3> out;
    CHECK(!findWayOut(shed(true), field(), {13, 7, 0}, {800, 0, 0}, out) && out.empty());
    CHECK(!findWayOut(shed(false), NavMesh(), {13, 7, 0}, {800, 0, 0}, out));
}

TEST(a_pit_is_what_nobody_gets_out_of) {
    const auto pit = [](std::vector<Box> all, Vec3 at) {
        const BcmModel m = boxes(all);
        PitSearch s;
        s.begin(at);
        int traces = 0;
        for (int before = 0; s.step([&](Vec3 a, Vec3 b, TraceHit& hit) { return ++traces, traceSegment(m, a, b, kContentsSolid, hit); }, 100) == PitSearch::State::Searching; before = traces) CHECK(traces - before < 200);
        return s.state() == PitSearch::State::Pit;
    };
    const auto walls = [](float high, float gap) {
        return std::vector<Box>{{{-2000, -2000, -20}, {2000, 2000, 0}}, {{-150, -150, 0}, {-130, 150, high}}, {{130, -150, 0}, {150, 150, high}}, {{-150, -150, 0}, {150, -130, high}}, {{-150 + gap, 130, 0}, {150, 150, high}}};
    };
    CHECK(pit(walls(300, 0), {0, 0, 0}));
    CHECK(!pit(walls(300, 60), {-60, 0, 0}));  // a gap that one gets through
    CHECK(!pit(walls(60, 0), {0, 0, 0}));      // over the wall
    CHECK(!pit({{{-2000, -2000, -20}, {2000, 2000, 0}}}, {0, 0, 0}));
    // A ledge that one can drop from is none, though what is below may be.
    CHECK(!pit({{{-100, -100, -20}, {100, 100, 0}}, {{-2000, -2000, -900}, {2000, 2000, -880}}}, {0, 0, 0}));
    // Nobody falls through the crack between the floor and the walls, unless it is as wide as he is.
    const auto cracked = [](float wide) {
        const float w = 124 + wide;
        return std::vector<Box>{{{-124, -124, -20}, {124, 124, 0}}, {{-w - 20, -w, -20}, {-w, w, 300}}, {{w, -w, -20}, {w + 20, w, 300}}, {{-w, -w - 20, -20}, {w, -w, 300}}, {{-w, w, -20}, {w, w + 20, 300}}, {{-2000, -2000, -900}, {2000, 2000, -880}}};
    };
    CHECK(pit(cracked(9), {0, 0, 0}));
    CHECK(!pit(cracked(60), {0, 0, 0}));
}

// The bottom of a level is large, and still nothing leads out of it; or a door does.
TEST(a_hall_is_looked_at_as_far_as_it_goes) {
    const auto shut = [](float gap, bool hall) {
        const BcmModel m = boxes({{{-4000, -4000, -20}, {4000, 4000, 0}}, {{-720, -720, 0}, {-700, 720, 700}}, {{700, -720, 0}, {720, 720, 700}}, {{-720, -720, 0}, {720, -700, 700}}, {{-720 + gap, 700, 0}, {720, 720, 700}}});
        PitSearch s;
        s.begin({300, -200, 0}, hall);
        while (s.step([&](Vec3 a, Vec3 b, TraceHit& hit) { return traceSegment(m, a, b, kContentsSolid, hit); }) == PitSearch::State::Searching) {}
        return s.state() == PitSearch::State::Pit;
    };
    CHECK(shut(0, true));
    CHECK(!shut(110, true));
    CHECK(!shut(0, false));  // too large for a pit
}

TEST(who_is_wedged_in_a_gap_does_not_get_out_of_it) {
    const auto wedged = [](float deep, float wide, float roof) {
        std::vector<Box> all{{{-900, -900, -100}, {900, 900, -deep}}, {{-900, -900, -deep}, {-60, 900, 0}}, {{60, -900, -deep}, {900, 900, 0}}, {{-60, -900, -deep}, {60, -wide / 2, 0}}, {{-60, wide / 2, -deep}, {60, 900, 0}}};
        all.push_back({{-900, -900, roof}, {900, 900, roof + 20}});
        SolidWorld level;
        level.build(boxes(all));
        const LevelSolids solids(level);
        const LevelSolids::Query q(solids, Mover::Player, kNoEntity);
        MotionTuning t;
        t.capsule.radius = 16, t.capsule.height = 72, t.stepHeight = 20, t.gravity = 1066, t.walkSpeed = 200;
        CharacterMotion body;
        body.feet = {0, 0, 1 - deep}, body.grounded = true;
        WedgeSearch w;
        w.begin(body, {t, 300, 95, 320, 40});
        while (w.step(q) == WedgeSearch::State::Searching) {}
        return w.state() == WedgeSearch::State::Pit;
    };
    CHECK(wedged(80, 40, 400));   // too deep
    CHECK(wedged(48, 40, 50));    // no room above it to get out
    CHECK(!wedged(40, 40, 400));  // he jumps out
    CHECK(!wedged(15, 40, 400));
    CHECK(!wedged(80, 700, 400));
}

TEST(nobody_walks_up_what_is_too_steep_to_stand_on) {
    // A long bank across the way, 100 units to its top and 100 down again.
    const auto over = [](float rise) {
        const auto ground = [rise](float x) { return x < 100 || x > 300 ? 0 : (x < 200 ? x - 100 : 300 - x) * rise / 100; };
        const Traces trace = [&](Vec3 a, Vec3 b, TraceHit& hit) {
            for (int i = 0; i <= 200; ++i) {
                const Vec3 p = lerp(a, b, float(i) / 200);
                if (p.z > ground(p.x)) continue;
                hit.position = {p.x, p.y, ground(p.x)}, hit.normal = p.x > 100 && p.x < 300 ? normalize(Vec3{(p.x < 200 ? -rise : rise) / 100, 0, 1}) : Vec3{0, 0, 1};
                return true;
            }
            return false;
        };
        Vec3 to{400, 0, 0};
        return walksTo(trace, {0, 0, 0}, to);
    };
    CHECK(over(60) && !over(108) && !over(160));
}

// A bar right between two of the lines along which one looks.
TEST(the_way_out_goes_round_a_thin_bar) {
    const std::vector<Box> level{{{-1000, -1000, -20}, {1000, 1000, 0}}, {{100, -150, 50}, {102, 150, 52}}, {{-1000, 150, 0}, {102, 152, 80}}};
    SolidWorld solids;
    solids.build(boxes(level));
    const Fits fits = [&](Vec3 feet) {
        Contact c;
        return !deepestContact(solids.solid(), {14, 58}, feet + Vec3{0, 0, 24}, 3, c);
    };
    const std::vector<Vec3> line{{13, 7, 0}, {800, 0, 0}};
    CHECK(walksAlong(solids.model(), line, 500) && !walksAlong(solids.model(), line, 500, fits));
    const NavMesh none;
    WayOutSearch s;
    s.begin(line[0], line[1], line, fits);
    while (s.step(solids.model(), none) == WayOutSearch::State::Searching) {
    }
    CHECK(s.state() == WayOutSearch::State::Found && s.corners().size() > 1);
    float south = 0;
    for (const Vec3& p : s.corners()) south = std::min(south, p.y);
    CHECK(south < -150);  // north is the wall
    CHECK(s.corners().back().x > 200);  // and on behind it
}
