#include "engine/game/play/way_guide.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>

namespace rage::game {
namespace {

constexpr float kWalkTo = 5000;    // up to here the floor is asked first, for one on foot
constexpr float kDriven = 0.4f;    // effort of a unit by car
constexpr float kDirect = 700;     // so close, a detour over the road makes no sense
constexpr float kLevel = 110;
constexpr float kGoesRound = 4;    // times as long as straight there, a road goes round something. Guess
constexpr float kKnownWay = 300;  // so much further away the first free place of a road may be than the nearest one
constexpr float kOffRoad = 6000;   // from the road to the goal, or to the road
constexpr float kSnap = 200;       // the goal may be a thing on a table
constexpr float kNear = 260, kNearHigh = 120, kNearAtAll = 290;  // the end of the floor to the goal: beside it, above or below, and as the crow flies
constexpr float kDoorStep = 60;    // from the middle of a door to where one stands before and behind it
constexpr float kSteep = 0.8f, kCliff = 90, kBesideRoad = 200;  // of a road that nobody walks up, and how far off the ladder may be. Guess
constexpr float kLadderSnap = 60, kStandOff = 36, kPlatform = 500, kFromLadder = 4000;
constexpr float kUphill = 0.4f, kOntoRoad = 4000;  // so steep from the foot of it, a road is looked for that one gets to; and how far
constexpr size_t kPlacesAsked = 16;
constexpr float kBody = 14;        // half of somebody, a little less than it is
constexpr float kDeep = 380;       // a longer fall hurts
constexpr float kOpens = 40;       // seconds; so much of a detour is better than to wait for something to open
constexpr float kLift = 5;         // of the marks over the ground
constexpr float kLookStep = 100, kCutsCorner = 220;  // how finely a driver looks ahead, and how far off the road he may be led
constexpr float kWarnBefore = 1600, kWarnSize = 1.9f;  // of the marks before a leap: from how far, and how much larger
constexpr int kAgain = 3;             // times that a way found is taken again before it is looked for anew
constexpr float kAgainEach = 1000;    // and once more for so much of its length: only a shorter one could have come up, and that matters less then
constexpr int kMostAgain = 10;
constexpr float kStoodStill = 10;
constexpr size_t kOthers = 5;         // ways to other goals that are kept
constexpr int kNoneAgain = 9;         // and that there is none, which takes longest to find out
constexpr size_t kReaches = 300;      // places from where it is remembered what one gets to
constexpr float kOnTheWay = 60, kReached = 30;  // from the way last shown, and from a corner of it
constexpr float kOnStretch = 40, kStretchHigh = 48;  // beside, and above or below, the line between the ends of some stairs. Guess
constexpr float kBesideIt = 80;                 // a parked vehicle
constexpr float kWalking = 300, kAtCorner = 25; // nobody drives by an arrow this short; and so near he is at a corner
constexpr float kBeginning = 250;
constexpr float kMostWalked = 28000;            // in search of a way round a vehicle; of 111 that were found, 108 took less
constexpr float kClearlyShorter = 0.7f;         // another way has to be, to be shown instead

constexpr float kFromEdge = 28, kEdge = 40;  // so far the way keeps off where it goes down by more than that
constexpr size_t kCornersKept = 20;  // of those ahead; the others have time until he is nearer
constexpr float kBeforeIt = 120, kWaitsForIt = 4;  // how near, and for how many seconds, until something counts as closed for good

float flat(Vec3 v) { return length(Vec3{v.x, v.y, 0}); }
bool isSteep(Vec3 up) { return up.z > kLevel && up.z > kUphill * flat(up); }

bool crossesBox(const Aabb& box, Vec3 a, Vec3 b) { return RoadNetwork::crosses(box, a, b); }

bool sameBoxes(const std::vector<Aabb>& a, const std::vector<Aabb>& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const Aabb& x, const Aabb& y) { return lengthSq(x.min - y.min) < 4 && lengthSq(x.max - y.max) < 4; });
}

}  // namespace

const std::vector<Aabb>& StaysShut::look(const std::vector<Aabb>& closed, const std::vector<Aabb>& all, Vec3 goal, Vec3 feet, float seconds) {
    const auto among = [](const std::vector<Aabb>& list, const Aabb& box) { return std::any_of(list.begin(), list.end(), [&](const Aabb& b) { return rage::lengthSq(b.min - box.min) + rage::lengthSq(b.max - box.max) < 1; }); };
    if (rage::lengthSq(goal - goal_) > 1) shut_.clear(), goal_ = goal, before_ = 0;
    // Opened, moved or gone.
    shut_.erase(std::remove_if(shut_.begin(), shut_.end(), [&](const Aabb& b) { return !among(all, b); }), shut_.end());
    const Aabb body{feet - Vec3{kBeforeIt, kBeforeIt, 0}, feet + Vec3{kBeforeIt, kBeforeIt, 70}};
    before_ = std::any_of(closed.begin(), closed.end(), [&](const Aabb& b) { return b.overlaps(body); }) ? before_ + seconds : std::max(0.0f, before_ - seconds / 2);  // whoever rattles at it hops about
    if (before_ >= kWaitsForIt)
        for (const Aabb& b : closed)
            if (!among(shut_, b)) shut_.push_back(b);
    return shut_;
}

bool WayGuide::onFoot(const NavMesh& nav, Vec3 from, Vec3 to, std::vector<Vec3>& out) {
    if (nav.empty()) return false;
    // A plan asks for some of them more than once.
    for (const Asked& a : asked_)
        if (lengthSq(a.from - from) == 0 && lengthSq(a.to - to) == 0) return out.insert(out.end(), a.way.begin(), a.way.end()), a.there;
    Asked now{from, to, {}, false};
    // Where no floor leads, even if everything stood open, there is no use in trying what to go round.
    NavOptions free;
    free.snapDistance = kSnap, free.within = kNearAtAll, free.moves = kNavDefaultMoves | navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
    bool leads = reaches(nav, from, to, free);
    if (NavPath path; !leads) leads = nav.findPath(from, to, free, scratch_, path) || nearGoal(path, to);
    for (const size_t n : {locked_.size(), firm_})
        if (std::vector<Vec3> way; leads && n && !now.there && onFootPast(nav, from, to, n, false, way)) now.way = std::move(way), now.there = true;
    if (!now.there) now.there = onFootPast(nav, from, to, 0, !leads, now.way);
    out.insert(out.end(), now.way.begin(), now.way.end());
    asked_.push_back(std::move(now));
    return asked_.back().there;
}

// Somebody behind a counter is reached well enough.
bool WayGuide::nearGoal(const NavPath& p, Vec3 to) { return !p.points.empty() && flat(p.points.back().position - to) < kNear && std::fabs(p.points.back().position.z - to.z) < kNearHigh; }

