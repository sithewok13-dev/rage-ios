#include "engine/game/play/way_out.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace rage::game {
namespace {

constexpr float kCell = 50, kChest = 60, kKnee = 32, kBody = 20;
constexpr float kUp = 30, kDown = 90;    // from one cell to the next
constexpr float kOffIt = 200, kLeapUp = 52, kLeapDown = 400;
constexpr float kRoof = 250;
constexpr float kFree = 500;             // of the way from outside, longer than a trailer
constexpr size_t kMostCells = 900;
constexpr size_t kMostToPlaces = 2500;  // of them, if it goes on toward a place
constexpr size_t kMostFar = 12000;
constexpr float kFarCell = 100;
constexpr size_t kMostWays = 40;            // searches over the floor,
constexpr float kApart = 120;            // from places so far from each other
constexpr int kNearest = 20, kPath = 60;  // what looking for the floor and for a path cost, in traces
constexpr float kSquare = 32;            // of a pit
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

}  // namespace

// The paths are for characters, some of whom get over a railing where the player does not.
bool walksAlong(const BcmModel& solid, const std::vector<Vec3>& way, float stretch, const Fits& fits) {
    return walksAlong([&](Vec3 a, Vec3 b, TraceHit& hit) { return traceSegment(solid, a, b, kWalls, hit); }, way, stretch, fits);
}

bool walksAlong(const Traces& trace, const std::vector<Vec3>& way, float stretch, const Fits& fits) {
    float far = 0;
    Vec3 at = way.empty() ? Vec3{} : way[0];  // the points of a road are only about on the ground
    for (size_t i = 1; i < way.size() && far < stretch; ++i) {
        const float l = length(way[i] - way[i - 1]);
        Vec3 to = l > stretch - far ? lerp(way[i - 1], way[i], (stretch - far) / l) : way[i];
        if (!walksTo(trace, at, to, fits)) return false;
        far += l, at = to;
    }
    return true;
}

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

bool wayMeets(const BcmModel& solid, const std::vector<Vec3>& way, float stretch, Vec3& at) {
    for (size_t i = 1; i < way.size() && stretch > 0; ++i) {
        const float l = length(way[i] - way[i - 1]);
        const Vec3 up{0, 0, kChest}, to = l > stretch ? lerp(way[i - 1], way[i], stretch / l) : way[i];
        TraceHit hit;
        if (traceSegment(solid, way[i - 1] + up, to + up, kWalls, hit)) return at = hit.position - up, true;
        stretch -= l;
    }
    return false;
}

bool comesBy(const std::vector<Vec3>& way, Vec3 place, float near) {
    for (size_t i = 1; i < way.size(); ++i) {
        const Vec3 a = way[i - 1], d = way[i] - a;
        const float l = lengthSq(d), t = l > 0 ? clampf(dot(place - a, d) / l, 0, 1) : 0;
        if (length(a + d * t - place) < near) return true;
    }
    return false;
}

bool walksTo(const Traces& trace, Vec3 from, Vec3& to, const Fits& fits) {
    constexpr float kStride = 24, kStep = 24, kHolds = 0.7f, kHarmless = 130, kKnees = 26, kHead = 78, kHalf = 14;
    const Vec3 d{to.x - from.x, to.y - from.y, 0};
    const float far = length(d);
    if (far < 1) return true;
    const int n = std::min(2000, int(far / kStride) + 1);
    const Vec3 side = Vec3{-d.y, d.x, 0} * (kHalf / far);
    Vec3 at = from;
    TraceHit hit;
    float slid = 0;  // so far up where nobody stands: more than a step of that, and he slides back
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
        slid = hit.normal.z < kHolds && next.z > at.z ? slid + next.z - at.z : 0;
        if (slid > kStep || (fits && !fits(next))) return false;
        at = next;
    }
    to = at;
    return true;
}

void PitSearch::begin(Vec3 from, bool hall, bool voids, float far) {
    hall_ = hall, voids_ = voids, far_ = far > 0 ? far : !voids ? 1500 : hall ? 3000 : 600, square_ = hall ? 2 * kSquare : kSquare;
    from_ = from, cells_.assign(1, from), known_.clear(), known_.insert(key(from));
    reached_ = {from, from}, next_ = 0, way_ = traces_ = 0, state_ = State::Searching;
}

PitSearch::Key PitSearch::key(Vec3 p) const { return {int(std::lround((p.x - from_.x) / square_)), int(std::lround((p.y - from_.y) / square_)), int(std::floor(p.z / 40))}; }

