#include "engine/game/play/floor_way.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace rage::game {
namespace {

constexpr float kSquare = 32;
constexpr float kStepUp = 20, kHead = 70, kSide = 12;
constexpr float kLowHead = 51, kLowCost = 3;  // crouching, and that many times as far
constexpr float kSlides = 8;                  // on what is too steep, where that counts
constexpr float kHop = 49;                    // onto a crate, with a jump
constexpr float kDrop = 230, kDropCost = 250, kDeepDrop = 370, kDeepDropCost = 2500,  // a fall from 380 would hurt
     kLinkCost = 200, kShutCost = 8000, kForGoodCost = 100000, kWithinCost = 4;
constexpr float kLeap = 165, kLeapUp = 28, kLeapDown = 200, kLeapHigh = 40, kLeapCost = 600;  // at a run
constexpr float kAround = 96;       // how near one has to come to the goal
constexpr float kNear = 320;        // to look whether that was it; more than any lift is wide
constexpr float kMoved = 120;       // a goal that moved less is still the same
constexpr float kEye = 68;           // of who stands and looks at whom he talks to
constexpr float kTalks = 130;        // over a counter or a fence
constexpr float kRoundFence = 400;  // as far as this from the goal, if the fence has to do
constexpr size_t kNiche = 12;         // squares that lead nowhere else
constexpr float kBeforeNiche = 130, kNicheHigh = 100;
constexpr float kOffTheWay = 150;  // further from the last way it is no use any more
constexpr float kCarCost = 4;       // so the player walks as far as there is a way
constexpr float kCarSide = 26;      // half as wide as the bomb car, and a little more
constexpr float kCarHead = 26;      // the bomb car goes under what is higher than this
constexpr size_t kMostKnown = 600000;  // pieces
constexpr int kPlace = 3;            // as much work as so many rays: what a place costs whose surroundings are known
constexpr int kLooks = 4;            // looks whether there is a place, as much work as a ray
constexpr float kSlab = 256, kSlabFrom = 7.3f;  // floors tend to lie at even heights: none is on the edge of a piece

constexpr float kSeam = 0.64f;

int column(float v) { return int(std::floor(v / kSquare)); }
float middle(int c) { return (float(c) + 0.5f) * kSquare; }
uint64_t keyOf(Vec3 p, bool car = false) {
    const auto part = [](int v) { return uint64_t(uint32_t(v + (1 << 20)) & 0x1fffff); };
    return part(column(p.x)) << 42 | part(column(p.y)) << 21 | part(int(std::lround(p.z / 4)) + (car ? 1 << 19 : 0));
}

uint64_t mixed(uint64_t a, uint64_t b) {
    uint64_t h = a * 0x9e3779b97f4a7c15ull ^ (b + 0x7f4a7c159e3779b9ull);
    h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ull;
    h = (h ^ (h >> 27)) * 0x94d049bb133111ebull;
    return h ^ (h >> 31);
}

}  // namespace

namespace {
constexpr float kLarge = 256;  // no ray is longer
uint64_t large(float x, float y) { return uint64_t(uint32_t(int(std::floor(x / kLarge)))) << 32 | uint32_t(int(std::floor(y / kLarge))); }
}  // namespace

void FloorWay::list() {
    about_.clear();
    stood_ = things_->standing();
    for (size_t i = 0; i < stood_.size(); ++i) {
        const Aabb& b = stood_[i].box;
        if (!b.valid() || !(length(b.max - b.min) < 1e5f)) continue;
        for (float x = std::floor(b.min.x / kLarge) * kLarge; x <= b.max.x; x += kLarge)
            for (float y = std::floor(b.min.y / kLarge) * kLarge; y <= b.max.y; y += kLarge) about_[large(x, y)].push_back(uint32_t(i));
    }
}

size_t FloorWay::Index::slotOf(uint64_t key) const {
    size_t i = size_t(mixed(key, 0)) & (slots_.size() - 1);
    while (slots_[i].age == age_ && slots_[i].key != key) i = (i + 1) & (slots_.size() - 1);
    return i;
}

int32_t FloorWay::Index::add(uint64_t key, int32_t cell, bool& fresh) {
    // From the beginning so many that it never grows with as many cells as there may be: that would hold up a picture.
    if (slots_.empty()) slots_.resize(size_t(1) << 18);
    if (count_ * 4 >= slots_.size() * 3) {
        std::vector<Slot> old(slots_.size() * 2);
        old.swap(slots_);
        for (const Slot& s : old)
            if (s.age == age_) slots_[slotOf(s.key)] = s;
    }
    Slot& s = slots_[slotOf(key)];
    fresh = s.age != age_;
    if (fresh) s = {key, age_, cell}, ++count_;
    return s.cell;
}

