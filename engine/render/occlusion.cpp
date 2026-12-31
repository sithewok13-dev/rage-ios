#include "engine/render/occlusion.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <mutex>
#include <thread>
#include <tuple>

namespace rage {
namespace {

constexpr int kTile = 8, kWide = Occluders::kWidth / kTile, kHigh = Occluders::kHeight / kTile;
static_assert(kWide * kTile == Occluders::kWidth && kHigh * kTile == Occluders::kHeight, "whole tiles");
constexpr float kCloser = 1.01f;   // a thing must be farther away than a wall by this much to be behind it
constexpr float kGrazing = 0.3f;   // cosine; seen flatter than that, a wall gets much farther away within one pixel
constexpr float kFlat = 0.99f;     // cosine between two triangles that count as one wall
constexpr float kLeastPixels = 2;  // with less than that of a wall, too many others are in the same pixel
constexpr size_t kMostInGroup = 65000, kWideLand = 1500000;

auto order(const Vec3& p) { return std::tie(p.x, p.y, p.z); }

// The edge of one triangle and the same one of its neighbour run in opposite directions. There are many: small.
struct Edge {
    uint32_t from, to;   // vertices
    uint32_t triangle;   // * 4 + side
};

// `work` on so many threads at once, this one among them.
void together(unsigned threads, const std::function<void()>& work) {
    std::vector<std::thread> pool;
    for (unsigned k = 1; k < threads; ++k) pool.emplace_back(work);
    work();
    for (std::thread& t : pool) t.join();
}

}  // namespace

void Occluders::build(const Scene& s, const DrawList& list, float leastArea, size_t most, unsigned threads) {
    *this = Occluders();
    horizon_.build(s, list, threads);
    float least = leastArea * s.unitsPerMeter * s.unitsPerMeter;
    const auto use = [&](const DrawItem& d) {
        const Material& m = s.materials[d.material];
        return m.alphaMode == AlphaMode::Opaque && !m.sky && !(m.water > 0);
    };
    const auto points = [&](const DrawItem& d, uint32_t k, Vec3 p[3]) {
        const Mesh& mesh = s.meshes[d.mesh];
        for (uint32_t c = 0; c < 3; ++c) p[c] = transformPoint(s.instances[d.instance].transform, mesh.vertices[mesh.indices[d.firstIndex + k + c]].position);
        return length(cross(p[1] - p[0], p[2] - p[0])) * 0.5f;
    };
    // How many there are of each size, in steps of a quarter more.
    constexpr size_t kSizes = 64;
    const std::vector<DrawItem>& items = list.items();
    size_t sizes[kSizes] = {}, all = 0;
    std::atomic<size_t> next{0};
    std::mutex lock;
    together(threads, [&] {
        size_t mine[kSizes] = {};
        for (size_t n; (n = next++) < items.size();) {
            const DrawItem& d = items[n];
            if (!use(d)) continue;
            Vec3 p[3];
            for (uint32_t k = 0; k + 2 < d.indexCount; k += 3)
                if (const float area = points(d, k, p); area >= least && std::isfinite(area)) ++mine[std::min(kSizes - 1, size_t(std::log(area / least) / std::log(1.25f)))];
        }
        std::lock_guard<std::mutex> l(lock);
        for (size_t i = 0; i < kSizes; ++i) sizes[i] += mine[i], all += mine[i];
    });
    // Land as wide as that is open, and there is nothing much to hide behind.
    if (all > kWideLand) most /= 3;
    for (size_t i = 0; i < kSizes && all > most; ++i) all -= sizes[i], least *= 1.25f;
    // No group goes on from one draw to the next, so each run of them is worked on by itself and they are put together in order.
    constexpr size_t kRun = 100000;  // indices
    struct Run {
        size_t first, last;  // of items
        std::vector<Vec3> vertices;
        std::vector<Triangle> triangles;
        std::vector<Group> groups;
    };
    std::vector<Run> runs;
    for (size_t i = 0, held = kRun; i < items.size(); ++i) {
        if (held >= kRun) held = 0, runs.push_back({i, i, {}, {}, {}});
        runs.back().last = i + 1, held += items[i].indexCount;
    }
    next = 0;
    together(threads, [&] {
        std::vector<uint32_t> known;  // by vertex of the mesh; the number in the group plus one
        std::vector<uint32_t> used;
        for (size_t n; (n = next++) < runs.size();) {
            auto& [first, last, vertices, triangles, groups] = runs[n];
            for (size_t i = first; i < last; ++i) {
                const DrawItem& d = items[i];
                if (!use(d)) continue;
                const Mesh& mesh = s.meshes[d.mesh];
                if (known.size() < mesh.vertices.size()) known.resize(mesh.vertices.size());
                Group g;
                const auto begin = [&, &vertices = vertices, &triangles = triangles] {
                    for (uint32_t v : used) known[v] = 0;
                    used.clear();
                    g = {{}, d.bounds, uint32_t(triangles.size()), 0, uint32_t(vertices.size()), 0, d.nearDistance, d.drawDistance, s.materials[d.material].twoSided};
                };
                const auto end = [&, &vertices = vertices, &triangles = triangles, &groups = groups] {
                    g.count = uint32_t(triangles.size()) - g.first, g.vertexCount = uint32_t(vertices.size()) - g.firstVertex;
                    if (g.count) groups.push_back(g);
                };
                begin();
                for (uint32_t k = 0; k + 2 < d.indexCount; k += 3) {
                    uint32_t v[3];
                    for (uint32_t c = 0; c < 3; ++c) v[c] = mesh.indices[d.firstIndex + k + c];
                    Vec3 p[3];
                    const float area = points(d, k, p);
                    if (!(area >= least) || !std::isfinite(area)) continue;
                    if (d.mirrored) std::swap(v[1], v[2]), std::swap(p[1], p[2]);
                    if (used.size() + 3 > kMostInGroup || triangles.size() - g.first >= kMostInGroup) end(), begin();
                    Triangle t{{}, {kOpen, kOpen, kOpen}};
                    for (size_t c = 0; c < 3; ++c) {
                        if (!known[v[c]]) {
                            vertices.push_back(p[c]), used.push_back(v[c]), g.bounds.add(p[c]);
                            known[v[c]] = uint32_t(used.size());
                        }
                        t.v[c] = uint16_t(known[v[c]] - 1);
                    }
                    triangles.push_back(t);
                }
                end();
                begin();
            }
        }
    });
    size_t corners = 0, groups = 0;
    for (const Run& r : runs) corners += r.vertices.size(), groups += r.groups.size();
    vertices_.reserve(corners), triangles_.reserve(all), groups_.reserve(groups);
    for (Run& r : runs) {
        for (Group& g : r.groups) g.first += uint32_t(triangles_.size()), g.firstVertex += uint32_t(vertices_.size()), groups_.push_back(g);
        vertices_.insert(vertices_.end(), r.vertices.begin(), r.vertices.end()), triangles_.insert(triangles_.end(), r.triangles.begin(), r.triangles.end());
        r = Run{};
    }
    vertices_.shrink_to_fit(), triangles_.shrink_to_fit(), groups_.shrink_to_fit();

    // Who is beside whom: first within each group, then among the edges that are left. Near and far versions of a thing
    // are never there together, so only the near ones are joined.
    const auto same = [&](uint32_t a, uint32_t b) { return a == b || order(vertices_[a]) == order(vertices_[b]); };
    const auto before = [&](const Edge& a, const Edge& b) {
        if (!same(a.from, b.from)) return order(vertices_[a.from]) < order(vertices_[b.from]);
        return !same(a.to, b.to) && order(vertices_[a.to]) < order(vertices_[b.to]);
    };
    const auto edgeOf = [&](const Group& g, uint32_t triangle, uint32_t side) {
        const Triangle& t = triangles_[triangle];
        return Edge{g.firstVertex + t.v[side], g.firstVertex + t.v[(side + 1) % 3], triangle * 4 + side};
    };
    // Calls `found` for all that run the other way, until it returns true.
    const auto across = [&](const std::vector<Edge>& edges, const Edge& e, const auto& found) {
        const Edge back{e.to, e.from, 0};
        for (auto it = std::lower_bound(edges.begin(), edges.end(), back, before); it != edges.end() && same(it->from, back.from) && same(it->to, back.to); ++it)
            if (found(it->triangle / 4)) return true;
        return false;
    };
    std::vector<Edge> left;
    next = 0;
    together(threads, [&] {
        std::vector<Edge> edges, alone;
        for (size_t n; (n = next++) < groups_.size();) {
            const Group& g = groups_[n];
            edges.clear();
            for (uint32_t t = g.first; t < g.first + g.count; ++t)
                for (uint32_t i = 0; i < 3; ++i) edges.push_back(edgeOf(g, t, i));
            std::sort(edges.begin(), edges.end(), before);
            for (const Edge& e : edges)
                if (!across(edges, e, [&](uint32_t other) { return triangles_[e.triangle / 4].beside[e.triangle % 4] = uint16_t(other - g.first), true; }) && g.nearDistance <= 0) alone.push_back(e);
        }
        std::lock_guard<std::mutex> l(lock);
        left.insert(left.end(), alone.begin(), alone.end());
    });
    std::sort(left.begin(), left.end(), before);
    const auto normal = [&](uint32_t triangle) {
        const Group& g = *(std::upper_bound(groups_.begin(), groups_.end(), triangle, [](uint32_t t, const Group& of) { return t < of.first; }) - 1);
        const Vec3* p = &vertices_[g.firstVertex];
        const Triangle& t = triangles_[triangle];
        return normalize(cross(p[t.v[1]] - p[t.v[0]], p[t.v[2]] - p[t.v[0]]), {0, 0, 1});
    };
    for (const Edge& e : left)
        if (across(left, e, [&](uint32_t other) { return dot(normal(e.triangle / 4), normal(other)) > kFlat; })) triangles_[e.triangle / 4].beside[e.triangle % 4] = kJoined;
}

Occluders::Corner Occluders::corner(Vec4 p) const {
    const float w = p.w > near_ ? 1 / p.w : 0;
    return {(p.x * w * 0.5f + 0.5f) * kWidth, (0.5f - p.y * w * 0.5f) * kHeight, w, p};
}

// `open`: whether the wall ends at the edge from a to b, b to c, c to a.
// `beside`: how much 1 / distance can fall within half a pixel on the walls that go on from this one.
void Occluders::fill(const Corner& a, const Corner& b, const Corner& c, const bool open[3], float beside) {
    const Corner* v[3] = {&a, &b, &c};
    const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (!(std::fabs(area) > kLeastPixels * 2) || !std::isfinite(area)) return;
    const float top = std::max(std::min({a.y, b.y, c.y}), 0.0f), bottom = std::min(std::max({a.y, b.y, c.y}), float(kHeight));
    if (!(top < bottom)) return;
    const int y0 = int(std::ceil(top - 0.5f)), y1 = std::min(kHeight - 1, int(std::floor(bottom - 0.5f)));
    // 1 / distance is flat over the picture. A pixel gets the farthest there is in it, on this wall or on the next.
    const float dx = ((b.w - a.w) * (c.y - a.y) - (c.w - a.w) * (b.y - a.y)) / area, dy = ((c.w - a.w) * (b.x - a.x) - (b.w - a.w) * (c.x - a.x)) / area;
    const float slack = 0.5f * (std::fabs(dx) + std::fabs(dy)) + 2 * beside, sign = area > 0 ? 1.0f : -1.0f;
    float ex[3], ey[3], ec[3];  // above 0 inside
    for (int i = 0; i < 3; ++i) {
        const Corner &p = *v[i], &q = *v[(i + 1) % 3];
        ex[i] = -(q.y - p.y) * sign, ey[i] = (q.x - p.x) * sign, ec[i] = -(ex[i] * p.x + ey[i] * p.y);
        if (open[i]) ec[i] -= 0.5f * (std::fabs(ex[i]) + std::fabs(ey[i]));
    }
    for (int y = std::max(0, y0); y <= y1; ++y) {
        const float py = float(y) + 0.5f;
        float from = 0, to = float(kWidth);
        for (int i = 0; i < 3; ++i) {
            const float rest = ey[i] * py + ec[i];
            if (ex[i] > 0) from = std::max(from, -rest / ex[i]);
            else if (ex[i] < 0) to = std::min(to, -rest / ex[i]);
            else if (rest < 0) to = -1;
        }
        if (!(from < to)) continue;
        const int x0 = std::max(0, int(std::ceil(from - 0.5f))), x1 = std::min(kWidth - 1, int(std::floor(to - 0.5f)));
        const float start = a.w + dy * (py - a.y) + dx * (0.5f - a.x) - slack;
        float* row = &nearness_[size_t(y) * kWidth];
        for (int x = x0; x <= x1; ++x) row[x] = std::max(row[x], start + dx * float(x));
    }
}

// Some of it is behind the eye: only what is in front.
void Occluders::cutAndFill(const Corner* const v[3], const bool open[3], float beside) {
    const float at = near_ * 1.01f;
    Corner cut[4];
    bool ends[4];
    int n = 0;
    for (int k = 0; k < 3; ++k) {
        const Vec4 &p = v[k]->clip, &q = v[(k + 1) % 3]->clip;
        const bool in = p.w > at, next = q.w > at;
        if (in) cut[n] = corner(p), ends[n++] = open[k];
        if (in == next) continue;
        const float share = (at - p.w) / (q.w - p.w);
        cut[n] = corner(p * (1 - share) + q * share), ends[n++] = in || open[k];
    }
    for (int k = 1; k + 1 < n; ++k) {
        const bool edges[3] = {k == 1 && ends[0], ends[k], k + 2 == n && ends[n - 1]};
        fill(cut[0], cut[k], cut[k + 1], edges, beside);
    }
}

void Occluders::draw(const Mat4& viewProjection, Vec3 eye, float nearPlane, size_t most) {
    nearness_.assign(size_t(kWidth) * kHeight, 0);
    least_.clear();
    viewProjection_ = viewProjection, near_ = nearPlane, drawn_ = 0;
    // A view that comes to rest leaves numbers so small that some processors take a hundred times as long for them.
    for (float& v : viewProjection_.m)
        if (std::fabs(v) < 1e-20f) v = 0;
    const Frustum frustum = Frustum::fromViewProjection(viewProjection);
    order_.clear();
    for (uint32_t i = 0; i < groups_.size(); ++i) {
        const Group& g = groups_[i];
        if (!frustum.intersects(g.bounds)) continue;
        const float distance = distanceTo(g.whole, eye);
        if (distance >= g.nearDistance && (g.drawDistance <= 0 || distance < g.drawDistance)) order_.push_back({distance, i});
    }
    std::sort(order_.begin(), order_.end());
    // By how much the line of sight, one unit deep, moves from one pixel to the next.
    const auto step = [&](int row, int pixels) {
        const Vec3 r{viewProjection_.m[row], viewProjection_.m[4 + row], viewProjection_.m[8 + row]};
        return r * (2 / (float(pixels) * std::max(lengthSq(r), 1e-12f)));
    };
    const Vec3 across = step(0, kWidth), down = step(1, kHeight);
    for (const auto& [distance, index] : order_) {
        if (drawn_ >= most) break;
        const Group& g = groups_[index];
        if (distance > 0 && hidden(g.bounds)) continue;
        const Vec3* points = &vertices_[g.firstVertex];
        const Triangle* triangles = &triangles_[g.first];
        corners_.resize(g.vertexCount), faces_.resize(g.count), falls_.resize(g.count);
        for (uint32_t i = 0; i < g.vertexCount; ++i) corners_[i] = corner(viewProjection_ * Vec4{points[i].x, points[i].y, points[i].z, 1});
        for (uint32_t i = 0; i < g.count; ++i) {
            const Vec3 a = points[triangles[i].v[0]];
            const Vec3 normal = cross(points[triangles[i].v[1]] - a, points[triangles[i].v[2]] - a), there = eye - a;
            const float d = g.twoSided ? std::fabs(dot(normal, there)) : dot(normal, there);
            faces_[i] = !(d > 0) ? kAway : d * d < kGrazing * kGrazing * lengthSq(normal) * lengthSq(there) ? kFlatly : kFacing;
            falls_[i] = (std::fabs(dot(normal, across)) + std::fabs(dot(normal, down))) * 0.5f / std::max(std::fabs(d), 1e-20f);
        }
        for (uint32_t i = 0; i < g.count; ++i) {
            if (faces_[i] == kAway) continue;
            const Triangle& t = triangles[i];
            bool open[3];
            float beside = 0;
            for (int e = 0; e < 3; ++e) {
                const uint8_t other = t.beside[e] == kOpen ? uint8_t(kAway) : t.beside[e] == kJoined ? uint8_t(kFacing) : faces_[t.beside[e]];
                // Of ground seen flatly, several pieces can follow each other within a pixel, each much farther away.
                open[e] = other != kFacing || faces_[i] != kFacing;
                if (!open[e]) beside = std::max(beside, falls_[t.beside[e] == kJoined ? i : t.beside[e]]);
            }
            const Corner* const c[3] = {&corners_[t.v[0]], &corners_[t.v[1]], &corners_[t.v[2]]};
            const int front = (c[0]->w > 0) + (c[1]->w > 0) + (c[2]->w > 0);
            if (!front) continue;
            front == 3 ? fill(*c[0], *c[1], *c[2], open, beside) : cutAndFill(c, open, beside);
            ++drawn_;
        }
    }
    least_.assign(size_t(kWide) * kHigh, INFINITY);
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) {
            float& l = least_[size_t(y / kTile) * kWide + size_t(x / kTile)];
            l = std::min(l, nearness_[size_t(y) * kWidth + size_t(x)]);
        }
}

