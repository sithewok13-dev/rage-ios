// What to draw, without the vertex data: renderers can drop a Scene's bulk after uploading it
// and keep one of these for culling and ordering.
#pragma once
#include <vector>

#include "engine/scene/scene.h"

namespace rage {

struct DrawItem {
    uint32_t mesh, submesh, material, instance;
    uint32_t firstIndex, indexCount;
    Aabb bounds;    // world space
    bool mirrored;  // the transform flips the winding: clockwise triangles face the viewer
};

struct VisibleSet {
    // Item indices. Opaque and masked items are grouped by material then mesh, so equal
    // neighbours can be instanced. Blended items run far to near.
    std::vector<uint32_t> solid, blended;
};

class DrawList {
public:
    void build(const Scene& scene);
    void cull(const Mat4& viewProjection, Vec3 eye, VisibleSet& out) const;
    const std::vector<DrawItem>& items() const { return items_; }
    // True if two items differ only by instance (and may share one instanced draw call).
    bool sameDraw(uint32_t a, uint32_t b) const {
        const DrawItem &x = items_[a], &y = items_[b];
        return x.mesh == y.mesh && x.submesh == y.submesh && x.mirrored == y.mirrored;
    }

private:
    std::vector<DrawItem> items_;
    size_t solidCount_ = 0;  // solid items come first
};

}  // namespace rage