void FloorWay::forget() { pieces_.clear(), spots_.clear(), joins_.clear(); }

FloorWay::Piece FloorWay::floors(int x, int y, int slab, bool car) {
    const auto part = [](int v) { return uint64_t(uint32_t(v + (1 << 20)) & 0x1fffff); };
    const auto [it, fresh] = pieces_.try_emplace(part(x) << 42 | part(y) << 21 | part(slab + (car ? 1 << 19 : 0)));
    if (!fresh) return it->second;
    Piece& p = it->second;
    p.first = uint32_t(spots_.size());
    const float low = float(slab) * kSlab + kSlabFrom, px = middle(x), py = middle(y);
    for (float z = low + kSlab; z > low;) {
        float up = 0, beside = 0;
        float t = cast({px, py, z}, {px, py, low}, &up, car);
        // Levels are built on the same grid, and a ray down the seam of two floors finds neither.
        if (const float other = cast({px + kSeam, py + kSeam, z}, {px + kSeam, py + kSeam, low}, &beside, car); other < t && beside >= level_) t = other, up = beside;
        if (t >= 1) break;
        const float at = z + (low - z) * t;
        z = at - 1;
        if (up >= level_) {
            const bool high = stands({px, py, at}, car);
            spots_.push_back({at, high, !high && !car && clear({px, py, at + 1}, {px, py, at + kLowHead})}), ++p.count;
        }
    }
    return p;
}

bool FloorWay::joined(Vec3 from, Vec3 to, bool car, How how) {
    bool fresh = false;
    bool& yes = joins_.at(mixed(keyOf(from, car), keyOf(to, car) ^ (how == How::Low ? ~0ull : how == How::Hop ? 0x5555555555555555ull : 0)), fresh);
    if (fresh) yes = passes(from, to, car, how);
    return yes;
}

void FloorWay::clear() {
    world_ = nullptr, answered_ = false;
    wide_ = 0, leapt_ = crawled_ = 0;
    last_.clear();
    cells_.clear(), index_.clear(), queue_.clear(), links_.clear(), shut_.clear(), lines_.clear();
}

void FloorWay::seek(const SolidWorld& world, Vec3 goal, const Links& lifts, const std::vector<Shut>& shut, To to, const LevelSolids* things) {
    const auto same = [](const Shut& a, const Shut& b) { return a.forGood == b.forGood && lengthSq(a.box.min - b.box.min) + lengthSq(a.box.max - b.box.max) < 1; };
    const bool other = things != things_ || (things && things->standingChanges() != thingsWere_);
    if (!other && world_ == &world && to_ == to && lengthSq(goal - goal_) < kMoved * kMoved && std::equal(shut.begin(), shut.end(), shut_.begin(), shut_.end(), same)) return;
    std::vector<Vec3> last = lengthSq(goal - goal_) < kMoved * kMoved ? std::move(last_) : std::vector<Vec3>();
    clear();
    last_ = std::move(last);
    if (!std::isfinite(goal.x + goal.y + goal.z) || length(goal) > 1e6f) return;
    if (other) things_ = things, thingsWere_ = things ? things->standingChanges() : 0, about_.clear();
    if (other && things) list();
    if (other || ground_ != &world || pieces_.size() > kMostKnown) forget();
    // Tables that grow later on hold up a picture.
    if (std::exchange(ground_, &world) != &world) pieces_.reserve(150000), cells_.reserve(80000);
    world_ = &world, goal_ = goal, links_ = lifts, shut_ = shut, to_ = to;
    for (const Ladder& l : world.ladders()) links_.push_back({l.foot, l.landing, 48});
    begin(kAround, true);
}

// Past what only keeps the player's feet away, as there is over many a counter. A wall of a house may be no more than that
// and opaque, so that nothing solid tells it.
bool FloorWay::sees(Vec3 from, Vec3 to) const {
    ++rays_;
    return lineOfSight(world_->model(), from, to);
}

