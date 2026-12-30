// Where walking, jumping and crouching take a player who tries everything: from many places at once, with the player's own
// movement among what is there now. It finds the steps that lead through something solid, and the small places that one
// gets into but not out of again. Doors and lifts stay as they are, so a room behind a shut one is such a place as well.
#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_map>
#include <vector>

#include "engine/game/play/cli/on_foot.h"

namespace rage::game {

class Leaps {
public:
    struct Through {
        Vec3 from, before, after, end;
        OnFoot::Step by;
    };
    struct Trap {
        Aabb box;
        size_t places = 0, ways = 0;  // the latter: into it
        Vec3 from, end;               // one of them
        OnFoot::Step by;
        std::vector<OnFoot::Step> way;  // to `from`, from a place that was given
        Vec3 begins;
    };
    using Solid = std::function<bool(Vec3 from, Vec3 to)>;  // whether something is between them

    Leaps(const OnFoot::Rules& r, const SolidQuery& solid, Solid between) : r_(r), solid_(solid), between_(std::move(between)) {}

    void seed(Vec3 feet) {
        Node n;
        n.m.feet = feet;
        for (int i = 0; i < 60 && !n.m.grounded; ++i) n.m.step(r_.tick, {}, 0, r_.tuning, solid_);
        Contact c;
        if (!n.m.grounded || length(n.m.feet - feet) > 60 || solid_.deepest(r_.tuning.capsule, n.m.feet, 2, c)) return;
        add(n);
    }

    // Goes on till everything is known or there are `most` places. False if some are left.
    bool search(size_t most) {
        for (; next_ < nodes_.size() && nodes_.size() < most; ++next_) {
            bool free = false;
            for (int k = 0; k < r_.ways * 4; ++k) {
                const int how = k % 4;
                if (how == 0) free = false;
                if (how > 0 && free) continue;  // straight on was no trouble, so nothing else leads anywhere new
                Node n = nodes_[next_];
                OnFoot::Step by = {float(k / 4) * (2 * kPi / float(r_.ways)), how == 1 || how == 2, how == 2, how == 3, 0, {}};
                const bool went = go(n, by);
                if (how == 0) free = went && length(n.m.feet - nodes_[next_].m.feet) > r_.run * r_.tick * float(r_.ticks) * 0.8f && n.m.feet.z > nodes_[next_].m.feet.z - 30;
                if (!went) continue;
                n.before = int(next_), n.by = by;
                const size_t to = add(n);
                if (to != next_) edges_.push_back({uint32_t(next_), uint32_t(to), by});
            }
        }
        return next_ >= nodes_.size();
    }

    size_t places() const { return nodes_.size(); }
    const std::vector<Through>& through() const { return through_; }

    // Places no wider than `wide` out of which nothing leads that was found. Not those with one of the first `known` places in them.
    std::vector<Trap> traps(float wide, size_t known = 0) const {
        const size_t count = nodes_.size();
        std::vector<uint32_t> first(count + 1, 0);
        for (const Edge& e : edges_) ++first[e.from + 1];
        for (size_t i = 0; i < count; ++i) first[i + 1] += first[i];
        // Strongly connected parts, by Tarjan, without recursion. The edges are in the order of their places.
        std::vector<int> index(count, -1), low(count, 0), part(count, -1);
        std::vector<uint32_t> stack, at(first.begin(), first.end() - 1);
        int counter = 0, parts = 0;
        for (size_t root = 0; root < count; ++root) {
            if (index[root] >= 0) continue;
            std::vector<uint32_t> calls{uint32_t(root)};
            index[root] = low[root] = counter++, stack.push_back(uint32_t(root));
            while (!calls.empty()) {
                const uint32_t v = calls.back();
                if (at[v] < first[v + 1]) {
                    const uint32_t w = edges_[at[v]++].to;
                    if (index[w] < 0) index[w] = low[w] = counter++, stack.push_back(w), calls.push_back(w);
                    else if (part[w] < 0) low[v] = std::min(low[v], index[w]);
                    continue;
                }
                calls.pop_back();
                if (!calls.empty()) low[calls.back()] = std::min(low[calls.back()], low[v]);
                if (low[v] != index[v]) continue;
                for (uint32_t w = v + 1; w != v;) w = stack.back(), stack.pop_back(), part[w] = parts;
                ++parts;
            }
        }
        std::vector<Trap> all{size_t(parts)};
        std::vector<char> open(size_t(parts), 0);
        for (size_t i = 0; i < count; ++i) {
            Trap& t = all[size_t(part[i])];
            const Vec3 p = nodes_[i].m.feet;
            if (!t.places++) t.box = {p, p};
            for (int a = 0; a < 3; ++a) t.box.min[a] = std::min(t.box.min[a], p[a]), t.box.max[a] = std::max(t.box.max[a], p[a]);
            if (i >= next_ || i < known) open[size_t(part[i])] = 1;  // nobody has looked where it leads
        }
        for (const Edge& e : edges_) {
            if (part[e.from] == part[e.to]) continue;
            open[size_t(part[e.from])] = 1;
            Trap& t = all[size_t(part[e.to])];
            if (!t.ways++) t.from = nodes_[e.from].m.feet, t.end = nodes_[e.to].m.feet, t.by = e.by, comes(e.from, t);
        }
        std::vector<Trap> out;
        for (size_t i = 0; i < all.size(); ++i)
            if (!open[i] && all[i].ways && all[i].box.max.x - all[i].box.min.x < wide && all[i].box.max.y - all[i].box.min.y < wide) out.push_back(all[i]);
        return out;
    }

private:
    struct Node {
        CharacterMotion m;
        bool crouched = false;
        int before = -1;  // and by what he came from there
        OnFoot::Step by;
    };
    struct Edge {
        uint32_t from, to;
        OnFoot::Step by;
    };

