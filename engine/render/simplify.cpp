#include "engine/render/simplify.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rage {
namespace {

// Gives the vertices of one cube the same number. Made for being filled and emptied again and again.
class Cells {
public:
    struct Key {
        int32_t x, y, z;
        uint32_t group;
        bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z && group == o.group; }
    };
    void clear(size_t most) {
        size_t n = 16;
        while (n < most * 2) n *= 2;
        places_.assign(n, kNone), keys_.clear();
    }
    // Numbers count up from 0 in the order in which they come.
    uint32_t number(const Key& k) {
        for (size_t at = hash(k);; ++at) {
            uint32_t& place = places_[at & (places_.size() - 1)];
            if (place == kNone) return keys_.push_back(k), place = uint32_t(keys_.size() - 1);
            if (keys_[place] == k) return place;
        }
    }

private:
    static size_t hash(const Key& k) {
        uint64_t h = uint32_t(k.x) * 0x9e3779b97f4a7c15ull;
        h = (h ^ h >> 29 ^ uint32_t(k.y)) * 0xbf58476d1ce4e5b9ull;
        h = (h ^ h >> 32 ^ uint32_t(k.z)) * 0x94d049bb133111ebull;
        h = (h ^ h >> 30 ^ k.group) * 0x9e3779b97f4a7c15ull;
        return size_t(h ^ h >> 31);
    }
    std::vector<uint32_t> places_;
    std::vector<Key> keys_;
};

struct Clusters {
    explicit Clusters(const Mesh& m) : mesh(m), local(m.vertices.size(), kNone) {
        const auto bits = [](float f) { int32_t i; return std::memcpy(&i, &f, 4), i; };
        for (std::vector<uint32_t>* list : {&places, &spots}) {
            list->reserve(m.vertices.size()), cells.clear(m.vertices.size());
            for (const Vertex& v : m.vertices)
                list->push_back(list == &places ? cells.number({bits(v.position.x), bits(v.position.y), bits(v.position.z), 0}) : cells.number({bits(v.uv.x), bits(v.uv.y), 0, 0}));
        }
        areas.assign(m.vertices.size(), 0), firsts.assign(m.vertices.size(), kNone);
    }
    void run(const std::vector<uint32_t>& in, float cell, float uvCell, std::vector<uint32_t>& out);

    const Mesh& mesh;
    std::vector<uint32_t> local;     // of every vertex, its place in `used` while it runs
    std::vector<uint32_t> used;      // each vertex once, in the order in which they come
    std::vector<uint32_t> cubes, groups;    // of each of those
    std::vector<uint32_t> anchors, chosen;  // by cube, by group
    std::vector<uint32_t> pieces;    // of each of `used`, another one of its piece, or itself
    std::vector<float> weights, most;       // of each of `used`: of the surface that hangs there; by group: the largest
    std::vector<uint32_t> places, spots;    // of every vertex: the same number for the same position; for the same uv
    std::vector<float> areas;               // by place, 0 when it does not run
    std::vector<uint32_t> firsts;           // by spot, kNone when it does not run
    Cells cells;
};