bool PitSearch::has(Vec3 p) const {
    return std::any_of(cells_.begin(), cells_.end(), [&](Vec3 c) { return std::fabs(c.x - p.x) < square_ && std::fabs(c.y - p.y) < square_ && std::fabs(c.z - p.z) < 60; });
}

bool PitSearch::below(const Aabb& box) const {
    return std::any_of(cells_.begin(), cells_.end(), [&](Vec3 c) { return c.x > box.min.x && c.x < box.max.x && c.y > box.min.y && c.y < box.max.y && c.z < box.max.z; });
}

PitSearch::State PitSearch::step(const Traces& trace, int most) {
    const int upTo = traces_ + most;
    while (state_ == State::Searching && traces_ < upTo) {
        if (next_ >= cells_.size()) return state_ = State::Pit;
        if (!leap(trace, cells_[next_], way_)) return state_ = State::Free;
        if (++way_ == 16) way_ = 0, ++next_;
    }
    return state_;
}

// From one place as far as a jump goes, one way. False if that leads out.
bool PitSearch::leap(const Traces& trace, Vec3 at, int way) {
    constexpr float kAbyss = 4000, kHalf = 12, kWide = 14, kDrops = 100;
    const float up = voids_ ? 80 : 64;  // or as high as he really gets
    const int leap = hall_ ? 3 : 5;
    const size_t most = hall_ ? 3000 : 260;
    const Vec3 d{std::cos(float(way) * kPi / 8), std::sin(float(way) * kPi / 8), 0}, side = Vec3{-d.y, d.x, 0} * kHalf;
    TraceHit hit;
    const auto runsInto = [&](Vec3 a, Vec3 b) { return ++traces_, trace(a, b, hit); };
    // Between where a floor ends and the wall there may be a crack: a trace goes down there, he does not. Off the walls beside
    // him he has to have nothing under him.
    const auto fallsAt = [&](Vec3 p, float below) {
        const std::array<Vec3, 4> sides{Vec3{kWide, 0, 0}, Vec3{-kWide, 0, 0}, Vec3{0, kWide, 0}, Vec3{0, -kWide, 0}};
        for (const Vec3& s : sides)
            if (runsInto(p, p + s)) p = hit.position - s;
        return std::none_of(sides.begin(), sides.end(), [&](const Vec3& s) { return runsInto(p + s * 0.8f, {p.x + s.x * 0.8f, p.y + s.y * 0.8f, below}); });
    };
    for (int n = 1; n <= leap; ++n) {
        const Vec3 to = at + d * (square_ * float(n));
        bool open = false;
        for (const float h : {30.0f, 60.0f, up + 20}) {
            bool free = true;
            for (const float s : {0.0f, 1.0f, -1.0f}) free = free && !runsInto(at + side * s + Vec3{0, 0, h}, to + side * s + Vec3{0, 0, h});
            if (!free) continue;
            open = true;
            const bool ground = runsInto(to + Vec3{0, 0, h}, to - Vec3{0, 0, kAbyss});
            const TraceHit below = hit;
            // A wall seen from behind stops nobody's look, but it stops him.
            const Vec3 high{0, 0, h};
            if ((!ground || below.position.z < at.z - kDrops) && (runsInto(to + high, at + high) || !fallsAt(to + high, at.z - kDrops))) continue;
            hit = below;
            if (!ground) {
                if (voids_) return false;  // that is no place to stay, but it leads out
                continue;
            }
            if (hit.position.z > at.z + up || (hit.normal.z < (voids_ ? 0.5f : 0.7f) && hit.position.z > at.z - kSquare)) continue;  // down a steep slope one slides
            const Vec3 p = hit.position;
            if (!known_.insert(key(p)).second) continue;
            if (length(p - from_) > far_ || cells_.size() >= most) return false;
            cells_.push_back(p);
            for (int c = 0; c < 3; ++c) reached_.min[c] = std::min(reached_.min[c], p[c]), reached_.max[c] = std::max(reached_.max[c], p[c]);
        }
        if (!open) break;
    }
    return true;
}

constexpr float kWedge = 110;
constexpr int kWays = 16, kHows = 3;       // walks, jumps, crouches
constexpr int kTrySteps = 50;              // of a 60th of a second
constexpr size_t kMostPlaces = 40, kMostInNiche = 150;

