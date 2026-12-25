// Reader for the compiled navigation files, .baas_monster24/48/96. Each holds the walkable floor of a
// level as convex polygons ("areas") for one size of character, the ways to get from one to the
// next ("reachabilities") and cover positions. The polygons are where the character's origin (feet,
// centre) may be, so they already keep away from walls by half its width.
//
// This is the raw file. Use NavMesh (nav_mesh.h) for queries.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "engine/core/math.h"

namespace rage {

// Archive path for map "game/wasteland1/well" and an entity's aasName, for example "aas_monster48".
std::string aasPath(std::string_view map, std::string_view aasName);

struct AasSettings {
    Aabb bounds;              // of the character, relative to its feet
    float gravity = 0;        // units/s^2, positive
    float maxStepHeight = 0;
    float maxBarrierHeight = 0;
    float maxFallHeight = 0;
    float minFloorCos = 0;
    float groundSpeed = 0;    // units/s, what travel times are based on
};

struct AasEdge {
    uint32_t v[2];
    uint32_t flags = 0;  // 0 inside the floor, 1 at a wall, 2 at a ledge (from statistics); others unknown
};

struct AasReach {
    enum Type : uint32_t {
        kWalk = 0x20,
        kDrop = 0x40,        // off a ledge
        kBarrierDown = 0x80, // down something higher than a step
        kBarrierUp = 0x100,  // jump up onto it
        kTraversalMask = 0xffff0000u,  // plays an animation, see AasTraversal
    };
    uint32_t type = 0;
    uint16_t time = 0;  // hundredths of a second, on top of the distance walked
    uint16_t from = 0, to = 0;
    Vec3 start, end;
};

struct AasArea {
    uint32_t contents = 0;  // 1 marks a cluster portal, 8 is always set
    uint16_t flags = 0;     // 2 is always set; others unknown
    uint32_t firstEdge = 0; // into AasFile::edgeRefs
    uint16_t numEdges = 0;
    uint16_t cluster = 0;
};

struct AasNode {
    uint32_t plane = 0;
    int32_t child[2] = {0, 0};  // [0] in front of the plane; 0 is solid, negative c is area -c
};

struct AasCover {
    Vec3 position;
    Vec3 normal;       // horizontal unit vector, away from what gives cover (from pictures)
    uint16_t area = 0;
    uint16_t flags = 0;  // unknown: probably standing/crouching and which sides one can fire from
};

struct AasTraversal {
    Vec3 start, end;
    float heading[2] = {1, 0};  // unit direction to face at the start
    std::string animation;
    uint16_t from = 0, to = 0;
};

struct AasFile {
    AasSettings settings;
    std::vector<Vec4> planes;   // front when dot(n, p) + w > 0
    std::vector<Vec3> vertices;
    std::vector<AasEdge> edges;
    std::vector<int32_t> edgeRefs;  // negative: walk edge -r from v[1] to v[0]
    std::vector<AasReach> reaches;
    std::vector<AasArea> areas;     // 0 is a dummy
    std::vector<AasNode> nodes;     // 0 is a dummy, root is 1
    std::vector<AasCover> cover;
    std::vector<AasTraversal> traversals;

    // Vertices of an area run clockwise seen from above.
    uint32_t areaVertex(const AasArea& a, unsigned corner) const {
        const int32_t r = edgeRefs[size_t(a.firstEdge) + corner];
        return r < 0 ? edges[size_t(-int64_t(r))].v[1] : edges[size_t(r)].v[0];
    }
    // The area whose floor is under p, or 0 when p is in solid space. Ignores how far below it is.
    uint32_t areaAt(Vec3 p) const;
};

// Every index in a successfully parsed file has been range-checked and every number is finite.
bool parseAas(const uint8_t* data, size_t size, AasFile& out, std::string& error);

}  // namespace rage