// Replaces the vertices in every cube of side `cell` by one of them. Those with texture coordinates in
// different parts of the texture stay apart, but take vertices near the same point, so that seams stay closed.
// Without a `uvCell` such a part is what hangs together: in a virtual texture any two pieces may be neighbours, and
// the front of a sign would get the picture of its back.
void Clusters::run(const std::vector<uint32_t>& in, float cell, float uvCell, std::vector<uint32_t>& out) {
    constexpr float kLarge = 64;  // sides of a cube; 1 % more triangles than without, where 16 takes 3 % and 0 up to 70 %
    const std::vector<Vertex>& vertices = mesh.vertices;
    used.clear(), cubes.clear(), groups.clear(), anchors.clear(), chosen.clear();
    for (uint32_t v : in)
        if (local[v] == kNone) local[v] = uint32_t(used.size()), used.push_back(v);
    const auto grid = [](float f, float size) { return int32_t(clampf(std::floor(f / size), -2e9f, 2e9f)); };
    const auto before = [&](uint32_t a, uint32_t b) {  // any fixed order of positions
        const Vec3 &p = vertices[a].position, &q = vertices[b].position;
        return p.x != q.x ? p.x < q.x : p.y != q.y ? p.y < q.y : p.z < q.z;
    };
    // What stays is where most of the surface hangs. Large faces keep their plane so; pulled back to their rim by the
    // side of a cube, what is right behind them would come out in front.
    for (size_t i = 0; i + 2 < in.size(); i += 3) {
        const Vec3 &p = vertices[in[i]].position, &q = vertices[in[i + 1]].position, &r = vertices[in[i + 2]].position;
        const float area = length(cross(q - p, r - p));
        for (size_t k = 0; k < 3; ++k) areas[places[in[i + k]]] += area;
    }
    weights.clear(), most.clear();
    for (uint32_t v : used) weights.push_back(areas[places[v]]);
    for (uint32_t v : used) areas[places[v]] = 0;
    const auto better = [&](uint32_t a, uint32_t b) { return weights[local[a]] != weights[local[b]] ? weights[local[a]] > weights[local[b]] : before(a, b); };
    cells.clear(used.size());
    for (uint32_t v : used) {
        const Vec3& p = vertices[v].position;
        const uint32_t cube = cells.number({grid(p.x, cell), grid(p.y, cell), grid(p.z, cell), 0});
        cubes.push_back(cube);
        if (cube == anchors.size()) anchors.push_back(v);
        else if (better(v, anchors[cube])) anchors[cube] = v;
    }
    const auto piece = [&](uint32_t i) {
        while (pieces[i] != i) i = pieces[i] = pieces[pieces[i]];
        return i;
    };
    if (uvCell <= 0) {
        // Along an edge that is hard to the light there are two vertices, but with one place in the texture.
        pieces.clear();
        for (uint32_t i = 0; i < used.size(); ++i) {
            uint32_t& first = firsts[spots[used[i]]];
            if (first == kNone) first = i;
            pieces.push_back(first);
        }
        for (uint32_t v : used) firsts[spots[v]] = kNone;
        for (size_t i = 0; i + 2 < in.size(); i += 3)
            for (size_t k = 1; k < 3; ++k) {
                const uint32_t a = piece(local[in[i + k]]), b = piece(local[in[i]]);
                pieces[a] = b;
            }
    }
    cells.clear(used.size());
    for (size_t i = 0; i < used.size(); ++i) {
        const uint32_t v = used[i];
        const Vec2 uv = vertices[v].uv;
        const uint32_t part = uvCell <= 0 ? piece(uint32_t(i)) : uint32_t(grid(uv.x, uvCell)) * 73856093u ^ uint32_t(grid(uv.y, uvCell)) * 19349663u;
        // Nor does a large face take a vertex of one that looks another way: a thin beam would lose its front to its back.
        const Vec3 n = vertices[v].normal, m{std::fabs(n.x), std::fabs(n.y), std::fabs(n.z)};
        int32_t faces = 0;
        if (uvCell <= 0 && weights[i] >= kLarge * cell * cell)
            faces = m.z >= m.x && m.z >= m.y ? (n.z < 0 ? 1 : 2) : m.x >= m.y ? (n.x < 0 ? 3 : 4) : (n.y < 0 ? 5 : 6);
        const uint32_t group = cells.number({int32_t(cubes[i]), faces, 0, part});
        groups.push_back(group);
        if (group == chosen.size()) chosen.push_back(v), most.push_back(0);
        most[group] = std::max(most[group], weights[i]);
    }
    const auto away = [&](uint32_t i) {
        const float d = lengthSq(vertices[used[i]].position - vertices[anchors[cubes[i]]].position);
        return weights[i] * 2 < most[groups[i]] ? d + 1e30f : d;
    };
    for (size_t i = 0; i < used.size(); ++i)
        if (away(uint32_t(i)) < away(local[chosen[groups[i]]])) chosen[groups[i]] = used[i];
    out.clear();
    for (size_t i = 0; i + 2 < in.size(); i += 3) {
        const uint32_t a = chosen[groups[local[in[i]]]], b = chosen[groups[local[in[i + 1]]]], c = chosen[groups[local[in[i + 2]]]];
        const Vec3 &p = vertices[a].position, &q = vertices[b].position, &r = vertices[c].position;
        if (lengthSq(cross(q - p, r - p)) > 0) out.insert(out.end(), {a, b, c});
    }
    for (uint32_t v : used) local[v] = kNone;
}

}  // namespace

void addDistantLevels(Mesh& m, const std::vector<Material>& materials, const SimplifyOptions& o) {
    const size_t count = m.submeshes.size();
    std::vector<uint32_t> current, next;
    Clusters clusters(m);
    for (size_t i = 0; i < count; ++i) {
        const Material& mat = materials[m.submeshes[i].material];
        if (mat.alphaMode == AlphaMode::Blend || m.submeshes[i].nearDistance > 0 || m.submeshes[i].drawDistance > 0) continue;
        size_t shown = i;  // the submesh used just before the next level
        const Submesh full = m.submeshes[i];
        current.assign(m.indices.begin() + full.firstIndex, m.indices.begin() + full.firstIndex + full.indexCount);
        for (float metres : o.distances) {
            if (current.empty()) break;
            const float distance = metres * o.unitsPerMeter;
            clusters.run(current, distance * o.error, mat.virtualTexture == kNone ? 0.25f : 0, next);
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
