#include "engine/game/play/floor_way.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace rage::game {
namespace {

constexpr float kSquare = 32;
constexpr float kStepUp = 20, kHead = 70, kSide = 12;
constexpr float kDrop = 130, kDropCost = 250, kLinkCost = 200, kShutCost = 8000, kForGoodCost = 100000;
constexpr float kFloor = 0.6f;      // how level the ground must be
constexpr float kAround = 96;       // how near one has to come to the goal
constexpr float kNear = 320;        // to look whether that was it; more than any lift is wide
constexpr float kMoved = 120;       // a goal that moved less is still the same
constexpr float kRoundFence = 400;  // as far as this from the goal, if the fence has to do
constexpr float kCarCost = 4;       // so the player walks as far as there is a way
constexpr float kCarHead = 26;      // the bomb car goes under what is higher than this
constexpr size_t kMostCells = 150000;

int column(float v) { return int(std::floor(v / kSquare)); }
float middle(int c) { return (float(c) + 0.5f) * kSquare; }
uint64_t keyOf(Vec3 p, bool car = false) {
    const auto part = [](int v) { return uint64_t(uint32_t(v + (1 << 20)) & 0x1fffff); };
    return part(column(p.x)) << 42 | part(column(p.y)) << 21 | part(int(std::lround(p.z / 4)) + (car ? 1 << 19 : 0));
}

}  // namespace

void FloorWay::clear() {
    world_ = nullptr;
    wide_ = false;
    cells_.clear(), index_.clear(), queue_.clear(), links_.clear(), shut_.clear();
}

void FloorWay::seek(const SolidWorld& world, Vec3 goal, const Links& lifts, const std::vector<Shut>& shut, To to) {
    const auto same = [](const Shut& a, const Shut& b) { return a.forGood == b.forGood && lengthSq(a.box.min - b.box.min) + lengthSq(a.box.max - b.box.max) < 1; };
    if (world_ == &world && to_ == to && lengthSq(goal - goal_) < kMoved * kMoved && std::equal(shut.begin(), shut.end(), shut_.begin(), shut_.end(), same)) return;
    clear();
    if (!std::isfinite(goal.x + goal.y + goal.z) || length(goal) > 1e6f) return;
    world_ = &world, goal_ = goal, links_ = lifts, shut_ = shut, to_ = to;
    for (const Ladder& l : world.ladders()) links_.push_back({l.foot, l.landing, 48});
    begin(kAround, true);
}

void FloorWay::begin(float around, bool seen) {
    // Whoever stands behind a counter or on a box is reached from in front of it.
    const bool car = to_ == To::ByCar;
    const float eye = car ? 20 : 50, above = seen ? eye : 200;
    const int n = int(around / kSquare);
    for (int x = -n; x <= n; ++x)
        for (int y = -n; y <= n; ++y) {
            Vec3 p{middle(column(goal_.x) + x), middle(column(goal_.y) + y), goal_.z + above};
            const float d = length(Vec3{p.x - goal_.x, p.y - goal_.y, 0});
            if (d > around || (seen && !clear(goal_ + Vec3{0, 0, eye}, p, car))) continue;
            float up = 0;
            const Vec3 below{p.x, p.y, goal_.z - 120};
            const float t = cast(p, below, &up, car);
            if (t >= 1 || up < kFloor) continue;
            p.z += (below.z - p.z) * t;
            if (stands(p, car)) offer(p, seen ? d : 4 * d, -1, car);
        }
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
    return found ? std::min(best / l, 0.99999f) : 1;
}

bool FloorWay::stands(Vec3 feet, bool car) const { return clear(feet + Vec3{0, 0, 1}, feet + Vec3{0, 0, car ? kCarHead : kHead}, car); }

