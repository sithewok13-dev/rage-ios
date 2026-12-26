#include "engine/game/play/way_out.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>

namespace rage::game {
namespace {

constexpr float kCell = 50, kChest = 60, kKnee = 32, kBody = 20;
constexpr float kUp = 30, kDown = 90;    // from one cell to the next
constexpr float kRoof = 250;
constexpr float kFree = 500;             // of the way from outside, longer than a trailer
constexpr size_t kMostCells = 900;
constexpr int kMostWays = 40;            // searches over the floor,
constexpr float kApart = 120;            // from places so far from each other
constexpr uint32_t kWalls = kContentsSolid | kContentsPlayerClip;

bool clear(const BcmModel& solid, Vec3 a, Vec3 b) {
    TraceHit hit;
    return !traceSegment(solid, a + Vec3{0, 0, kChest}, b + Vec3{0, 0, kChest}, kWalls, hit);
}

// Low things are in the way as well, where the floor does not say that one can go.
bool walks(const BcmModel& solid, Vec3 a, Vec3 b) {
    TraceHit hit;
    return clear(solid, a, b) && !traceSegment(solid, a + Vec3{0, 0, kKnee}, b + Vec3{0, 0, kKnee}, kWalls, hit);
}

// The paths are for characters, some of whom get over a railing where the player does not.
bool walksAlong(const BcmModel& solid, const std::vector<Vec3>& way, float stretch) {
    const Traces trace = [&](Vec3 a, Vec3 b, TraceHit& hit) { return traceSegment(solid, a, b, kWalls, hit); };
    float far = 0;
    for (size_t i = 1; i < way.size() && far < stretch; ++i) {
        const float l = length(way[i] - way[i - 1]);
        Vec3 to = l > stretch - far ? lerp(way[i - 1], way[i], (stretch - far) / l) : way[i];
        if (!walksTo(trace, way[i - 1], to)) return false;
        far += l;
    }
    return true;
}

}  // namespace

bool wayIsFree(const BcmModel& solid, const std::vector<Vec3>& way, float stretch) {
    float far = 0;
    for (size_t i = 1; i < way.size() && far < stretch; ++i) {
        const float l = length(way[i] - way[i - 1]);
        const Vec3 to = l > stretch ? lerp(way[i - 1], way[i], stretch / l) : way[i];
        if (!clear(solid, way[i - 1], to)) return false;
        far += l;
    }
    return true;
}

bool walksTo(const Traces& trace, Vec3 from, Vec3& to) {
    constexpr float kStride = 24, kStep = 24, kHarmless = 130, kKnees = 26, kHead = 78, kHalf = 14;
    const Vec3 d{to.x - from.x, to.y - from.y, 0};
    const float far = length(d);
    if (far < 1) return true;
    const int n = std::min(2000, int(far / kStride) + 1);
    const Vec3 side = Vec3{-d.y, d.x, 0} * (kHalf / far);
    Vec3 at = from;
    TraceHit hit;
    for (int i = 1; i <= n; ++i) {
        const Vec3 flat = from + d * (float(i) / float(n));
        Vec3 next{flat.x, flat.y, at.z};
        // Low enough to step on it, or else it is in the way.
        for (const float s : {0.0f, 1.0f, -1.0f})
            for (const float h : {kKnees, 43.0f, 60.0f, kHead})  // a railing is thin
                if (const Vec3 o = side * s + Vec3{0, 0, h}; trace(at + o, next + o, hit)) return false;
        if (!trace(next + Vec3{0, 0, kKnees}, next - Vec3{0, 0, kHarmless}, hit)) return false;
        if (hit.normal.z < 0.5f && hit.position.z > at.z + 2) return false;
        next.z = hit.position.z;
        if (next.z > at.z + kStep) return false;
        at = next;
    }
    to = at;
    return true;
}

bool hasRoof(const BcmModel& solid, Vec3 at) {
    TraceHit hit;
    return traceSegment(solid, at + Vec3{0, 0, kChest}, at + Vec3{0, 0, kRoof}, kWalls, hit);
}

bool isCutOff(const BcmModel& solid, const NavMesh& nav, Vec3 at) {
    const NavHit floor = nav.nearest(at, 200);
    return !floor || !clear(solid, at, floor.position);
}

bool findWayOut(const BcmModel& solid, const NavMesh& nav, Vec3 from, Vec3 goal, std::vector<Vec3>& out) {
    struct Cell {
        Vec3 at;
        size_t before;
        float cost;
        bool done = false;
    };
    using Key = std::pair<int, int>;
    std::vector<Cell> cells{{from, 0, 0}};
    std::map<Key, size_t> known{{{0, 0}, 0}};
    std::vector<Key> keys{{0, 0}};
    std::priority_queue<std::pair<float, size_t>, std::vector<std::pair<float, size_t>>, std::greater<>> open;
    open.push({0, 0});
    NavScratch scratch;
    NavPath path;
    NavOptions options;
    options.snapDistance = 200;  // the goal may be a thing on a table
    int ways = 0;
    std::vector<Vec3> tried;
    while (!open.empty() && ways < kMostWays) {
        const size_t n = open.top().second;
        open.pop();
        if (cells[n].done) continue;
        cells[n].done = true;
        const Vec3 at = cells[n].at;
        const NavHit floor = n == 0 ? NavHit() : nav.nearest(at, 60);
        if (floor && std::hypot(floor.position.x - at.x, floor.position.y - at.y) < 25 &&
            std::none_of(tried.begin(), tried.end(), [&](Vec3 t) { return lengthSq(t - at) < kApart * kApart; }) && clear(solid, at, floor.position)) {
            tried.push_back(at), ++ways;
            nav.findPath(floor.position, goal, options, scratch, path);
            std::vector<Vec3> rest;
            for (const NavPoint& p : path.points) rest.push_back(p.position);
            if (!rest.empty() && wayIsFree(solid, rest, kFree) && walksAlong(solid, rest, kFree)) {
                out.assign(1, floor.position);
                for (size_t i = n; i != 0; i = cells[i].before) out.push_back(cells[i].at);
                std::reverse(out.begin(), out.end());
                return true;
            }
        }
        for (int i = 0; i < 8 && cells.size() < kMostCells; ++i) {
            constexpr int dx[] = {1, 0, -1, 0, 1, -1, -1, 1}, dy[] = {0, 1, 0, -1, 1, 1, -1, -1};
            const Key key{keys[n].first + dx[i], keys[n].second + dy[i]};
            const float cost = cells[n].cost + (i < 4 ? kCell : kCell * 1.4142f);
            const auto it = known.find(key);
            if (it != known.end() && (cells[it->second].done || cells[it->second].cost <= cost)) continue;
            Vec3 p = it != known.end() ? cells[it->second].at : at + Vec3{float(dx[i]) * kCell, float(dy[i]) * kCell, 0};
            if (it == known.end()) {
                TraceHit hit;
                if (!clear(solid, at, p)) continue;  // the ground may rise
                if (!traceSegment(solid, p + Vec3{0, 0, kChest}, p - Vec3{0, 0, kDown}, kWalls, hit) || hit.normal.z < 0.6f || hit.position.z > at.z + kUp) continue;
                p.z = hit.position.z;
                bool room = walks(solid, at, p);
                for (const Vec3 side : {Vec3{kBody, 0, 0}, Vec3{-kBody, 0, 0}, Vec3{0, kBody, 0}, Vec3{0, -kBody, 0}}) room &= walks(solid, p, p + side);
                if (!room) continue;
                known[key] = cells.size(), keys.push_back(key), cells.push_back({p, n, cost});
                open.push({cost, cells.size() - 1});
            } else if (walks(solid, at, p) && std::fabs(at.z - p.z) < kUp) {
                cells[it->second].before = n, cells[it->second].cost = cost;
                open.push({cost, it->second});
            }
        }
    }
    return false;
}

}  // namespace rage::game
