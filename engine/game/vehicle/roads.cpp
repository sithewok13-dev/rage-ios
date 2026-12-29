#include "engine/game/vehicle/roads.h"

#include <algorithm>
#include <cmath>
#include <queue>

#include "engine/formats/level.h"
#include "engine/game/world/fields.h"

namespace rage::game {
namespace {
constexpr float kWalkCost = 10;  // of a unit on foot, for one who would rather drive
constexpr float kNarrow = 170, kNarrowCost = 2.5f;  // where one drives at walking pace, and how much longer that takes (guess)
constexpr float kWalledCost = 8;
constexpr float kClimbs = 130, kTooSteep = 0.5f, kClimbCost = 20;  // so high and so steep nobody walks up to a road; and how much further it counts for that. Guess
constexpr float kWallWide = 350;  // to either side of a road that is parted at a wall
constexpr float kJoin = 420;  // ends of roads this close to another road meet it
}

bool RoadNetwork::load(std::string_view entities, std::string& error) {
    std::vector<Road> roads;
    EntityFile file;
    if (!parseEntities(entities, file, error, [&](const LevelEntity& e, const DeclNode* edit) {
            if (e.className != "idQuestNavSplinePath") return;
            const Field f = fieldsFrom(edit);
            Road r;
            r.name = e.name;
            r.onFoot = f.boolean("humanPath");
            const std::vector<const Field*> widths = f.list("pathWidth");
            for (const Field* p : f.list("controlPoints")) {
                RoadPoint q;
                q.position = p->vector("");
                if (r.points.size() < widths.size()) q.width = clampf(float(widths[r.points.size()]->number("", q.width)), 40, 2000);
                r.points.push_back(q);
            }
            roads.push_back(std::move(r));
        }))
        return false;
    build(std::move(roads));
    if (empty()) error = "the level has no roads";
    return !empty();
}

void RoadNetwork::build(std::vector<Road> roads) {
    roads_.clear(), first_.clear(), links_.clear(), walkers_.clear(), leapers_.clear(), lies_.clear();
    for (Road& r : roads)
        if (r.points.size() >= 2) roads_.push_back(std::move(r));
    for (const Road& r : roads_) {
        first_.push_back(uint32_t(links_.size()));
        links_.resize(links_.size() + r.points.size());
        walkers_.resize(links_.size(), r.onFoot), leapers_.resize(links_.size(), r.leap);
    }
    auto join = [&](uint32_t a, uint32_t b, float cost, float width) {
        const float drive = width < kNarrow ? kNarrowCost : 1;
        links_[a].push_back({b, cost, drive}), links_[b].push_back({a, cost, drive});
    };
    // Where a road is parted others may end as well, and the piece behind the wall is near enough to be taken for a crossing.
    const auto throughWall = [&](const Road& one, const Road& other, Vec3 a, Vec3 b) {
        return !one.onFoot && !other.onFoot && std::any_of(roads_.begin(), roads_.end(), [&](const Road& gap) {
            if (!gap.onFoot || !gap.whole) return false;
            const Vec3 before = gap.points.front().position, d = gap.points.back().position - before;
            const auto along = [&](Vec3 p) { return dot(p - before, d) / std::max(1.0f, dot(d, d)) - 0.5f; };
            const float from = along(a), to = along(b);
            return (from < 0) != (to < 0) && length(lerp(a, b, from / (from - to)) - (before + d * 0.5f)) < std::min(gap.points.front().width, kWallWide);
        });
    };
    for (size_t i = 0; i < roads_.size(); ++i) {
        const std::vector<RoadPoint>& p = roads_[i].points;
        // They are followed from the goal back.
        for (uint32_t k = 0; roads_[i].leap && k + 1 < p.size(); ++k) links_[first_[i] + k + 1].push_back({first_[i] + k, length(p[k + 1].position - p[k].position), 1});
        for (uint32_t k = 0; !roads_[i].leap && k + 1 < p.size(); ++k) join(first_[i] + k, first_[i] + k + 1, length(p[k + 1].position - p[k].position), (p[k].width + p[k + 1].width) / 2);
        for (const size_t end : {size_t(0), p.size() - 1})
            for (size_t j = 0; j < roads_.size(); ++j) {
                if (j == i || roads_[j].leap || (roads_[i].whole && roads_[i].whole == roads_[j].whole && !roads_[i].onFoot && !roads_[j].onFoot)) continue;
                size_t best = 0;
                float distance = FLT_MAX;
                for (size_t k = 0; k < roads_[j].points.size(); ++k)
                    if (const float d = length(roads_[j].points[k].position - p[end].position); d < distance && d <= kJoin && !throughWall(roads_[i], roads_[j], p[end].position, roads_[j].points[k].position)) distance = d, best = k;
                if (distance <= kJoin) join(first_[i] + uint32_t(end), first_[j] + uint32_t(best), distance, kNarrow);
            }
    }
}

void RoadNetwork::avoid(const std::function<bool(Vec3, Vec3)>& walled) {
    for (uint32_t n = 0; n < links_.size(); ++n)
        for (Link& l : links_[n])
            if (!leapers_[n] && walled(pointOf(n), pointOf(l.to))) l.drive *= kWalledCost;
}

namespace {
// From a to b, by the ends of short pieces across a strip `side` wide to either hand; empty if that does not do.
std::vector<Vec3> roundabout(Vec3 a, Vec3 b, float side, const std::function<bool(Vec3, Vec3)>& free, const std::function<bool(Vec3&)>& ground) {
    constexpr float kAlong = 150, kAcross = 100;
    const Vec3 d = b - a, flat = normalize(Vec3{d.x, d.y, 0}), left{-flat.y, flat.x, 0};
    const int rows = std::clamp(int(length(d) / kAlong), 2, 60), half = int(side / kAcross), across = 2 * half + 1;
    struct Spot {
        Vec3 at;
        float cost = FLT_MAX;
        int from = -1;
        bool there = false;
    };
    std::vector<Spot> spots(size_t(rows + 1) * size_t(across));
    const auto spot = [&](int row, int k) -> Spot& { return spots[size_t(row) * size_t(across) + size_t(k)]; };
    spot(0, half) = {a, 0, -1, true}, spot(rows, half) = {b, FLT_MAX, -1, true};
    for (int row = 1; row < rows; ++row)
        for (int k = 0; k < across; ++k) {
            Spot& s = spot(row, k);
            s.at = a + d * (float(row) / float(rows)) + left * (float(k - half) * kAcross);
            s.there = ground(s.at);
        }
    for (int row = 1; row <= rows; ++row)
        for (int k = 0; k < across; ++k) {
            Spot& s = spot(row, k);
            if (!s.there) continue;
            for (const int by : {0, 1, -1, 2, -2}) {
                if (k + by < 0 || k + by >= across) continue;
                const Spot& p = spot(row - 1, k + by);
                if (!p.there || p.cost == FLT_MAX) continue;
                if (const float c = p.cost + length(s.at - p.at); c < s.cost && free(p.at, s.at)) s.cost = c, s.from = k + by;
            }
        }
    std::vector<Vec3> way;
    if (spot(rows, half).cost == FLT_MAX) return way;
    for (int row = rows, k = half; row > 0; k = spot(row, k).from, --row)
        if (row < rows) way.push_back(spot(row, k).at);
    std::reverse(way.begin(), way.end());
    // Without needless corners.
    std::vector<Vec3> out;
    Vec3 at = a;
    for (size_t i = 0; i < way.size(); ++i) {
        const Vec3 next = i + 1 < way.size() ? way[i + 1] : b;
        if (length(next - at) < 600 && free(at, next)) continue;
        out.push_back(way[i]), at = way[i];
    }
    return out;
}
}  // namespace

int RoadNetwork::bend(const std::function<bool(Vec3, Vec3)>& free, const std::function<bool(Vec3&)>& ground) {
    int bent = 0;
    std::vector<Road> roads = roads_;
    for (Road& r : roads) {
        if (r.onFoot || r.leap) continue;
        std::vector<RoadPoint> points{r.points.front()};
        for (size_t k = 1; k < r.points.size(); ++k) {
            const RoadPoint a = r.points[k - 1], b = r.points[k];
            Vec3 from = a.position, to = b.position;
            if (length(to - from) > 300 && ground(from) && ground(to) && !free(from, to)) {
                const float width = std::min(a.width, b.width);
                std::vector<Vec3> way;
                for (const float side : {300.0f, 700.0f, 1300.0f}) {
                    if (way.empty() && (side == 300 || width > side / 2)) way = roundabout(from, to, std::min(side, width), free, ground);
                }
                bent += !way.empty();
                for (const Vec3& p : way) points.push_back({p, std::min(width, 300.0f), false});
            }
            points.push_back(b);
        }
        r.points = std::move(points);
    }
    if (bent) build(std::move(roads));
    return bent;
}

int RoadNetwork::lower(const std::function<bool(Vec3, Vec3)>& free, const std::function<bool(Vec3&)>& ground) {
    constexpr float kHangs = 100;
    int lowered = 0;
    std::vector<Road> roads = roads_;
    for (Road& r : roads) {
        if (r.onFoot || r.leap) continue;
        for (size_t k = 1; k + 1 < r.points.size(); ++k) {
            Vec3 at = r.points[k].position, before = r.points[k - 1].position, behind = r.points[k + 1].position;
            if (!ground(at) || r.points[k].position.z - at.z < kHangs || !ground(before) || !ground(behind)) continue;
            if (!free(before, at) || !free(at, behind)) continue;
            r.points[k].position = at, ++lowered;
        }
    }
    if (lowered) build(std::move(roads));
    return lowered;
}

int RoadNetwork::unbury(const std::function<bool(Vec3)>& buried, const std::function<bool(Vec3, Vec3)>& free, const std::function<bool(Vec3&)>& ground) {
    constexpr float kEvery = 100, kFar = 1200, kSame = 10;
    int moved = 0;
    std::vector<Road> roads = roads_;
    const auto leads = [&](Vec3 a, Vec3 b) {
        if (free(a, b)) return true;
        for (const float side : {300.0f, 700.0f, 1300.0f})
            if (!roundabout(a, b, side, free, ground).empty()) return true;
        return false;
    };
    std::vector<Vec3> done;
    for (size_t r = 0; r < roads.size(); ++r) {
        if (roads[r].onFoot || roads[r].leap) continue;
        for (size_t k = 0; k < roads[r].points.size(); ++k) {
            const Vec3 at = roads[r].points[k].position;
            if (std::any_of(done.begin(), done.end(), [&](Vec3 p) { return length(p - at) < kSame; }) || !buried(at)) continue;
            done.push_back(at);
            std::vector<Vec3> beside;  // on all the roads that lead there
            for (const Road& o : roads)
                for (size_t i = 0; i < o.points.size() && !o.onFoot && !o.leap; ++i) {
                    if (length(o.points[i].position - at) >= kSame) continue;
                    for (const size_t j : {i - 1, i + 1})
                        if (Vec3 p; j < o.points.size() && (p = o.points[j].position, !buried(p) && ground(p))) beside.push_back(p);
                }
            if (beside.empty()) continue;
            std::vector<std::pair<float, Vec3>> places;
            const int most = int(kFar / kEvery);
            for (int x = -most; x <= most; ++x)
                for (int y = -most; y <= most; ++y)
                    if (const Vec3 d{float(x) * kEvery, float(y) * kEvery, 0}; length(d) <= kFar && length(d) > 0) places.push_back({length(d), at + d});
            std::sort(places.begin(), places.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            for (const auto& place : places) {
                const float far = place.first;
                Vec3 to = place.second;  // ground() sets it down
                if (buried(to) || !ground(to) || std::fabs(to.z - at.z) > std::max(100.0f, far / 2) || !std::all_of(beside.begin(), beside.end(), [&](Vec3 p) { return leads(p, to); })) continue;
                for (Road& o : roads)
                    for (RoadPoint& p : o.points)
                        if (length(p.position - at) < kSame) p.position = to;
                done.push_back(to), ++moved;
                break;
            }
        }
    }
    if (moved) build(std::move(roads));
    return moved;
}

int RoadNetwork::part(const std::function<bool(const RoadPoint&, const RoadPoint&, Vec3&)>& shut) {
    constexpr float kBefore = 120;  // of the wall, for the middle of the vehicle
    int parted = 0;
    std::vector<Road> roads;
    for (const Road& r : roads_) {
        Road piece = r;
        if (r.onFoot || r.leap) {
            roads.push_back(std::move(piece));
            continue;
        }
        piece.points = {r.points.front()};
        for (size_t k = 1; k < r.points.size(); ++k) {
            const RoadPoint &a = r.points[k - 1], &b = r.points[k];
            if (Vec3 at; shut(a, b, at)) {
                if (piece.whole == 0) piece.whole = int(roads.size()) + 1;
                const Vec3 d = normalize(b.position - a.position);
                // At least a little of the road is left on either side, or it would be none.
                const float far = length(at - a.position), all = length(b.position - a.position);
                RoadPoint before = a, behind = b;
                before.position = a.position + d * std::max(1.0f, far - kBefore), behind.position = a.position + d * std::min(all - 1, far + kBefore);
                piece.points.push_back(before);
                Road gap{r.name, {before, behind}, true, piece.whole};
                for (RoadPoint& p : gap.points) p.onFoot = true;
                roads.push_back(piece), roads.push_back(std::move(gap));
                piece.points = {behind};
                ++parted;
            }
            piece.points.push_back(b);
        }
        roads.push_back(std::move(piece));
    }
    if (parted) build(std::move(roads));
    return parted;
}

void RoadNetwork::add(Road road) {
    std::vector<Road> roads = roads_;
    roads.push_back(std::move(road));
    build(std::move(roads));
}

void RoadNetwork::settle(const std::function<bool(Vec3&)>& ground) {
    constexpr float kEvery = 200, kFar = 200;  // what is further off is not the ground of this road, but what a bridge leads over
    lies_.assign(links_.size(), {});
    for (size_t r = 0; r < roads_.size(); ++r)
        for (size_t k = 0; k + 1 < roads_[r].points.size(); ++k) {
            const Vec3 a = roads_[r].points[k].position, b = roads_[r].points[k + 1].position;
            const int parts = std::clamp(int(length(b - a) / kEvery) + 1, 1, 200);
            std::vector<float>& all = lies_[first_[r] + k];
            if (roads_[r].onFoot || roads_[r].leap) continue;  // those keep close to the floor
            for (int i = 0; i <= parts; ++i) {
                const Vec3 on = lerp(a, b, float(i) / float(parts));
                Vec3 p = on;
                all.push_back(ground(p) && std::fabs(p.z - on.z) < kFar ? p.z - on.z : 0);
            }
        }
}

float RoadNetwork::lies(size_t road, float along) const {
    if (lies_.empty()) return 0;
    const size_t k = std::min(size_t(along), roads_[road].points.size() - 2);
    const std::vector<float>& all = lies_[first_[road] + k];
    if (all.empty()) return 0;
    const float at = clampf(along - float(k), 0, 1) * float(all.size() - 1);
    const size_t i = std::min(size_t(at), all.size() - 2);
    return all[i] + (all[i + 1] - all[i]) * (at - float(i));
}

Vec3 RoadNetwork::pointOf(uint32_t node) const {
    const size_t road = size_t(std::upper_bound(first_.begin(), first_.end(), node) - first_.begin()) - 1;
    return roads_[road].points[node - first_[road]].position;
}

bool RoadNetwork::crosses(const Aabb& box, Vec3 a, Vec3 b) {
    float t0 = 0, t1 = 1;
    const float from[] = {a.x, a.y, a.z}, to[] = {b.x, b.y, b.z}, lo[] = {box.min.x, box.min.y, box.min.z}, hi[] = {box.max.x, box.max.y, box.max.z};
    for (int i = 0; i < 3; ++i) {
        const float d = to[i] - from[i];
        if (std::fabs(d) < 1e-4f) {
            if (from[i] < lo[i] || from[i] > hi[i]) return false;
            continue;
        }
        const float x = (lo[i] - from[i]) / d, y = (hi[i] - from[i]) / d;
        t0 = std::max(t0, std::min(x, y)), t1 = std::min(t1, std::max(x, y));
    }
    return t0 <= t1;
}

namespace {
bool crossesAny(const std::vector<Aabb>& boxes, Vec3 a, Vec3 b) {
    // Roads lie on the ground, which may be a little under a gate.
    a.z += 30, b.z += 30;
    const Vec3 low = vmin(a, b), high = vmax(a, b);
    return std::any_of(boxes.begin(), boxes.end(), [&](const Aabb& box) {
        // Nearly all of them are somewhere else.
        if (box.min.x > high.x || box.max.x < low.x || box.min.y > high.y || box.max.y < low.y) return false;
        return RoadNetwork::crosses(box, a, b);
    });
}
}  // namespace

float RoadNetwork::toWalk(Vec3 from, Vec3 to) {
    const float up = to.z - from.z, flat = std::hypot(to.x - from.x, to.y - from.y);
    return length(to - from) + (up > kClimbs && up > kTooSteep * flat ? kClimbCost * up : 0);
}

RoadNetwork::Place RoadNetwork::nearest(Vec3 p, bool onFoot, const std::vector<Aabb>& closed, bool climbs, bool leaps) const {
    Place out;
    float least = out.distance;
    for (size_t i = 0; i < roads_.size(); ++i) {
        if ((roads_[i].onFoot && !onFoot) || (roads_[i].leap && !leaps)) continue;
        for (size_t k = 0; k + 1 < roads_[i].points.size(); ++k) {
            const RoadPoint &a = roads_[i].points[k], &b = roads_[i].points[k + 1];
            const Vec3 e = b.position - a.position;
            const float l = lengthSq(e), t = l > 0 ? clampf(dot(p - a.position, e) / l, 0, 1) : 0;
            const Vec3 on = a.position + e * t;
            Vec3 q = on;
            // Looking it up takes longer than most of them are worth.
            if (climbs && std::hypot(q.x - p.x, q.y - p.y) < least) q.z += lies(i, float(k) + t);
            if (const float d = climbs ? toWalk(p, q) : length(p - q); d < least && (closed.empty() || !crossesAny(closed, p, q))) least = d, out = {i, float(k) + t, on, a.width + (b.width - a.width) * t, length(p - q)};
        }
    }
    return out;
}

std::vector<RoadPoint> RoadNetwork::route(Vec3 from, Vec3 to, Use use, float spacing, const std::vector<Aabb>& closed) const {
    std::vector<RoadPoint> way;
    std::vector<std::pair<size_t, float>> at;  // the road of each, and where on it
    const Place a = nearest(from, use == Use::Walk, closed, use == Use::Walk, use == Use::LeapThenWalk), b = nearest(to, use != Use::Drive, {}, false, use == Use::LeapThenWalk);
    if (!a || !b) return way;
    // Along one road there is nothing to choose, unless it is a bad one to drive on.
    const auto bad = [&] {
        const size_t first = size_t(std::min(a.along, b.along)), last = size_t(std::max(a.along, b.along));
        for (size_t k = first; use != Use::Walk && first < last && k <= last && k + 1 < roads_[a.road].points.size(); ++k)
            for (const Link& l : links_[first_[a.road] + k])
                if (l.to == first_[a.road] + k + 1 && l.drive > 1) return true;
        return false;
    };
    if (a.road == b.road && !bad()) {
        const std::vector<RoadPoint>& p = roads_[a.road].points;
        const auto pass = [&](size_t k) { way.push_back({p[k].position, p[k].width, roads_[a.road].onFoot}), at.push_back({a.road, float(k)}); };
        way.push_back({a.position, a.width, roads_[a.road].onFoot}), at.push_back({a.road, a.along});
        if (a.along <= b.along)
            for (size_t k = size_t(a.along) + 1; float(k) < b.along; ++k) pass(k);
        else
            for (size_t k = size_t(std::ceil(a.along)); k-- > 0 && float(k) > b.along;) pass(k);
        way.push_back({b.position, b.width, roads_[b.road].onFoot}), at.push_back({b.road, b.along});
        for (size_t i = 1; i < way.size(); ++i)
            if (!closed.empty() && crossesAny(closed, way[i - 1].position, way[i].position)) {
                way.clear(), at.clear();
                break;
            }
    }
    if (way.empty()) {
        // From b's two neighbours back to a's, so that following the links leads the right way. Every node counts twice:
        // for somebody in a vehicle, and behind that once more for one on foot. Who has got off walks all the rest.
        const uint32_t count = uint32_t(links_.size());
        std::vector<float> cost(2 * size_t(count), FLT_MAX);
        std::vector<uint32_t> next(cost.size(), UINT32_MAX);
        const float step = use == Use::Walk ? 1 : kWalkCost;
        using Entry = std::pair<float, uint32_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
        const auto reach = [&](uint32_t n, float c, uint32_t by) {
            if (c < cost[n]) cost[n] = c, next[n] = by, open.push({c, n});
        };
        auto ends = [&](const Place& p, auto&& fn) {
            const size_t k = std::min(size_t(p.along), roads_[p.road].points.size() - 2);
            for (size_t i : {k, k + 1}) fn(first_[p.road] + uint32_t(i), length(roads_[p.road].points[i].position - p.position));
        };
        ends(b, [&](uint32_t n, float d) {
            if (!closed.empty() && crossesAny(closed, pointOf(n), b.position)) return;
            if (use != Use::Drive) reach(n + count, d * step, UINT32_MAX);
            if (use != Use::Walk && !walkers_[n]) reach(n, d, UINT32_MAX);
        });
        while (!open.empty()) {
            const auto [c, n] = open.top();
            open.pop();
            if (c > cost[n]) continue;
            const bool walks = n >= count;
            const uint32_t here = walks ? n - count : n;
            if (walks && use != Use::Walk && !walkers_[here]) reach(here, c, n);  // one gets off there
            for (const Link& l : links_[here]) {
                if ((!walks && walkers_[l.to]) || (leapers_[l.to] && (walks || use != Use::LeapThenWalk))) continue;
                const float d = c + l.cost * (walks ? step : l.drive);
                const uint32_t to = walks ? l.to + count : l.to;
                if (d < cost[to] && (closed.empty() || !crossesAny(closed, pointOf(here), pointOf(l.to)))) reach(to, d, n);
            }
        }
        uint32_t node = UINT32_MAX;
        float best = FLT_MAX;
        ends(a, [&](uint32_t n, float d) {
            if (!closed.empty() && crossesAny(closed, a.position, pointOf(n))) return;
            const uint32_t k = use == Use::Walk || walkers_[n] ? n + count : n;
            if (cost[k] < FLT_MAX && cost[k] + d < best) best = cost[k] + d, node = k;
        });
        if (node == UINT32_MAX) return way;
        way.push_back({a.position, a.width, roads_[a.road].onFoot}), at.push_back({a.road, a.along});
        for (uint32_t last = UINT32_MAX; node != UINT32_MAX; last = node, node = next[node]) {
            const uint32_t n = node % count;
            if (last == n && node != n) continue;  // the same place, now on foot
            const size_t road = size_t(std::upper_bound(first_.begin(), first_.end(), n) - first_.begin()) - 1;
            way.push_back(roads_[road].points[n - first_[road]]), at.push_back({road, float(n - first_[road])});
            way.back().onFoot = node >= count && (use != Use::Walk || roads_[road].onFoot);
        }
        way.push_back({b.position, b.width, roads_[b.road].onFoot || ((use == Use::DriveThenWalk || use == Use::LeapThenWalk) && way.back().onFoot)}), at.push_back({b.road, b.along});
    }
    std::vector<RoadPoint> fine;
    for (size_t n = 0; n < way.size(); ++n) {
        const RoadPoint& p = way[n];
        if (n > 0) {
            const RoadPoint& last = way[n - 1];
            const float l = length(p.position - last.position);
            const int parts = std::max(1, int(std::ceil(l / std::max(1.0f, spacing))));
            for (int i = 1; i < parts; ++i) {
                const float t = float(i) / float(parts);
                fine.push_back({lerp(last.position, p.position, t), last.width + (p.width - last.width) * t, last.onFoot || p.onFoot});
                if (use == Use::Walk && at[n].first == at[n - 1].first) fine.back().position.z += lies(at[n].first, at[n - 1].second + (at[n].second - at[n - 1].second) * t);
            }
            if (l < 1) continue;
        }
        fine.push_back(p);
        if (use == Use::Walk) fine.back().position.z += lies(at[n].first, at[n].second);
    }
    return fine;
}

}  // namespace rage::game
