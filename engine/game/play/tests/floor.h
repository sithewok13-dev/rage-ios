// A made-up floor to find ways on.
#pragma once
#include "engine/ai/nav/aas.h"
#include "engine/ai/nav/nav_mesh.h"
#include "tests/check.h"

namespace rage::game {

// One floor from x = -1000 to `end`, so far to both sides.
inline NavMesh floorTo(float end, float side = 500) {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250, f.settings.gravity = 1066, f.settings.maxFallHeight = 900;
    f.planes = {{}, {1, 0, 0, -5000}};
    f.vertices = {{-1000, -side, 0}, {-1000, side, 0}, {end, side, 0}, {end, -side, 0}};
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
    NavMesh nav;
    std::string error;
    CHECK(nav.build(f, error));
    return nav;
}

}  // namespace rage::game
