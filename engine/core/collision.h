// Vertical capsule against a static triangle world.
#pragma once
#include "engine/core/bvh.h"

namespace rage {

struct Capsule {
    float radius = 0.35f;
    float height = 1.8f;  // total, including both caps; must be >= 2 * radius
};

struct Contact {
    Vec3 normal;      // from the surface towards the capsule
    Vec3 faceNormal;  // plane normal of the triangle, on the capsule's side
    float depth = 0;  // penetration; > 0 when overlapping
};

// Closest points between segment pq and triangle abc. Returns the squared distance.
float closestSegmentTriangle(Vec3 p, Vec3 q, Vec3 a, Vec3 b, Vec3 c, Vec3& onSegment, Vec3& onTriangle);

// `feet` is the lowest point of the capsule. Finds the deepest contact deeper than `tolerance`.
bool deepestContact(const TriangleBvh& world, const Capsule& c, Vec3 feet, float tolerance, Contact& out);
bool deepestContact(const NearTriangles& world, const Capsule& c, Vec3 feet, float tolerance, Contact& out);

// True if some triangle within `reach` of the capsule can be stood on (face normal z >= minZ,
// touching the lower part of the capsule).
bool hasWalkableSupport(const TriangleBvh& world, const Capsule& c, Vec3 feet, float reach, float minZ);

}  // namespace rage
