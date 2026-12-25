#include "engine/render/simplify.h"

#include <unordered_map>

namespace rage {
namespace {

struct Key {
    int32_t x, y, z;
    uint32_t group;
    bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z && group == o.group; }
};
struct Hash {
    size_t operator()(const Key& k) const {
        uint64_t h = uint32_t(k.x) * 0x9e3779b97f4a7c15ull;
        h = (h ^ h >> 29 ^ uint32_t(k.y)) * 0xbf58476d1ce4e5b9ull;
        h = (h ^ h >> 32 ^ uint32_t(k.z)) * 0x94d049bb133111ebull;
        h = (h ^ h >> 30 ^ k.group) * 0x9e3779b97f4a7c15ull;
        return size_t(h ^ h >> 31);
    }
};

// Replaces the vertices in every cube of side `cell` by one of them. Those with texture coordinates in
// different parts of the texture stay apart, but take vertices near the same point, so that seams stay closed.
void cluster(const Mesh& m, const std::vector<uint32_t>& in, float cell, float uvCell, std::vector<uint32_t>& out) {
    std::unordered_map<Key, uint32_t, Hash> anchors, chosen;
    std::unordered_map<uint32_t, uint32_t> moved;
    moved.reserve(in.size() / 2);
    auto cellOf = [&](uint32_t v, bool group) {
        const Vertex& a = m.vertices[v];
        auto grid = [](float f, float size) { return int32_t(clampf(std::floor(f / size), -2e9f, 2e9f)); };
        Key k{grid(a.position.x, cell), grid(a.position.y, cell), grid(a.position.z, cell), 0};
        if (group) k.group = 1 + (uint32_t(grid(a.uv.x, uvCell)) * 73856093u ^ uint32_t(grid(a.uv.y, uvCell)) * 19349663u);
        return k;
    };
    auto before = [&](uint32_t a, uint32_t b) {  // any fixed order of positions
        const Vec3 &p = m.vertices[a].position, &q = m.vertices[b].position;
        return p.x != q.x ? p.x < q.x : p.y != q.y ? p.y < q.y : p.z < q.z;
    };
    for (uint32_t v : in) {
        auto [it, fresh] = anchors.try_emplace(cellOf(v, false), v);
        if (!fresh && before(v, it->second)) it->second = v;
    }
    for (uint32_t v : in) {
        if (moved.count(v)) continue;
        moved.emplace(v, 0);
        const Vec3 anchor = m.vertices[anchors[cellOf(v, false)]].position;
        auto [it, fresh] = chosen.try_emplace(cellOf(v, true), v);
        if (!fresh && lengthSq(m.vertices[v].position - anchor) < lengthSq(m.vertices[it->second].position - anchor)) it->second = v;
    }
    for (auto& v : moved) v.second = chosen[cellOf(v.first, true)];
    out.clear();
    for (size_t i = 0; i + 2 < in.size(); i += 3) {
        const uint32_t a = moved[in[i]], b = moved[in[i + 1]], c = moved[in[i + 2]];
        const Vec3 &p = m.vertices[a].position, &q = m.vertices[b].position, &r = m.vertices[c].position;
        if (lengthSq(cross(q - p, r - p)) > 0) out.insert(out.end(), {a, b, c});
    }
}

}  // namespace

void addDistantLevels(Mesh& m, const std::vector<Material>& materials, const SimplifyOptions& o) {
    const size_t count = m.submeshes.size();
    std::vector<uint32_t> current, next;
    for (size_t i = 0; i < count; ++i) {
        const Material& mat = materials[m.submeshes[i].material];
        if (mat.alphaMode == AlphaMode::Blend || m.submeshes[i].nearDistance > 0 || m.submeshes[i].drawDistance > 0) continue;
        size_t shown = i;  // the submesh used just before the next level
        const Submesh full = m.submeshes[i];
        current.assign(m.indices.begin() + full.firstIndex, m.indices.begin() + full.firstIndex + full.indexCount);
        for (float metres : o.distances) {
            if (current.empty()) break;
            const float distance = metres * o.unitsPerMeter;
            cluster(m, current, distance * o.error, mat.virtualTexture == kNone ? 0.25f : 1.0f / 64, next);
            if (float(next.size()) > o.worthwhile * float(current.size())) continue;
            m.submeshes[shown].drawDistance = distance;
            current.swap(next);
            if (current.empty()) break;  // too small to see from there on
            Submesh u = full;            // the same bounds, so that exactly one level is drawn
            u.nearDistance = distance;
            u.firstIndex = uint32_t(m.indices.size()), u.indexCount = uint32_t(current.size());
            m.indices.insert(m.indices.end(), current.begin(), current.end());
            shown = m.submeshes.size();
            m.submeshes.push_back(u);
        }
    }
}

}  // namespace rage
