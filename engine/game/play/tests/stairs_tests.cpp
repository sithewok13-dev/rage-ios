// Tests of the stairs that the floor of the characters leaves out.
#include "tests/check.h"

#include "engine/game/play/stairs.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {
// Two floors, the second at z 80, with 100 units between them.
NavMesh twoFloors() {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250;
    f.planes = {{}, {1, 0, 0, 0}};
    f.vertices = {{-400, -200, 0}, {-400, 200, 0}, {-70, 200, 0}, {-70, -200, 0}, {70, -200, 80}, {70, 200, 80}, {400, 200, 80}, {400, -200, 80}};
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
    NavMesh out;
    std::string error;
    CHECK(out.build(f, error));
    return out;
}
// Steps of 16 units from one to the other, as wide as `width`.
SolidWorld steps(float width, float height = 16) {
    std::vector<Box> list{{{-500, -300, -20}, {-50, 300, 0}}, {{50, -300, -20}, {500, 300, 80}}};
    for (int i = 0; i < 5; ++i) list.push_back({{-50 + float(i) * 20, -width / 2, -20}, {-30 + float(i) * 20, width / 2, std::min(80.0f, height * float(i + 1))}});
    SolidWorld w;
    w.build(boxes(list));
    return w;
}
}  // namespace

TEST(narrow_stairs_join_two_floors) {
    NavMesh nav = twoFloors();
    const std::vector<NavMesh::Join> found = findStairs(nav, steps(60));
    CHECK(!found.empty() && found.size() < 4);
    nav.join(found);
    CHECK(nav.island(1) == nav.island(2));
    NavScratch scratch;
    NavPath path;
    NavOptions options;
    CHECK(!nav.findPath({-300, 0, 0}, {300, 0, 80}, options, scratch, path));  // not for the characters
    options.moves |= navMoveBit(NavMove::Stairs);
    CHECK(nav.findPath({-300, 0, 0}, {300, 0, 80}, options, scratch, path) && path.complete);
    CHECK(nav.findPath({300, 0, 80}, {-300, 0, 0}, options, scratch, path) && path.complete);
}

TEST(what_is_too_steep_or_missing_is_no_stair) {
    CHECK(findStairs(twoFloors(), steps(60, 40)).empty());
    CHECK(findStairs(twoFloors(), steps(4, 0)).empty());
}