void FloorWay::begin(float around, bool seen) {
    // Whoever stands behind a counter or on a box is reached from in front of it.
    const bool car = to_ == To::ByCar;
    const float eye = car ? 20 : 50;
    const int n = int(around / kSquare);
    for (int x = -n; x <= n; ++x)
        for (int y = -n; y <= n; ++y) {
            Vec3 p{middle(column(goal_.x) + x), middle(column(goal_.y) + y), goal_.z + eye};
            const float d = length(Vec3{p.x - goal_.x, p.y - goal_.y, 0});
            if (d > around || (seen && !(around > kAround ? sees(p + Vec3{0, 0, kEye - eye}, goal_ + Vec3{0, 0, kEye}) : clear(goal_ + Vec3{0, 0, eye}, p, car)))) continue;
            // Out in the open the ground may be higher there; under a roof it is not what one finds from above.
            for (const float above : {eye, 200.0f}) {
                if (above != eye && (seen || to_ != To::Near)) continue;
                p.z = goal_.z + above;
                float up = 0;
                const Vec3 below{p.x, p.y, goal_.z - 120};
                const float t = cast(p, below, &up, car);
                if (t >= 1 || up < level_) continue;
                p.z += (below.z - p.z) * t;
                if (stands(p, car)) offer(p, seen && around <= kAround ? d : 4 * d, -1, car);
            }
        }
}

void FloorWay::widen() {
    while (queue_.empty() && to_ == To::Near && wide_ < 3) ++wide_, begin(wide_ == 2 ? kTalks : kRoundFence, wide_ == 1);
}

float FloorWay::cast(Vec3 from, Vec3 to, float* up, bool car) const {
    const Vec3 d = to - from;
    const float l = length(d);
    if (l <= 0) return 1;
    float best = l;
    bool found = false;
    for (const TriangleBvh* b : {&world_->solid(), car ? &world_->vehicleClip() : &world_->clip(Mover::Player)}) {
        RayHit hit;
        ++rays_;
        if (b->empty() || !b->raycast(from, d * (1 / l), best, &hit)) continue;
        found = true, best = hit.distance;
        if (up) *up = std::fabs(hit.normal.z);
    }
    const uint64_t here = large(from.x, from.y), there = large(to.x, to.y);
    for (const uint64_t square : {here, there}) {
        const auto it = about_.find(square);
        if (it != about_.end())
            for (const uint32_t i : it->second) {
                const LevelSolids::Standing& s = stood_[i];
                const Vec3 end = from + d * (best / l);
                if (std::max(from.x, end.x) < s.box.min.x || std::min(from.x, end.x) > s.box.max.x || std::max(from.y, end.y) < s.box.min.y || std::min(from.y, end.y) > s.box.max.y ||
                    std::max(from.z, end.z) < s.box.min.z || std::min(from.z, end.z) > s.box.max.z)
                    continue;
                RayHit hit;
                ++rays_;
                if (!s.shape->stops(Mover::Player).raycast(s.axis.toLocal(from - s.origin), s.axis.toLocal(d * (1 / l)), best, &hit)) continue;
                found = true, best = hit.distance;
                if (up) *up = std::fabs(s.axis.toWorld(hit.normal).z);
            }
        if (here == there) break;
    }
    return found ? std::min(best / l, 0.99999f) : 1;
}

bool FloorWay::stands(Vec3 feet, bool car) const { return clear(feet + Vec3{0, 0, 1}, feet + Vec3{0, 0, car ? kCarHead : kHead}, car); }

// Between neighbours: wide and high enough, and no more than a step up at a time.
bool FloorWay::passes(Vec3 from, Vec3 to, bool car, How how) const {
    const float high = std::max(from.z, to.z);
    const Vec3 a{from.x, from.y, high}, b{to.x, to.y, high}, d = b - a;
    const float l = length(d);
    if (l <= 0) return true;
    if (how == How::Hop ? to.z - from.z > kHop : to.z - from.z > kStepUp) {
        if (how == How::Hop) return false;
        const Vec3 m = (a + b) * 0.5f, top = m + Vec3{0, 0, 10}, bottom{m.x, m.y, from.z - 10};
        float up = 1;
        const float t = cast(top, bottom, &up, car), z = top.z + (bottom.z - top.z) * t;
        if (t >= 1 || (slopes_ && up < level_) || z - from.z > kStepUp || to.z - z > kStepUp) return false;
    }
    // A ridge between the two: on what is steep he gets up as high as a small step, and no higher.
    if (slopes_ && to.z > from.z + kSlides) {
        constexpr int kParts = 5;
        float z = from.z, slid = 0;
        for (int i = 1; i <= kParts; ++i) {
            const Vec3 p = a + d * (float(i) / float(kParts));
            float up = 1;
            const float t = cast({p.x, p.y, high + 30}, {p.x, p.y, from.z - 40}, &up, car), at = high + 30 + (from.z - 70 - high) * t;
            if (t >= 1) return false;
            if (up < level_ && at > z) slid += at - z;
            z = at;
        }
        if (slid > kSlides) return false;
    }
    const float top = car ? kCarHead : how == How::Low ? kLowHead - 2 : kHead - 6;
    // Whoever drops down there falls through no floor, nor through a board that lies there at the height of his knees.
    if (from.z - to.z > 2 * kStepUp && !clear(b + Vec3{0, 0, top}, to + Vec3{0, 0, 4}, car)) return false;
    const Vec3 side = Vec3{-d.y, d.x, 0} * ((car ? kCarSide : kSide) / l);
    for (const float h : {kStepUp + 4, top})
        for (const float s : {0.0f, 1.0f, -1.0f})
            if (const Vec3 o = side * s + Vec3{0, 0, h}; !clear(a + o, b + o, car)) return false;
    return true;
}