// Round the first so many of the locked doors.
bool WayGuide::onFootPast(const NavMesh& nav, Vec3 from, Vec3 to, size_t locked, bool once, std::vector<Vec3>& out) {
    // Round what is closed now, if one can get there that way: a gate for vehicles often has a door beside it. Doors are
    // no matter, the way leads through them. And up onto what is waist-high, a railing for one, only where there are no stairs.
    // What has to be opened first is passed as if it stood open, but no more of that than needed.
    const auto with = [&](std::vector<Aabb> boxes) {
        boxes.insert(boxes.end(), locked_.begin(), locked_.begin() + std::ptrdiff_t(locked));
        return boxes;
    };
    const std::vector<Aabb> all = with(inTheWay_), walls = with(walls_), shut = with({});
    std::vector<std::pair<const std::vector<Aabb>*, float>> rounds{{&all, 0.0f}};
    if (walls_.size() < inTheWay_.size()) rounds.push_back({&walls, 0.0f});
    if (locked && !inTheWay_.empty()) rounds.push_back({&shut, 0.0f});
    if (!locked && !rounds.back().first->empty()) rounds.push_back({rounds.back().first, kOpens});
    const uint32_t moves = kNavDefaultMoves | navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
    NavPath path, open;
    if (locked) {
        // With no more in the way than these doors, and over anything: where that does not lead, nothing below does, and
        // to find that out takes longest.
        NavOptions options;
        options.snapDistance = kSnap, options.within = kNearAtAll;
        options.moves = moves;
        options.obstacles = shut.data(), options.obstacleCount = shut.size();
        if (!nav.findPath(from, to, options, scratch_, open) && !nearGoal(open, to)) return false;
    }
    // Where it does not climb, it is also the best without climbing, and the search for that would take as long once more.
    const bool climbs = std::any_of(open.points.begin(), open.points.end(), [](const NavPoint& p) { return p.move == NavMove::BarrierUp; });
    bool there = false, close = false;
    for (int over = 0; over < (once ? 1 : 2) && !there; ++over)
        for (const auto& [closed, opens] : rounds) {
            NavOptions options;
            options.snapDistance = kSnap;
            options.moves = moves & ~(over ? 0 : navMoveBit(NavMove::BarrierUp));
            options.obstacles = closed->data(), options.obstacleCount = closed->size(), options.throughObstacle = opens;
            if (!path.points.empty()) options.within = kNearAtAll;  // the first is shown even if it ends far off
            NavPath found;
            if (open.complete && (closed == &shut || inTheWay_.empty()) && (over || !climbs)) found = open;
            else nav.findPath(from, to, options, scratch_, found);
            there = found.complete;
            bool falls = false;
            for (size_t i = 1; there && i < found.points.size(); ++i) falls |= found.points[i].move == NavMove::Drop && found.points[i - 1].position.z - found.points[i].position.z > kDeep;
            if (falls) {
                NavPath gentler;
                options.maxDrop = kDeep;
                if (nav.findPath(from, to, options, scratch_, gentler) && gentler.complete) found = std::move(gentler);
            }
            if (there || (!close && nearGoal(found, to)) || path.points.empty()) path = std::move(found), close = nearGoal(path, to);
            if (there || once) break;
        }
    there |= close;
    size_t first = 0;
    // Where there is a hole in the floor they know, it begins beside it: not behind whoever stands there already.
    for (size_t i = 1; i < path.points.size() && i < 4; ++i) {
        const Vec3 a = path.points[i - 1].position, way = path.points[i].position - a, off = from - a;
        const float l = flat(way), on = l > 0 ? (off.x * way.x + off.y * way.y) / l : 0;
        if (on > 1 && on < l && std::fabs(off.x * way.y - off.y * way.x) / l < 2 * kBody && std::fabs(off.z) < kLevel) first = i;
    }
    for (size_t i = first; i < path.points.size(); ++i) out.push_back(path.points[i].position);
    return there;
}

bool WayGuide::byDoor(const NavMesh& nav, Vec3 from, Vec3 to, std::vector<Vec3>& out) {
    if (nav.empty() || doors_.empty()) return false;
    const NavHit a = nav.nearest(from, kSnap);
    if (!a) return false;
    std::vector<Vec3> best, here, there;
    float shortest = 1e30f;
    for (const Vec3& door : doors_)
        for (int side = 0; side < 4; ++side) {
            const Vec3 d = side < 2 ? Vec3{side ? -kDoorStep : kDoorStep, 0, 0} : Vec3{0, side > 2 ? -kDoorStep : kDoorStep, 0};
            const NavHit before = nav.nearest(door - d, kDoorStep), behind = nav.nearest(door + d, kDoorStep);
            if (!before || !behind || nav.island(before.area) != nav.island(a.area) || nav.island(behind.area) == nav.island(a.area)) continue;
            here.clear(), there.clear();
            if (!onFoot(nav, from, before.position, here) || !onFoot(nav, behind.position, to, there)) continue;
            here.push_back(door), here.insert(here.end(), there.begin(), there.end());
            float l = 0;
            for (size_t i = 1; i < here.size(); ++i) l += rage::length(here[i] - here[i - 1]);
            if (l < shortest) shortest = l, best = here;
        }
    if (best.empty()) return false;
    out = std::move(best);
    return true;
}

// Out of a gorge, or down into one: the nearest place on a road from which the ground leads to `at`, or back. False if that is not known, or none is near.
bool WayGuide::onTheRoad(const RoadNetwork& roads, const NavMesh& nav, Vec3 at, bool leaves, std::vector<Vec3>& walk, Vec3& place) {
    std::vector<std::pair<float, Vec3>> near;
    for (const RoadNetwork::Road& r : roads.roads())
        for (const RoadPoint& p : r.points)
            if (const float d = RoadNetwork::toWalk(at, p.position); d < kOntoRoad && std::none_of(near.begin(), near.end(), [&](const auto& n) { return lengthSq(n.second - p.position) < 1; })) near.push_back({d, p.position});
    std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (size_t i = 0; i < near.size() && i < kPlacesAsked; ++i) {
        walk.clear();
        place = near[i].second;
        const Vec3 from = leaves ? at : place;
        // Away from the settlements there are no paths: straight over the ground.
        if (Vec3 to = leaves ? place : at; onFoot(nav, from, to, walk) || (leg_ && leg_(from, to))) return true;
    }
    return walk.clear(), false;
}

