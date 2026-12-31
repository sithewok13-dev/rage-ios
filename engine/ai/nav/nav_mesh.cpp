#include "engine/ai/nav/nav_mesh.h"

#include <algorithm>
#include <atomic>
#include <functional>

#include "engine/formats/resources.h"

namespace rage {
namespace {

constexpr uint32_t kNoNode = 0xffffffffu;
constexpr float kEdgeSlack = 1.5f;  // stored positions are rounded to whole units
constexpr float kOnStairs = 35;  // from the line between the ends of stairs to somebody on them
constexpr float kWalkSlack = 1.0f;  // straight walks may touch corners and run along walls

float cross2(Vec3 a, Vec3 b) { return a.x * b.y - a.y * b.x; }
float distanceXY(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y); }

Vec3 closestOnSegmentXY(Vec3 a, Vec3 b, Vec3 p) {
    const Vec3 d = b - a;
    const float l = d.x * d.x + d.y * d.y;
    const float t = l > 1e-6f ? clampf(((p.x - a.x) * d.x + (p.y - a.y) * d.y) / l, 0, 1) : 0;
    return a + d * t;
}

bool inside(const Aabb& b, Vec3 p) {
    return p.x > b.min.x && p.x < b.max.x && p.y > b.min.y && p.y < b.max.y && p.z > b.min.z && p.z < b.max.z;
}

bool segmentHitsBox(Vec3 a, Vec3 b, const Aabb& box) {
    float lo = 0, hi = 1;
    const Vec3 d = b - a;
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d[i]) < 1e-6f) {
            if (a[i] <= box.min[i] || a[i] >= box.max[i]) return false;
            continue;
        }
        float t0 = (box.min[i] - a[i]) / d[i], t1 = (box.max[i] - a[i]) / d[i];
        if (t0 > t1) std::swap(t0, t1);
        lo = std::max(lo, t0), hi = std::min(hi, t1);
        if (lo >= hi) return false;
    }
    return true;
}

bool moveOf(uint32_t type, NavMove& move) {
    if (type & AasReach::kTraversalMask) return move = NavMove::Traversal, true;
    switch (type) {
        case AasReach::kWalk: return move = NavMove::Walk, true;
        case AasReach::kDrop: return move = NavMove::Drop, true;
        case AasReach::kBarrierDown: return move = NavMove::BarrierDown, true;
        case AasReach::kBarrierUp: return move = NavMove::BarrierUp, true;
        default: return false;
    }
}