bool FloorWay::crosses(Vec3 from, Vec3 to, const Aabb& b) {
    if (std::max(from.x, to.x) <= b.min.x - 8 || std::min(from.x, to.x) >= b.max.x + 8 || std::max(from.y, to.y) <= b.min.y - 8 || std::min(from.y, to.y) >= b.max.y + 8) return false;
    // In steps shorter than any door is wide.
    const int n = std::clamp(int(length(to - from) / 8), 8, 2000);
    for (int i = 0; i <= n; ++i) {
        const Vec3 p = from + (to - from) * (float(i) / float(n));
        if (p.x > b.min.x - 8 && p.x < b.max.x + 8 && p.y > b.min.y - 8 && p.y < b.max.y + 8 && p.z < b.max.z && p.z + kHead > b.min.z) return true;
    }
    return false;
}

bool FloorWay::meets(Vec3 from, Vec3 to, const Shut& s, bool car) {
    if (!crosses(from, to, s.box)) return false;
    if (!s.thing.shape) return true;
    const Vec3 d = to - from;
    const float l = length(d);
    if (l < 1) return false;
    const Vec3 side = Vec3{-d.y, d.x, 0} * (kSide / std::max(1.0f, length(Vec3{d.x, d.y, 0})));
    for (const float h : {kStepUp + 4, car ? kCarHead : 45.0f, car ? kCarHead : kHead - 6})
        for (const float k : {0.0f, 1.0f, -1.0f}) {
            RayHit hit;
            if (s.thing.shape->stops(Mover::Player).raycast(s.thing.axis.toLocal(from + side * k + Vec3{0, 0, h} - s.thing.origin), s.thing.axis.toLocal(d * (1 / l)), l, &hit)) return true;
        }
    return false;
}

float FloorWay::barred(Vec3 from, Vec3 to, bool car) const {
    float most = 0;
    for (const Shut& s : shut_)
        if (meets(from, to, s, car)) most = std::max(most, s.forGood ? kForGoodCost : kShutCost);
    return most;
}

float FloorWay::toll(Vec3 from, Vec3 to, bool car) const {
    float most = 0;
    for (const Shut& s : shut_)
        if (meets(from, to, s, car)) {
            // Whoever is in the fire already pays where it ends, and for each step in it only a little.
            const bool within = !s.forGood && !s.thing.shape && crosses(to, to, s.box);
            most = std::max(most, s.forGood ? kForGoodCost : within ? kWithinCost * length(to - from) : kShutCost);
        }
    return most;
}

void FloorWay::offer(Vec3 at, float cost, int32_t next, bool car, bool low) {
    bool fresh = false;
    const int32_t it = index_.add(keyOf(at, car), int32_t(cells_.size()), fresh);
    if (fresh) cells_.push_back({at, cost, next, false, car, low});
    Cell& c = cells_[size_t(it)];
    if (!fresh && (c.closed || c.cost <= cost)) return;
    c.cost = cost, c.next = next, c.low = low;
    queue_.push_back({cost + length(at - from_), it});  // rather towards who asks
    std::push_heap(queue_.begin(), queue_.end(), std::greater<>());
}

namespace {
float dropCost(float down) { return down > kDrop ? kDeepDropCost : down > 2 * kStepUp ? kDropCost : 0; }
}  // namespace