void WedgeSearch::begin(const CharacterMotion& from, const Moves& moves, float reach) {
    reach_ = reach, hows_ = reach > kWedge ? 2 : kHows, moves_ = moves, from_ = from.feet, places_.assign(1, from), known_.clear(), reached_ = {from_, from_};
    next_ = 0, try_ = 0, state_ = State::Searching;
    start();
}

void WedgeSearch::start() { body_ = places_[next_], body_.velocity = {}, steps_ = still_ = 0; }

bool WedgeSearch::on() {
    if (++try_ == kWays * hows_) try_ = 0, ++next_;
    if (next_ >= places_.size()) {
        if (hows_ == kHows) return false;
        hows_ = kHows, next_ = 0, try_ = 0;  // nothing without crouching
    }
    start();
    return true;
}

WedgeSearch::State WedgeSearch::step(const SolidQuery& world, int most) {
    const float grid = reach_ > kWedge ? 40 : 20;
    for (int n = 0; n < most && state_ == State::Searching; ++n) {
        const float a = float(try_ % kWays) * 2 * kPi / kWays;
        const int how = try_ / kWays;
        const Vec3 was = body_.feet;
        MotionTuning t = moves_.tuning;
        if (how == 2) t.capsule.height = moves_.low;
        body_.step(1.0f / 60, Vec3{std::cos(a), std::sin(a), 0} * (how == 2 ? moves_.crouch : moves_.run), how == 1 && !steps_ ? moves_.jump : 0, t, world);
        const Vec3 p = body_.feet;
        if (std::hypot(p.x - from_.x, p.y - from_.y) > reach_ || std::fabs(p.z - from_.z) > reach_) return state_ = State::Free;
        for (int c = 0; c < 3; ++c) reached_.min[c] = std::min(reached_.min[c], p[c]), reached_.max[c] = std::max(reached_.max[c], p[c]);
        still_ = body_.canJump() && lengthSq(p - was) < 0.01f ? still_ + 1 : 0;
        if (++steps_ < kTrySteps && still_ < 5) continue;
        if (body_.canJump() && known_.insert({int(std::floor(p.x / grid)), int(std::floor(p.y / grid)), int(std::floor(p.z / grid))}).second) {
            if (places_.size() >= (reach_ > kWedge ? kMostInNiche : kMostPlaces)) return state_ = State::Free;
            places_.push_back(body_);
        }
        if (!on()) state_ = State::Pit;
    }
    return state_;
}

void cutShort(const BcmModel& solid, Vec3 from, std::vector<Vec3>& corners, float near, const Fits& fits) {
    for (size_t i = corners.size(); i-- > 1;)
        if (length(corners[i] - from) < near && walksAlong(solid, {from, corners[i]}, near, fits)) return void(corners.erase(corners.begin(), corners.begin() + std::ptrdiff_t(i)));
}

bool hasRoof(const BcmModel& solid, Vec3 at) {
    TraceHit hit;
    return traceSegment(solid, at + Vec3{0, 0, kChest}, at + Vec3{0, 0, kRoof}, kWalls, hit);
}

bool isCutOff(const BcmModel& solid, const NavMesh& nav, Vec3 at) {
    const NavHit floor = nav.nearest(at, 200);
    return !floor || !clear(solid, at, floor.position);
}

void VainTries::at(Vec3 feet) {
    if (std::hypot(feet.x - from_.x, feet.y - from_.y) > 120) from_ = feet, tried_ = 0;
}

void VainTries::step(Vec3 feet, Vec3 wish, const Vec3* corner) {
    wish.z = 0;
    if (length(wish) < 0.3f) return;
    const Vec3 to = corner ? Vec3{corner->x - feet.x, corner->y - feet.y, 0} : wish;
    if (dot(wish, to) > 0.7f * length(wish) * length(to)) ++tried_;
}

void VainTries::giveUp(Vec3 corner, uint64_t now) { corner_ = corner, until_ = now + 900, tried_ = 0; }

void WayOutSearch::begin(Vec3 from, Vec3 goal, std::vector<Vec3> line, Fits fits, Traces placed) {
    line_ = std::move(line), fits_ = std::move(fits), placed_ = std::move(placed);
    goal_ = goal, cell_ = kCell, guided_ = leaps_ = false, shift_ = 0, places_.clear(), leads_ = {};
    start(from);
}

