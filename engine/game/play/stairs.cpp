#include "engine/game/play/stairs.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "engine/core/character_motion.h"
#include "engine/game/play/solids.h"

namespace rage::game {
namespace {

constexpr float kApart = 40;      // between two points of an edge
constexpr float kOutside = 26;    // so far beyond the edge there is no more floor
constexpr float kLow = 24, kHigh = 170, kFar = 260;
constexpr float kTall = 400, kLong = 600;  // the same for a flight between storeys that nothing else joins
constexpr float kDetour = 700;    // what the floor offers already may be so much longer
constexpr int kLooks = 60, kTries = 3;  // for the same two areas
constexpr float kFailed = 70;     // so close to where it did not work it will not either
constexpr float kAside = 40;     // as far from the straight line that one is shown later
constexpr float kSame = 160;      // two ways up so close to each other are one
constexpr float kPace = 400, kDt = 1.0f / 60;

float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

struct Edge {
    uint32_t area;
    Vec3 at;
};
struct Pair {
    float far;
    uint32_t low, high;
};
using Pairs = std::map<std::pair<uint32_t, uint32_t>, std::vector<Pair>>;

// Places at the edges of two areas, one so much higher than the other and not too far from it. `apart` tells which areas
// are of interest.
template <class Apart>
Pairs pairsOf(const std::vector<Edge>& edges, float low, float high, float reach, const Apart& apart) {
    // By squares, so that only neighbours are looked at.
    std::map<std::pair<int, int>, std::vector<uint32_t>> squares;
    const auto square = [&](Vec3 p) { return std::pair<int, int>(int(std::floor(p.x / reach)), int(std::floor(p.y / reach))); };
    for (uint32_t i = 0; i < edges.size(); ++i) squares[square(edges[i].at)].push_back(i);
    Pairs pairs;
    for (uint32_t i = 0; i < edges.size(); ++i) {
        const auto [x, y] = square(edges[i].at);
        for (int sx = x - 1; sx <= x + 1; ++sx)
            for (int sy = y - 1; sy <= y + 1; ++sy) {
                const auto near = squares.find({sx, sy});
                if (near == squares.end()) continue;
                for (const uint32_t k : near->second) {
                    const Vec3 d = edges[k].at - edges[i].at;
                    if (d.z <= low || d.z >= high || edges[k].area == edges[i].area || !apart(edges[i].area, edges[k].area)) continue;
                    if (const float far = flat(d); far < reach && far > d.z) pairs[{edges[i].area, edges[k].area}].push_back({far, i, k});
                }
            }
    }
    return pairs;
}

}  // namespace

std::vector<NavMesh::Join> findStairs(const NavMesh& nav, const SolidWorld& world, const std::atomic<bool>* stop) {
    std::vector<Edge> edges;
    for (uint32_t a = 0; a < nav.areaCount() && !(stop && *stop); ++a) {
        const size_t n = nav.cornerCount(a);
        for (size_t i = 0; i < n; ++i) {
            const Vec3 from = nav.corner(a, i), to = nav.corner(a, (i + 1) % n), d = to - from;
            const float l = flat(d);
            if (l < 8) continue;
            const Vec3 out = Vec3{d.y, -d.x, 0} * (1 / l), in = out * -2.0f;
            const int parts = std::max(1, int(l / kApart));
            for (int k = 0; k < parts; ++k) {
                const Vec3 p = from + d * ((float(k) + 0.5f) / float(parts));
                const NavHit there = nav.nearest(p + out * kOutside, kOutside);
                if (there && flat(there.position - p) > kOutside * 0.6f) continue;
                edges.push_back({a, p + in});
            }
        }
    }
    const LevelSolids solids(world);
    const LevelSolids::Query query(solids, Mover::Player, kNoEntity);
    MotionTuning tuning;
    tuning.capsule.radius = 16, tuning.capsule.height = 88, tuning.stepHeight = 20, tuning.gravity = 1066, tuning.walkSpeed = kPace;
    // Quickly tells most of what is none: the ground between the two rises about evenly.
    const auto rises = [&](Vec3 from, Vec3 to) {
        for (const float t : {0.5f, 0.25f, 0.75f}) {
            const Vec3 p = from + (to - from) * t;
            TraceHit hit;
            if (!solids.trace(p + Vec3{0, 0, 45}, p - Vec3{0, 0, 45}, kContentsSolid | kContentsPlayerClip, hit) || hit.normal.z < 0.5f) return false;
        }
        return true;
    };
    const auto walks = [&](Vec3 from, Vec3 to) {
        CharacterMotion who;
        who.feet = from + Vec3{0, 0, 4}, who.grounded = true;
        float nearest = flat(to - from);
        const Vec3 along = Vec3{to.x - from.x, to.y - from.y, 0} * (1 / std::max(1.0f, nearest));
        int idle = 0;
        for (int i = 0; i < 120 && idle < 8; ++i) {
            const Vec3 d = to - who.feet;
            const float left = flat(d);
            if (left < 10) return std::fabs(d.z) < kLow;
            who.step(kDt, Vec3{d.x, d.y, 0} * (kPace / left), 0, tuning, query);
            idle = left < nearest - 0.5f ? 0 : idle + 1;
            nearest = std::min(nearest, left);
            if (who.feet.z < std::min(from.z, to.z) - kLow) return false;
            // Along a railing and round its end is not the way that the arrow would show.
            if (std::fabs((who.feet.x - from.x) * along.y - (who.feet.y - from.y) * along.x) > kAside) return false;
        }
        return false;
    };

    std::vector<NavMesh::Join> out;
    NavScratch scratch;
    NavPath path;
    std::vector<std::pair<Vec3, Vec3>> failed;
    NavOptions options;
    options.moves = kNavWalkOnly;
    const auto look = [&](Pairs pairs) {
        std::vector<std::pair<std::pair<uint32_t, uint32_t>, std::vector<Pair>*>> order;
        for (auto& [areas, list] : pairs) {
            const size_t n = std::min(list.size(), size_t(kLooks));
            std::partial_sort(list.begin(), list.begin() + std::ptrdiff_t(n), list.end(), [](const Pair& a, const Pair& b) { return a.far < b.far; });
            list.resize(n);
            order.push_back({areas, &list});
        }
        std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.second->front().far < b.second->front().far; });
        for (const auto& [areas, list] : order) {
            if (stop && *stop) return;
            const Pair& best = list->front();
            const Vec3 a = edges[best.low].at, b = edges[best.high].at;
            if (std::any_of(out.begin(), out.end(), [&](const NavMesh::Join& j) { return length(j.start - a) < kSame && length(j.end - b) < kSame; })) continue;
            float l = 0;
            if (nav.findPath(a, b, options, scratch, path) && path.complete)
                for (size_t k = 1; k < path.points.size(); ++k) l += length(path.points[k].position - path.points[k - 1].position);
            if (l > 0 && l < best.far + kDetour) continue;
            int tries = 0;
            for (const Pair& p : *list) {
                const Vec3 low = edges[p.low].at, high = edges[p.high].at;
                if (tries >= kTries || std::any_of(failed.begin(), failed.end(), [&](const auto& f) { return length(f.first - low) < kFailed && length(f.second - high) < kFailed; }) || !rises(low, high)) continue;
                ++tries;
                // Up somebody may slide along a railing to where it ends, and down stand behind it.
                if (!walks(low, high) || !walks(high, low)) {
                    failed.push_back({low, high});
                    continue;
                }
                out.push_back({areas.first, areas.second, low, high});
                break;
            }
        }
    };
    look(pairsOf(edges, kLow, kHigh, kFar, [](uint32_t, uint32_t) { return true; }));

    // What is still apart may have a long flight between, from one storey to the next.
    std::vector<uint32_t> part(nav.areaCount());
    for (uint32_t a = 0; a < part.size(); ++a) part[a] = nav.island(a);
    std::map<uint32_t, uint32_t> joined;
    const auto root = [&](uint32_t p) {
        for (auto it = joined.find(p); it != joined.end(); it = joined.find(p)) p = it->second;
        return p;
    };
    for (const NavMesh::Join& j : out)
        if (const uint32_t a = root(part[j.from]), b = root(part[j.to]); a != b) joined[a] = b;
    for (uint32_t& p : part) p = root(p);
    look(pairsOf(edges, kHigh, kTall, kLong, [&](uint32_t a, uint32_t b) { return part[a] != part[b]; }));
    return out;
}

}  // namespace rage::game