bool WayGuide::byRoad(const RoadNetwork& roads, const NavMesh& nav, Vec3 from, Vec3 to, bool driving) {
    if (roads.empty()) return false;
    std::vector<RoadPoint> road;
    const RoadNetwork::Use use = !driving ? RoadNetwork::Use::Walk : hurries_ ? RoadNetwork::Use::LeapThenWalk : RoadNetwork::Use::DriveThenWalk;
    if (!driving && !inTheWay_.empty()) {
        std::vector<Aabb> all = inTheWay_;
        all.insert(all.end(), barred_.begin(), barred_.end());
        road = roads.route(from, to, RoadNetwork::Use::Walk, 200, all);
        // Rather round what is known to be shut than round everything else.
        if (road.size() < 2 && !barred_.empty() && roads.route(from, to, RoadNetwork::Use::Walk, 200, barred_).size() < 2) road = roads.route(from, to, RoadNetwork::Use::Walk, 200, inTheWay_);
    }
    // A thing beside a bridge must not send him to a road on the other side of the ravine.
    if (!road.empty() && rage::length(road.front().position - from) > 1.5f * roads.nearest(from, true).distance + kKnownWay) road.clear();
    const auto open = [&](Vec3 there) {
        std::vector<RoadPoint> way;
        if (!barred_.empty()) way = roads.route(from, there, use, 200, barred_);
        return way.size() < 2 ? roads.route(from, there, use) : way;
    };
    if (road.size() < 2) road = open(to);
    if (road.size() < 2 || flat(road.front().position - from) > kOffRoad || flat(road.back().position - to) > kOffRoad) return false;
    // Right above the goal nobody gets down to it.
    Vec3 end = to;
    bool below = false;
    if (isSteep(road.back().position - to)) {
        if (rage::length(downTo_ - to) > 1) downTo_ = to, goesDown_ = onTheRoad(roads, nav, to, false, down_, downFrom_);
        if (goesDown_)
            if (std::vector<RoadPoint> other = open(downFrom_); other.size() > 1) road = std::move(other), end = downFrom_, below = true;
    }
    // From where one is, not from the place nearest to it: that may lie behind.
    size_t first = 0;
    for (size_t i = 1; i < road.size() && i < 40; ++i)
        if (driving ? lengthSq(road[i].position - from) < lengthSq(road[first].position - from) : RoadNetwork::toWalk(from, road[i].position) < RoadNetwork::toWalk(from, road[first].position)) first = i;
    const bool above = !driving && first + 1 < road.size() && RoadNetwork::toWalk(from, road[first + 1].position) > 5 * RoadNetwork::toWalk(from, road[first].position);  // the next one, but not this
    if (!above && first + 1 < road.size() && dot(from - road[first].position, road[first + 1].position - road[first].position) > 0) ++first;
    // Nor back to the end of the road from where one has left it for the goal.
    if (!driving && first + 1 == road.size() && dot(from - road[first].position, to - road[first].position) > 0) ++first;
    line_.push_back(from);
    if (!driving && first < road.size()) {
        std::vector<Vec3> walk;
        const Vec3 up = road[first].position - from;
        std::vector<RoadPoint> other;
        if (Vec3 place; isSteep(up) && onTheRoad(roads, nav, from, true, walk, place)) other = roads.route(place, end, RoadNetwork::Use::Walk);
        if (other.size() > 1) {
            line_.insert(line_.end(), walk.begin(), walk.end());
            road = std::move(other), first = 0;
        } else if (flat(road[first].position - from) > kDirect && onFoot(nav, from, road[first].position, walk)) line_.insert(line_.end(), walk.begin(), walk.end());
    }
    bool walks = false;
    for (size_t i = first; i < road.size(); ++i) {
        line_.push_back(road[i].position);
        walks |= road[i].onFoot;
        if (!walks || !driving) roadEnd_ = road[i].position;  // who walks gets off nowhere
    }
    // The rest is for the feet, so what can be walked counts, also while still driving.
    std::vector<Vec3> walk;
    if (below) line_.insert(line_.end(), down_.begin(), down_.end());
    else if (onFoot(nav, first < road.size() ? road.back().position : from, to, walk)) line_.insert(line_.end(), walk.begin(), walk.end());
    line_.push_back(to);
    return true;
}

float WayGuide::effort(const RoadNetwork& roads, Vec3 from, Vec3 to, bool driving, const std::vector<Aabb>& closed, bool leaps, bool fetches) {
    constexpr float kNoWayOn = 60000;  // worth any way round
    const auto use = driving ? leaps ? RoadNetwork::Use::LeapThenWalk : RoadNetwork::Use::DriveThenWalk : RoadNetwork::Use::Walk;
    const std::vector<RoadPoint> road = roads.route(from, to, use, 200, closed);
    if (road.empty() && !closed.empty()) return effort(roads, from, to, driving, {}, leaps, fetches) + (roads.empty() ? 0 : kNoWayOn);
    const float straight = rage::length(to - from);
    if (road.empty()) return driving ? straight * kDriven : straight;
    float sum = rage::length(to - road.back().position);
    bool rides = driving;
    Vec3 last = from;
    for (const RoadPoint& p : road) {
        rides &= !p.onFoot;
        sum += rage::length(p.position - last) * (rides ? kDriven : 1);
        last = p.position;
    }
    // Close to the goal the road may only be a detour.
    // But where it is many times as long, there is a gorge between, or a ridge.
    const float direct = straight * 1.3f;
    return !driving && straight < (fetches ? 0.7f : 1) * kWalkTo && std::fabs(to.z - from.z) < 0.3f * straight && sum < kGoesRound * direct ? std::min(sum, direct) : sum;
}

// From a ladder it is always the same, and there may be many of them.
bool WayGuide::reaches(const NavMesh& nav, Vec3 a, Vec3 b, const NavOptions& options) {
    if (nav.empty()) return false;
    const NavHit from = nav.nearest(a, options.snapDistance), to = from ? nav.nearest(b, options.snapDistance) : NavHit();
    if (!to) return false;
    if (reachNav_ != &nav || reach_.size() > kReaches) reach_.clear(), reachNav_ = &nav;
    const auto [it, fresh] = reach_.try_emplace({from.area, options.moves, options.maxDrop});
    if (fresh) it->second = nav.reach(from.area, options);
    return it->second[to.area];
}