// Everywhere one can come from.
void FloorWay::expand(int32_t c) {
    rays_ += kPlace;
    const Vec3 at = cells_[size_t(c)].at;
    const float cost = cells_[size_t(c)].cost;
    const bool car = cells_[size_t(c)].car;
    if (car && stands(at)) offer(at, cost, c);  // here the player lets it go
    if (cells_[size_t(c)].low) return crawl(c);
    // Beside a lift there may be no ground nearer than its edge.
    int reach = 1;
    for (const World::Passage& l : links_)
        if (lengthSq(l.a - at) < 1 || lengthSq(l.b - at) < 1) reach = std::clamp(int(l.radius / kSquare) + 1, 1, 8);
    for (int x = -reach; x <= reach; ++x)
        for (int y = -reach; y <= reach; ++y) {
            if (!x && !y) continue;
            // Several floors may lie above each other. From the higher ones one drops down.
            const int cx = column(at.x) + x, cy = column(at.y) + y;
            const float low = at.z - 2 * kStepUp, top = at.z + (car ? 2 * kStepUp : kDeepDrop);
            for (int slab = int(std::floor((top - kSlabFrom) / kSlab)); slab >= int(std::floor((low - kSlabFrom) / kSlab)); --slab) {
                const Piece piece = floors(cx, cy, slab, car);
                for (uint32_t i = 0; i < piece.count; ++i) {
                    const Spot spot = spots_[piece.first + i];
                    if (!spot.stands || spot.z > top || spot.z <= low) continue;
                    const Vec3 p{middle(cx), middle(cy), spot.z};
                    const float whole = cost + (car ? kCarCost : 1) * length(at - p) + dropCost(p.z - at.z);
                    // Whether one gets here from there takes the longest to find out, and is of no use for a longer way.
                    if (const int32_t it = index_.find(keyOf(p, car)); it >= 0 && (cells_[size_t(it)].closed || cells_[size_t(it)].cost <= whole)) continue;
                    if (joined(p, at, car)) offer(p, whole + toll(p, at, car), c, car);
                }
            }
        }
    if (car) return;
    for (const World::Passage& l : links_)
        for (const auto& [here, there] : {std::pair{l.b, l.a}, std::pair{l.a, l.b}})
            if (std::fabs(here.z - at.z) < 40 && std::fabs(here.x - at.x) < l.radius + kSquare && std::fabs(here.y - at.y) < l.radius + kSquare) {
                offer(there, cost + length(there - here) + kLinkCost, c);
                if (l.down) break;
                offer(here, cost + length(at - here), c);  // for whoever stands on it already
            } else if (l.down) {
                break;
            }
}

// The places beside it from where one has to crouch or to jump up to get there; only once nothing else leads on.
void FloorWay::crawl(int32_t c) {
    rays_ += kPlace;
    const Vec3 at = cells_[size_t(c)].at;
    const float cost = cells_[size_t(c)].cost;
    const bool here = cells_[size_t(c)].low;
    if (cells_[size_t(c)].car) return;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y) {
            if (!x && !y) continue;
            const int cx = column(at.x) + x, cy = column(at.y) + y;
            const float least = at.z - kHop, top = at.z + kDrop;
            for (int slab = int(std::floor((top - kSlabFrom) / kSlab)); slab >= int(std::floor((least - kSlabFrom) / kSlab)); --slab) {
                const Piece piece = floors(cx, cy, slab, false);
                for (uint32_t i = 0; i < piece.count; ++i) {
                    const Spot spot = spots_[piece.first + i];
                    if ((!spot.stands && !spot.low) || spot.z > top || spot.z <= least) continue;
                    const Vec3 p{middle(cx), middle(cy), spot.z};
                    const bool hop = at.z - p.z > kStepUp && !here && !spot.low;
                    const float whole = cost + (hop ? kLeapCost : 0) + kLowCost * length(at - p) + (p.z - at.z > 2 * kStepUp ? kDropCost : 0);
                    if (const int32_t it = index_.find(keyOf(p)); it >= 0 && (cells_[size_t(it)].closed || cells_[size_t(it)].cost <= whole)) continue;
                    if (joined(p, at, false, hop ? How::Hop : How::Low)) offer(p, whole + barred(p, at), c, false, !spot.stands || (!hop && !joined(p, at, false)));
                }
            }
        }
}

