#include "engine/core/bvh.h"

#include <algorithm>

namespace rage {

void TriangleBvh::build(std::vector<Vec3> vertices, std::vector<uint32_t> indices) {
    vertices_ = std::move(vertices);
    nodes_.clear();
    indices_.clear();

    // Moved about themselves, not numbers of them: each half is read from one end to the other, again and again.
    struct Item {
        Aabb box;
        uint32_t source;
    };
    std::vector<Item> items;
    struct Bounds {
        Aabb box, centers;
        void add(const Aabb& b) { box.add(b), centers.add(b.center()); }
        void add(const Bounds& b) { box.add(b.box), centers.add(b.centers); }
    } all;
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
        size_t n = vertices_.size();
        if (a >= n || b >= n || c >= n) continue;
        Vec3 va = vertices_[a], vb = vertices_[b], vc = vertices_[c];
        if (!isFinite(va) || !isFinite(vb) || !isFinite(vc)) continue;
        if (!(lengthSq(cross(vb - va, vc - va)) > 0)) continue;
        Aabb box;
        box.add(va), box.add(vb), box.add(vc);
        items.push_back({box, uint32_t(i)});
        all.add(box);
    }
    if (items.empty()) return;

    struct Work {
        uint32_t node, first, count;
        int depth;
        Bounds bounds;
    };
    std::vector<Work> work{{0, 0, uint32_t(items.size()), 0, all}};
    nodes_.reserve(items.size());
    nodes_.emplace_back();
    constexpr int kBins = 12;
    constexpr uint32_t kLeaf = 4;

    while (!work.empty()) {
        Work w = work.back();
        work.pop_back();
        const Aabb& centers = w.bounds.centers;
        nodes_[w.node].box = w.bounds.box;
        auto leaf = [&] { nodes_[w.node].first = w.first, nodes_[w.node].count = w.count; };
        if (w.count <= kLeaf || w.depth >= kMaxDepth - 2) {
            leaf();
            continue;
        }

        Vec3 size = centers.max - centers.min;
        int axis = size.x > size.y ? (size.x > size.z ? 0 : 2) : (size.y > size.z ? 1 : 2);
        uint32_t mid = w.first + w.count / 2;
        const auto begin = items.begin() + w.first, end = begin + w.count;
        Bounds sides[2];
        bool split = false;
        // Past half the depth limit fall back to median splits, which bound the depth.
        if (size[axis] > 0 && w.depth < kMaxDepth / 2) {
            struct Bin {
                Bounds bounds;
                uint32_t count = 0;
            } bins[kBins];
            float scale = kBins / size[axis];
            auto binOf = [&](Vec3 center) { return std::min(kBins - 1, int((center[axis] - centers.min[axis]) * scale)); };
            for (auto it = begin; it != end; ++it) {
                Bin& b = bins[binOf(it->box.center())];
                b.bounds.add(it->box);
                ++b.count;
            }
            auto area = [](const Aabb& b) {
                Vec3 d = b.max - b.min;
                return b.valid() ? d.x * d.y + d.y * d.z + d.z * d.x : 0.0f;
            };
            float rightCost[kBins] = {};
            struct {
                Aabb box;
                uint32_t count = 0;
            } acc;
            for (int i = kBins - 1; i > 0; --i) {
                acc.box.add(bins[i].bounds.box), acc.count += bins[i].count;
                rightCost[i] = area(acc.box) * acc.count;
            }
            acc = {};
            float best = FLT_MAX;
            int bestBin = -1;
            for (int i = 0; i < kBins - 1; ++i) {
                acc.box.add(bins[i].bounds.box), acc.count += bins[i].count;
                float cost = area(acc.box) * acc.count + rightCost[i + 1];
                if (acc.count && acc.count < w.count && cost < best) best = cost, bestBin = i;
            }
            if (bestBin >= 0) {
                auto it = std::partition(begin, end, [&](const Item& t) { return binOf(t.box.center()) <= bestBin; });
                mid = uint32_t(it - items.begin());
                for (int i = 0; i < kBins; ++i)
                    if (bins[i].count) sides[i > bestBin].add(bins[i].bounds);
                split = true;
            }
        }
        if (!split) {
            std::nth_element(begin, items.begin() + mid, end, [&](const Item& a, const Item& b) { return a.box.center()[axis] < b.box.center()[axis]; });
            for (uint32_t i = 0; i < w.count; ++i) sides[w.first + i >= mid].add(begin[i].box);
        }
        uint32_t child = uint32_t(nodes_.size());
        nodes_.emplace_back();
        nodes_.emplace_back();
        nodes_[w.node].first = child;
        nodes_[w.node].count = 0;
        work.push_back({child, w.first, mid - w.first, w.depth + 1, sides[0]});
        work.push_back({child + 1, mid, w.first + w.count - mid, w.depth + 1, sides[1]});
    }

    indices_.resize(items.size() * 3);
    for (size_t i = 0; i < items.size(); ++i)
        for (int k = 0; k < 3; ++k) indices_[i * 3 + k] = indices[items[i].source + k];
    nodes_.shrink_to_fit(), vertices_.shrink_to_fit();
}

bool TriangleBvh::raycast(Vec3 o, Vec3 d, float maxDistance, RayHit* hit) const {
    if (nodes_.empty()) return false;
    Vec3 inv{1.0f / d.x, 1.0f / d.y, 1.0f / d.z};
    float best = maxDistance;
    bool found = false;
    auto entry = [&](const Aabb& b) {
        float t0 = 0, t1 = best;
        for (int a = 0; a < 3; ++a) {
            if (d[a] == 0) {
                if (o[a] < b.min[a] || o[a] > b.max[a]) return FLT_MAX;
                continue;
            }
            float n = (b.min[a] - o[a]) * inv[a], f = (b.max[a] - o[a]) * inv[a];
            if (n > f) std::swap(n, f);
            t0 = std::max(t0, n), t1 = std::min(t1, f * 1.0000004f);
        }
        return t0 <= t1 ? t0 : FLT_MAX;
    };
    uint32_t stack[kMaxDepth + 1];
    int top = 0;
    stack[top++] = 0;
    while (top) {
        const Node& n = nodes_[stack[--top]];
        if (entry(n.box) > best) continue;
        if (!n.count) {
            uint32_t a = n.first, b = n.first + 1;
            if (entry(nodes_[a].box) < entry(nodes_[b].box)) std::swap(a, b);
            stack[top++] = a, stack[top++] = b;  // nearer child is popped first
            continue;
        }
        for (uint32_t i = n.first; i < n.first + n.count; ++i) {
            Vec3 v[3];
            triangle(i, v);
            Vec3 e1 = v[1] - v[0], e2 = v[2] - v[0], p = cross(d, e2);
            float det = dot(e1, p);
            if (det == 0) continue;
            float id = 1.0f / det;
            Vec3 s = o - v[0];
            float u = dot(s, p) * id;
            if (!(u >= 0 && u <= 1)) continue;
            Vec3 q = cross(s, e1);
            float w = dot(d, q) * id;
            if (!(w >= 0 && u + w <= 1)) continue;
            float t = dot(e2, q) * id;
            if (t < 0 || t > best || (found && t == best)) continue;
            best = t, found = true;
            if (hit) hit->distance = t, hit->triangle = i, hit->normal = normalize(cross(e1, e2));
        }
    }
    return found;
}

}  // namespace rage