void WayOutSearch::onto(Vec3 from, std::vector<Vec3> places, std::function<bool(Vec3)> leads, Fits fits, bool leaps, bool far) {
    cell_ = far ? kFarCell : kCell, shift_ = 0;
    line_.clear(), placed_ = {}, fits_ = std::move(fits), places_ = std::move(places), leads_ = std::move(leads);
    guided_ = true, leaps_ = leaps, dropped_ = places_.empty();
    start(from);
    if (places_.empty()) state_ = State::None;
}

void WayOutSearch::start(Vec3 from) {
    cells_.assign(1, Cell{from, 0, 0}), keys_.assign(1, Key{0, 0}), known_.clear(), known_[{0, 0}] = 0;
    open_ = {}, open_.push({0, 0}), tried_.clear(), straight_.clear(), out_.clear(), stood_ = false, state_ = State::Searching;
}

WayOutSearch::State WayOutSearch::step(const BcmModel& solid, const NavMesh& nav, int most) {
    int spent = 0;
    if (state_ == State::Searching && !stood_ && fits_ && !fits_(cells_[0].at)) fromTheWall(solid, spent);
    stood_ = true;
    while (state_ == State::Searching && spent < most) {
        if (open_.empty() || tried_.size() >= kMostWays) {
            // The gap that leads out may lie between two squares, and who leans on a railing is always as far from it.
            if (open_.empty() && toPlaces() && !dropped_ && !far() && !leaps_ && shift_ < 3) {
                ++shift_, start(Vec3(cells_[0].at));
                continue;
            }
            // Once more, now first toward the line: it may be too far for a search to all sides. Not at once, as that
            // easily ends just behind what is in the way, from where the line leads him back.
            if (guided_ || line_.size() < 3) return state_ = State::None;
            guided_ = true, start(Vec3(cells_[0].at));
            continue;
        }
        const size_t n = open_.top().second;
        open_.pop();
        if (cells_[n].done) continue;
        cells_[n].done = true;
        if (n != 0 && (spent += kNearest, toPlaces() ? atPlace(solid, n, spent) : backOnLine(solid, n, spent) || straightOn(solid, n, spent) || leadsOn(solid, nav, n, spent))) return state_ = State::Found;
        spread(solid, n, spent);
    }
    return state_;
}

// Whether the floor there is that of the paths, and the way to the goal free from there.
bool WayOutSearch::leadsOn(const BcmModel& solid, const NavMesh& nav, size_t n, int& spent) {
    const Vec3 at = cells_[n].at;
    const NavHit floor = nav.nearest(at, 60);
    if (!floor || std::hypot(floor.position.x - at.x, floor.position.y - at.y) >= 25) return false;
    if (std::any_of(tried_.begin(), tried_.end(), [&](Vec3 t) { return lengthSq(t - at) < kApart * kApart; }) || !clear(solid, at, floor.position)) return false;
    tried_.push_back(at), spent += kPath;
    NavOptions options;
    options.snapDistance = 200;  // the goal may be a thing on a table
    nav.findPath(floor.position, goal_, options, scratch_, path_);
    // Into a dead end is no way round for somebody who knows one all the way.
    if (!path_.complete && !line_.empty() && lengthSq(line_.back() - goal_) < 200.0f * 200) return false;
    std::vector<Vec3> rest;
    for (const NavPoint& p : path_.points) rest.push_back(p.position);
    // One that ends at the next fence leads nowhere. It ends where its last piece of floor begins, and goes on to the edge of that.
    float gets = path_.length();
    if (!path_.complete && gets < kFree && !rest.empty())
        if (const NavWalk on = nav.walkStraight(rest.back(), goal_); std::hypot(on.end.x - rest.back().x, on.end.y - rest.back().y) > 1) gets += length(on.end - rest.back()), rest.push_back(on.end);
    if (!path_.complete && gets < kFree && (rest.empty() || length(goal_ - rest.back()) > kFree)) return false;
    if (rest.empty() || !wayIsFree(solid, rest, kFree) || !walksAlong(solid, rest, kFree, fits_)) return false;
    take(n, floor.position);
    goOn(rest);
    return true;
}

Aabb WayOutSearch::reached() const {
    Aabb box{from(), from()};
    for (const Cell& c : cells_)
        for (int i = 0; i < 3; ++i) box.min[i] = std::min(box.min[i], c.at[i]), box.max[i] = std::max(box.max[i], c.at[i]);
    return box;
}

float WayOutSearch::toPlace(Vec3 at) const {
    float least = FLT_MAX;
    for (const Vec3& p : places_) least = std::min(least, length(p - at));
    return least < FLT_MAX ? least : 0;
}