    void comes(size_t n, Trap& t) const {
        for (; nodes_[n].before >= 0; n = size_t(nodes_[n].before)) t.way.push_back(nodes_[n].by);
        std::reverse(t.way.begin(), t.way.end());
        t.begins = nodes_[n].m.feet;
    }
    uint64_t key(const Node& n) const {
        const auto cell = [](float v, float size) { return uint64_t(int64_t(std::floor(v / size)) & 0xfffff); };
        return cell(n.m.feet.x, r_.cell) << 41 | cell(n.m.feet.y, r_.cell) << 21 | cell(n.m.feet.z, 20) << 1 | uint64_t(n.crouched);
    }
    size_t add(const Node& n) {
        const auto [it, fresh] = known_.try_emplace(key(n), nodes_.size());
        if (fresh) nodes_.push_back(n);
        return it->second;
    }
    bool go(Node& n, OnFoot::Step& by) {
        MotionTuning t = r_.tuning;
        if (by.crouch != n.crouched) {
            Contact c;
            Capsule tall = t.capsule;
            tall.height = r_.standHeight;
            if (!by.crouch && solid_.deepest(tall, n.m.feet, 3, c)) return false;
            n.crouched = by.crouch;
        }
        t.capsule.height = n.crouched ? r_.crouchHeight : r_.standHeight;
        if (by.jump && !n.m.canJump()) return false;
        const Vec3 was = n.m.feet, wish = Vec3{std::cos(by.yaw), std::sin(by.yaw), 0} * (by.crouch ? r_.crouched : by.sprint ? r_.sprint : r_.run);
        const int least = by.crouch ? r_.ticks * 5 / 3 : r_.ticks;
        Vec3 before, after;
        bool passed = false;
        for (; by.ticks < 150; ++by.ticks) {
            if (by.ticks >= least && n.m.grounded) break;
            const Vec3 a = n.m.feet;
            n.m.step(r_.tick, wish, by.jump && by.ticks == 0 ? r_.jump : 0, t, solid_);
            // The middle of him never gets through anything by itself.
            const Vec3 up = {0, 0, 0.5f * t.capsule.height};
            if (!passed && between_(a + up, n.m.feet + up)) passed = true, before = a, after = n.m.feet;
        }
        by.end = n.m.feet;
        const bool stands = n.m.grounded && was.z - n.m.feet.z < r_.drop;
        if (passed && stands) through_.push_back({was, before, after, n.m.feet, by});
        return stands && length(n.m.feet - was) > 6;
    }

    OnFoot::Rules r_;
    const SolidQuery& solid_;
    Solid between_;
    std::vector<Node> nodes_;
    std::vector<Edge> edges_;
    std::unordered_map<uint64_t, size_t> known_;
    std::vector<Through> through_;
    size_t next_ = 0;
};

}  // namespace rage::game
