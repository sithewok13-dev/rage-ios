// Tests of the way out of what the walkable floor knows nothing of.
#include "tests/check.h"

#include <algorithm>

#include "engine/game/play/tests/rig.h"
#include "engine/game/play/way_out.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {
// One floor, 2000 units square.
NavMesh field() {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250;
    f.planes = {{}, {1, 0, 0, 0}};
    f.vertices = {{-1000, -1000, 0}, {-1000, 1000, 0}, {1000, 1000, 0}, {1000, -1000, 0}};
    f.edges.resize(1), f.edgeRefs.push_back(0);
    for (uint32_t i = 0; i < 4; ++i) {
        AasEdge e;
        e.v[0] = i, e.v[1] = (i + 1) % 4, e.flags = 1;
        f.edges.push_back(e), f.edgeRefs.push_back(int32_t(i + 1));
    }
    f.areas.resize(2);
    f.areas[1].contents = 8, f.areas[1].flags = 2, f.areas[1].firstEdge = 1, f.areas[1].numEdges = 4;
    f.nodes.resize(2);
    f.nodes[1].plane = 1, f.nodes[1].child[0] = -1, f.nodes[1].child[1] = -1;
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

TEST(no_way_out_of_a_closed_shed) {
    std::vector<Vec3> out;
    CHECK(!findWayOut(shed(true), field(), {13, 7, 0}, {800, 0, 0}, out) && out.empty());
    CHECK(!findWayOut(shed(false), NavMesh(), {13, 7, 0}, {800, 0, 0}, out));
}

TEST(a_pit_is_what_nobody_gets_out_of) {
    const auto pit = [](std::vector<Box> all, Vec3 at) {
        const BcmModel m = boxes(all);
        Aabb reached;
        return isPit([&](Vec3 a, Vec3 b, TraceHit& hit) { return traceSegment(m, a, b, kContentsSolid, hit); }, at, reached);
    };
    const auto walls = [](float high, float gap) {
        return std::vector<Box>{{{-2000, -2000, -20}, {2000, 2000, 0}}, {{-150, -150, 0}, {-130, 150, high}}, {{130, -150, 0}, {150, 150, high}}, {{-150, -150, 0}, {150, -130, high}}, {{-150 + gap, 130, 0}, {150, 150, high}}};
    };
    CHECK(pit(walls(300, 0), {0, 0, 0}));
    // A little in each step comes to the same.
    const BcmModel m = boxes(walls(300, 0));
    PitSearch search;
    search.begin({0, 0, 0});
    int steps = 0, asked = 0, most = 0;
    PitSearch::Found found = PitSearch::Found::NotYet;
    while (found == PitSearch::Found::NotYet && ++steps < 5000) {
        asked = 0;
        found = search.step([&](Vec3 a, Vec3 b, TraceHit& hit) { return ++asked, traceSegment(m, a, b, kContentsSolid, hit); }, 100);
        most = std::max(most, asked);
    }
    CHECK(found == PitSearch::Found::Pit && steps > 5 && most < 200 && !search.searching() && search.reached().max.x > 80);
    CHECK(!pit(walls(300, 60), {-60, 0, 0}));  // a gap that one gets through
    CHECK(!pit(walls(60, 0), {0, 0, 0}));      // over the wall
    CHECK(!pit({{{-2000, -2000, -20}, {2000, 2000, 0}}}, {0, 0, 0}));
    // A ledge that one can drop from is none, though what is below may be.
    CHECK(!pit({{{-100, -100, -20}, {100, 100, 0}}, {{-2000, -2000, -900}, {2000, 2000, -880}}}, {0, 0, 0}));
}
