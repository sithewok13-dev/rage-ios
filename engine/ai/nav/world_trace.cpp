#include "engine/ai/nav/world_trace.h"

#include <utility>
#include <vector>

namespace rage {
namespace {

constexpr float kPad = 1.0f;  // stored bounds are rounded and sometimes a little small

struct Segment {
    Vec3 a, d;
    uint32_t contents;
    bool any;  // the first hit will do
    TraceHit* hit;
    bool found = false;
    bool done() const { return found && any; }
};

// Narrows [t0, t1] to the part of the segment inside the box.
template <class Bounds>
bool clip(const Segment& s, const Bounds& box, float t1) {
    float t0 = 0;
    for (int i = 0; i < 3; ++i) {
        const float lo = float(box.min[i]) - kPad, hi = float(box.max[i]) + kPad;
        if (std::fabs(s.d[i]) < 1e-9f) {
            if (s.a[i] < lo || s.a[i] > hi) return false;
            continue;
        }
        float u = (lo - s.a[i]) / s.d[i], v = (hi - s.a[i]) / s.d[i];
        if (u > v) std::swap(u, v);
        t0 = std::max(t0, u), t1 = std::min(t1, v);
        if (t0 > t1) return false;
    }
    return true;
}

// Visits the children of a node that the segment touches.
template <class Fn>
void split(const Segment& s, int axis, float dist, Fn&& visit) {
    const float a = s.a[axis], b = a + s.d[axis] * s.hit->fraction;
    if (std::max(a, b) >= dist - kPad) visit(0);
    if (std::min(a, b) <= dist + kPad) visit(1);
}

void tracePolygon(const BcmChunk& c, const BcmPolygon& p, Segment& s) {
    if (p.numEdges < 3 || !clip(s, p, s.hit->fraction)) return;
    auto vertex = [&](unsigned i) {
        const BcmVertex& v = c.vertices[c.polygonVertex(p, i)];
        return Vec3{v.x, v.y, v.z} - s.a;  // relative to the start, for precision
    };
    const Vec3 first = vertex(0);
    Vec3 normal, previous = vertex(1);
    for (unsigned i = 2; i < p.numEdges; ++i) {
        const Vec3 v = vertex(i);
        normal += cross(previous - first, v - first);
        previous = v;
    }
    const float along = dot(normal, s.d);
    if (along == 0) return;
    const float t = dot(normal, first) / along;
    if (!(t >= 0 && t < s.hit->fraction)) return;
    // Which side of each edge does the line pass? Shared edges give the same answer for both
    // polygons, so nothing slips through between them.
    bool positive = false, negative = false;
    Vec3 v = vertex(p.numEdges - 1u);
    for (unsigned i = 0; i < p.numEdges; ++i) {
        const Vec3 w = vertex(i);
        const float side = dot(s.d, cross(v, w));
        positive |= side > 0, negative |= side < 0;
        v = w;
    }
    if (positive && negative) return;
    const BcmMaterial& m = c.materials[p.material];
    s.found = true;
    s.hit->fraction = t;
    s.hit->normal = normalize(normal);
    s.hit->contents = m.contents;
    s.hit->surfaceType = m.surfaceType;
}

void traceChunk(const BcmChunk& c, Segment& s, std::vector<uint32_t>& stack) {
    bool relevant = false;
    for (const BcmMaterial& m : c.materials) relevant |= (m.contents & s.contents) != 0;
    if (!relevant || c.nodes.empty()) return;
    const size_t base = stack.size();
    stack.push_back(0);
    // A sound tree has each node once; the limit stops loops in a damaged one.
    for (size_t visits = 0; stack.size() > base && visits < c.nodes.size() && !s.done(); ++visits) {
        const BcmNode& n = c.nodes[stack.back()];
        stack.pop_back();
        for (unsigned i = 0; i < n.numPolygons && !s.done(); ++i) {
            const BcmPolygon& p = c.polygons[c.refs[size_t(n.firstRef) + i]];
            if (c.materials[p.material].contents & s.contents) tracePolygon(c, p, s);
        }
        if (n.axis >= 0) split(s, n.axis, n.dist, [&](int side) { stack.push_back(n.child[side]); });
    }
    stack.resize(base);
}

bool trace(const BcmModel& world, Vec3 a, Vec3 b, uint32_t contents, bool any, TraceHit& hit) {
    hit = TraceHit{};
    hit.position = b;
    if (!isFinite(a) || !isFinite(b)) return false;
    Segment s{a, b - a, contents, any, &hit};
    std::vector<uint32_t> stack;
    stack.reserve(64);
    auto chunk = [&](size_t i) {
        if (i < world.chunks.size() && clip(s, world.chunks[i].bounds, hit.fraction)) traceChunk(world.chunks[i], s, stack);
    };
    if (world.tree.empty()) {
        for (size_t i = 0; i < world.chunks.size() && !s.done(); ++i) chunk(i);
    } else {
        std::vector<int32_t> nodes;
        nodes.reserve(64);
        nodes.push_back(0);
        for (size_t visits = 0; !nodes.empty() && visits <= 2 * world.tree.size() && !s.done(); ++visits) {
            const int32_t n = nodes.back();
            nodes.pop_back();
            if (n < 0) {
                chunk(size_t(-1 - int64_t(n)));
                continue;
            }
            const BcmTreeNode& node = world.tree[size_t(n)];
            if (node.axis == BcmTreeNode::kBoth) nodes.push_back(node.child[0]), nodes.push_back(node.child[1]);
            else split(s, int(node.axis), node.dist, [&](int side) { nodes.push_back(node.child[side]); });
        }
    }
    if (s.found) hit.position = a + s.d * hit.fraction;
    return s.found;
}

}  // namespace

bool traceSegment(const BcmModel& world, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit) {
    return trace(world, a, b, contents, false, hit);
}

bool lineOfSight(const BcmModel& world, Vec3 eye, Vec3 target, uint32_t contents) {
    TraceHit hit;
    return !trace(world, eye, target, contents, true, hit);
}

}  // namespace rage