void FloorWay::leaps(int32_t c) {
    ++rays_;
    const Vec3 at = cells_[size_t(c)].at;
    const float cost = cells_[size_t(c)].cost;
    if (cells_[size_t(c)].car) return;
    int asked = 0;
    const auto known = [&](int cx, int cy) {
        ++asked;
        for (int z = -10; z <= 10; ++z)
            if (index_.find(keyOf({middle(cx), middle(cy), at.z + float(z) * 4})) >= 0) return true;
        return false;
    };
    const int most = int(kLeap / kSquare), cx = column(at.x), cy = column(at.y);
    for (int x = -most; x <= most; ++x)
        for (int y = -most; y <= most; ++y) {
            const float far = std::hypot(float(x), float(y)) * kSquare;
            if (far < 2 * kSquare || far > kLeap) continue;
            // Only off an edge: the ground ends in that direction.
            if (known(cx + int(std::lround(float(x) * kSquare / far)), cy + int(std::lround(float(y) * kSquare / far))) || known(cx + x, cy + y)) continue;
            const float low = at.z - kLeapUp, top = at.z + kLeapDown;
            for (int slab = int(std::floor((top - kSlabFrom) / kSlab)); slab >= int(std::floor((low - kSlabFrom) / kSlab)); --slab) {
                const Piece piece = floors(cx + x, cy + y, slab, false);
                for (uint32_t i = 0; i < piece.count; ++i) {
                    const Spot spot = spots_[piece.first + i];
                    if (!spot.stands || spot.z > top || spot.z < low) continue;
                    const Vec3 p{middle(cx + x), middle(cy + y), spot.z}, high = lerp(p, at, 0.5f) + Vec3{0, 0, std::max(p.z, at.z) - (p.z + at.z) / 2 + kLeapHigh};
                    const float whole = cost + far + kLeapCost + dropCost(p.z - at.z);
                    if (const int32_t it = index_.find(keyOf(p)); it >= 0 && (cells_[size_t(it)].closed || cells_[size_t(it)].cost <= whole)) continue;
                    bool free = true;
                    const Vec3 side = Vec3{float(-y), float(x), 0} * (kSide * kSquare / far);
                    for (const float s : {0.0f, 1.0f, -1.0f})
                        for (const float h : {kStepUp + 4, kHead - 6}) {
                            const Vec3 o = side * s + Vec3{0, 0, h};
                            free = free && clear(p + o, high + o) && clear(high + o, at + o);
                        }
                    if (free) offer(p, whole + toll(p, at), c);
                }
            }
        }
    rays_ += asked / kLooks;
}

int32_t FloorWay::cellAt(Vec3 from) const {
    // Not what lies behind something that he stands right before.
    const auto apart = [&](Vec3 at) { return std::any_of(shut_.begin(), shut_.end(), [&](const Shut& s) { return s.forGood && s.thing.shape && meets(from, at, s, false); }); };
    // To what lies lower: out first and then down, as the edge itself is in the way of a straight line.
    const auto sees = [&](Vec3 at) {
        if (slopes_) return straight(from, at);  // out there one sees over what one does not get over
        const Vec3 eye = from + Vec3{0, 0, 40}, to = at + Vec3{0, 0, 40}, over{to.x, to.y, eye.z};
        return clear(eye, to) || (at.z < from.z - 32 && clear(eye, over) && clear(over, to));
    };
    int32_t best = -1;
    const auto look = [&](int reach, int down, const auto& goes) {
        float least = 1e30f;
        for (int x = -reach; x <= reach; ++x)
            for (int y = -reach; y <= reach; ++y)
                for (int z = -down; z <= 8; ++z) {
                    const int32_t it = index_.find(keyOf({middle(column(from.x) + x), middle(column(from.y) + y), from.z + float(z) * 4}));
                    if (it < 0) continue;
                    const Cell& c = cells_[size_t(it)];
                    if (const float w = c.closed ? c.cost + 2 * length(c.at - from) + barred(from, c.at) : least; w < least && goes(from, c.at) && !apart(c.at)) least = w, best = it;
                }
    };
    // Off a rim that is too narrow to count as ground, too; and on something with sides the nearest spots may all be out of reach.
    for (const int wide : {1, 3})
        if (best < 0) look(wide, 16, [&](Vec3, Vec3 b) { return sees(b); });
    // Whoever stands on a barrel is a little higher than the floor, and hops off it.
    if (best < 0 && !slopes_) look(2, 20, [&](Vec3 a, Vec3 b) { return clear(a + Vec3{0, 0, 40}, a + Vec3{0, 0, 85}) && clear(a + Vec3{0, 0, 85}, {b.x, b.y, a.z + 85}) && clear({b.x, b.y, a.z + 85}, b + Vec3{0, 0, 40}); });
    // On a lift, whose floor is not the level's.
    for (const World::Passage& l : links_)
        for (const Vec3 end : {l.a, l.b})
            if (best < 0 && std::fabs(end.z - from.z) < 40 && std::fabs(end.x - from.x) < l.radius && std::fabs(end.y - from.y) < l.radius)
                if (const int32_t it = index_.find(keyOf(end)); it >= 0 && cells_[size_t(it)].closed) best = it;
    return best;
}

void FloorWay::more(int work) {
    if (to_ == To::ByCar) return;
    // Before anybody goes through what never opens, he jumps, or crouches.
    const auto stuck = [&] { return queue_.empty() || cells_[size_t(queue_.front().second)].cost >= kForGoodCost; };
    while (stuck() && leapt_ < cells_.size() && rays_ < work) leaps(int32_t(leapt_++));
    while (stuck() && leapt_ >= cells_.size() && crawled_ < cells_.size() && rays_ < work) crawl(int32_t(crawled_++));
}