bool WayGuide::climb(const NavMesh& nav, const std::vector<Ladder>& ladders, Vec3 from, Vec3 to, bool driving, bool gently, Climb& out) {
    NavOptions options;
    options.snapDistance = kLadderSnap;
    if (gently) options.maxDrop = kDeep;
    const auto walks = [&](Vec3 a, Vec3 b) {
        if (reaches(nav, a, b, options)) return true;
        // A platform at the end of a ladder may be too small for a floor of its own.
        return flat(a - b) < kPlatform && std::fabs(a.z - b.z) < kLevel;
    };
    float best = 1e30f;
    for (const Ladder& l : ladders) {
        const Vec3 c = l.box.center(), top{c.x, c.y, l.box.max.z}, bottom{c.x, c.y, l.box.min.z};
        // The end nearer in height to the goal is where one gets off.
        const bool up = std::fabs(to.z - top.z) < std::fabs(to.z - bottom.z);
        const Vec3 there = up ? top : bottom, here = up ? bottom : top;
        if (flat(there - to) > kFromLadder || (!up && (driving || flat(here - from) > kFromLadder || std::fabs(from.z - top.z) > std::fabs(from.z - bottom.z)))) continue;
        if (up && std::fabs(from.z - top.z) < kLevel && walks(from, to)) continue;
        const Climb way = up ? Climb{l.foot, bottom, top, l.landing} : Climb{l.landing, top, bottom, l.foot};
        if (const float far = rage::length(there - to); far < best && walks(way.after, to) && (up || walks(from, way.before))) best = far, out = way;
    }
    return best < 1e30f;
}

void WayGuide::plan(const RoadNetwork& roads, const NavMesh& nav, Vec3 from, Vec3 to, bool driving, const Floor& floor, const std::vector<Ladder>& ladders, const std::vector<Aabb>& inTheWay,
                    const std::vector<Aabb>& parked, const std::vector<Aabb>& walls) {
    std::vector<Vec3> places = doors_;
    for (const Ladder& l : ladders) places.push_back(l.foot), places.push_back(l.landing);
    if (found_.nav == &nav && stillOnIt(nav, from, to, driving, inTheWay, parked, walls, places)) return mark(driving, floor);
    for (Found& other : others_) {
        std::swap(found_, other);
        if (found_.nav == &nav && stillOnIt(nav, from, to, driving, inTheWay, parked, walls, places)) return mark(driving, floor);
        std::swap(found_, other);
    }
    edges_.clear();
    for (const RoadNetwork::Road& r : roads.roads())
        if (driving && hurries_ && r.leap && r.points.size() > 1) {
            edges_.emplace_back();
            for (const RoadPoint& p : r.points) edges_.back().push_back(p.position);
        }
    others_.erase(std::remove_if(others_.begin(), others_.end(), [&](const Found& f) { return lengthSq(f.to - to) <= 1; }), others_.end());
    if (found_.nav && lengthSq(found_.to - to) > 1) {
        if (others_.size() >= kOthers) others_.erase(others_.begin());
        others_.push_back(std::move(found_));
    }
    const std::vector<Vec3> before = std::move(line_);
    bool ladder = false;
    const bool same = !driving && !drove_ && before.size() > 1 && lengthSq(before.back() - to) < 1 && sameBoxes(around_, parked) && sameBoxes(closed_, inTheWay);
    const bool knew = known_;
    line_.clear();
    drove_ = driving, around_ = parked, closed_ = inTheWay;
    inTheWay_ = inTheWay, walls_ = walls;
    asked_.clear();
    Climb way;
    std::vector<Vec3> walk;
    const bool asked = !driving && flat(to - from) < kWalkTo, level = asked && onFoot(nav, from, to, walk);
    // Rather down a ladder than to fall a long way.
    bool falls = false;
    for (size_t i = 1; level && i < walk.size(); ++i) falls |= walk[i - 1].z - walk[i].z > kDeep && flat(walk[i] - walk[i - 1]) < walk[i - 1].z - walk[i].z;
    if ((!level || falls) && climb(nav, ladders, from, to, driving, falls, way)) {
        // Already on it, or beside it?
        const Vec3 on{way.from.x, way.from.y, from.z};
        ladder = true;
        const bool climbing = !driving && flat(on - from) < kStandOff + 30 && from.z > std::min(way.from.z, way.to.z) + 20 && from.z < std::max(way.from.z, way.to.z);
        if (climbing) {
            line_ = {from, on}, known_ = true, roadEnd_ = to;
        } else {
            planTo(roads, nav, from, way.before, driving);
            line_.push_back(way.from);
        }
        line_.push_back(way.to), line_.push_back(way.after);
        std::vector<Vec3> rest;
        if (onFoot(nav, way.after, to, rest)) line_.insert(line_.end(), rest.begin(), rest.end());
        if (flat(line_.back() - to) > 1) line_.push_back(to);
    } else {
        planTo(roads, nav, from, to, driving, asked ? &walk : nullptr, level);
        if (!driving && !roads.empty()) byLadders(nav, ladders);
        bool past = true;
        for (const Aabb& box : parked) past &= goRound(nav, box);
        if (!past) {
            // No room beside it: perhaps another way.
            inTheWay_.insert(inTheWay_.end(), parked.begin(), parked.end());
            asked_.clear();
            planTo(roads, nav, from, to, driving);
        }
        if (same && knew == known_ && std::any_of(parked.begin(), parked.end(), [&](const Aabb& box) {
                return from.x > box.min.x - kBesideIt && from.y > box.min.y - kBesideIt && from.x < box.max.x + kBesideIt && from.y < box.max.y + kBesideIt && std::fabs(from.z - box.center().z) < kLevel;
            })) keep(before, from);
    }
    if (!driving && known_ && roads.empty() && !ladder) offEdges(floor);
    found_ = {line_, inTheWay, parked, walls, locked_, std::move(places), &nav, firm_, from, to, roadEnd_, known_, driving, ladder ? 0 : known_ || nav.empty() ? std::min(kAgain + int(length() / kAgainEach), kMostAgain) : kNoneAgain};
    // Those that are asked for together are not to be looked for anew together.
    const auto taken = [&](const Found& f) { return f.again == found_.again; };
    while (found_.again > 0 && std::any_of(others_.begin(), others_.end(), taken)) ++found_.again;
    mark(driving, floor);
}

// The floor that the characters know ends right at the edge of a ledge, and so do the corners of its paths. Whoever
// walks along there needs a bit more room.
void WayGuide::offEdges(const Floor& floor) {
    for (size_t i = 1; i + 1 < line_.size() && i < kCornersKept; ++i) {
        const Vec3 p = line_[i];
        Vec3 away;
        for (int k = 0; k < 8; ++k) {
            const float a = float(k) * kPi / 4;
            const Vec3 d{std::cos(a), std::sin(a), 0};
            if (float z; !floor(p + d * kFromEdge, z) || z < p.z - kEdge) away = away - d;
        }
        if (rage::length(away) < 0.5f) continue;
        Vec3 to = p + normalize(away, {1, 0, 0}) * kFromEdge;
        if (float z; floor(to, z) && std::fabs(z - p.z) < kEdge / 2) to.z = z, line_[i] = to;
    }
}

