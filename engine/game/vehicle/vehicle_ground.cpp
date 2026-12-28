#include "engine/game/vehicle/vehicle_ground.h"

#include "engine/core/collision.h"

namespace rage::game {
namespace {

constexpr float kPad = 1;  // stored bounds are rounded and sometimes a little small

template <class Bounds>
bool near(const Bounds& b, Vec3 c, float r) {
    for (int i = 0; i < 3; ++i)
        if (c[i] + r < float(b.min[i]) - kPad || c[i] - r > float(b.max[i]) + kPad) return false;
    return true;
}

// One polygon, convex and with its corners anticlockwise seen from outside.
void touch(const BcmChunk& c, const BcmPolygon& p, Vec3 centre, float radius, std::vector<SphereContact>& out) {
    if (p.numEdges < 3) return;
    auto corner = [&](unsigned i) {
        const BcmVertex& v = c.vertices[c.polygonVertex(p, i)];
        return Vec3{v.x, v.y, v.z} - centre;
    };
    const Vec3 first = corner(0);
    Vec3 area, previous = corner(1);
    for (unsigned i = 2; i < p.numEdges; ++i) {
        const Vec3 v = corner(i);
        area += cross(previous - first, v - first);
        previous = v;
    }
    const Vec3 n = normalize(area);
    if (lengthSq(n) < 0.5f) return;
    const float side = -dot(n, first);  // of the centre: above 0 is outside
    if (side > radius || side < -radius) return;
    const Vec3 foot = n * -side;
    bool inside = true;
    float best = FLT_MAX;
    Vec3 closest;
    Vec3 a = corner(p.numEdges - 1u);
    for (unsigned i = 0; i < p.numEdges; ++i) {
        const Vec3 b = corner(i), e = b - a;
        if (dot(cross(e, foot - a), n) < 0) inside = false;
        const float l = lengthSq(e);
        const Vec3 q = a + e * (l > 0 ? clampf(-dot(a, e) / l, 0, 1) : 0);
        if (const float d = lengthSq(q); d < best) best = d, closest = q;
        a = b;
    }
    SphereContact k;
    k.surfaceType = c.materials[p.material].surfaceType;
    k.vehiclesOnly = !(c.materials[p.material].contents & kContentsSolid);
    if (inside) {
        k.point = centre + foot, k.normal = n, k.depth = radius - side;
    } else {
        // Past an edge, only what is in front counts: from behind another face of the same solid takes over.
        if (side < 0 || best >= radius * radius) return;
        const float d = std::sqrt(best);
        k.point = centre + closest;
        k.normal = d > 1e-3f ? closest * (-1 / d) : n;
        k.depth = radius - d;
    }
    out.push_back(k);
}

void touch(const BcmChunk& c, Vec3 centre, float radius, uint32_t contents, std::vector<SphereContact>& out) {
    bool relevant = false;
    for (const BcmMaterial& m : c.materials) relevant |= (m.contents & contents) != 0;
    if (!relevant || c.nodes.empty()) return;
    uint16_t stack[128];
    int top = 0;
    stack[top++] = 0;
    for (size_t visits = 0; top > 0 && visits < c.nodes.size(); ++visits) {
        const BcmNode& n = c.nodes[stack[--top]];
        for (unsigned i = 0; i < n.numPolygons; ++i) {
            const BcmPolygon& p = c.polygons[c.refs[size_t(n.firstRef) + i]];
            if (c.materials[p.material].contents & contents && near(p, centre, radius)) touch(c, p, centre, radius, out);
        }
        if (n.axis < 0 || top > 126) continue;
        if (centre[n.axis] + radius + kPad > n.dist) stack[top++] = n.child[0];
        if (centre[n.axis] - radius - kPad <= n.dist) stack[top++] = n.child[1];
    }
}

}  // namespace

Aabb VehicleGround::bounds() const {
    const BcmBounds& b = world_->bounds;
    return {{b.min[0], b.min[1], b.min[2]}, {b.max[0], b.max[1], b.max[2]}};
}

bool VehicleGround::trace(Vec3 a, Vec3 b, TraceHit& hit, uint32_t contents) const {
    bool found = traceSegment(*world_, a, b, contents, hit);
    if (found && comesOut && !(hit.contents & kContentsSolid) && contents & kContentsSolid && dot(hit.normal, b - a) > 0) found = traceSegment(*world_, a, b, kContentsSolid, hit);
    if (placed.empty()) return found;
    Aabb box;
    box.add(a), box.add(b);
    const float whole = length(b - a);
    if (!(whole > 0)) return found;
    for (const Placed& p : placed) {
        if (!p.mesh || !p.box.overlaps(box)) continue;
        RayHit r;
        if (!p.mesh->raycast(p.axis.toLocal(a - p.origin), normalize(p.axis.toLocal(b - a)), whole * hit.fraction, &r)) continue;
        found = true;
        hit = TraceHit();
        hit.fraction = r.distance / whole;
        hit.position = a + (b - a) * hit.fraction;
        hit.normal = p.axis.toWorld(r.normal);
        hit.contents = kContentsSolid;
        hit.surfaceType = 1;
    }
    return found;
}

size_t VehicleGround::contacts(Vec3 centre, float radius, std::vector<SphereContact>& out, uint32_t contents) const {
    const size_t before = out.size();
    if (!isFinite(centre)) return 0;
    const BcmModel& w = *world_;
    auto chunk = [&](size_t i) {
        if (i < w.chunks.size() && near(w.chunks[i].bounds, centre, radius)) touch(w.chunks[i], centre, radius, contents, out);
    };
    if (w.tree.empty()) {
        for (size_t i = 0; i < w.chunks.size(); ++i) chunk(i);
    } else {
        int32_t stack[128];
        int top = 0;
        stack[top++] = 0;
        for (size_t visits = 0; top > 0 && visits <= 2 * w.tree.size(); ++visits) {
            const int32_t n = stack[--top];
            if (n < 0) {
                chunk(size_t(-1 - int64_t(n)));
                continue;
            }
            const BcmTreeNode& t = w.tree[size_t(n)];
            if (top > 126) continue;
            if (t.axis == BcmTreeNode::kBoth) {
                stack[top++] = t.child[0], stack[top++] = t.child[1];
                continue;
            }
            if (centre[int(t.axis)] + radius + kPad > t.dist) stack[top++] = t.child[0];
            if (centre[int(t.axis)] - radius - kPad <= t.dist) stack[top++] = t.child[1];
        }
    }
    const Vec3 r{radius, radius, radius};
    for (const Placed& p : placed) {
        if (!p.mesh || !p.box.overlaps({centre - r, centre + r})) continue;
        const Vec3 c = p.axis.toLocal(centre - p.origin);
        p.mesh->query({c - r, c + r}, [&](uint32_t i) {
            Vec3 v[3], s, t;
            p.mesh->triangle(i, v);
            const float d = std::sqrt(closestSegmentTriangle(c, c, v[0], v[1], v[2], s, t));
            if (d >= radius || d < 1e-4f) return;
            out.push_back({p.origin + p.axis.toWorld(t), p.axis.toWorld((c - t) * (1 / d)), radius - d, 1});
        });
    }
    return out.size() - before;
}

}  // namespace rage::game