bool WayOutSearch::atPlace(const BcmModel& solid, size_t n, int& spent) {
    constexpr float kNearIt = 120, kLevel = 60;
    const Vec3 at = cells_[n].at;
    for (size_t i = 0; i < places_.size(); ++i) {
        Vec3 to = places_[i];
        if (std::hypot(to.x - at.x, to.y - at.y) > kNearIt || std::fabs(to.z - at.z) > kLevel) continue;
        spent += kPath;
        if (!walksTo([&](Vec3 a, Vec3 b, TraceHit& hit) { return traceSegment(solid, a, b, kWalls, hit); }, at, to, fits_) || std::fabs(to.z - places_[i].z) > kLevel) continue;
        if (leads_ && !leads_(places_[i])) {
            // Nor toward it any longer.
            if (places_.size() == 1) return dropped_ = true, state_ = State::None, false;
            places_.erase(places_.begin() + std::ptrdiff_t(i--));
            continue;
        }
        take(n, to);
        return true;
    }
    return false;
}

bool WayOutSearch::backOnLine(const BcmModel& solid, size_t n, int& spent) {
    constexpr float kOnIt = 40, kAbove = 120, kOnwards = 300;
    const Vec3 at = cells_[n].at;
    for (size_t i = 1; i < line_.size(); ++i) {
        const Vec3 a = line_[i - 1], d = line_[i] - a;
        const float l = d.x * d.x + d.y * d.y, t = l > 1 ? clampf(((at.x - a.x) * d.x + (at.y - a.y) * d.y) / l, 0, 1) : 1;
        const Vec3 on = a + d * t;
        if (std::hypot(on.x - at.x, on.y - at.y) > kOnIt || std::fabs(on.z - at.z) > kAbove) continue;
        // One may fail at a post right there, and the next one not.
        if (std::any_of(tried_.begin(), tried_.end(), [&](Vec3 p) { return lengthSq(p - at) < 0.8f * kCell * kCell; })) return false;
        tried_.push_back(at), spent += kPath;
        std::vector<Vec3> rest{at};
        rest.insert(rest.end(), line_.begin() + std::ptrdiff_t(i), line_.end());
        if (!walksAlong(solid, rest, kOnwards, fits_) && !(placed_ && walksAlong(placed_, rest, kOnwards, fits_))) return false;
        take(n, at);
        goOn(rest);
        return true;
    }
    return false;
}

// Outdoors, beside a wall that a road runs behind: nothing at all between there and the goal.
bool WayOutSearch::straightOn(const BcmModel& solid, size_t n, int& spent) {
    const Vec3 at = cells_[n].at;
    const float far = length(goal_ - at);
    if (line_.empty() || far < 2 * kBeforeGoal || far > kOpenTo || std::any_of(straight_.begin(), straight_.end(), [&](Vec3 p) { return lengthSq(p - at) < kApart * kApart; })) return false;
    straight_.push_back(at), spent += kPath;
    Vec3 to = lerp(goal_, at, kBeforeGoal / far);
    if (!walksTo([&](Vec3 a, Vec3 b, TraceHit& hit) { return traceSegment(solid, a, b, kWalls, hit); }, at, to, fits_) || std::fabs(to.z - goal_.z) > kLevelWith) return false;
    take(n, at);
    goOn({at, to});
    return true;
}

// In the open the search would else spread to all sides alike and be spent before it is round anything large.
float WayOutSearch::toLine(Vec3 at) const {
    constexpr size_t kFirst = 12;
    float least = FLT_MAX;
    for (size_t i = 1; i < std::min(line_.size(), kFirst); ++i) {
        const Vec3 a = line_[i - 1], d = line_[i] - a;
        const float l = d.x * d.x + d.y * d.y, t = l > 1 ? clampf(((at.x - a.x) * d.x + (at.y - a.y) * d.y) / l, 0, 1) : 0;
        // The first bit begins where he stands and leads through what is in the way.
        if (i > 1) least = std::min(least, std::hypot(a.x + d.x * t - at.x, a.y + d.y * t - at.y));
    }
    return least < FLT_MAX ? least : 0;
}

void WayOutSearch::take(size_t n, Vec3 last) {
    out_.assign(1, last);
    for (size_t i = n; i != 0; i = cells_[i].before) out_.push_back(cells_[i].at);
    std::reverse(out_.begin(), out_.end());
}

