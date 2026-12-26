#include "engine/game/play/static_solids.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>

#include "engine/core/math.h"
#include "engine/game/world/fields.h"

namespace rage::game {
namespace {

constexpr float kFar = 32000;  // what fits into a polygon's bounds

// Sorts the polygons of a chunk into a tree; those on both sides of a split stay with the node.
size_t sortPolygons(BcmChunk& c, std::vector<uint16_t> list, int depth) {
    constexpr size_t kFew = 8;
    const size_t self = c.nodes.size();
    c.nodes.emplace_back();
    std::vector<uint16_t> high, low, here;
    int axis = -1;
    float dist = 0;
    if (list.size() > kFew && depth < 12) {
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (const uint16_t i : list)
            for (int k = 0; k < 3; ++k) {
                const float m = 0.5f * (float(c.polygons[i].min[k]) + float(c.polygons[i].max[k]));
                lo[k] = std::min(lo[k], m), hi[k] = std::max(hi[k], m);
            }
        axis = 0;
        for (int k = 1; k < 3; ++k)
            if (hi[k] - lo[k] > hi[axis] - lo[axis]) axis = k;
        dist = 0.5f * (lo[axis] + hi[axis]);
        for (const uint16_t i : list) {
            const BcmPolygon& p = c.polygons[i];
            (float(p.min[axis]) > dist ? high : float(p.max[axis]) < dist ? low : here).push_back(i);
        }
        if (high.empty() || low.empty()) axis = -1;
    }
    if (axis < 0) here = std::move(list);
    c.nodes[self].firstRef = uint16_t(c.refs.size()), c.nodes[self].numPolygons = uint16_t(here.size());
    c.refs.insert(c.refs.end(), here.begin(), here.end());
    if (axis < 0) return self;
    c.nodes[self].axis = axis, c.nodes[self].dist = dist;
    const size_t a = sortPolygons(c, std::move(high), depth + 1), b = sortPolygons(c, std::move(low), depth + 1);
    c.nodes[self].child[0] = uint16_t(a), c.nodes[self].child[1] = uint16_t(b);
    return self;
}

// The number of a node of the tree, or -1 - that of a chunk. The list is not empty.
int32_t sortChunks(BcmModel& w, std::vector<size_t> list, int from) {
    if (list.size() == 1) return -1 - int32_t(list[0]);
    const size_t self = w.tree.size();
    w.tree.emplace_back();
    for (int n = 0; n < 3; ++n) {
        const int axis = (from + n) % 3;
        std::vector<float> middles;
        for (const size_t i : list) middles.push_back(0.5f * (w.chunks[i].bounds.min[axis] + w.chunks[i].bounds.max[axis]));
        std::nth_element(middles.begin(), middles.begin() + std::ptrdiff_t(middles.size() / 2), middles.end());
        const float dist = middles[middles.size() / 2];
        std::vector<size_t> high, low, both;
        for (const size_t i : list) (w.chunks[i].bounds.min[axis] > dist ? high : w.chunks[i].bounds.max[axis] < dist ? low : both).push_back(i);
        if (high.empty() || low.empty()) continue;
        size_t split = self;
        if (!both.empty()) {
            split = w.tree.size();
            w.tree.emplace_back();
            const int32_t rest = sortChunks(w, std::move(both), axis + 1);
            w.tree[self].axis = BcmTreeNode::kBoth, w.tree[self].child[0] = int32_t(split), w.tree[self].child[1] = rest;
        }
        const int32_t a = sortChunks(w, std::move(high), axis + 1), b = sortChunks(w, std::move(low), axis + 1);
        w.tree[split].axis = uint32_t(axis), w.tree[split].dist = dist, w.tree[split].child[0] = a, w.tree[split].child[1] = b;
        return int32_t(self);
    }
    // They all lie across each other.
    std::vector<size_t> half(list.begin() + std::ptrdiff_t(list.size() / 2), list.end());
    list.resize(list.size() / 2);
    const int32_t a = sortChunks(w, std::move(list), from), b = sortChunks(w, std::move(half), from);
    w.tree[self].axis = BcmTreeNode::kBoth, w.tree[self].child[0] = a, w.tree[self].child[1] = b;
    return int32_t(self);
}

}  // namespace

void addStatic(BcmModel& world, const BcmModel& model, const LevelEntity& at) {
    for (const BcmChunk& from : model.chunks) {
        if (from.polygons.empty() || from.polygons.size() > 0xffff) continue;
        BcmChunk c;
        c.materials = from.materials, c.polygons = from.polygons, c.edgeRefs = from.edgeRefs, c.edges = from.edges, c.vertices = from.vertices;
        bool fits = true;
        for (BcmVertex& v : c.vertices) {
            const float l[3] = {v.x * at.scale[0], v.y * at.scale[1], v.z * at.scale[2]};
            float w[3];
            for (size_t k = 0; k < 3; ++k) {
                w[k] = at.position[k] + l[0] * at.axis[0][k] + l[1] * at.axis[1][k] + l[2] * at.axis[2][k];
                fits = fits && std::isfinite(w[k]);
            }
            v = {w[0], w[1], w[2]};
        }
        if (!fits) continue;
        Aabb box;
        for (BcmPolygon& p : c.polygons) {
            Aabb b;
            for (unsigned k = 0; k < p.numEdges; ++k) {
                const BcmVertex& v = c.vertices[c.polygonVertex(p, k)];
                b.add(Vec3{v.x, v.y, v.z});
            }
            if (!b.valid()) b.add(Vec3{at.position[0], at.position[1], at.position[2]});
            for (int k = 0; k < 3; ++k) p.min[k] = int16_t(clampf(std::floor(b.min[k]), -kFar, kFar)), p.max[k] = int16_t(clampf(std::ceil(b.max[k]), -kFar, kFar));
            box.add(b);
        }
        for (int k = 0; k < 3; ++k) c.bounds.min[k] = box.min[k], c.bounds.max[k] = box.max[k];
        std::vector<uint16_t> all(c.polygons.size());
        for (size_t i = 0; i < all.size(); ++i) all[i] = uint16_t(i);
        sortPolygons(c, std::move(all), 0);
        world.chunkInfo.push_back({c.bounds, 0, 0});
        for (int k = 0; k < 3; ++k) world.bounds.min[k] = std::min(world.bounds.min[k], box.min[k]), world.bounds.max[k] = std::max(world.bounds.max[k], box.max[k]);
        world.chunks.push_back(std::move(c));
    }
}

void scaleModel(BcmModel& model, std::array<float, 3> by) {
    for (float& s : by)
        if (!(s > 0) || !std::isfinite(s)) s = 1;
    const auto box = [&](auto& b) {
        for (size_t k = 0; k < 3; ++k) b.min[k] *= by[k], b.max[k] *= by[k];
    };
    const auto small = [&](auto& b) {
        for (size_t k = 0; k < 3; ++k) b.min[k] = int16_t(clampf(std::floor(float(b.min[k]) * by[k]), -kFar, kFar)), b.max[k] = int16_t(clampf(std::ceil(float(b.max[k]) * by[k]), -kFar, kFar));
    };
    box(model.bounds);
    for (BcmTreeNode& n : model.tree)
        if (n.axis < 3) n.dist *= by[n.axis];
    for (BcmChunkInfo& i : model.chunkInfo) box(i.bounds);
    for (BcmChunk& c : model.chunks) {
        box(c.bounds);
        for (BcmNode& n : c.nodes)
            if (n.axis >= 0 && n.axis < 3) n.dist *= by[size_t(n.axis)];
        for (BcmVertex& v : c.vertices) v.x *= by[0], v.y *= by[1], v.z *= by[2];
        for (BcmPolygon& p : c.polygons) small(p);
        for (BcmBrush& b : c.brushes) small(b);
        for (BcmPlane& p : c.planes) {
            for (size_t k = 0; k < 3; ++k) p.n[k] /= by[k];
            const float l = std::sqrt(p.n[0] * p.n[0] + p.n[1] * p.n[1] + p.n[2] * p.n[2]);
            if (l > 0) p.n[0] /= l, p.n[1] /= l, p.n[2] /= l, p.d /= l;
        }
    }
}

void joinStatics(BcmModel& world, size_t first) {
    if (first >= world.chunks.size()) return;
    if (world.tree.empty() && first > 0) first = 0;
    std::vector<size_t> list;
    for (size_t i = first; i < world.chunks.size(); ++i) list.push_back(i);
    if (world.tree.empty()) {
        if (list.size() > 1) sortChunks(world, std::move(list), 0);
        return;
    }
    const int32_t old = int32_t(world.tree.size());
    world.tree.push_back(world.tree[0]);
    const int32_t added = sortChunks(world, std::move(list), 0);
    world.tree[0].axis = BcmTreeNode::kBoth, world.tree[0].child[0] = old, world.tree[0].child[1] = added;
}

std::set<std::string> addStatics(BcmModel& world, const std::string& entities, const std::function<bool(const std::string& name, BcmModel& out)>& read, const std::string& script) {
    std::set<std::string> added, named;
    // Whatever stands between quotes may be a name, and in a script also what follows a $.
    const auto quoted = [&](const std::string& text) {
        for (size_t at = text.find('"'); at != text.npos;) {
            const size_t end = text.find('"', at + 1);
            if (end == text.npos) break;
            if (end - at - 1 < 128) named.insert(lowerName(text.substr(at + 1, end - at - 1)));
            at = text.find('"', end + 1);
        }
    };
    quoted(entities), quoted(script);
    for (size_t at = script.find('$'); at != script.npos; at = script.find('$', at + 1)) {
        size_t end = at + 1;
        while (end < script.size() && (std::isalnum(uint8_t(script[end])) || script[end] == '_')) ++end;
        named.insert(lowerName(script.substr(at + 1, end - at - 1)));
    }
    const size_t first = world.chunks.size();
    std::map<std::string, std::unique_ptr<BcmModel>> models;
    EntityFile file;
    std::string ignored;
    parseEntities(entities, file, ignored, [&](const LevelEntity& e, const DeclNode*) {
        // Some levels leave one in a layer or hide it; whether it is there can change then.
        if (e.className != "idStaticEntity" || e.clipType == "CLIPMODEL_NONE" || e.hidden || !e.layers.empty() || !e.bindParent.empty() || named.count(lowerName(e.name))) return;
        const std::string& name = e.clipModel.empty() ? e.renderModel : e.clipModel;
        if (name.empty()) return;
        auto [it, fresh] = models.try_emplace(name);
        if (fresh) {
            auto m = std::make_unique<BcmModel>();
            if (read(name, *m)) it->second = std::move(m);
        }
        if (it->second) addStatic(world, *it->second, e), added.insert(e.name);
    });
    joinStatics(world, first);
    return added;
}

}  // namespace rage::game
