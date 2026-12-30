// Bounding volume hierarchy over a static triangle soup.
#pragma once
#include <vector>

#include "engine/core/math.h"

namespace rage {

struct RayHit {
    float distance = 0;
    uint32_t triangle = 0;
    Vec3 normal;  // unit face normal, from the triangle's winding
};

class TriangleBvh {
public:
    // Takes ownership of the data. Triangles that are degenerate or index out of range are dropped.
    void build(std::vector<Vec3> vertices, std::vector<uint32_t> indices);

    bool empty() const { return nodes_.empty(); }
    size_t triangleCount() const { return indices_.size() / 3; }
    size_t nodeCount() const { return nodes_.size(); }
    Aabb bounds() const { return empty() ? Aabb{} : nodes_[0].box; }
    void triangle(uint32_t i, Vec3 out[3]) const {
        for (int k = 0; k < 3; ++k) out[k] = vertices_[indices_[size_t(i) * 3 + k]];
    }

    // Calls fn(triangleIndex) for each triangle whose own bounds overlap `box`.
    template <class Fn>
    void query(const Aabb& box, Fn&& fn) const {
        if (nodes_.empty()) return;
        uint32_t stack[kMaxDepth + 1];
        int top = 0;
        stack[top++] = 0;
        while (top) {
            const Node& n = nodes_[stack[--top]];
            if (!n.box.overlaps(box)) continue;
            if (n.count) {
                for (uint32_t i = n.first; i < n.first + n.count; ++i) {
                    Vec3 v[3];
                    triangle(i, v);
                    Aabb b;
                    b.add(v[0]), b.add(v[1]), b.add(v[2]);
                    if (b.overlaps(box)) fn(i);
                }
            } else {
                stack[top++] = n.first;
                stack[top++] = n.first + 1;
            }
        }
    }

    // Nearest hit along a unit direction; both sides of a triangle count.
    bool raycast(Vec3 origin, Vec3 dir, float maxDistance, RayHit* hit = nullptr) const;

private:
    static constexpr int kMaxDepth = 64;
    struct Node {
        Aabb box;
        uint32_t first = 0;  // first triangle (leaf) or left child; the right child follows it
        uint32_t count = 0;  // 0 for inner nodes
    };
    std::vector<Vec3> vertices_;
    std::vector<uint32_t> indices_;
    std::vector<Node> nodes_;
};

// The triangles of one that reach into a box, for many questions about the same place. Within the box the answers are the
// very same, and in the same order.
class NearTriangles {
public:
    void gather(const TriangleBvh& world, const Aabb& box) {
        list_.clear();
        world.query(box, [&](uint32_t i) {
            Triangle& t = list_.emplace_back();
            world.triangle(i, t.v);
            for (const Vec3& v : t.v) t.box.add(v);
        });
    }
    void triangle(uint32_t i, Vec3 out[3]) const {
        for (int k = 0; k < 3; ++k) out[k] = list_[i].v[k];
    }
    template <class Fn>
    void query(const Aabb& box, Fn&& fn) const {
        for (size_t i = 0; i < list_.size(); ++i)
            if (list_[i].box.overlaps(box)) fn(uint32_t(i));
    }

private:
    struct Triangle {
        Vec3 v[3];
        Aabb box;
    };
    std::vector<Triangle> list_;
};

}  // namespace rage