// Who has just come to the gap in a fence would be led against the fence again, so there are corners behind it as well.
void WayOutSearch::goOn(const std::vector<Vec3>& way) {
    constexpr float kBetween = 75, kFar = 300;
    float next = kBetween, far = 0;
    for (size_t i = 1; i < way.size() && next <= kFar; ++i) {
        const float l = length(way[i] - way[i - 1]);
        for (; next <= kFar && next <= far + l; next += kBetween) out_.push_back(lerp(way[i - 1], way[i], (next - far) / std::max(l, 1.0f)));
        far += l;
    }
}

// Under a rock that leans over him his head touches it, and as he stands he has no room: from there no step would count.
void WayOutSearch::fromTheWall(const BcmModel& solid, int& spent) {
    const Vec3 at = cells_[0].at;
    const Traces trace = [&](Vec3 a, Vec3 b, TraceHit& hit) { return traceSegment(solid, a, b, kWalls, hit); };
    for (const float far : {15.0f, 30.0f, 45.0f, 60.0f})
        for (int i = 0; i < 16; ++i) {
            const float a = float(i) * kPi / 8;
            Vec3 to = at + Vec3{std::cos(a), std::sin(a), 0} * far;
            spent += 10;
            if (walksTo(trace, at, to) && fits_(to)) return void(cells_[0].at = to);
        }
    dropped_ = true, state_ = State::None;  // it shows nothing
}

size_t WayOutSearch::most() const { return far() ? kMostFar : toPlaces() ? kMostToPlaces : kMostCells; }

void WayOutSearch::spread(const BcmModel& solid, size_t n, int& spent) {
    constexpr int dx[] = {1, 0, -1, 0, 1, -1, -1, 1}, dy[] = {0, 1, 0, -1, 1, 1, -1, -1};
    const Vec3 at = cells_[n].at;
    const float steep = cell_ / kCell, up = kUp * steep;
    const auto ahead = [&](Vec3 p) { return toPlaces() ? toPlace(p) : guided_ ? toLine(p) : 0; };
    for (int i = 0; i < 8 && cells_.size() < most(); ++i) {
        const Key key{keys_[n].first + dx[i], keys_[n].second + dy[i]};
        const float cost = cells_[n].cost + (i < 4 ? cell_ : cell_ * 1.4142f);
        const auto it = known_.find(key);
        if (it != known_.end() && (cells_[it->second].done || cells_[it->second].cost <= cost)) continue;
        Vec3 p = it != known_.end() ? cells_[it->second].at : at + Vec3{float(dx[i]) * cell_, float(dy[i]) * cell_, 0};
        if (n == 0 && it == known_.end()) p.x += shift_ & 1 ? cell_ / 2 : 0, p.y += shift_ & 2 ? cell_ / 2 : 0;
        spent += 2;
        if (it == known_.end()) {
            TraceHit hit;
            if (!clear(solid, at, p)) continue;  // the ground may rise
            // Whoever jumped up on something gets down from there as well.
            const float down = leaps_ ? kLeapDown : n == 0 ? kOffIt : kDown * steep;
            if (!traceSegment(solid, p + Vec3{0, 0, kChest}, p - Vec3{0, 0, down}, kWalls, hit) || hit.normal.z < (leaps_ && hit.position.z < at.z ? 0.5f : 0.7f) || hit.position.z > at.z + (leaps_ ? kLeapUp : up)) continue;
            p.z = hit.position.z;
            spent += 30;
            const bool leap = leaps_ && (at.z - p.z > kDown || p.z - at.z > 0) && (!fits_ || fits_(p));
            bool room = (n == 0 && at.z - p.z > kDown * steep) || leap || walksAlong(solid, {at, p}, 2 * cell_, fits_);
            for (const Vec3 side : {Vec3{kBody, 0, 0}, Vec3{-kBody, 0, 0}, Vec3{0, kBody, 0}, Vec3{0, -kBody, 0}}) room &= walks(solid, p, p + side);
            if (!room) continue;
            known_[key] = cells_.size(), keys_.push_back(key), cells_.push_back({p, n, cost});
            open_.push({cost + ahead(p), cells_.size() - 1});
        } else if (std::fabs(at.z - p.z) < up && walksAlong(solid, {at, p}, 2 * cell_, fits_)) {
            cells_[it->second].before = n, cells_[it->second].cost = cost;
            open_.push({cost + ahead(p), it->second});
        }
    }
    dropped_ |= cells_.size() >= most();
}

}  // namespace rage::game