bool WayGuide::stillOnIt(const NavMesh& nav, Vec3 from, Vec3 to, bool driving, const std::vector<Aabb>& inTheWay, const std::vector<Aabb>& parked, const std::vector<Aabb>& walls, const std::vector<Vec3>& places) {
    const auto same = [](Vec3 a, Vec3 b) { return lengthSq(a - b) < 1; };
    if (!std::equal(places.begin(), places.end(), found_.places.begin(), found_.places.end(), same)) return false;
    if (found_.again <= 0 || found_.driving != driving || found_.line.size() < 2 || lengthSq(found_.to - to) > 1 || found_.forGood != firm_) return false;
    if (!sameBoxes(found_.locked, locked_) || !sameBoxes(found_.inTheWay, inTheWay) || !sameBoxes(found_.parked, parked) || !sameBoxes(found_.walls, walls)) return false;
    std::vector<Vec3> line = found_.line;
    if (lengthSq(from - found_.from) < kStoodStill * kStoodStill) {
        // Its first corner may well lie off, where the floor ends that the characters know.
        line.front() = from;
    } else if (!found_.known) {
        if (lengthSq(from - found_.from) > 100 * 100) return false;
        line.front() = from;
    } else {
        const float wide = driving ? 120.0f : kReached;
        size_t at = line.size();
        float best = wide * wide;
        for (size_t i = 0; i + 1 < line.size() && i < 4; ++i) {
            const Vec3 e = line[i + 1] - line[i];
            const float l = e.x * e.x + e.y * e.y, t = l > 0 ? clampf(((from.x - line[i].x) * e.x + (from.y - line[i].y) * e.y) / l, 0, 1) : 0;
            const Vec3 off = line[i] + e * t - from;
            if (const float d = off.x * off.x + off.y * off.y; std::fabs(off.z) < kLevel && d < best) best = d, at = i;
        }
        if (at + 1 < line.size()) {
            line.erase(line.begin(), line.begin() + long(at));
            line.front() = from;
        } else if (driving || !backOnto(nav, from, inTheWay, parked, line)) {
            return false;
        }
    }
    --found_.again;
    if (found_.known) found_.from = from;  // the line begins there now
    line_ = found_.line = std::move(line), known_ = found_.known, roadEnd_ = found_.roadEnd;
    return true;
}

// Whoever walks cuts the corners. If he only has to walk straight on to be on the way again, it still holds.
bool WayGuide::backOnto(const NavMesh& nav, Vec3 from, const std::vector<Aabb>& inTheWay, const std::vector<Aabb>& parked, std::vector<Vec3>& line) {
    constexpr float kAhead = 700, kBeside = 250, kApart = 60, kRound = 1.5f;  // Guess
    constexpr uint64_t kMostWork = 4000;  // links; the whole way takes up to 60000
    if (nav.empty()) return false;
    std::vector<Aabb> boxes = inTheWay;
    boxes.insert(boxes.end(), parked.begin(), parked.end());
    NavOptions options;
    options.obstacles = boxes.data(), options.obstacleCount = boxes.size();
    // Rather to a place further on.
    std::vector<std::pair<size_t, Vec3>> places;  // and the corner behind each
    float gone = 0;
    for (size_t i = 0; i + 1 < line.size() && gone < kAhead; ++i) {
        const Vec3 e = line[i + 1] - line[i];
        const float l = rage::length(e);
        for (float s = 0; s < l && gone + s < kAhead; s += kApart)
            if (const Vec3 p = line[i] + e * (s / l); flat(p - from) < kBeside && std::fabs(p.z - from.z) < kLevel) places.push_back({i + 1, p});
        gone += l;
    }
    for (auto p = places.rbegin(); p != places.rend(); ++p)
        // Not to the edge of the floor beside it: it may be on stairs, which only begin somewhere else.
        if (const NavWalk walk = nav.walkStraight(from, p->second, options); walk.reached && flat(walk.end - p->second) < 5) {
            line.erase(line.begin(), line.begin() + long(p->first));
            line.insert(line.begin(), {from, p->second});
            return true;
        }
    // Or round a corner. That is a short search, or none.
    if (places.empty()) return false;
    options.snapDistance = kSnap, options.mostWork = kMostWork;
    options.moves = kNavDefaultMoves | navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
    const auto [next, to] = places[places.size() / 2];
    NavPath path;
    if (!nav.findPath(from, to, options, scratch_, path) || path.points.empty() || flat(path.points.back().position - to) > 5) return false;
    float far = flat(path.points.front().position - from);
    for (size_t i = 1; i < path.points.size(); ++i) far += rage::length(path.points[i].position - path.points[i - 1].position);
    if (far > kRound * flat(to - from) + kBeside) return false;
    line.erase(line.begin(), line.begin() + long(next));
    std::vector<Vec3> back{from};
    for (const NavPoint& p : path.points)
        if (flat(p.position - back.back()) > 1) back.push_back(p.position);
    if (flat(back.back() - line.front()) < 1) back.pop_back();
    if (back.empty()) back.push_back(from);
    line.insert(line.begin(), back.begin(), back.end());
    return true;
}

