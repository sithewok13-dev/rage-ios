#include "engine/core/collision.h"

namespace rage {
namespace {

Vec3 closestOnTriangle(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    // Walk the Voronoi regions: vertices, then edges, then the face.
    Vec3 ab = b - a, ac = c - a, ap = p - a;
    float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    Vec3 bp = p - b;
    float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    Vec3 cp = p - c;
    float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    float va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0)
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    float k = 1.0f / (va + vb + vc);
    return a + ab * (vb * k) + ac * (vc * k);
}

float closestSegmentSegment(Vec3 p1, Vec3 q1, Vec3 p2, Vec3 q2, Vec3& c1, Vec3& c2) {
    Vec3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    float a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r), s = 0, t = 0;
    if (a > 0 && e > 0) {
        float c = dot(d1, r), b = dot(d1, d2), den = a * e - b * b;
        s = den > 1e-12f * a * e ? clampf((b * f - c * e) / den, 0, 1) : 0;
        t = (b * s + f) / e;
        if (t < 0) t = 0, s = clampf(-c / a, 0, 1);
        else if (t > 1) t = 1, s = clampf((b - c) / a, 0, 1);
    } else if (a > 0) {
        s = clampf(-dot(d1, r) / a, 0, 1);
    } else if (e > 0) {
        t = clampf(f / e, 0, 1);
    }
    c1 = p1 + d1 * s, c2 = p2 + d2 * t;
    return lengthSq(c1 - c2);
}

template <class World, class Fn>
void forEachNear(const World& world, const Capsule& c, Vec3 feet, float reach, Fn&& fn) {
    float r = c.radius + reach;
    Vec3 p = feet + Vec3{0, 0, c.radius}, q = feet + Vec3{0, 0, std::max(c.radius, c.height - c.radius)};
    Aabb box;
    box.min = p - Vec3{r, r, r}, box.max = q + Vec3{r, r, r};
    world.query(box, [&](uint32_t i) {
        Vec3 v[3], s, t;
        world.triangle(i, v);
        // Both ends well beyond the same side of the triangle's plane: most of what is in the box.
        const Vec3 n = cross(v[1] - v[0], v[2] - v[0]);
        const float below = dot(n, p - v[0]), above = dot(n, q - v[0]);
        if ((below > 0) == (above > 0) && std::min(below * below, above * above) > 1.02f * r * r * lengthSq(n)) return;
        float d2 = closestSegmentTriangle(p, q, v[0], v[1], v[2], s, t);
        if (d2 >= r * r) return;
        Vec3 face = normalize(n);
        if (dot(face, (p + q) * 0.5f - v[0]) < 0) face = -face;
        float d = std::sqrt(d2);
        Contact k;
        k.faceNormal = face;
        k.normal = d > 1e-5f * c.radius ? (s - t) * (1.0f / d) : face;
        k.depth = c.radius - d;
        fn(k);
    });
}

template <class World>
bool deepest(const World& world, const Capsule& c, Vec3 feet, float tolerance, Contact& out) {
    bool found = false;
    forEachNear(world, c, feet, 0, [&](const Contact& k) {
        if (k.depth > tolerance && (!found || k.depth > out.depth)) out = k, found = true;
    });
    return found;
}

}  // namespace

float closestSegmentTriangle(Vec3 p, Vec3 q, Vec3 a, Vec3 b, Vec3 c, Vec3& onSeg, Vec3& onTri) {
    Vec3 n = cross(b - a, c - a), d = q - p;
    float dn = dot(n, d);
    if (dn != 0) {
        float t = dot(n, a - p) / dn;
        if (t >= 0 && t <= 1) {
            Vec3 x = p + d * t;
            if (dot(n, cross(b - a, x - a)) >= 0 && dot(n, cross(c - b, x - b)) >= 0 &&
                dot(n, cross(a - c, x - c)) >= 0) {
                onSeg = onTri = x;
                return 0;
            }
        }
    }
    onSeg = p, onTri = closestOnTriangle(p, a, b, c);
    float best = lengthSq(onSeg - onTri);
    auto consider = [&](float d2, Vec3 s, Vec3 t) {
        if (d2 < best) best = d2, onSeg = s, onTri = t;
    };
    Vec3 t = closestOnTriangle(q, a, b, c), s;
    consider(lengthSq(q - t), q, t);
    const Vec3 e[4] = {a, b, c, a};
    for (int i = 0; i < 3; ++i) {
        float d2 = closestSegmentSegment(p, q, e[i], e[i + 1], s, t);
        consider(d2, s, t);
    }
    return best;
}

bool deepestContact(const TriangleBvh& world, const Capsule& c, Vec3 feet, float tolerance, Contact& out) { return deepest(world, c, feet, tolerance, out); }
bool deepestContact(const NearTriangles& world, const Capsule& c, Vec3 feet, float tolerance, Contact& out) { return deepest(world, c, feet, tolerance, out); }

bool hasWalkableSupport(const TriangleBvh& world, const Capsule& c, Vec3 feet, float reach, float minZ) {
    bool found = false;
    forEachNear(world, c, feet, reach,
                [&](const Contact& k) { found |= k.faceNormal.z >= minZ && k.normal.z > 0.1f; });
    return found;
}

}  // namespace rage
