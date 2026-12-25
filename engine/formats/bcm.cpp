#include "bcm.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rage {
namespace {

uint16_t u16(const uint8_t* p, bool le) {
    return le ? uint16_t(p[0] | p[1] << 8) : uint16_t(p[1] | p[0] << 8);
}
uint32_t u32(const uint8_t* p, bool le) {
    return le ? uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24
              : uint32_t(p[3]) | uint32_t(p[2]) << 8 | uint32_t(p[1]) << 16 | uint32_t(p[0]) << 24;
}
float f32(const uint8_t* p, bool le) {
    const uint32_t v = u32(p, le);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

bool readBounds(const uint8_t* p, bool le, BcmBounds& b) {
    bool ok = true;
    for (int i = 0; i < 3; ++i) {
        b.min[i] = f32(p + 4 * i, le);
        b.max[i] = f32(p + 12 + 4 * i, le);
        ok = ok && std::isfinite(b.min[i]) && std::isfinite(b.max[i]);
    }
    return ok;
}

bool fail(std::string& error, const char* what) {
    error = std::string("collision model: ") + what;
    return false;
}

constexpr size_t kHeader = 0x2c;
constexpr size_t kChunkEntry = 32;
constexpr size_t kChunkHeader = 0x70;

// Array order inside a chunk, with the size of one element.
enum { kNodes, kRefs, kMaterials, kPolygons, kEdgeRefs, kEdges, kVertices, kBrushes, kPlanes, kArrays };
constexpr size_t kElement[kArrays] = {16, 2, 16, 16, 2, 4, 16, 16, 16};

}  // namespace

bool parseBcmChunk(const uint8_t* d, size_t size, bool le, BcmChunk& out, std::string& error) {
    out = BcmChunk();
    if (!d || size < kChunkHeader) return fail(error, "chunk is truncated");
    if (u32(d, le) != size) return fail(error, "chunk size does not match");
    if (!readBounds(d + 8, le, out.bounds)) return fail(error, "bad chunk bounds");

    const uint8_t* at[kArrays];
    size_t n[kArrays];
    for (int i = 0; i < kArrays; ++i) {
        n[i] = u32(d + 0x24 + 8 * i, le);
        const size_t off = u32(d + 0x28 + 8 * i, le);
        if (off > size || n[i] > (size - off) / kElement[i]) return fail(error, "array runs past the chunk");
        at[i] = d + off;
    }

    out.nodes.resize(n[kNodes]);
    for (size_t i = 0; i < n[kNodes]; ++i) {
        const uint8_t* p = at[kNodes] + 16 * i;
        BcmNode& o = out.nodes[i];
        o.axis = int32_t(u32(p, le));
        o.dist = f32(p + 4, le);
        o.child[0] = u16(p + 8, le);
        o.child[1] = u16(p + 10, le);
        o.firstRef = u16(p + 12, le);
        o.numPolygons = p[14];
        o.numBrushes = p[15];
        if (o.axis < -1 || o.axis > 2) return fail(error, "bad node axis");
        // Children always come after their parent, which also rules out cycles.
        if (o.axis >= 0)
            for (uint16_t c : o.child)
                if (c <= i || c >= n[kNodes]) return fail(error, "bad node child");
        if (size_t(o.firstRef) + o.numPolygons + o.numBrushes > n[kRefs])
            return fail(error, "bad node contents");
    }
    out.refs.resize(n[kRefs]);
    for (size_t i = 0; i < n[kRefs]; ++i) out.refs[i] = u16(at[kRefs] + 2 * i, le);
    // Two shipped levels have a node with 256 to 511 polygons, numbered 0, 1, 2... The tool that wrote
    // them counted in 8 bits: the stored count has wrapped, and references 256 and up have overwritten
    // the first ones instead of following them. Undo that when the pattern is exactly this.
    size_t counted = 0;
    for (const BcmNode& o : out.nodes) counted += size_t(o.numPolygons) + o.numBrushes;
    for (BcmNode& o : out.nodes) {
        const size_t first = o.firstRef, wrapped = o.numPolygons;
        if (counted + 256 != n[kRefs]) break;
        if (!wrapped || o.numBrushes || first + 256 + wrapped > n[kRefs] || n[kPolygons] < 256 + wrapped) continue;
        bool match = true;
        for (size_t i = 0; i < 256 && match; ++i)
            match = out.refs[first + i] == (i < wrapped ? 256 + i : i);
        if (!match) continue;
        for (size_t i = 0; i < wrapped; ++i) {
            out.refs[first + i] = uint16_t(i);
            out.refs[first + 256 + i] = uint16_t(256 + i);
        }
        o.numPolygons = uint16_t(256 + wrapped);
        break;
    }
    for (const BcmNode& o : out.nodes) {
        for (unsigned i = 0; i < unsigned(o.numPolygons) + o.numBrushes; ++i)
            if (out.refs[size_t(o.firstRef) + i] >= n[i < o.numPolygons ? kPolygons : kBrushes])
                return fail(error, "bad polygon or brush reference");
    }

    out.materials.resize(n[kMaterials]);
    for (size_t i = 0; i < n[kMaterials]; ++i) {
        const uint8_t* p = at[kMaterials] + 16 * i;
        out.materials[i] = {u32(p, le), u32(p + 4, le), u32(p + 8, le)};
    }

    out.vertices.resize(n[kVertices]);
    for (size_t i = 0; i < n[kVertices]; ++i) {
        const uint8_t* p = at[kVertices] + 16 * i;
        BcmVertex& v = out.vertices[i];
        v = {f32(p, le), f32(p + 4, le), f32(p + 8, le)};
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
            return fail(error, "bad vertex");
    }
    out.edges.resize(n[kEdges]);
    for (size_t i = 0; i < n[kEdges]; ++i) {
        for (int k = 0; k < 2; ++k) {
            out.edges[i].v[k] = u16(at[kEdges] + 4 * i + 2 * k, le);
            if (out.edges[i].v[k] >= n[kVertices]) return fail(error, "bad edge");
        }
    }
    out.edgeRefs.resize(n[kEdgeRefs]);
    for (size_t i = 0; i < n[kEdgeRefs]; ++i) out.edgeRefs[i] = u16(at[kEdgeRefs] + 2 * i, le);

    // Polygons and brushes share a layout; only what the last two fields index differs.
    auto item = [&](auto& o, const uint8_t* p, uint8_t& count, uint16_t& first, size_t limit) {
        for (int k = 0; k < 3; ++k) {
            o.min[k] = int16_t(u16(p + 2 * k, le));
            o.max[k] = int16_t(u16(p + 6 + 2 * k, le));
        }
        o.material = p[12];
        count = p[13];
        first = u16(p + 14, le);
        return o.material < n[kMaterials] && size_t(first) + count <= limit;
    };
    out.polygons.resize(n[kPolygons]);
    for (size_t i = 0; i < n[kPolygons]; ++i) {
        BcmPolygon& o = out.polygons[i];
        if (!item(o, at[kPolygons] + 16 * i, o.numEdges, o.firstEdge, n[kEdgeRefs]))
            return fail(error, "bad polygon");
        for (unsigned k = 0; k < o.numEdges; ++k)
            if ((out.edgeRefs[size_t(o.firstEdge) + k] & BcmChunk::kEdgeMask) >= n[kEdges])
                return fail(error, "bad edge reference");
    }
    out.brushes.resize(n[kBrushes]);
    for (size_t i = 0; i < n[kBrushes]; ++i) {
        BcmBrush& o = out.brushes[i];
        if (!item(o, at[kBrushes] + 16 * i, o.numPlanes, o.firstPlane, n[kPlanes]))
            return fail(error, "bad brush");
    }
    out.planes.resize(n[kPlanes]);
    for (size_t i = 0; i < n[kPlanes]; ++i) {
        const uint8_t* p = at[kPlanes] + 16 * i;
        out.planes[i] = {{f32(p, le), f32(p + 4, le), f32(p + 8, le)}, f32(p + 12, le)};
    }
    return true;
}

bool parseBcm(const uint8_t* d, size_t size, BcmModel& out, std::string& error) {
    out = BcmModel();
    if (!d || size < kHeader + 4) return fail(error, "file is truncated");
    if (std::memcmp(d, "BCM6", 4) != 0 && std::memcmp(d, "BCM5", 4) != 0)
        return fail(error, "not a BCM file");
    out.checksum = u32(d + 4, false);
    if (!readBounds(d + 8, false, out.bounds)) return fail(error, "bad bounds");
    out.contents = u32(d + 0x20, false);
    out.external = d[0x27] != 0;

    size_t p = kHeader;
    const size_t numNodes = u32(d + 0x28, false);
    if (numNodes > (size - p - 4) / 16) return fail(error, "tree is truncated");
    const size_t numChunks = u32(d + p + 16 * numNodes, false);
    if (numChunks > (size - p - 4 - 16 * numNodes) / kChunkEntry)
        return fail(error, "chunk list is truncated");
    if (numNodes && !numChunks) return fail(error, "tree without chunks");

    out.tree.resize(numNodes);
    for (size_t i = 0; i < numNodes; ++i, p += 16) {
        BcmTreeNode& o = out.tree[i];
        o.axis = u32(d + p, false);
        o.dist = f32(d + p + 4, false);
        if (o.axis > 2) return fail(error, "bad tree axis");
        for (int k = 0; k < 2; ++k) {
            const int32_t c = int32_t(u32(d + p + 8 + 4 * k, false));
            o.child[k] = c;
            if (c < 0 ? size_t(-1 - int64_t(c)) >= numChunks : (size_t(c) <= i || size_t(c) >= numNodes))
                return fail(error, "bad tree child");
        }
    }
    p += 4;
    // Ten prop models have a tree that misses some of their chunks. Drop it, so that callers do not
    // lose collision: without a tree every chunk is tested. Parents come before their children.
    if (numNodes) {
        std::vector<bool> nodeSeen(numNodes), chunkSeen(numChunks);
        nodeSeen[0] = true;
        for (size_t i = 0; i < numNodes; ++i) {
            if (!nodeSeen[i]) continue;
            for (int32_t c : out.tree[i].child) {
                if (c < 0) chunkSeen[size_t(-1 - int64_t(c))] = true;
                else nodeSeen[size_t(c)] = true;
            }
        }
        if (std::find(chunkSeen.begin(), chunkSeen.end(), false) != chunkSeen.end()) out.tree.clear();
    }

    out.chunkInfo.resize(numChunks);
    if (!out.external) out.chunks.resize(numChunks);
    uint64_t externalOffset = 0;
    for (size_t i = 0; i < numChunks; ++i) {
        BcmChunkInfo& o = out.chunkInfo[i];
        if (size - p < kChunkEntry) return fail(error, "chunk list is truncated");
        o.size = u32(d + p, false);
        if (u32(d + p + 4, false) != kChunkEntry) return fail(error, "unexpected chunk entry");
        if (!readBounds(d + p + 8, false, o.bounds)) return fail(error, "bad chunk bounds");
        p += kChunkEntry;
        if (out.external) {
            o.offset = externalOffset;
            externalOffset += o.size;
            continue;
        }
        if (o.size > size - p) return fail(error, "chunk is truncated");
        o.offset = p;
        if (!parseBcmChunk(d + p, o.size, false, out.chunks[i], error)) return false;
        p += o.size;
    }
    if (size - p < 4 || std::memcmp(d + p, d, 4) != 0) return fail(error, "missing end marker");
    return true;
}

void appendTriangles(const BcmChunk& chunk, uint32_t mask, std::vector<BcmVertex>& vertices,
                     std::vector<uint32_t>& indices) {
    const uint32_t base = uint32_t(vertices.size());
    vertices.insert(vertices.end(), chunk.vertices.begin(), chunk.vertices.end());
    for (const BcmPolygon& poly : chunk.polygons) {
        if (!(chunk.materials[poly.material].contents & mask)) continue;
        for (unsigned k = 2; k < poly.numEdges; ++k) {
            indices.push_back(base + chunk.polygonVertex(poly, 0));
            indices.push_back(base + chunk.polygonVertex(poly, k - 1));
            indices.push_back(base + chunk.polygonVertex(poly, k));
        }
    }
}

}  // namespace rage
