// Reader for .bcm collision models ("BCM6", and the identical "BCM5").
//
// A file holds one collision model: a small axis-aligned tree whose leaves are self-contained
// chunks. Each chunk has its own vertices, edges, convex polygons and convex brushes, so indices
// fit in 16 bits. Big open levels keep the chunks in a companion .tbcm file (little-endian), and
// the .bcm then holds only the tree and the chunk sizes; see BcmModel::external.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rage {

struct BcmBounds {
    float min[3] = {0, 0, 0};
    float max[3] = {0, 0, 0};
};

struct BcmMaterial {
    uint32_t contents = 0;      // what the surface blocks (bit 0 is ordinary solid)
    uint32_t surfaceFlags = 0;  // meaning not worked out
    uint32_t surfaceType = 0;   // small number, probably footstep/impact type
};

struct BcmPolygon {
    // Bounds of the part inside the chunk, limited to what fits in 16 bits. Around 1 in 1,500 is a
    // little too small, and vertices can lie far outside; do not use it as the polygon's extent.
    int16_t min[3], max[3];
    uint8_t material = 0;
    uint8_t numEdges = 0;    // a few degenerate ones have only 2
    uint16_t firstEdge = 0;  // into BcmChunk::edgeRefs
};

struct BcmBrush {
    int16_t min[3], max[3];
    uint8_t material = 0;
    uint8_t numPlanes = 0;
    uint16_t firstPlane = 0;
};

struct BcmPlane {
    float n[3];  // outward
    float d;     // a point is inside when dot(n, p) + d <= 0 for every plane
};

// Tree inside one chunk. Interior nodes can hold items too (the ones that straddle the split).
struct BcmNode {
    int32_t axis = -1;       // 0..2, or -1 for a leaf
    float dist = 0;
    uint16_t child[2] = {0, 0};  // [0] is the side with coordinate > dist
    uint16_t firstRef = 0;       // into BcmChunk::refs: numPolygons, then numBrushes
    uint16_t numPolygons = 0;    // stored in 8 bits; the parser repairs counts that wrapped
    uint8_t numBrushes = 0;
};

struct BcmVertex { float x, y, z; };
struct BcmEdge { uint16_t v[2]; };

struct BcmChunk {
    static constexpr uint16_t kReversed = 0x8000;  // walk the edge from v[1] to v[0]
    static constexpr uint16_t kInnerEdge = 0x4000; // concave, or between level polygons
    static constexpr uint16_t kEdgeMask = 0x3fff;

    BcmBounds bounds;
    std::vector<BcmNode> nodes;  // root is 0
    std::vector<uint16_t> refs;
    std::vector<BcmMaterial> materials;
    std::vector<BcmPolygon> polygons;
    std::vector<uint16_t> edgeRefs;
    std::vector<BcmEdge> edges;
    std::vector<BcmVertex> vertices;
    std::vector<BcmBrush> brushes;
    std::vector<BcmPlane> planes;

    // Vertex index of corner `corner` of a polygon. Safe for any chunk that parsed.
    uint16_t polygonVertex(const BcmPolygon& p, unsigned corner) const {
        const uint16_t r = edgeRefs[size_t(p.firstEdge) + corner];
        return edges[r & kEdgeMask].v[(r & kReversed) ? 1 : 0];
    }
};

struct BcmTreeNode {
    static constexpr uint32_t kBoth = 3;  // as axis: everything is on both sides; not in files, see game/play/static_solids.h
    uint32_t axis = 0;
    float dist = 0;
    int32_t child[2] = {0, 0};  // [0] is the side > dist; negative c means chunk -1 - c
};

struct BcmChunkInfo {
    BcmBounds bounds;
    uint64_t offset = 0;  // in the .bcm, or in the .tbcm when external
    uint32_t size = 0;
};

struct BcmModel {
    uint32_t checksum = 0;
    BcmBounds bounds;
    uint32_t contents = 0;     // all material contents or'ed together
    bool external = false;     // chunks are in the .tbcm
    std::vector<BcmTreeNode> tree;  // reaches every chunk, or is empty: then test them all
    std::vector<BcmChunkInfo> chunkInfo;
    std::vector<BcmChunk> chunks;   // same order as chunkInfo; empty when external
};

// Every index in a successfully parsed model or chunk has been range-checked.
bool parseBcm(const uint8_t* data, size_t size, BcmModel& out, std::string& error);

// One chunk on its own. .bcm chunks are big-endian, .tbcm chunks little-endian.
bool parseBcmChunk(const uint8_t* data, size_t size, bool littleEndian, BcmChunk& out,
                   std::string& error);

// Appends a chunk's polygons as triangles, three indices each, wound so that
// cross(b - a, c - a) points out of the solid. Polygons are skipped unless their material's
// contents share a bit with `contentsMask`.
void appendTriangles(const BcmChunk& chunk, uint32_t contentsMask, std::vector<BcmVertex>& vertices,
                     std::vector<uint32_t>& indices);

}  // namespace rage
