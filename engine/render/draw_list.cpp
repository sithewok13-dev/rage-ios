#include "engine/render/draw_list.h"

#include <cmath>
#include <tuple>

#include "engine/render/look.h"

namespace rage {
namespace {

Mat4 toMat4(const PaletteMatrix& p) {
    Mat4 m;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) m.at(r, c) = p.m[r * 4 + c];
    return m;
}

}  // namespace

namespace {

Glow placed(Glow g, const Mat4& m) {
    g.from = transformPoint(m, g.from), g.to = transformPoint(m, g.to);
    g.half *= std::cbrt(std::fabs(normalMatrix(m).determinant));
    return g;
}

}  // namespace

void DrawList::build(const Scene& s) {
    items_.clear(), glows_.clear();
    for (uint32_t i = 0; i < s.instances.size(); ++i) {
        const Instance& inst = s.instances[i];
        const Mesh& m = s.meshes[inst.mesh];
        for (const Glow& g : m.glows) glows_.push_back(placed(g, inst.transform));
        bool mirrored = normalMatrix(inst.transform).determinant < 0;
        for (uint32_t k = 0; k < m.submeshes.size(); ++k) {
            const Submesh& u = m.submeshes[k];
            if (!u.indexCount) continue;
            Aabb bounds = u.bounds;
            if (const float by = s.materials[u.material].sways; by > 0) bounds.min = bounds.min - Vec3{by, by, 0}, bounds.max = bounds.max + Vec3{by, by, 0};
            items_.push_back({inst.mesh, k, u.material, i, u.firstIndex, u.indexCount,
                              transformAabb(inst.transform, bounds), mirrored, u.nearDistance, u.drawDistance, s.materials[u.material].sky});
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

void DrawList::cull(const Mat4& vp, Vec3 eye, VisibleSet& out, float minSize) const {
    Frustum f = Frustum::fromViewProjection(vp);
    out.solid.clear();
    out.blended.clear();
    for (uint32_t i = 0; i < items_.size(); ++i) {
        const DrawItem& d = items_[i];
        if (!f.intersects(d.bounds)) continue;
        if (d.nearDistance > 0 || d.drawDistance > 0 || minSize > 0) {
            const float distance = distanceTo(d.bounds, eye);
            if (distance < d.nearDistance || (d.drawDistance > 0 && distance >= d.drawDistance)) continue;
            if (length(d.bounds.extent()) < distance * minSize) continue;
        }
        (i < solidCount_ ? out.solid : out.blended).push_back(i);
    }
    std::sort(out.blended.begin(), out.blended.end(), [&](uint32_t a, uint32_t b) {
        const float da = items_[a].farFrom(eye), db = items_[b].farFrom(eye);
        return da != db ? da > db : a < b;
    });
}

void DynamicDraws::build(const Scene& s) {
    shapes_.assign(s.meshes.size(), {});
    for (size_t i = 0; i < s.meshes.size(); ++i) {
        const Mesh& m = s.meshes[i];
        Shape& shape = shapes_[i];
        shape.submeshes = m.submeshes, shape.glows = m.glows;
        for (const Submesh& u : m.submeshes)
            if (u.indexCount) shape.bounds.add(u.bounds);
        for (size_t v = 0; v < m.skin.size(); ++v)
            for (int k = 0; k < 4; ++k) {
                if (!m.skin[v].weights[k]) continue;
                const size_t j = m.skin[v].joints[k];
                if (j >= shape.joints.size()) shape.joints.resize(j + 1);
                shape.joints[j].add(m.vertices[v].position);
            }
    }
    modes_.clear(), virtual_.clear();
    for (const Material& m : s.materials) modes_.push_back(m.alphaMode), virtual_.push_back(m.virtualTexture != kNone);
}

bool DynamicDraws::posed(const DynamicFrame& f, const DynamicInstance& i) const {
    const Shape& shape = shapes_[i.mesh];
    return !shape.joints.empty() && i.jointCount >= shape.joints.size() && i.firstJoint <= f.joints.size() &&
           i.jointCount <= f.joints.size() - i.firstJoint;
}

Aabb DynamicDraws::bounds(const DynamicFrame& f, const DynamicInstance& i) const {
    if (i.mesh >= shapes_.size()) return {};
    const Shape& shape = shapes_[i.mesh];
    if (!posed(f, i)) return transformAabb(i.transform, shape.bounds);
    // A blend of joints lies between what the joints would do alone.
    Aabb b;
    for (size_t j = 0; j < shape.joints.size(); ++j)
        if (shape.joints[j].valid()) b.add(transformAabb(toMat4(f.joints[i.firstJoint + j]), shape.joints[j]));
    return transformAabb(i.transform, b);
}

void DynamicDraws::cull(const DynamicFrame& f, const Mat4& vp, Vec3 eye) {
    solid.clear(), blended.clear(), viewSolid.clear(), viewBlended.clear(), glows.clear();
    instances = 0;
    middles.assign(f.world.size() + f.viewModel.size(), {});
    boxes.assign(middles.size(), {});
    const Frustum frustum = Frustum::fromViewProjection(vp);
    for (uint32_t n = 0; n < f.world.size() + f.viewModel.size(); ++n) {
        const DynamicInstance& i = instance(f, n);
        const bool view = n >= f.world.size();
        const bool hurt = showWounds && i.mesh < shapes_.size() && posed(f, i) && i.woundCount && i.woundCount <= kMostWounds && i.firstWound <= f.wounds.size() && i.woundCount <= f.wounds.size() - i.firstWound;
        if (i.wounded && !hurt) continue;
        if (!view && i.mesh < shapes_.size())
            for (Glow g : shapes_[i.mesh].glows) {
                const Vec4 c = screenColor(i.tint);
                g.color = {g.color.x * c.x, g.color.y * c.y, g.color.z * c.z, g.color.w * c.w};
                glows.push_back(placed(g, i.transform));
            }
        const Aabb box = bounds(f, i);
        if (!box.valid() || !isFinite(box.min) || !isFinite(box.max) || (!view && !frustum.intersects(box))) continue;
        ++instances;
        middles[n] = box.center(), boxes[n] = box;
        const bool mirrored = normalMatrix(i.transform).determinant < 0, skinned = posed(f, i);
        const float distance = length(box.center() - eye);
        const size_t firsts[2] = {(view ? viewSolid : solid).size(), (view ? viewBlended : blended).size()};
        for (const Submesh& u : shapes_[i.mesh].submeshes) {
            if (i.hidden >> (u.part & 63) & 1) continue;
            if (!u.indexCount || u.nearDistance > 0) continue;
            const bool blend = modes_[u.material] == AlphaMode::Blend, parted = hurt && !blend && virtual_[u.material];
            if (i.wounded && !parted) continue;
            std::vector<DynamicDraw>& list = view ? (blend ? viewBlended : viewSolid) : (blend ? blended : solid);
            // Pieces that can come off are drawn along with the rest as long as they are on.
            if (list.size() > firsts[blend] && list.back().material == u.material && list.back().wounds == parted && list.back().firstIndex + list.back().indexCount == u.firstIndex) {
                list.back().indexCount += u.indexCount;
                continue;
            }
            list.push_back({i.mesh, u.material, n, u.firstIndex, u.indexCount, mirrored, skinned, distance, parted});
        }
    }
    std::stable_sort(solid.begin(), solid.end(), [](const DynamicDraw& a, const DynamicDraw& b) { return a.material < b.material; });
    std::stable_sort(blended.begin(), blended.end(), [](const DynamicDraw& a, const DynamicDraw& b) { return a.distance > b.distance; });
}

void mergeBlended(const DrawList& list, const VisibleSet& visible, const DynamicDraws* dynamic, Vec3 eye,
                  std::vector<BlendedDraw>& out) {
    out.clear();
    for (uint32_t i : visible.blended) out.push_back({list.items()[i].farFrom(eye), false, i});
    if (!dynamic || dynamic->blended.empty()) return;
    for (uint32_t i = 0; i < dynamic->blended.size(); ++i) out.push_back({dynamic->blended[i].distance, true, i});
    std::stable_sort(out.begin(), out.end(), [](const BlendedDraw& a, const BlendedDraw& b) { return a.distance > b.distance; });
}

}  // namespace rage
