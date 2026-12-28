// What to draw, without the vertex data: renderers can drop a Scene's bulk after uploading it
// and keep these for culling and ordering.
#pragma once
#include <vector>

#include "engine/scene/scene.h"

namespace rage {

struct DrawItem {
    uint32_t mesh, submesh, material, instance;
    uint32_t firstIndex, indexCount;
    Aabb bounds;    // world space
    bool mirrored;  // the transform flips the winding: clockwise triangles face the viewer
    float nearDistance, drawDistance;
    bool sky;       // behind all others
    float farFrom(Vec3 eye) const { return sky ? 1e30f : length(bounds.center() - eye); }  // for the order of blended ones
};

struct VisibleSet {
    // Item indices. Opaque and masked items are grouped by material then mesh, so equal
    // neighbours can be instanced. Blended items run far to near.
    std::vector<uint32_t> solid, blended;
};

inline float distanceTo(const Aabb& b, Vec3 p) { return length(vmin(vmax(p, b.min), b.max) - p); }

// Scene::instances.
class DrawList {
public:
    void build(const Scene& scene);
    // Things that look smaller than `minSize` (radius divided by distance) are left out.
    void cull(const Mat4& viewProjection, Vec3 eye, VisibleSet& out, float minSize = 0) const;
    const std::vector<DrawItem>& items() const { return items_; }
    const std::vector<Glow>& glows() const { return glows_; }  // in world space
    // True if two items differ only by instance (and may share one instanced draw call).
    bool sameDraw(uint32_t a, uint32_t b) const {
        const DrawItem &x = items_[a], &y = items_[b];
        return x.mesh == y.mesh && x.submesh == y.submesh && x.mirrored == y.mirrored;
    }

private:
    std::vector<DrawItem> items_;
    std::vector<Glow> glows_;
    size_t solidCount_ = 0;  // solid items come first
};

struct DynamicDraw {
    uint32_t mesh, material, instance;  // instance: index into world, then on into viewModel
    uint32_t firstIndex, indexCount;
    bool mirrored;
    bool skinned;    // the instance's palette is valid and covers every joint the mesh uses
    float distance;  // from the eye to the middle
    bool wounds = false;  // only a part of it shows: engine/render/wounds.h
};

// The draws of a DynamicFrame. Instances with a bad mesh number are ignored, those with too short a palette
// are shown in their bind pose.
class DynamicDraws {
public:
    void build(const Scene& scene);  // remembers the shape of every mesh
    void cull(const DynamicFrame& frame, const Mat4& viewProjection, Vec3 eye);
    void leaveOut(uint32_t instance) { --instances, middles[instance] = {}; }  // the caller removes its draws

    std::vector<DynamicDraw> solid, blended;          // blended: far to near
    std::vector<DynamicDraw> viewSolid, viewBlended;  // view models, not culled
    std::vector<Glow> glows;                          // in world space, not culled
    size_t instances = 0;                             // visible ones, view models included
    std::vector<Vec3> middles;                        // by DynamicDraw::instance; only set for visible ones
    std::vector<Aabb> boxes;                          // the same, in world space
    bool showWounds = true;                           // a renderer that cannot leaves all of them out

    static const DynamicInstance& instance(const DynamicFrame& f, uint32_t i) {
        return i < f.world.size() ? f.world[i] : f.viewModel[i - f.world.size()];
    }
    // World bounds in the instance's current pose. Invalid for a mesh without triangles.
    Aabb bounds(const DynamicFrame& frame, const DynamicInstance& instance) const;

private:
    struct Shape {
        std::vector<Submesh> submeshes;
        Aabb bounds;
        std::vector<Aabb> joints;  // of the vertices each joint moves
        std::vector<Glow> glows;
    };
    bool posed(const DynamicFrame& frame, const DynamicInstance& instance) const;
    std::vector<Shape> shapes_;
    std::vector<AlphaMode> modes_;  // by material
    std::vector<bool> virtual_;     // the same
};

// Static and dynamic blended draws in one order, far to near.
struct BlendedDraw {
    float distance;
    bool dynamic;
    uint32_t index;  // into DrawList::items() or DynamicDraws::blended
};
void mergeBlended(const DrawList& list, const VisibleSet& visible, const DynamicDraws* dynamic, Vec3 eye,
                  std::vector<BlendedDraw>& out);

// What the view model shares with the world is the depth buffer: the world gets the part below this value,
// view models the part above it. (Depth is reversed; nearer is larger.)
constexpr float kViewModelDepth = 0.95f;
// DrawList::cull's minSize for pictures of ordinary size: about one and a half pixels on a phone.
constexpr float kMinDrawSize = 0.0015f;

}  // namespace rage