bool FloorWay::nearest(Vec3 from, float within, Vec3& to, const std::function<bool(Vec3)>& fits) const {
    std::vector<std::pair<float, Vec3>> near;
    for (const Cell& c : cells_)
        if (c.closed && !c.car && !c.low && c.cost < kForGoodCost)
            if (const float d = length(c.at - from); d < within) near.push_back({d, c.at});
    std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [d, at] : near)
        if (!fits || fits(at)) return to = at, true;
    return false;
}

bool FloorWay::low(Vec3 from) const {
    int32_t c = world_ ? cellAt(from) : -1;
    for (int n = 0; n < 3 && c >= 0; ++n, c = cells_[size_t(c)].next)
        if (cells_[size_t(c)].low) return true;
    return false;
}

void FloorWay::step(Vec3 from, int work) {
    if (!seeking()) return;
    rays_ = 0, answered_ = false;
    // Right beside him there may be nothing at all from where he is seen, as with whoever sits against something solid.
    widen();
    // Whoever stands close to a gate is not behind it.
    const auto here = [&] {
        const int32_t c = cellAt(from);
        return c >= 0 && barred(from, cells_[size_t(c)].at) <= 0;
    };
    if (here()) return;
    more(work);
    if (lengthSq(from - from_) > 500 * 500) {
        from_ = from;
        for (auto& [order, c] : queue_) order = cells_[size_t(c)].cost + length(cells_[size_t(c)].at - from_);
        std::make_heap(queue_.begin(), queue_.end(), std::greater<>());
    }
    while (!queue_.empty() && rays_ < work) {
        std::pop_heap(queue_.begin(), queue_.end(), std::greater<>());
        const int32_t c = queue_.back().second;
        queue_.pop_back();
        const bool known = std::exchange(cells_[size_t(c)].closed, true);  // offered again for less in the meantime
        if (cells_.size() > kMostCells) return queue_.clear();
        if (!known) expand(c);
        // Not to the other side of a wall, as long as some way leads to where one sees it.
        // Who cannot be seen from anywhere is close behind something, before he is behind a wall further off.
        widen();
        // It lies in a niche or behind a lid: from before that. Whoever could only fall into it from above does not count.
        if (queue_.empty() && to_ != To::Near && !wide_ && size_t(std::count_if(cells_.begin(), cells_.end(), [&](const Cell& o) { return o.car == (to_ == To::ByCar) && o.at.z < cells_.front().at.z + kNicheHigh; })) < kNiche) wide_ = 1, begin(kBeforeNiche, false);
        more(work);
        if (!known && lengthSq(cells_[size_t(c)].at - from) < kNear * kNear && here()) return;
    }
}

bool FloorWay::straight(Vec3 from, Vec3 to) const {
    const Vec3 d = to - from;
    const int n = int(length(d) / kSquare) + 1;
    Vec3 last = from;
    for (int i = 1; i <= n; ++i) {
        Vec3 p = from + d * (float(i) / float(n));
        const Vec3 top{p.x, p.y, last.z + 40}, bottom{p.x, p.y, last.z - 40};
        float up = 1;
        const float t = cast(top, bottom, &up);
        if (t >= 1 || (slopes_ && up < level_)) return false;
        p.z = top.z - 80 * t;
        // Not along the very edge of what lies higher.
        const Vec3 side = Vec3{-d.y, d.x, 0} * (kSide / std::max(1.0f, length(Vec3{d.x, d.y, 0})));
        for (const float s : {1.0f, -1.0f})
            if (cast(p + side * s + Vec3{0, 0, 20}, p + side * s - Vec3{0, 0, 40}) >= 1) return false;
        if (!passes(last, p) || barred(last, p)) return false;
        last = p;
    }
    return std::fabs(last.z - to.z) < 10;
}

std::vector<Vec3> FloorWay::beyond(Vec3 from) const {
    std::vector<Vec3> out;
    if (!world_ || to_ != To::ByCar) return out;
    size_t n = 0;
    for (int32_t c = cellAt(from); c >= 0 && n <= cells_.size(); c = cells_[size_t(c)].next, ++n)
        if (cells_[size_t(c)].car) out.push_back(cells_[size_t(c)].at);
    if (!out.empty()) out.push_back(goal_);
    return out;
}

std::vector<Vec3> FloorWay::way(Vec3 from) const {
    if (!answered_ || lengthSq(from - askedFrom_) > 0) answer_ = wayFrom(from), askedFrom_ = from, answered_ = true;
    return answer_;
}

