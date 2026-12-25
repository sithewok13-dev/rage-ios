#include "engine/render/draw_list.h"

#include <tuple>

namespace rage {

void DrawList::build(const Scene& s) {
    items_.clear();
    for (uint32_t i = 0; i < s.instances.size(); ++i) {
        const Instance& inst = s.instances[i];
        const Mesh& m = s.meshes[inst.mesh];
        bool mirrored = normalMatrix(inst.transform).determinant < 0;
        for (uint32_t k = 0; k < m.submeshes.size(); ++k) {
            const Submesh& u = m.submeshes[k];
            if (!u.indexCount) continue;
            items_.push_back({inst.mesh, k, u.material, i, u.firstIndex, u.indexCount,
                              transformAabb(inst.transform, u.bounds), mirrored});
        }
    }
    auto key = [&](const DrawItem& d) {
        const Material& m = s.materials[d.material];
        return std::make_tuple(int(m.alphaMode), m.twoSided, d.mirrored, d.material, d.mesh, d.submesh, d.instance);
    };
    std::sort(items_.begin(), items_.end(), [&](const DrawItem& a, const DrawItem& b) { return key(a) < key(b); });
    solidCount_ = 0;
    while (solidCount_ < items_.size() &&
           s.materials[items_[solidCount_].material].alphaMode != AlphaMode::Blend)
        ++solidCount_;
}

void DrawList::cull(const Mat4& vp, Vec3 eye, VisibleSet& out) const {
    Frustum f = Frustum::fromViewProjection(vp);
    out.solid.clear();
    out.blended.clear();
    for (uint32_t i = 0; i < items_.size(); ++i)
        if (f.intersects(items_[i].bounds)) (i < solidCount_ ? out.solid : out.blended).push_back(i);
    std::sort(out.blended.begin(), out.blended.end(), [&](uint32_t a, uint32_t b) {
        float da = lengthSq(items_[a].bounds.center() - eye), db = lengthSq(items_[b].bounds.center() - eye);
        return da != db ? da > db : a < b;
    });
}

}  // namespace rage