void WayGuide::byLadders(const NavMesh& nav, const std::vector<Ladder>& ladders) {
    if (ladders.empty() || line_.size() < 2) return;
    // On to the last point of the line soon behind `at` that the floor leads to, and on from there.
    const auto onward = [&](std::vector<Vec3>& out, size_t at) {
        std::vector<Vec3> walk;
        size_t to = at;
        float far = 0;
        for (size_t i = at; i < line_.size() && far < kPlatform; far += i + 1 < line_.size() ? flat(line_[i + 1] - line_[i]) : 0, ++i)
            if (std::vector<Vec3> w; onFoot(nav, out.back(), line_[i], w)) walk = std::move(w), to = i;
        out.insert(out.end(), walk.begin(), walk.end());
        out.insert(out.end(), line_.begin() + long(to), line_.end());
    };
    // On one already?
    for (const Ladder& l : ladders) {
        const Vec3 c = l.box.center(), p = line_[0];
        if (flat(c - p) > kStandOff + 30 || p.z < l.box.min.z + 20 || p.z > l.box.max.z - 10) continue;
        size_t at = 1;
        while (at + 1 < line_.size() && line_[at].z > l.box.min.z + 30 && line_[at].z < l.box.max.z - 30) ++at;
        const bool up = std::fabs(line_[at].z - l.box.max.z) < std::fabs(line_[at].z - l.box.min.z);
        std::vector<Vec3> out{p, {c.x, c.y, up ? l.box.max.z : l.box.min.z}, up ? l.landing : l.foot};
        onward(out, at);
        line_ = std::move(out);
        return;
    }
    std::vector<const Ladder*> used;  // each once, and always further on
    size_t behind = 0;
    for (size_t i = 0; i + 1 < line_.size(); ++i) {
        const auto steep = [&](size_t k) {
            const float d = line_[k + 1].z - line_[k].z;
            return std::fabs(d) > kSteep * flat(line_[k + 1] - line_[k]) ? d : 0;
        };
        if (steep(i) == 0) continue;
        size_t end = i + 1;
        while (end + 1 < line_.size() && steep(end) * steep(i) > 0) ++end;
        const Vec3 a = line_[i], b = line_[end];
        const Ladder* best = nullptr;
        float least = kBesideRoad;
        if (std::fabs(b.z - a.z) > kCliff)
            for (const Ladder& l : ladders) {
                const Vec3 c = l.box.center(), e = b - a;
                const float t = clampf(((c.x - a.x) * e.x + (c.y - a.y) * e.y) / std::max(1.f, e.x * e.x + e.y * e.y), 0, 1);
                const float low = std::min(a.z, b.z), high = std::max(a.z, b.z);
                if (std::fabs(l.foot.z - low) > kLevel || std::fabs(l.landing.z - high) > kLevel || std::find(used.begin(), used.end(), &l) != used.end()) continue;
                if (const float d = flat(a + e * t - c); d < least) least = d, best = &l;
            }
        if (best) {
            const Vec3 c = best->box.center(), top{c.x, c.y, best->box.max.z}, bottom{c.x, c.y, best->box.min.z};
            const bool up = b.z > a.z;
            const Vec3 before = up ? best->foot : best->landing;
            std::vector<Vec3> out;
            // As early as the floor leads there.
            float far = 0;
            size_t from = i;
            std::vector<Vec3> walk;
            for (size_t k = i + 1; k-- > behind && far < kPlatform; far += k > 0 ? flat(line_[k] - line_[k - 1]) : 0)
                if (std::vector<Vec3> w; onFoot(nav, line_[k], before, w)) walk = std::move(w), from = k;
            out.assign(line_.begin(), line_.begin() + long(from) + 1);
            out.insert(out.end(), walk.begin(), walk.end());
            if (flat(out.back() - before) > 1) out.push_back(before);
            out.push_back(up ? bottom : top), out.push_back(up ? top : bottom), out.push_back(up ? best->landing : best->foot);
            const size_t done = out.size();
            onward(out, end);
            line_ = std::move(out);
            end = behind = done;
            used.push_back(best);
        }
        i = end - 1;
    }
}

std::vector<Aabb> WayGuide::closed() const {
    std::vector<Aabb> out;
    Aabb all;
    for (const Vec3 p : line_) all.add(p);
    for (const Aabb& box : inTheWay_) {
        if (box.min.x > all.max.x + 1 || box.max.x < all.min.x - 1 || box.min.y > all.max.y + 1 || box.max.y < all.min.y - 1) continue;  // nearly all of them
        // Neither a step nor what hangs above the head.
        const Aabb body{{box.min.x, box.min.y, box.min.z - 70}, {box.max.x, box.max.y, box.max.z - 24}};
        if (!box.valid() || !body.valid() || line_.empty()) continue;
        // Nor what one stands within, here or there: pieces that lie about are one large box.
        const auto within = [&](Vec3 p) { return p.x > box.min.x && p.x < box.max.x && p.y > box.min.y && p.y < box.max.y; };
        if (within(line_.front()) || within(line_.back())) continue;
        for (size_t i = 1; i < line_.size(); ++i)
            if (crossesBox(body, line_[i - 1], line_[i])) {
                out.push_back(box);
                break;
            }
    }
    return out;
}

void WayGuide::begin(Vec3 from, const std::vector<Vec3>& through, const Floor& floor) {
    line_.insert(line_.begin(), through.begin(), through.end());
    line_.insert(line_.begin(), from);
    mark(false, floor);
}

// Two ways round a vehicle can be about as long, each the shorter one from its own side: whoever follows them would go
// to and fro for ever. So the way already taken stays, until another one is clearly shorter.
void WayGuide::keep(const std::vector<Vec3>& before, Vec3 from) {
    size_t at = 0;
    float best = 1e30f;
    for (size_t i = 0; i + 1 < before.size() && i < 4; ++i) {
        const Vec3 e = before[i + 1] - before[i];
        const float l = lengthSq(e), t = l > 0 ? clampf(dot(from - before[i], e) / l, 0, 1) : 0;
        if (const float d = lengthSq(before[i] + e * t - from); d < best) best = d, at = i;
    }
    if (best > kOnTheWay * kOnTheWay) return;
    std::vector<Vec3> rest{from};
    rest.insert(rest.end(), before.begin() + long(at) + 1, before.end());
    // A corner that is reached is behind.
    if (rest.size() > 2 && flat(rest[1] - from) < kReached && std::fabs(rest[1].z - from.z) < kLevel) rest.erase(rest.begin() + 1);
    const Vec3 was = rest[1] - from, now = line_.size() > 1 ? line_[1] - from : was;
    if (was.x * now.x + was.y * now.y >= 0) return;  // about the same direction: the new one knows more
    std::swap(rest, line_);
    const float kept = length();
    std::swap(rest, line_);
    if (length() >= kClearlyShorter * kept) line_ = std::move(rest);
}

// Leads the line round a vehicle that stands on it. The floor's own search only knows points far apart from each other.
bool WayGuide::wideRound(const Aabb& box, Vec3 a, Vec3 b, bool last, std::vector<Vec3>& out) const {
    const auto grown = [&](float by) { return Aabb{{box.min.x - by, box.min.y - by, box.min.z - 100}, {box.max.x + by, box.max.y + by, box.max.z + 60}}; };
    // Whoever leans against it may only go away from it.
    const auto passes = [&](Vec3 from, Vec3 to) {
        for (const float by : {kBody, kBody / 2, 0.0f})
            if (const Aabb g = grown(by); by == 0 || !(from.x > g.min.x && from.x < g.max.x && from.y > g.min.y && from.y < g.max.y)) return !crossesBox(g, from, to);
        return true;
    };
    std::vector<Vec3> places{a};
    for (const float by : {kBody + 20, kBody + 80, kBody + 160}) {
        const Aabb g = grown(by);
        for (const Vec3 p : {Vec3{g.min.x, g.min.y, a.z}, {g.max.x, g.min.y, a.z}, {g.max.x, g.max.y, a.z}, {g.min.x, g.max.y, a.z}}) places.push_back(p);
    }
    for (const float far : {60.0f, 130.0f, 220.0f})
        for (int k = 0; k < 8; ++k) places.push_back(a + Vec3{std::cos(float(k) * kPi / 4), std::sin(float(k) * kPi / 4), 0} * far);
    // The shortest first, and only what is on it gets walked: that is what takes time.
    struct Leg {
        float whole, sofar;  // whole: with what is left as the crow flies
        size_t from, to;     // to: behind the last place comes `b`
        bool operator>(const Leg& o) const { return whole > o.whole; }
    };
    std::priority_queue<Leg, std::vector<Leg>, std::greater<>> open;
    std::vector<size_t> before(places.size(), 0);
    std::vector<char> done(places.size(), 0);
    const auto leave = [&](size_t at, float sofar) {
        done[at] = 1;
        if (at && passes(places[at], b)) open.push({sofar + flat(b - places[at]), sofar, at, places.size()});
        for (size_t i = 1; i < places.size(); ++i)
            if (const float far = sofar + flat(places[i] - places[at]); !done[i] && passes(places[at], places[i])) open.push({far + flat(b - places[i]), far, at, i});
    };
    leave(0, 0);
    // Where nothing leads round it, every leg would be tried in vain, all at once in one step.
    float left = kMostWalked;
    const auto walks = [&](Vec3 from, Vec3& to) { return left -= flat(to - from), leg_(from, to); };
    while (!open.empty() && left > 0) {
        const Leg leg = open.top();
        open.pop();
        const Vec3 from = places[leg.from];
        if (leg.to == places.size()) {
            Vec3 to = flat(b - from) > kBeginning ? lerp(from, b, kBeginning / flat(b - from)) : b;
            if (!last && !walks(from, to)) continue;
            for (size_t i = leg.from; i != 0; i = before[i]) out.push_back(places[i]);
            std::reverse(out.begin(), out.end());
            return true;
        }
        Vec3 to = places[leg.to];
        if (done[leg.to] || !walks(from, to)) continue;
        places[leg.to].z = to.z, before[leg.to] = leg.from;
        leave(leg.to, leg.sofar);
    }
    return false;
}