std::vector<Vec3> FloorWay::wayFrom(Vec3 from) const {
    std::vector<Vec3> out;
    if (!world_) return out;
    std::vector<Vec3> all;
    for (int32_t c = cellAt(from); c >= 0 && !cells_[size_t(c)].car && all.size() <= cells_.size(); c = cells_[size_t(c)].next) all.push_back(cells_[size_t(c)].at);
    if (all.empty()) return out;
    // Whoever is on a lift that has arrived walks off it, and not back to its middle first.
    bool off = false;
    if (all.size() > 1)
        for (const World::Passage& l : links_)
            for (const auto& [here, there] : {std::pair{l.a, l.b}, std::pair{l.b, l.a}})
                off |= lengthSq(all[0] - here) < 1 && lengthSq(all[1] - there) > 1 && clear(from + Vec3{0, 0, 40}, all[1] + Vec3{0, 0, 40});
    if (off) all.erase(all.begin());
    // Whoever is already between where one jumps off and where one lands does not go back for a run if he gets up there from here.
    for (size_t i = 0; i + 1 < all.size() && i < 8; ++i) {
        const Vec3 leg = all[i + 1] - all[i], d = from - all[i];
        const float l = std::hypot(leg.x, leg.y), along = l > 0 ? (d.x * leg.x + d.y * leg.y) / l : 0, aside = l > 0 ? std::fabs(d.x * leg.y - d.y * leg.x) / l : 0;
        if (l < 1.6f * kSquare || l > kLeap) continue;
        if (along > 0 && along < l && aside < 1.5f * kSquare && all[i + 1].z - from.z < kHop && clear(from + Vec3{0, 0, 85}, all[i + 1] + Vec3{0, 0, 85})) all.erase(all.begin(), all.begin() + std::ptrdiff_t(i) + 1);
        break;
    }
    // The search takes any place around the far end of a ladder for that end. Whoever climbs has to go straight up.
    for (size_t i = 0; i + 1 < all.size(); ++i)
        for (const World::Passage& l : links_) {
            if (l.down || std::fabs(l.a.z - l.b.z) < 80) continue;
            const Vec3 end = lengthSq(all[i] - l.a) < 1 ? l.b : lengthSq(all[i] - l.b) < 1 ? l.a : all[i];
            const Vec3 d = all[i + 1] - end;
            if (lengthSq(end - all[i]) < 1 || lengthSq(d) < 1 || std::fabs(d.z) > 40 || length(d) > l.radius + 2 * kSquare) continue;
            all.insert(all.begin() + std::ptrdiff_t(i) + 1, end);
            ++i;
            break;
        }
    out.push_back(from);
    // Corners where there are none are taken out, as far as one can see from here.
    size_t i = 0;
    for (float seen = 0; i < all.size();) {
        size_t far = i;
        if (seen < 1200) {
            // Further each time, and once that fails, halfway back. From place to place the answer stays the same.
            const auto goes = [&](size_t k) {
                if (i == 0) return straight(out.back(), all[k]);
                const auto [it, fresh] = lines_.try_emplace(mixed(keyOf(out.back()), ~keyOf(all[k])));
                if (fresh) it->second = straight(out.back(), all[k]);
                return it->second;
            };
            size_t bad = std::min(all.size(), i + 12);
            for (size_t by = 1; far + by < bad; by *= 2) {
                if (!goes(far + by)) {
                    bad = far + by;
                    break;
                }
                far += by;
            }
            while (far + 1 < bad) {
                const size_t k = (far + bad) / 2;
                (goes(k) ? far : bad) = k;
            }
        }
        seen += length(all[far] - out.back());
        out.push_back(all[far]);
        i = far + 1;
    }
    if (to_ != To::ByCar && length(Vec3{goal_.x - out.back().x, goal_.y - out.back().y, 0}) > 1) out.push_back(goal_);
    last_ = out;
    return out;
}

std::vector<Vec3> FloorWay::meanwhile(Vec3 from) const {
    size_t at = 0;
    float best = kOffTheWay * kOffTheWay;
    for (size_t i = 0; i + 1 < last_.size(); ++i) {
        const Vec3 e = last_[i + 1] - last_[i];
        const float l = lengthSq(e), t = l > 0 ? std::clamp(dot(from - last_[i], e) / l, 0.0f, 1.0f) : 0;
        if (const float d = lengthSq(last_[i] + e * t - from); d < best) best = d, at = i + 1;
    }
    std::vector<Vec3> out;
    if (at == 0 || !seeking()) return out;
    out.push_back(from);
    out.insert(out.end(), last_.begin() + std::ptrdiff_t(at), last_.end());
    return out;
}

}  // namespace rage::game