// Convex hull of pts in place, counter-clockwise.
void makeConvex(std::vector<Vec2>& pts, std::vector<Vec2>& hull) {
    std::sort(pts.begin(), pts.end(), [](Vec2 a, Vec2 b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    hull.clear();
    auto add = [&](Vec2 p, size_t keep) {
        while (hull.size() >= keep + 2) {
            const Vec2 u = hull[hull.size() - 1] - hull[hull.size() - 2], v = p - hull[hull.size() - 2];
            if (u.x * v.y - u.y * v.x > 0) break;
            hull.pop_back();
        }
        hull.push_back(p);
    };
    for (const Vec2& p : pts) add(p, 0);
    const size_t lower = hull.size() - 1;
    for (size_t i = pts.size() - 1; i-- > 0;) add(pts[i], lower);
    hull.pop_back();
}

}  // namespace

float NavPath::length() const {
    float l = 0;
    for (size_t i = 1; i < points.size(); ++i) l += rage::length(points[i].position - points[i - 1].position);
    return l;
}

bool NavMesh::build(const AasFile& file, std::string& error) {
    *this = NavMesh{};
    settings_ = file.settings;
    const Vec3 size = settings_.bounds.max;
    radius_ = std::max(0.0f, std::min(size.x, size.y));
    cover_ = file.cover;
    if (!cover_.empty()) cover_.erase(cover_.begin());  // the first is a dummy
    traversals_ = file.traversals;

    areas_.resize(file.areas.size());
    size_t usable = 0;
    std::vector<Vec2> points, hull;
    for (size_t i = 1; i < file.areas.size(); ++i) {
        const AasArea& in = file.areas[i];
        Area& a = areas_[i];
        a.first = uint32_t(corners_.size());
        for (unsigned k = in.numEdges; k-- > 0;) {  // the file has them clockwise
            const Vec3 v = file.vertices[file.areaVertex(in, k)];
            if (corners_.size() == a.first || distanceXY(v, corners_.back()) > 0.01f) corners_.push_back(v);
        }
        while (corners_.size() > a.first + 1 && distanceXY(corners_.back(), corners_[a.first]) <= 0.01f) corners_.pop_back();
        a.count = uint32_t(corners_.size()) - a.first;
        float twiceArea = 0;
        for (uint32_t k = 1; k + 1 < a.count; ++k)
            twiceArea += cross2(corners_[a.first + k] - corners_[a.first], corners_[a.first + k + 1] - corners_[a.first]);
        if (!(twiceArea > 0.1f)) {
            corners_.resize(a.first);
            a.count = 0;
            continue;
        }
        for (uint32_t k = 0; k < a.count; ++k) a.box.add(corners_[a.first + k]);
        ++usable;
        // A few outlines are concave, nearly all by a fraction of a unit at a needless corner. For those
        // few that really are (28 of 30,059 by more than a unit) the hull is slightly generous.
        points.clear();
        for (uint32_t k = 0; k < a.count; ++k) points.push_back({corners_[a.first + k].x, corners_[a.first + k].y});
        makeConvex(points, hull);
        a.firstHull = uint32_t(hull_.size()), a.hullCount = uint32_t(hull.size());
        hull_.insert(hull_.end(), hull.begin(), hull.end());
    }
    if (!usable) {
        error = "navigation file: no walkable areas";
        *this = NavMesh{};
        return false;
    }

    // Links, grouped by the area they leave.
    auto use = [&](const AasReach& r) {
        NavMove m;
        return r.from != r.to && areas_[r.from].count && areas_[r.to].count && moveOf(r.type, m);
    };
    for (const AasReach& r : file.reaches) areas_[r.from].linkCount += use(r);
    uint32_t total = 0;
    for (Area& a : areas_) a.firstLink = total, total += a.linkCount, a.linkCount = 0;
    links_.resize(total);
    for (const AasReach& r : file.reaches) {
        if (!use(r)) continue;
        Area& from = areas_[r.from];
        const Area& to = areas_[r.to];
        Link& l = links_[from.firstLink + from.linkCount++];
        moveOf(r.type, l.move);
        l.start = r.start, l.end = r.end, l.to = r.to;
        l.seconds = float(r.time) / 100.0f;
        l.left = l.right = (r.start + r.end) * 0.5f;
        if (l.move == NavMove::Traversal) {
            // Times of animated moves look like 30 Hz frames; that fits the length of the moves best.
            l.seconds = float(r.time) / 30.0f;
            for (size_t t = 1; t < traversals_.size(); ++t)
                if (traversals_[t].from == r.from && traversals_[t].to == r.to &&
                    lengthSq(traversals_[t].start - r.start) < 9 && lengthSq(traversals_[t].end - r.end) < 9) {
                    l.traversal = int32_t(t);
                    break;
                }
        }
        if (l.move != NavMove::Walk) continue;

        // The border: where an edge of one area runs along an edge of the other near the stored point.
        float best = 0;
        for (uint32_t i = 0; i < from.count; ++i) {
            const Vec3 a = corners_[from.first + i], b = corners_[from.first + (i + 1) % from.count];
            if (distanceXY(closestOnSegmentXY(a, b, r.start), r.start) > 2 * kEdgeSlack) continue;
            const float len = distanceXY(a, b);
            const Vec3 dir = (b - a) * (1 / len);
            for (uint32_t k = 0; k < to.count; ++k) {
                const Vec3 c = corners_[to.first + k], d = corners_[to.first + (k + 1) % to.count];
                // Neighbours go round the other way, so d..c runs along a..b.
                if (std::fabs(cross2(dir, c - a)) > kEdgeSlack || std::fabs(cross2(dir, d - a)) > kEdgeSlack) continue;
                const float t0 = std::max(0.0f, (d.x - a.x) * dir.x + (d.y - a.y) * dir.y);
                const float t1 = std::min(len, (c.x - a.x) * dir.x + (c.y - a.y) * dir.y);
                if (t1 - t0 > best) {
                    best = t1 - t0;
                    l.right = a + dir * t0, l.left = a + dir * t1;  // going out over a..b, the start of it is on the right
                }
            }
        }
    }

    findIslands();
    return true;
}

size_t NavMesh::joinDoors(const std::vector<Vec3>& doors, float reach) {
    // Floors that belong together by whatever link, in whichever direction.
    std::vector<uint32_t> group(areas_.size());
    for (size_t i = 0; i < group.size(); ++i) group[i] = uint32_t(i);
    const auto root = [&](uint32_t i) {
        while (group[i] != i) i = group[i] = group[group[i]];
        return i;
    };
    std::vector<std::pair<uint32_t, Link>> added;
    for (size_t i = 0; i < areas_.size(); ++i)
        for (uint32_t k = 0; k < areas_[i].linkCount; ++k) group[root(uint32_t(i))] = root(links_[areas_[i].firstLink + k].to);
    const float step = std::max(settings_.maxStepHeight, 1.0f), speed = settings_.groundSpeed > 1 ? settings_.groundSpeed : 260.0f;
    for (const Vec3 door : doors) {
        if (!isFinite(door)) continue;
        std::vector<uint32_t> near;
        for (size_t i = 1; i < areas_.size(); ++i)
            if (areas_[i].count && lengthSq(closestOnArea(areas_[i], door) - door) < reach * reach) near.push_back(uint32_t(i));
        float best = reach;
        uint32_t from = 0, to = 0;
        Vec3 a, b;
        for (const uint32_t i : near)
            for (const uint32_t j : near) {
                if (root(i) == root(j)) continue;
                Vec3 p = closestOnArea(areas_[i], door), q = closestOnArea(areas_[j], p);
                for (int n = 0; n < 4; ++n) p = closestOnArea(areas_[i], q), q = closestOnArea(areas_[j], p);
                if (std::fabs(p.z - q.z) > step || length(p - q) >= best || lengthSq((p + q) * 0.5f - door) > reach * reach) continue;
                best = length(p - q), from = i, to = j, a = p, b = q;
            }
        if (!from) continue;
        group[root(from)] = root(to);
        Link l;
        l.start = a, l.end = b, l.left = l.right = (a + b) * 0.5f, l.to = to, l.move = NavMove::Door, l.seconds = best / speed;
        added.emplace_back(from, l);
        std::swap(l.start, l.end), l.to = from;
        added.emplace_back(to, l);
    }
    if (added.empty()) return 0;
    std::vector<Link> all;
    all.reserve(links_.size() + added.size());
    for (size_t i = 0; i < areas_.size(); ++i) {
        Area& area = areas_[i];
        const uint32_t first = uint32_t(all.size());
        all.insert(all.end(), links_.begin() + area.firstLink, links_.begin() + area.firstLink + area.linkCount);
        for (const auto& [from, link] : added)
            if (from == i) all.push_back(link);
        area.firstLink = first, area.linkCount = uint32_t(all.size()) - first;
    }
    links_ = std::move(all);
    findIslands();
    return added.size() / 2;
}

void NavMesh::join(const std::vector<Join>& joins) {
    std::vector<std::vector<Link>> more(areas_.size());
    for (const Join& j : joins) {
        if (j.from >= areas_.size() || j.to >= areas_.size() || !areas_[j.from].count || !areas_[j.to].count) continue;
        for (const bool back : {false, true}) {
            Link l;
            l.start = back ? j.end : j.start, l.end = back ? j.start : j.end, l.to = back ? j.from : j.to;
            l.left = l.right = (l.start + l.end) * 0.5f;
            l.move = NavMove::Stairs;
            more[back ? j.to : j.from].push_back(l);
        }
    }
    std::vector<Link> links;
    for (uint32_t i = 0; i < areas_.size(); ++i) {
        Area& a = areas_[i];
        const auto first = links_.begin() + std::ptrdiff_t(a.firstLink);
        const uint32_t at = uint32_t(links.size());
        links.insert(links.end(), first, first + std::ptrdiff_t(a.linkCount));
        links.insert(links.end(), more[i].begin(), more[i].end());
        a.firstLink = at, a.linkCount = uint32_t(links.size()) - at;
    }
    links_ = std::move(links);
    stairs_.clear();
    for (uint32_t i = 0; i < links_.size(); ++i)
        if (links_[i].move == NavMove::Stairs) stairs_.push_back(i);
    findIslands();
}

void NavMesh::changed() {
    static std::atomic<uint64_t> last{0};
    id_ = ++last;
    ends_.clear(), ends_.reserve(links_.size());
    for (const Link& l : links_) ends_.push_back({l.end, l.to});
}

void NavMesh::findIslands() {
    changed();
    islands_.resize(areas_.size());
    for (uint32_t i = 0; i < islands_.size(); ++i) islands_[i] = i;
    const auto root = [&](uint32_t i) {
        while (islands_[i] != i) i = islands_[i] = islands_[islands_[i]];
        return i;
    };
    for (uint32_t i = 0; i < areas_.size(); ++i)
        for (uint32_t k = 0; k < areas_[i].linkCount; ++k)
            if (const Link& l = links_[areas_[i].firstLink + k]; l.move != NavMove::Traversal) islands_[root(i)] = root(l.to);
    for (uint32_t i = 0; i < islands_.size(); ++i) islands_[i] = root(i);
}

bool NavMesh::containsXY(const Area& a, float x, float y, float slack) const {
    if (x < a.box.min.x - slack || x > a.box.max.x + slack || y < a.box.min.y - slack || y > a.box.max.y + slack) return false;
    for (uint32_t i = 0; i < a.hullCount; ++i) {
        const Vec2 p = hull_[a.firstHull + i], q = hull_[a.firstHull + (i + 1) % a.hullCount];
        const float side = (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x);
        if (side < -slack * length(q - p)) return false;
    }
    return a.hullCount != 0;
}

// Areas can cover several steps or bumps, so they are not flat: interpolate over a fan around the middle.
float NavMesh::floorHeight(const Area& a, float x, float y) const {
    Vec3 mid;
    for (uint32_t i = 0; i < a.count; ++i) mid += corners_[a.first + i];
    mid = mid * (1.0f / float(a.count));
    const Vec3 p{x - mid.x, y - mid.y, 0};
    float best = -FLT_MAX, height = mid.z;
    for (uint32_t i = 0; i < a.count; ++i) {
        const Vec3 u = corners_[a.first + i] - mid, v = corners_[a.first + (i + 1) % a.count] - mid;
        const float det = cross2(u, v);
        if (det < 1e-3f) continue;
        const float s = cross2(p, v) / det, t = cross2(u, p) / det;
        const float in = std::min(std::min(s, t), 0.0f);
        if (in > best) best = in, height = mid.z + s * u.z + t * v.z;
    }
    return clampf(height, a.box.min.z, a.box.max.z);
}

Vec3 NavMesh::closestOnArea(const Area& a, Vec3 p) const {
    if (containsXY(a, p.x, p.y, 0)) return {p.x, p.y, floorHeight(a, p.x, p.y)};
    Vec3 best = corners_[a.first];
    float bestDistance = FLT_MAX;
    for (uint32_t i = 0; i < a.count; ++i) {
        const Vec3 c = closestOnSegmentXY(corners_[a.first + i], corners_[a.first + (i + 1) % a.count], p);
        const float d = distanceXY(c, p);
        if (d < bestDistance) bestDistance = d, best = c;
    }
    return best;
}

NavHit NavMesh::nearest(Vec3 p, float maxDistance) const {
    NavHit hit;
    if (!isFinite(p) || !(maxDistance >= 0)) return hit;
    float bestScore = FLT_MAX;
    for (size_t i = 1; i < areas_.size(); ++i) {
        const Area& a = areas_[i];
        if (!a.count) continue;
        const Vec3 gap = vmax(vmax(a.box.min - p, p - a.box.max), Vec3{0, 0, 0});
        const float bound = lengthSq(gap);
        if (bound > maxDistance * maxDistance || bound >= bestScore) continue;
        const Vec3 c = closestOnArea(a, p);
        const Vec3 d = c - p;
        if (lengthSq(d) > maxDistance * maxDistance) continue;
        // Floor over one's head counts as twice as far, except within a step.
        const float dz = d.z > settings_.maxStepHeight ? 2 * d.z : d.z;
        const float score = d.x * d.x + d.y * d.y + dz * dz;
        if (score < bestScore) {
            bestScore = score;
            hit.area = uint32_t(i), hit.position = c, hit.distance = length(d);
        }
    }
    return hit;
}

void NavGrid::build(const Aabb* boxes, size_t count) {
    bounds_ = Aabb(), first_.clear(), items_.clear();
    for (size_t i = 0; i < count; ++i)
        if (boxes[i].valid()) bounds_.add(boxes[i]);
    if (!bounds_.valid()) return;
    for (int k = 0; k < 2; ++k) scale_[k] = float(kSide) / std::max(1.0f, bounds_.max[k] - bounds_.min[k]);
    first_.assign(size_t(kSide * kSide) + 1, 0);
    const auto each = [&](auto&& fn) {
        for (size_t i = 0; i < count; ++i) {
            const Aabb& b = boxes[i];
            if (!b.valid()) continue;
            const int x0 = cell(b.min.x, 0), x1 = cell(b.max.x, 0), y1 = cell(b.max.y, 1);
            for (int y = cell(b.min.y, 1); y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) fn(size_t(y * kSide + x), uint32_t(i));
        }
    };
    each([&](size_t c, uint32_t) { ++first_[c]; });
    uint32_t sum = 0;
    for (uint32_t& f : first_) sum += f, f = sum;
    items_.resize(sum);
    each([&](size_t c, uint32_t i) { items_[--first_[c]] = i; });
}

bool NavMesh::blocked(Vec3 a, Vec3 b, const NavOptions& options) const {
    // Nearly all of them are elsewhere in the level, and this is asked for every link that a search looks at.
    const Vec3 low = vmin(a, b) - Vec3{radius_, radius_, 0}, high = vmax(a, b) + Vec3{radius_, radius_, std::max(0.0f, settings_.bounds.max.z)};
    const auto hit = [&](size_t i) {
        Aabb box = options.obstacles[i];
        if (box.min.x > high.x || box.max.x < low.x || box.min.y > high.y || box.max.y < low.y || box.min.z > high.z || box.max.z < low.z) return false;
        if (!box.valid()) return false;
        // What is no higher than a step is no obstacle. That also lets stairs pass over a wall that stands below them.
        box.min.z -= std::max(0.0f, settings_.bounds.max.z), box.max.z -= std::max(0.0f, settings_.maxStepHeight);
        Aabb wide = box;
        wide.min = wide.min - Vec3{radius_, radius_, 0}, wide.max = wide.max + Vec3{radius_, radius_, 0};
        if (!inside(wide, a)) return segmentHitsBox(a, b, wide);
        // Whoever stands close to it may go away from it and along it, but not through it. Out of it one gets anywhere.
        return !inside(box, a) && segmentHitsBox(a, b, box);
    };
    if (options.grid) return options.grid->any(low, high, hit);
    for (size_t i = 0; i < options.obstacleCount; ++i)
        if (hit(i)) return true;
    return false;
}

// The area at p, just outside `from`, that one can step into; 0 if there is none.
uint32_t NavMesh::stepInto(uint32_t from, Vec3 p) const {
    const float step = std::max(settings_.maxStepHeight, 1.0f);
    uint32_t best = 0;
    float bestGap = FLT_MAX;
    auto consider = [&](uint32_t i, float maxGap) {
        const Area& a = areas_[i];
        if (i == from || !containsXY(a, p.x, p.y, kWalkSlack)) return;
        float gap = std::fabs(floorHeight(a, p.x, p.y) - p.z);
        if (gap > maxGap) return;
        if (!containsXY(a, p.x, p.y, 0)) gap += 4 * step;  // second choice
        if (gap < bestGap) bestGap = gap, best = i;
    };
    // Known neighbours get more room: heights inside an area that covers several steps are estimates.
    const Area& a = areas_[from];
    for (uint32_t k = 0; k < a.linkCount; ++k)
        if (links_[a.firstLink + k].move == NavMove::Walk) consider(links_[a.firstLink + k].to, 4 * step);
    // Passing exactly through a corner leads to an area that is not a direct neighbour.
    if (!best)
        for (size_t i = 1; i < areas_.size(); ++i) consider(uint32_t(i), step);
    return best;
}

NavWalk NavMesh::walk(uint32_t area, Vec3 from, Vec3 to, const NavOptions& options) const {
    NavWalk out;
    out.end = from, out.area = area;
    const Vec3 dir{to.x - from.x, to.y - from.y, 0};
    const float len = length(dir);
    float t = 0;  // along the line, 0..1
    for (size_t steps = 0; steps < areas_.size(); ++steps) {
        const Area& a = areas_[out.area];
        // Where the line leaves this area.
        float exit = 1;
        for (uint32_t i = 0; i < a.hullCount; ++i) {
            const Vec2 p = hull_[a.firstHull + i], q = hull_[a.firstHull + (i + 1) % a.hullCount];
            const float rate = (q.x - p.x) * dir.y - (q.y - p.y) * dir.x;  // of getting further inside
            if (rate >= 0) continue;
            const float side = (q.x - p.x) * (from.y - p.y) - (q.y - p.y) * (from.x - p.x);
            exit = std::min(exit, -(side + kWalkSlack * rage::length(q - p)) / rate);
        }
        exit = std::max(exit, t);
        Vec3 at = from + dir * exit;
        at.z = floorHeight(a, at.x, at.y);
        if (blocked(out.end, at, options)) return out;
        out.end = at;
        if (exit >= 1 || len < 1e-3f) {
            out.reached = std::fabs(at.z - to.z) <= std::max(settings_.maxStepHeight, 1.0f);
            return out;
        }
        // Look a little further on for the next area. Tiny gaps come from rounding.
        uint32_t next = 0;
        for (float ahead : {0.1f, 1.0f}) {
            const float s = std::min(1.0f, exit + ahead / len);
            Vec3 probe = from + dir * s;
            probe.z = at.z;
            next = stepInto(out.area, probe);
            if (next) {
                t = s;
                break;
            }
            if (s >= 1) {  // the target itself is on the border
                out.reached = std::fabs(at.z - to.z) <= std::max(settings_.maxStepHeight, 1.0f);
                return out;
            }
        }
        if (!next) return out;
        out.area = next;
    }
    return out;
}

NavWalk NavMesh::walkStraight(Vec3 from, Vec3 to, const NavOptions& options) const {
    const NavHit a = nearest(from, options.snapDistance), b = nearest(to, options.snapDistance);
    NavWalk out;
    out.end = from;
    if (!a) return out;
    // Beyond the edge of the floor there is still a line to follow, but no way to arrive.
    out = walk(a.area, a.position, b ? b.position : to, options);
    out.reached = out.reached && b;
    return out;
}

// Turns the walk through links chain[first..last) into as few straight lines as possible.
void NavMesh::addWalkRun(const std::vector<uint32_t>& chain, size_t first, size_t last, Vec3 from, Vec3 to,
                         uint32_t toArea, const NavOptions& options, NavPath& out) const {
    const size_t before = out.points.size();
    auto left = [&](size_t i) { return i < last ? links_[chain[i]].left : to; };
    auto right = [&](size_t i) { return i < last ? links_[chain[i]].right : to; };
    auto add = [&](Vec3 p, uint32_t area) {
        if (!out.points.empty() && lengthSq(out.points.back().position - p) < 0.01f) return;
        NavPoint point;
        point.position = p, point.area = area;
        out.points.push_back(point);
    };

    // Funnel: keep the widest wedge from `apex` that passes every border so far; when a border closes
    // it, turn at the corner in the way and start again from there.
    Vec3 apex = from;
    size_t start = first;
    size_t budget = (last - first + 1) * 64;  // restarts are few in practice; this only bounds the worst case
    bool funnel = true;
    while (funnel) {
        Vec3 l = apex, r = apex;
        size_t li = start, ri = start;
        bool turned = false;
        for (size_t i = start; i <= last; ++i) {
            if (budget-- == 0) {
                funnel = false;
                break;
            }
            const Vec3 nl = left(i), nr = right(i);
            const bool openR = distanceXY(apex, r) < 0.01f, openL = distanceXY(apex, l) < 0.01f;
            if (openR || cross2(r - apex, nr - apex) >= 0) {
                if (!openL && cross2(l - apex, nr - apex) > 0) {
                    apex = l, start = li + 1, turned = true;
                    break;
                }
                r = nr, ri = i;
            }
            if (openL || cross2(l - apex, nl - apex) <= 0) {
                if (!openR && cross2(r - apex, nl - apex) < 0) {
                    apex = r, start = ri + 1, turned = true;
                    break;
                }
                l = nl, li = i;
            }
        }
        if (!turned) break;
        if (start > last) break;
        add(apex, links_[chain[start - 1]].to);
    }
    add(to, toArea);

    // Going from border to border is always possible; use that if pulling the path straight ran into
    // an obstacle.
    bool bad = !funnel;
    Vec3 previous = from;
    // Through as many as the way itself, if it leads through some.
    int may = 0;
    if (options.throughObstacle > 0 && options.obstacleCount) {
        Vec3 at = from;
        for (size_t i = first; i < last; ++i) may += blocked(at, links_[chain[i]].end, options), at = links_[chain[i]].end;
        may += blocked(at, to, options);
    }
    for (size_t i = before; i < out.points.size() && !bad; ++i) {
        bad = blocked(previous, out.points[i].position, options) && --may < 0;
        previous = out.points[i].position;
    }
    if (!bad) return;
    out.points.resize(before);
    for (size_t i = first; i < last; ++i) add(links_[chain[i]].end, links_[chain[i]].to);
    add(to, toArea);
}

bool NavMesh::allowed(const Link& l, const NavOptions& options) {
    if (!(options.moves & navMoveBit(l.move))) return false;
    if (l.move == NavMove::Drop && l.start.z - l.end.z > options.maxDrop) return false;
    return l.move != NavMove::Traversal || !options.traversals || (l.traversal >= 0 && size_t(l.traversal) < options.traversals->size() && (*options.traversals)[size_t(l.traversal)] >= 0);
}

std::vector<bool> NavMesh::reach(uint32_t area, const NavOptions& options) const {
    std::vector<bool> there(areas_.size());
    if (area >= areas_.size()) return there;
    std::vector<uint32_t> next{area};
    there[area] = true;
    while (!next.empty()) {
        const Area& in = areas_[next.back()];
        next.pop_back();
        for (uint32_t i = in.firstLink; i < in.firstLink + in.linkCount; ++i)
            if (const Link& l = links_[i]; !there[l.to] && allowed(l, options)) there[l.to] = true, next.push_back(l.to);
    }
    return there;
}

// Whether all of `few` are among `many`, in the same order. They are put together from the same lists.
static bool among(const std::vector<Aabb>& few, const Aabb* many, size_t count) {
    const auto same = [](const Aabb& a, const Aabb& b) { return a.min.x == b.min.x && a.min.y == b.min.y && a.min.z == b.min.z && a.max.x == b.max.x && a.max.y == b.max.y && a.max.z == b.max.z; };
    size_t n = 0;
    for (size_t i = 0; i < count && n < few.size(); ++i) n += same(few[n], many[i]);
    return n == few.size();
}

float NavMesh::nearestLeft(const NavScratch& scratch, const NavOptions& options, uint32_t area, Vec3 to, size_t& flood) const {
    const bool climbs = options.moves & navMoveBit(NavMove::Traversal);
    const NavScratch::Flood* best = nullptr;
    for (size_t k = 0; k < scratch.floods.size(); ++k) {
        const NavScratch::Flood& f = *scratch.floods[k];
        // It could do all that this one can, and no more was in its way.
        if (f.mesh != id_ || (options.moves & ~f.moves) || options.maxDrop > f.maxDrop || (best && best->count <= f.count)) continue;
        if (climbs && !f.anyTraversal && (!options.traversals || *options.traversals != f.traversals)) continue;
        if (!among(f.obstacles, options.obstacles, options.throughObstacle > 0 ? 0 : options.obstacleCount)) continue;
        if (std::all_of(scratch.begins.begin(), scratch.begins.end(), [&](uint32_t i) { return f.has(i); })) best = &f, flood = k;
    }
    if (!best) return -1;
    float least = FLT_MAX;
    for (size_t w = 0; w < best->links.size(); ++w) {
        const uint64_t bits = best->links[w];
        if (!bits) continue;
        for (size_t i = w * 64, end = std::min(ends_.size(), i + 64); i < end; ++i) {
            if (!(bits >> (i % 64) & 1)) continue;
            const End& e = ends_[i];
            // From here it may well get to the goal itself.
            if (e.to == area && (!options.obstacleCount || options.throughObstacle > 0 || !blocked(e.at, to, options))) return -1;
            least = std::min(least, lengthSq(to - e.at));
        }
    }
    return std::sqrt(least);
}

void NavMesh::remember(NavScratch& scratch, const NavOptions& options) const {
    auto f = std::make_shared<NavScratch::Flood>();
    f->mesh = id_, f->moves = options.moves, f->maxDrop = options.maxDrop;
    f->anyTraversal = !options.traversals;
    if (options.traversals) f->traversals = *options.traversals;
    if (options.throughObstacle <= 0) f->obstacles.assign(options.obstacles, options.obstacles + options.obstacleCount);
    f->links.assign(links_.size() / 64 + 1, 0), f->count = scratch.reached.size();
    for (const uint32_t i : scratch.reached) f->links[i / 64] |= uint64_t(1) << (i % 64);
    if (scratch.floods.size() >= NavScratch::kFloods) scratch.floods.erase(scratch.floods.begin());
    scratch.floods.push_back(std::move(f));
}

bool NavMesh::findPath(Vec3 from, Vec3 to, const NavOptions& given, NavScratch& scratch, NavPath& out) const {
    out = NavPath{};
    NavOptions options = given;
    NavHit a = nearest(from, options.snapDistance);
    const NavHit b = nearest(to, options.snapDistance);
    // Halfway on stairs there is no floor, or only that below them: on from there to either end.
    std::vector<uint32_t> on;
    if (options.moves & navMoveBit(NavMove::Stairs))
        for (const uint32_t i : stairs_) {
            const Vec3 d = links_[i].end - links_[i].start;
            const float t = ((from.x - links_[i].start.x) * d.x + (from.y - links_[i].start.y) * d.y) / std::max(1.0f, d.x * d.x + d.y * d.y);
            const Vec3 off = links_[i].start + d * t - from;
            if (t > 0 && t < 1 && std::fabs(off.z) < kOnStairs && distanceXY(off, {}) < 2 * kOnStairs && (!a || length(off) < a.distance)) on.push_back(i);
        }
    if (!on.empty()) a = {links_[on[0]].to, from, 0};
    if (!a || !b) return false;
    if (!options.grid && options.obstacleCount > 24) scratch.grid.build(options.obstacles, options.obstacleCount), options.grid = &scratch.grid;
    const float speed = settings_.groundSpeed > 1 ? settings_.groundSpeed : 260.0f;

    // A* over links: a node is "just went through link i". The goal is node links_.size().
    const uint32_t goal = uint32_t(links_.size());
    if (scratch.nodes.size() != links_.size() + 1 || ++scratch.stamp == 0) {
        scratch.nodes.assign(links_.size() + 1, NavScratch::Node{});
        scratch.stamp = 1;
    }
    auto& heap = scratch.heap;
    heap.clear();
    const auto later = std::greater<std::pair<float, uint32_t>>();
    auto open = [&](uint32_t node, uint32_t parent, float cost, Vec3 at) {
        NavScratch::Node& n = scratch.nodes[node];
        if (n.stamp == scratch.stamp && (n.closed || n.cost <= cost)) return;
        n.stamp = scratch.stamp, n.cost = cost, n.parent = parent, n.closed = false;
        heap.emplace_back(cost + length(b.position - at) / speed, node);
        std::push_heap(heap.begin(), heap.end(), later);
    };
    // Seconds that obstacles between two points cost; below 0: there is no way through.
    const auto held = [&](Vec3 p, Vec3 q) { return !options.obstacleCount || !blocked(p, q, options) ? 0 : options.throughObstacle > 0 ? options.throughObstacle : -1.0f; };
    auto expand = [&](uint32_t node, uint32_t area, Vec3 at, float cost) {
        if (const float wait = area == b.area ? held(at, b.position) : -1; wait >= 0)
            open(goal, node, cost + wait + length(b.position - at) / speed, b.position);
        const Area& in = areas_[area];
        scratch.work += in.linkCount;
        for (uint32_t i = in.firstLink; i < in.firstLink + in.linkCount; ++i) {
            NavScratch::Node& n = scratch.nodes[i];
            const bool seen = n.stamp == scratch.stamp;
            if (seen && n.closed) continue;
            const Link& l = links_[i];
            if (!allowed(l, options)) continue;
            const float move = std::max(l.seconds, length(l.end - l.start) / speed);
            // Obstacles only add to it, and to look for them takes longest.
            if (seen && n.cost <= cost + length(l.start - at) / speed + move) continue;
            const float before = held(at, l.start);
            if (before < 0) continue;
            if (n.heldStamp != scratch.stamp) n.heldStamp = scratch.stamp, n.held = held(l.start, l.end);
            const float within = n.held;
            if (within < 0) continue;
            open(i, node, cost + before + within + length(l.start - at) / speed + move, l.end);
        }
    };

    uint32_t closest = kNoNode;
    float closestDistance = length(b.position - a.position);
    if (on.empty()) expand(kNoNode, a.area, a.position, 0);
    for (const uint32_t i : on) open(i, kNoNode, length(links_[i].end - from) / speed, links_[i].end);
    const uint64_t begun = scratch.work;
    scratch.begins.clear(), scratch.reached.clear();
    for (const auto& [cost, node] : heap)
        if (node != goal) scratch.begins.push_back(node);
    float enough = -1;  // no place it can get to is closer to the goal
    bool asked = false;
    while (!heap.empty() && (!options.mostWork || scratch.work - begun < options.mostWork)) {
        if (!asked && scratch.work - begun > scratch.isLong) {
            asked = true;
            if (size_t k = 0; scratch.nodes[goal].stamp != scratch.stamp) {
                enough = nearestLeft(scratch, options, b.area, b.position, k);
                if (enough >= 0) std::rotate(scratch.floods.begin() + std::ptrdiff_t(k), scratch.floods.begin() + std::ptrdiff_t(k) + 1, scratch.floods.end());
                if (enough >= 0 && options.within > 0 && std::min(enough, closestDistance) > options.within + length(b.position - to)) return false;
            }
        }
        if (closestDistance <= enough) break;
        const uint32_t node = heap.front().second;
        std::pop_heap(heap.begin(), heap.end(), later);
        heap.pop_back();
        NavScratch::Node& n = scratch.nodes[node];
        if (n.closed) continue;
        n.closed = true;
        if (node == goal) {
            out.complete = true;
            closest = node;
            break;
        }
        scratch.reached.push_back(node);
        const Link& l = links_[node];
        const float d = length(b.position - l.end);
        if (d < closestDistance) closestDistance = d, closest = node;
        expand(node, l.to, l.end, n.cost);
    }
    if (heap.empty() && !out.complete && scratch.work - begun > scratch.isLong) remember(scratch, options);
    if (closest != kNoNode) out.seconds = scratch.nodes[closest].cost;

    std::vector<uint32_t> chain;
    for (uint32_t n = closest; n != kNoNode; n = scratch.nodes[n].parent)
        if (n != goal) chain.push_back(n);
    std::reverse(chain.begin(), chain.end());

    NavPoint point;
    point.position = a.position, point.area = a.area;
    out.points.push_back(point);
    size_t first = 0;
    uint32_t area = a.area;
    for (size_t i = 0; i < chain.size(); ++i) {
        const Link& l = links_[chain[i]];
        if (l.move == NavMove::Walk) {
            area = l.to;
            continue;
        }
        if (i > 0 || on.empty()) addWalkRun(chain, first, i, out.points.back().position, l.start, area, options, out);
        point.position = l.end, point.area = l.to, point.move = l.move, point.traversal = l.traversal;
        out.points.push_back(point);
        area = l.to;
        first = i + 1;
    }
    const Vec3 last = out.complete ? b.position : (chain.empty() ? a.position : links_[chain.back()].end);
    addWalkRun(chain, first, chain.size(), out.points.back().position, last, area, options, out);
    return out.complete;
}

bool loadNavMesh(const GameData& game, const std::string& map, const std::string& aasName, NavMesh& out,
                 std::string& error) {
    std::vector<uint8_t> bytes;
    AasFile file;
    return game.readFile(aasPath(map, aasName), bytes, error) && parseAas(bytes.data(), bytes.size(), file, error) &&
           out.build(file, error);
}

}  // namespace rage