bool Occluders::hidden(const Aabb& b) const {
    if (nearness_.empty() || !b.valid()) return false;
    float x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY, nearest = 0;
    for (int i = 0; i < 8; ++i) {
        const Vec4 p = viewProjection_ * Vec4{i & 1 ? b.max.x : b.min.x, i & 2 ? b.max.y : b.min.y, i & 4 ? b.max.z : b.min.z, 1};
        if (!(p.w > near_)) return false;
        const Corner c = corner(p);
        x0 = std::min(x0, c.x), x1 = std::max(x1, c.x), y0 = std::min(y0, c.y), y1 = std::max(y1, c.y), nearest = std::max(nearest, c.w);
    }
    if (!(x1 >= 0 && y1 >= 0 && x0 < kWidth && y0 < kHeight)) return false;  // beside the picture: not for the walls to say
    const int left = int(std::max(x0, 0.0f)), right = int(std::min(x1, float(kWidth - 1)));
    const int top = int(std::max(y0, 0.0f)), bottom = int(std::min(y1, float(kHeight - 1)));
    nearest *= kCloser;
    for (int ty = top / kTile; ty <= bottom / kTile; ++ty)
        for (int tx = left / kTile; tx <= right / kTile; ++tx) {
            if (!least_.empty() && least_[size_t(ty) * kWide + size_t(tx)] > nearest) continue;
            for (int y = std::max(top, ty * kTile); y <= std::min(bottom, ty * kTile + kTile - 1); ++y)
                for (int x = std::max(left, tx * kTile); x <= std::min(right, tx * kTile + kTile - 1); ++x)
                    if (!(nearness_[size_t(y) * kWidth + size_t(x)] > nearest)) return false;
        }
    return true;
}

