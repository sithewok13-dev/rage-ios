#include "engine/ai/nav/world_trace.h"

#include <utility>
#include <vector>

namespace rage {
namespace {

constexpr float kPad = 1.0f;  // stored bounds are rounded and sometimes a little small
constexpr float kPadWithin = 2.0f;  // the same for where a stretch of the segment ends, which is rounded as well

struct Segment {
    Vec3 a, d;
    Vec3 per;         // 1 / d
    bool flat[3];     // no way along this axis
    uint32_t contents;
    bool any;  // the first hit will do
    TraceHit* hit;
    bool found = false;
    bool done() const { return found && any; }

    Segment(Vec3 from, Vec3 way, uint32_t c, bool first, TraceHit* h) : a(from), d(way), contents(c), any(first), hit(h) {
        for (int i = 0; i < 3; ++i) flat[i] = std::fabs(d[i]) < 1e-9f, per[i] = flat[i] ? 0 : 1 / d[i];
    }
};

// Nodes still to be looked at. On the stack of the thread, as rays are cast by the thousand.
template <class T>
class Pending {
public:
    bool empty() const { return !count_; }
    void push(T v) {
        if (count_ < kRoom) near_[count_] = v;
        else far_.push_back(v);
        ++count_;
    }
    T pop() {
        if (--count_ < kRoom) return near_[count_];
        const T v = far_.back();
        far_.pop_back();
        return v;
    }

private:
    static constexpr size_t kRoom = 96;
    T near_[kRoom];
    std::vector<T> far_;
    size_t count_ = 0;
};

// Narrows [t0, t1] to the part of the segment inside the box.
template <class Bounds>
bool clip(const Segment& s, const Bounds& box, float t1) {
    float t0 = 0;
    for (int i = 0; i < 3; ++i) {
        const float lo = float(box.min[i]) - kPad, hi = float(box.max[i]) + kPad;
        if (s.flat[i]) {
            if (s.a[i] < lo || s.a[i] > hi) return false;
            continue;
        }
        float u = (lo - s.a[i]) * s.per[i], v = (hi - s.a[i]) * s.per[i];
        if (u > v) std::swap(u, v);
        t0 = std::max(t0, u), t1 = std::min(t1, v);
        if (t0 > t1) return false;
    }
    return true;
}

// A node and the stretch of the segment, 0..1, that is within it; the latter only where any hit will do. By its two ends alone
// a long slanting segment touches every node that lies between them. That is left so where the hit itself is asked for: of
// two faces back to back the first one counts, and which one that is depends on the nodes gone through before.
template <class T, bool kAny>
struct Stretch {
    T node;
    Stretch() = default;
    Stretch(T n, float, float) : node(n) {}
    float from() const { return 0; }
    float to() const { return 1; }
};
template <class T>
struct Stretch<T, true> {
    T node;
    float t0, t1;
    Stretch() = default;
    Stretch(T n, float a, float b) : node(n), t0(a), t1(b) {}
    float from() const { return t0; }
    float to() const { return t1; }
};

// Visits the children of a node that the segment touches.
template <bool kAny, class Fn>
void split(const Segment& s, int axis, float dist, float from, float to, Fn&& visit) {
    const float a = s.a[axis], b = a + s.d[axis] * s.hit->fraction, per = s.per[axis];
    const bool within = kAny && !s.flat[axis], up = per > 0;
    if (std::max(a, b) >= dist - kPad) {
        const float at = within ? (dist - kPadWithin - a) * per : 0, t0 = within && up ? std::max(from, at) : from, t1 = within && !up ? std::min(to, at) : to;
        if (!within || t0 <= t1) visit(0, t0, t1);
    }
    if (std::min(a, b) <= dist + kPad) {
        const float at = within ? (dist + kPadWithin - a) * per : 0, t0 = within && !up ? std::max(from, at) : from, t1 = within && up ? std::min(to, at) : to;
        if (!within || t0 <= t1) visit(1, t0, t1);
    }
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

template <bool kAny>
void traceChunk(const BcmChunk& c, Segment& s, float from, float to) {
    bool relevant = false;
    for (const BcmMaterial& m : c.materials) relevant |= (m.contents & s.contents) != 0;
    if (!relevant || c.nodes.empty()) return;
    Pending<Stretch<uint16_t, kAny>> stack;
    stack.push({0, from, to});
    // A sound tree has each node once; the limit stops loops in a damaged one.
    for (size_t visits = 0; !stack.empty() && visits < c.nodes.size() && !s.done(); ++visits) {
        const Stretch<uint16_t, kAny> now = stack.pop();
        const BcmNode& n = c.nodes[now.node];
        for (unsigned i = 0; i < n.numPolygons && !s.done(); ++i) {
            const BcmPolygon& p = c.polygons[c.refs[size_t(n.firstRef) + i]];
            if (c.materials[p.material].contents & s.contents) tracePolygon(c, p, s);
        }
        if (n.axis >= 0) split<kAny>(s, n.axis, n.dist, now.from(), now.to(), [&](int side, float t0, float t1) { stack.push({n.child[side], t0, t1}); });
    }
}

template <bool kAny>
bool trace(const BcmModel& world, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit, float nearer = 1) {
    hit = TraceHit{};
    hit.fraction = nearer;
    hit.position = b;
    if (!isFinite(a) || !isFinite(b)) return false;
    Segment s(a, b - a, contents, kAny, &hit);
    auto chunk = [&](size_t i, float from, float to) {
        if (i < world.chunks.size() && clip(s, world.chunks[i].bounds, hit.fraction)) traceChunk<kAny>(world.chunks[i], s, from, to);
    };
    if (world.tree.empty()) {
        for (size_t i = 0; i < world.chunks.size() && !s.done(); ++i) chunk(i, 0, 1);
    } else {
        Pending<Stretch<int32_t, kAny>> nodes;
        nodes.push({0, 0, 1});
        for (size_t visits = 0; !nodes.empty() && visits <= 2 * world.tree.size() && !s.done(); ++visits) {
            const Stretch<int32_t, kAny> now = nodes.pop();
            const int32_t n = now.node;
            const float from = now.from(), to = now.to();
            if (n < 0) {
                chunk(size_t(-1 - int64_t(n)), from, to);
                continue;
            }
            const BcmTreeNode& node = world.tree[size_t(n)];
            if (node.axis == BcmTreeNode::kBoth) nodes.push({node.child[0], from, to}), nodes.push({node.child[1], from, to});
            else split<kAny>(s, int(node.axis), node.dist, from, to, [&](int side, float t0, float t1) { nodes.push({node.child[side], t0, t1}); });
        }
    }
    if (s.found) hit.position = a + s.d * hit.fraction;
    return s.found;
}

}  // namespace

bool traceSegment(const BcmModel& world, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit) {
    return trace<false>(world, a, b, contents, hit);
}

bool traceSegment(const BcmModel& world, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit, float nearer) {
    return trace<false>(world, a, b, contents, hit, nearer);
}

// Nodes and polygons are gone through in the order in which trace() does, as of two at the same distance the first counts.
void gather(const BcmModel& world, const Aabb& box, uint32_t contents, NearPolygons& out) {
    out.list.clear(), out.contents = 0;
    const auto meets = [&](const auto& b) {
        for (int i = 0; i < 3; ++i)
            if (!(box.min[i] <= float(b.max[i]) + kPad && box.max[i] >= float(b.min[i]) - kPad)) return false;
        return true;
    };
    const auto sides = [&](int axis, float dist, auto&& visit) {
        if (box.max[axis] >= dist - kPad) visit(0);
        if (box.min[axis] <= dist + kPad) visit(1);
    };
    const auto chunk = [&](size_t which) {
        if (which >= world.chunks.size() || !meets(world.chunks[which].bounds)) return;
        const BcmChunk& c = world.chunks[which];
        if (c.nodes.empty()) return;
        Pending<uint16_t> stack;
        stack.push(0);
        for (size_t visits = 0; !stack.empty() && visits < c.nodes.size(); ++visits) {
            const BcmNode& n = c.nodes[stack.pop()];
            for (unsigned i = 0; i < n.numPolygons; ++i) {
                const BcmPolygon& p = c.polygons[c.refs[size_t(n.firstRef) + i]];
                if (const uint32_t is = c.materials[p.material].contents; is & contents && meets(p)) out.list.push_back({&c, &p}), out.contents |= is;
            }
            if (n.axis >= 0) sides(n.axis, n.dist, [&](int side) { stack.push(n.child[side]); });
        }
    };
    if (world.tree.empty()) {
        for (size_t i = 0; i < world.chunks.size(); ++i) chunk(i);
        return;
    }
    Pending<int32_t> nodes;
    nodes.push(0);
    for (size_t visits = 0; !nodes.empty() && visits <= 2 * world.tree.size(); ++visits) {
        const int32_t n = nodes.pop();
        if (n < 0) {
            chunk(size_t(-1 - int64_t(n)));
            continue;
        }
        const BcmTreeNode& node = world.tree[size_t(n)];
        if (node.axis == BcmTreeNode::kBoth) nodes.push(node.child[0]), nodes.push(node.child[1]);
        else sides(int(node.axis), node.dist, [&](int side) { nodes.push(node.child[side]); });
    }
}

bool traceSegment(const NearPolygons& world, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit) {
    hit = TraceHit{};
    hit.position = b;
    if (!(world.contents & contents) || !isFinite(a) || !isFinite(b)) return false;
    Segment s(a, b - a, contents, false, &hit);
    for (const auto& [c, p] : world.list)
        if (c->materials[p->material].contents & contents) tracePolygon(*c, *p, s);
    if (s.found) hit.position = a + s.d * hit.fraction;
    return s.found;
}

bool lineOfSight(const BcmModel& world, Vec3 eye, Vec3 target, uint32_t contents) {
    TraceHit hit;
    return !trace<true>(world, eye, target, contents, hit);
}

}  // namespace rage
