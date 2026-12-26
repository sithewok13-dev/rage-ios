#include "engine/game/play/way_out.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <queue>

namespace rage::game {
namespace {
constexpr float kPitSquare = 32;

constexpr float kCell = 50, kChest = 60, kKnee = 32, kBody = 20;
constexpr float kUp = 30, kDown = 90;    // from one cell to the next
constexpr float kRoof = 250;
constexpr float kFree = 500;             // of the way from outside, longer than a trailer
constexpr size_t kMostCells = 900;
constexpr size_t kMostWays = 40;         // searches over the floor,
constexpr float kApart = 120;            // from places so far from each other
constexpr int kWayCosts = 8;             // as much as to look from so many places
constexpr uint32_t kWalls = kContentsSolid | kContentsPlayerClip;

bool isClear(const BcmModel& solid, Vec3 a, Vec3 b) {
    TraceHit hit;
    return !traceSegment(solid, a + Vec3{0, 0, kChest}, b + Vec3{0, 0, kChest}, kWalls, hit);
}

// Low things are in the way as well, where the floor does not say that one can go.
bool walks(const BcmModel& solid, Vec3 a, Vec3 b) {
    TraceHit hit;
    return isClear(solid, a, b) && !traceSegment(solid, a + Vec3{0, 0, kKnee}, b + Vec3{0, 0, kKnee}, kWalls, hit);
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
        if (!isClear(solid, way[i - 1], to)) return false;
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

PitSearch::Key PitSearch::keyOf(Vec3 p) const {
    return {int(std::lround((p.x - from_.x) / kPitSquare)), int(std::lround((p.y - from_.y) / kPitSquare)), int(std::floor(p.z / 40))};
}

void PitSearch::begin(Vec3 from) {
    from_ = from, known_.clear(), cells_.clear(), cell_ = 0, way_ = 0, reached_ = {from, from};
    cells_.push_back(from), known_[keyOf(from)] = true;
}

PitSearch::Found PitSearch::step(const Traces& trace, int traces) {
    while (cell_ < cells_.size()) {
        if (traces <= 0) return Found::NotYet;
        const Found found = look(trace, cells_[cell_], way_, traces);
        if (found != Found::NotYet) return stop(), found;
        if (++way_ == 16) way_ = 0, ++cell_;
    }
    return stop(), Found::Pit;
}

PitSearch::Found PitSearch::look(const Traces& trace, Vec3 at, int way, int& traces) {
    constexpr float kUpTo = 80, kAbyss = 4000, kFar = 600, kHalf = 12;
    constexpr int kLeap = 5;
    constexpr size_t kMost = 260;
    TraceHit hit;
    const Vec3 d{std::cos(float(way) * kPi / 8), std::sin(float(way) * kPi / 8), 0}, side = Vec3{-d.y, d.x, 0} * kHalf;
    for (int n = 1; n <= kLeap; ++n) {
        const Vec3 to = at + d * (kPitSquare * float(n));
        bool open = false;
        for (const float h : {30.0f, 60.0f, kUpTo + 20}) {
            bool free = true;
            for (const float s : {0.0f, 1.0f, -1.0f}) free = free && (--traces, !trace(at + side * s + Vec3{0, 0, h}, to + side * s + Vec3{0, 0, h}, hit));
            if (!free) continue;
            open = true;
            --traces;
            if (!trace(to + Vec3{0, 0, h}, to - Vec3{0, 0, kAbyss}, hit)) return Found::NoPit;  // that is no place to stay, but it leads out
            if (hit.position.z > at.z + kUpTo || (hit.normal.z < 0.5f && hit.position.z > at.z - kPitSquare)) continue;  // down a steep slope one slides
            const Vec3 p = hit.position;
            if (!known_.try_emplace(keyOf(p), true).second) continue;
            if (length(p - from_) > kFar || cells_.size() >= kMost) return Found::NoPit;
            cells_.push_back(p);
            for (int c = 0; c < 3; ++c) reached_.min[c] = std::min(reached_.min[c], p[c]), reached_.max[c] = std::max(reached_.max[c], p[c]);
        }
        if (!open) break;
    }
    return Found::NotYet;
}

bool isPit(const Traces& trace, Vec3 from, Aabb& reached) {
    PitSearch search;
    search.begin(from);
    const PitSearch::Found found = search.step(trace, 1 << 30);
    reached = search.reached();
    return found == PitSearch::Found::Pit;
}

bool hasRoof(const BcmModel& solid, Vec3 at) {
    TraceHit hit;
    return traceSegment(solid, at + Vec3{0, 0, kChest}, at + Vec3{0, 0, kRoof}, kWalls, hit);
}

bool isCutOff(const BcmModel& solid, const NavMesh& nav, Vec3 at) {
    const NavHit floor = nav.nearest(at, 200);
    return !floor || !isClear(solid, at, floor.position);
}

void WayOutSearch::begin(Vec3 from, Vec3 goal) {
    clear();
    goal_ = goal, cells_.clear(), known_ = {{{0, 0}, 0}}, keys_.clear(), tried_.clear();
    cells_.push_back({from, 0, 0}), keys_.push_back({0, 0});
    open_.push({0, 0});
}

bool WayOutSearch::step(const BcmModel& solid, const NavMesh& nav, int places, std::vector<Vec3>& out) {
    NavPath path;
    NavOptions options;
    options.snapDistance = 200;  // the goal may be a thing on a table
    for (; !open_.empty() && tried_.size() < kMostWays; --places) {
        if (places <= 0) return false;
        const size_t n = open_.top().second;
        open_.pop();
        if (cells_[n].done) continue;
        cells_[n].done = true;
        const Vec3 at = cells_[n].at;
        const NavHit floor = n == 0 ? NavHit() : nav.nearest(at, 60);
        if (floor && std::hypot(floor.position.x - at.x, floor.position.y - at.y) < 25 &&
            std::none_of(tried_.begin(), tried_.end(), [&](Vec3 t) { return lengthSq(t - at) < kApart * kApart; }) && isClear(solid, at, floor.position)) {
            tried_.push_back(at);
            places -= kWayCosts;
            nav.findPath(floor.position, goal_, options, scratch_, path);
            std::vector<Vec3> rest;
            for (const NavPoint& p : path.points) rest.push_back(p.position);
            if (!rest.empty() && wayIsFree(solid, rest, kFree) && walksAlong(solid, rest, kFree)) {
                out.assign(1, floor.position);
                for (size_t i = n; i != 0; i = cells_[i].before) out.push_back(cells_[i].at);
                std::reverse(out.begin(), out.end());
                clear();
                return true;
            }
        }
        for (int i = 0; i < 8 && cells_.size() < kMostCells; ++i) {
            constexpr int dx[] = {1, 0, -1, 0, 1, -1, -1, 1}, dy[] = {0, 1, 0, -1, 1, 1, -1, -1};
            const Key key{keys_[n].first + dx[i], keys_[n].second + dy[i]};
            const float cost = cells_[n].cost + (i < 4 ? kCell : kCell * 1.4142f);
            const auto it = known_.find(key);
            if (it != known_.end() && (cells_[it->second].done || cells_[it->second].cost <= cost)) continue;
            Vec3 p = it != known_.end() ? cells_[it->second].at : at + Vec3{float(dx[i]) * kCell, float(dy[i]) * kCell, 0};
            if (it == known_.end()) {
                TraceHit hit;
                if (!isClear(solid, at, p)) continue;  // the ground may rise
                if (!traceSegment(solid, p + Vec3{0, 0, kChest}, p - Vec3{0, 0, kDown}, kWalls, hit) || hit.normal.z < 0.6f || hit.position.z > at.z + kUp) continue;
                p.z = hit.position.z;
                bool room = walks(solid, at, p);
                for (const Vec3 side : {Vec3{kBody, 0, 0}, Vec3{-kBody, 0, 0}, Vec3{0, kBody, 0}, Vec3{0, -kBody, 0}}) room &= walks(solid, p, p + side);
                if (!room) continue;
                known_[key] = cells_.size(), keys_.push_back(key), cells_.push_back({p, n, cost});
                open_.push({cost, cells_.size() - 1});
            } else if (walks(solid, at, p) && std::fabs(at.z - p.z) < kUp) {
                cells_[it->second].before = n, cells_[it->second].cost = cost;
                open_.push({cost, it->second});
            }
        }
    }
    clear();
    return false;
}

bool findWayOut(const BcmModel& solid, const NavMesh& nav, Vec3 from, Vec3 goal, std::vector<Vec3>& out) {
    WayOutSearch search;
    for (search.begin(from, goal); search.searching();)
        if (search.step(solid, nav, 1000, out)) return true;
    return false;
}

}  // namespace rage::game