bool Occluders::leaveOut(const Mat4& viewProjection, Vec3 eye, float nearPlane, const DrawList& list, VisibleSet& still, DynamicDraws& moving) {
    const auto count = [&] { return still.solid.size() + still.blended.size() + moving.solid.size() + moving.blended.size(); };
    const size_t all = count();
    leftOut_ = 0;
    if (all < kLeastForHills || (groups_.empty() && horizon_.empty())) return false;
    const auto leave = [&](const auto& behind) {
        const auto unseen = [&](uint32_t i) { return behind(list.items()[i].bounds); };
        for (std::vector<uint32_t>* of : {&still.solid, &still.blended}) of->erase(std::remove_if(of->begin(), of->end(), unseen), of->end());
        // One thing has several draws. 1: seen, 2: not.
        out_.assign(moving.boxes.size(), 0);
        const auto gone = [&](const DynamicDraw& d) {
            uint8_t& known = out_[d.instance];
            if (!known && (known = behind(moving.boxes[d.instance]) ? 2 : 1) == 2) moving.leaveOut(d.instance);
            return known == 2;
        };
        for (std::vector<DynamicDraw>* of : {&moving.solid, &moving.blended}) of->erase(std::remove_if(of->begin(), of->end(), gone), of->end());
    };
    // That is quick, and often there is little left then.
    horizon_.look(eye);
    leave([&](const Aabb& b) { return horizon_.hidden(b); });
    const size_t left = count();
    leftOut_ = all - left;
    if (groups_.empty() || left < kLeastDraws || (pause_ > 0 && pause_--)) return true;
    draw(viewProjection, eye, nearPlane);
    leave([&](const Aabb& b) { return hidden(b); });
    leftOut_ = all - count();
    if (count() * 10 > left * 7) pause_ = kPause;
    return true;
}

}  // namespace rage