// Between neighbours: wide and high enough, and no more than a step up at a time.
bool FloorWay::passes(Vec3 from, Vec3 to, bool car) const {
    const float high = std::max(from.z, to.z);
    const Vec3 a{from.x, from.y, high}, b{to.x, to.y, high}, d = b - a;
    const float l = length(d);
    if (l <= 0) return true;
    if (to.z - from.z > kStepUp) {
        const Vec3 m = (a + b) * 0.5f, top = m + Vec3{0, 0, 10}, bottom{m.x, m.y, from.z - 10};
        const float t = cast(top, bottom, nullptr, car), z = top.z + (bottom.z - top.z) * t;
        if (t >= 1 || z - from.z > kStepUp || to.z - z > kStepUp) return false;
    }
    const Vec3 side = Vec3{-d.y, d.x, 0} * (kSide / l);
    for (const float h : {kStepUp + 4, car ? kCarHead : kHead - 6})
        for (const float s : {0.0f, 1.0f, -1.0f})
            if (const Vec3 o = side * s + Vec3{0, 0, h}; !clear(a + o, b + o, car)) return false;
    return true;
}

bool FloorWay::crosses(Vec3 from, Vec3 to, const Aabb& b) {
    // In steps shorter than any door is wide.
    const int n = std::clamp(int(length(to - from) / 8), 8, 2000);
    for (int i = 0; i <= n; ++i) {
        const Vec3 p = from + (to - from) * (float(i) / float(n));
        if (p.x > b.min.x - 8 && p.x < b.max.x + 8 && p.y > b.min.y - 8 && p.y < b.max.y + 8 && p.z < b.max.z && p.z + kHead > b.min.z) return true;
    }
    return false;
}

float FloorWay::barred(Vec3 from, Vec3 to) const {
    float most = 0;
    for (const Shut& s : shut_)
        if (crosses(from, to, s.box)) most = std::max(most, s.forGood ? kForGoodCost : kShutCost);
    return most;
}

void FloorWay::offer(Vec3 at, float cost, int32_t next, bool car) {
    const auto [it, fresh] = index_.try_emplace(keyOf(at, car), int32_t(cells_.size()));
    if (fresh) cells_.push_back({at, cost, next, false, car});
    Cell& c = cells_[size_t(it->second)];
    if (!fresh && (c.closed || c.cost <= cost)) return;
    c.cost = cost, c.next = next;
    queue_.push_back({cost + length(at - from_), it->second});  // rather towards who asks
    std::push_heap(queue_.begin(), queue_.end(), std::greater<>());
}