bool WayGuide::goRound(const NavMesh& nav, const Aabb& box) {
    const auto grown = [&](float by) { return Aabb{{box.min.x - by, box.min.y - by, box.min.z - 100}, {box.max.x + by, box.max.y + by, box.max.z + 60}}; };
    const Aabb touch = grown(kBody), round = grown(kBody + 20);
    const auto inside = [&](Vec3 p) { return p.x > touch.min.x && p.y > touch.min.y && p.z > touch.min.z && p.x < touch.max.x && p.y < touch.max.y && p.z < touch.max.z; };
    size_t first = 0, last = 0;  // the last point before it and the first one behind it
    for (size_t i = 1; i < line_.size(); ++i) {
        if (!crossesBox(touch, line_[i - 1], line_[i])) continue;
        if (last == 0) first = i - 1;
        last = i;
    }
    if (last == 0 || inside(line_[last])) return true;
    const Vec3 a = line_[first], b = line_[last];
    if (inside(a) && flat(a - b) < 60) return true;
    Vec3 corners[] = {{round.min.x, round.min.y, a.z}, {round.max.x, round.min.y, a.z}, {round.max.x, round.max.y, a.z}, {round.min.x, round.max.y, a.z}};
    NavOptions options;
    options.snapDistance = kLadderSnap;
    options.obstacles = inTheWay_.data(), options.obstacleCount = inTheWay_.size();
    const auto walks = [&](Vec3 from, Vec3& to) {
        if (leg_) return leg_(from, to);
        return nav.empty() || !nav.nearest(from, kLadderSnap) || nav.walkStraight(from, to, options).reached;
    };
    // Of the way on from there only the beginning counts.
    const auto goesOn = [&](Vec3 from) {
        Vec3 to = flat(b - from) > kBeginning ? lerp(from, b, kBeginning / flat(b - from)) : b;
        return last + 1 == line_.size() || walks(from, to);
    };
    std::vector<Vec3> best;
    float least = 1e30f;
    for (int start = 0; start < 4; ++start) {
        // From where one leans against it, any corner of that side will do.
        if (inside(a) ? crossesBox(grown(0), a, corners[start]) : crossesBox(touch, a, corners[start])) continue;
        if (!walks(a, corners[start])) continue;
        for (const int turn : {1, 3}) {
            std::vector<Vec3> way{corners[start]};
            float far = flat(corners[start] - a);
            for (int n = 0, at = start; n < 3; ++n) {
                if (!crossesBox(touch, way.back(), b)) {
                    // What is behind may be out of sight of the floor, as somebody at a counter.
                    if (far + flat(b - way.back()) < least && goesOn(way.back())) least = far + flat(b - way.back()), best = way;
                    break;
                }
                const int next = (at + turn) % 4;
                if (!walks(corners[at], corners[next])) break;
                far += flat(corners[next] - corners[at]), way.push_back(corners[next]), at = next;
            }
        }
    }
    if (best.empty() && !(leg_ && wideRound(box, a, b, last + 1 == line_.size(), best))) return false;
    line_.erase(line_.begin() + long(first) + 1, line_.begin() + long(last));
    line_.insert(line_.begin() + long(first) + 1, best.begin(), best.end());
    return true;
}

void WayGuide::planTo(const RoadNetwork& roads, const NavMesh& nav, Vec3 from, Vec3 to, bool driving, const std::vector<Vec3>* walked, bool arrived) {
    line_.clear();
    known_ = false;
    roadEnd_ = to;
    if (!driving && (roads.empty() || flat(to - from) < kWalkTo)) {
        std::vector<Vec3> walk;
        if (walked) walk = *walked, known_ = arrived;
        else known_ = onFoot(nav, from, to, walk);
        if (!known_ && byDoor(nav, from, to, walk)) known_ = true;
        if (known_ || roads.empty()) line_ = std::move(walk);
    }
    const bool close = flat(to - from) < kDirect && std::fabs(to.z - from.z) < kLevel;  // not on the floor above
    if (!known_) {
        std::vector<Vec3> part = std::move(line_);
        line_.clear();
        known_ = byRoad(roads, nav, from, to, driving);
        // Somebody indoors is found by the path to the door, but not by a long way round, unless the short one is known to be shut.
        if (known_ && close && barred_.empty() && part.empty() && length() > 2.5f * flat(to - from) + 300) known_ = false, line_.clear(), roadEnd_ = to;
        if (!known_) line_ = std::move(part);
    }
    if (line_.empty()) line_.push_back(from);
    if (flat(line_.back() - to) > 1) line_.push_back(to);
    if (flat(line_.front() - from) > 1) line_.insert(line_.begin(), from);
    // Who is on stairs already does not go back to their foot: the floor's data has only their two ends.
    for (size_t i = 1; !driving && i < 4 && i + 1 < line_.size(); ++i) {
        const Vec3 e = line_[i + 1] - line_[i], d = from - line_[i];
        const float l = e.x * e.x + e.y * e.y, t = l > 1 ? (d.x * e.x + d.y * e.y) / l : 0;
        const Vec3 off = d - e * t;
        if (t <= 0 || t >= 1 || flat(off) >= kOnStretch || std::fabs(off.z) >= kStretchHigh) continue;
        line_.erase(line_.begin() + 1, line_.begin() + std::ptrdiff_t(i) + 1);
        break;
    }
}