// Everywhere one can come from.
void FloorWay::expand(int32_t c) {
    const Vec3 at = cells_[size_t(c)].at;
    const float cost = cells_[size_t(c)].cost;
    const bool car = cells_[size_t(c)].car;
    if (car && stands(at)) offer(at, cost, c);  // here the player lets it go
    // Beside a lift there may be no ground nearer than its edge.
    int reach = 1;
    for (const World::Passage& l : links_)
        if (lengthSq(l.a - at) < 1 || lengthSq(l.b - at) < 1) reach = std::clamp(int(l.radius / kSquare) + 1, 1, 8);
    for (int x = -reach; x <= reach; ++x)
        for (int y = -reach; y <= reach; ++y) {
            if (!x && !y) continue;
            const float px = middle(column(at.x) + x), py = middle(column(at.y) + y);
            // Several floors may lie above each other. From the higher ones one drops down.
            const float low = at.z - 2 * kStepUp;
            for (float z = at.z + (car ? 2 * kStepUp : kDrop); z > low;) {
                float up = 0;
                const float t = cast({px, py, z}, {px, py, low}, &up, car);
                if (t >= 1) break;
                const Vec3 p{px, py, z + (low - z) * t};
                z = p.z - 1;
                if (up < kFloor) continue;
                if (const auto it = index_.find(keyOf(p, car)); it != index_.end() && cells_[size_t(it->second)].closed) continue;
                if (stands(p, car) && passes(p, at, car)) offer(p, cost + (car ? kCarCost : 1) * length(at - p) + (p.z - at.z > 2 * kStepUp ? kDropCost : 0) + barred(p, at), c, car);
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

int32_t FloorWay::cellAt(Vec3 from) const {
    int32_t best = -1;
    float least = 1e30f;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -8; z <= 8; ++z) {
                const auto it = index_.find(keyOf({middle(column(from.x) + x), middle(column(from.y) + y), from.z + float(z) * 4}));
                if (it == index_.end()) continue;
                const Cell& c = cells_[size_t(it->second)];
                if (const float w = c.cost + 2 * length(c.at - from); c.closed && w < least && clear(from + Vec3{0, 0, 40}, c.at + Vec3{0, 0, 40})) least = w, best = it->second;
            }
    // On a lift, whose floor is not the level's.
    for (const World::Passage& l : links_)
        for (const Vec3 end : {l.a, l.b})
            if (best < 0 && std::fabs(end.z - from.z) < 40 && std::fabs(end.x - from.x) < l.radius && std::fabs(end.y - from.y) < l.radius)
                if (const auto it = index_.find(keyOf(end)); it != index_.end() && cells_[size_t(it->second)].closed) best = it->second;
    return best;
}

void FloorWay::step(Vec3 from, int rays) {
    if (!seeking()) return;
    rays_ = 0;
    if (cellAt(from) >= 0) return;
    if (lengthSq(from - from_) > 500 * 500) {
        from_ = from;
        for (auto& [order, c] : queue_) order = cells_[size_t(c)].cost + length(cells_[size_t(c)].at - from_);
        std::make_heap(queue_.begin(), queue_.end(), std::greater<>());
    }
    while (!queue_.empty() && rays_ < rays) {
        std::pop_heap(queue_.begin(), queue_.end(), std::greater<>());
        const int32_t c = queue_.back().second;
        queue_.pop_back();
        if (std::exchange(cells_[size_t(c)].closed, true)) continue;
        if (cells_.size() > kMostCells) return queue_.clear();
        expand(c);
        if (queue_.empty() && to_ == To::Near && !std::exchange(wide_, true)) begin(kRoundFence, false);
        if (lengthSq(cells_[size_t(c)].at - from) < kNear * kNear && cellAt(from) >= 0) return;
    }
}

bool FloorWay::straight(Vec3 from, Vec3 to) const {
    const Vec3 d = to - from;
    const int n = int(length(d) / kSquare) + 1;
    Vec3 last = from;
    for (int i = 1; i <= n; ++i) {
        Vec3 p = from + d * (float(i) / float(n));
        const Vec3 top{p.x, p.y, last.z + 40}, bottom{p.x, p.y, last.z - 40};
        const float t = cast(top, bottom);
        if (t >= 1) return false;
        p.z = top.z - 80 * t;
        if (!passes(last, p) || barred(last, p)) return false;
        last = p;
    }
    return std::fabs(last.z - to.z) < 10;
}

std::vector<Vec3> FloorWay::way(Vec3 from) const {
    std::vector<Vec3> out;
    if (!world_) return out;
    std::vector<Vec3> all;
    for (int32_t c = cellAt(from); c >= 0 && !cells_[size_t(c)].car && all.size() <= cells_.size(); c = cells_[size_t(c)].next) all.push_back(cells_[size_t(c)].at);
    if (all.empty()) return out;
    out.push_back(from);
    // Corners where there are none are taken out, as far as one can see from here.
    size_t i = 0;
    for (float seen = 0; i < all.size();) {
        size_t far = i;
        for (size_t k = i + 1; seen < 1200 && k < all.size() && k < i + 12 && straight(out.back(), all[k]); ++k) far = k;
        seen += length(all[far] - out.back());
        out.push_back(all[far]);
        i = far + 1;
    }
    if (to_ != To::ByCar && length(Vec3{goal_.x - out.back().x, goal_.y - out.back().y, 0}) > 1) out.push_back(goal_);
    return out;
}

}  // namespace rage::game