void WayGuide::follow(std::vector<Vec3> line, const Floor& floor) {
    line_ = std::move(line);
    known_ = line_.size() > 1;
    if (known_) roadEnd_ = line_.back();
    mark(false, floor);
}

float WayGuide::length() const {
    float l = 0;
    for (size_t i = 1; i < line_.size(); ++i) l += rage::length(line_[i] - line_[i - 1]);
    return l;
}

// Within the first part of it.
size_t WayGuide::nearestStretch(Vec3 from, Vec3& p) const {
    size_t at = 0;
    float best = 1e30f, walked = 0;
    p = line_[0];
    for (size_t i = 0; i + 1 < line_.size() && walked < 4000; ++i) {
        const Vec3 e = line_[i + 1] - line_[i];
        const float l = lengthSq(e), t = l > 0 ? clampf(dot(from - line_[i], e) / l, 0, 1) : 0;
        const Vec3 q = line_[i] + e * t;
        if (const float d = lengthSq(q - from); d < best) best = d, at = i, p = q;
        walked += std::sqrt(l);
    }
    return at;
}

Vec3 WayGuide::aheadOnRoad(Vec3 from, float least, float most) const {
    if (line_.empty()) return from;
    Vec3 p, to = ahead(from, least);
    const size_t at = nearestStretch(from, p);
    const auto beside = [&](Vec3 q, Vec3 end) {
        const Vec3 e{end.x - p.x, end.y - p.y, 0}, d{q.x - p.x, q.y - p.y, 0};
        const float l = lengthSq(e);
        return flat(d - e * (l > 0 ? clampf(dot(d, e) / l, 0, 1) : 0));
    };
    float along = 0;
    Vec3 q = p;
    for (size_t i = at + 1; i < line_.size() && along < most; ++i) {
        const float l = rage::length(line_[i] - q);
        for (float d = std::max(least - along, 0.0f) + kLookStep; d < l + kLookStep && along + std::min(d, l) > least; d += kLookStep) {
            const float on = std::min({d, l, most - along});
            const Vec3 end = q + (line_[i] - q) * (on / std::max(l, 1e-3f));
            for (size_t k = at + 1; k < i; ++k)
                if (beside(line_[k], end) > kCutsCorner) return to;
            to = end;
            if (on >= most - along) return to;
        }
        along += l, q = line_[i];
    }
    return to;
}

size_t WayGuide::warnings() const { return size_t(std::count_if(marks_.begin(), marks_.end(), [](const Mark& m) { return m.leap; })); }

Vec3 WayGuide::ahead(Vec3 from, float distance) const {
    if (line_.empty()) return from;
    Vec3 p;
    const size_t at = nearestStretch(from, p);
    for (size_t i = at + 1; i < line_.size(); ++i) {
        const float l = rage::length(line_[i] - p);
        if (l >= distance) return p + (line_[i] - p) * (distance / l);
        // Whoever walks goes up to a corner first where the way turns back, or what is ahead of him would be beside him.
        if (distance < kWalking && i + 1 < line_.size() && l > kAtCorner) {
            const Vec3 in = line_[i] - p, on = line_[i + 1] - line_[i];
            if (in.x * on.x + in.y * on.y < -0.5f * flat(in) * flat(on)) return line_[i];
        }
        distance -= l, p = line_[i];
    }
    return line_.back();
}

void WayGuide::mark(bool driving, const Floor& floor) {
    marks_.clear();
    const float gap = driving ? 260.0f : 130.0f, first = driving ? 420.0f : 110.0f, last = driving ? 4200.0f : 1500.0f;
    float along = 0, next = first;
    // From where to where along the line it leads up to an edge.
    std::vector<std::pair<float, float>> over;
    for (const std::vector<Vec3>& e : edges_) {
        float at = 0, edge = -1, begins = -1;
        for (size_t i = 0; driving && i < line_.size(); at += i + 1 < line_.size() ? rage::length(line_[i + 1] - line_[i]) : 0, ++i) {
            if (begins < 0 && flat(line_[i] - e[0]) < 1) begins = at;
            if (flat(line_[i] - e[e.size() - 2]) < 1) edge = at;
        }
        // Who is past its beginning has only the rest of it before him.
        if (edge >= 0) over.push_back({(begins >= 0 ? begins : 0) - kWarnBefore, edge + 1});
    }
    // They stay where they are while one goes along: their places count from the goal.
    if (const float all = length(); all > first) next = first + std::fmod(all - first, gap);
    for (size_t i = 1; i < line_.size() && next < last; ++i) {
        const Vec3 a = line_[i - 1], b = line_[i];
        const float l = rage::length(b - a);
        for (; next <= along + l && next < last; next += gap) {
            Vec3 p = a + (b - a) * ((next - along) / std::max(l, 1e-3f));
            if (float height; floor) {
                if (!floor(p, height)) continue;
                p.z = height;
            }
            marks_.push_back({p + Vec3{0, 0, kLift}, next, std::any_of(over.begin(), over.end(), [&](const auto& o) { return next > o.first && next < o.second; })});
        }
        along += l;
    }
}

void WayGuide::draw(DynamicFrame& frame, uint32_t disc, Vec3 eye, float seconds) const {
    if (disc == kNone || marks_.empty()) return;
    const float end = marks_.back().along + 1;
    for (const Mark& m : marks_) {
        const float away = rage::length(m.at - eye);
        if (away < 60) continue;
        // A light runs along them, to tell the direction.
        const float wave = 0.5f + 0.5f * std::cos(m.along * 0.006f - seconds * 5);
        const float size = clampf(away * 0.06f, 16, 150) * (0.8f + 0.4f * wave) * (m.leap ? kWarnSize : 1);
        // Open country is drawn coarser than it is walked on; higher up they do not sink into it.
        Mat4 at = Mat4::translation(m.at + Vec3{0, 0, std::min(away * 0.02f, 40.0f)});
        // Lying on the ground: its own x is up.
        at.m[0] = 0, at.m[1] = 0, at.m[2] = 1;
        at.m[4] = size, at.m[5] = 0, at.m[6] = 0;
        at.m[8] = 0, at.m[9] = size, at.m[10] = 0;
        const float shows = (0.6f + 0.4f * wave) * (1 - 0.5f * m.along / end);
        frame.add(disc, at).tint = m.leap ? Vec4{1.5f, 0.02f, 0.5f, 0.5f + 0.5f * shows} : Vec4{0.03f, 0.5f, 1.6f, shows};
    }
}

}  // namespace rage::game
