// Whether a person could get somewhere by walking, sprinting, jumping and crouching alone, whatever the level's own floor
// for bandits says. It searches with the player's own movement among what is there now; doors and lifts stay as they are.
#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <unordered_set>
#include <vector>

#include "engine/core/character_motion.h"

namespace rage::game {

class OnFoot {
public:
    struct Step {
        float yaw = 0;
        bool jump = false, sprint = false, crouch = false;
        int ticks = 0;
        Vec3 end;  // where he should be then
    };
    struct Rules {
        MotionTuning tuning;
        float run = 200, sprint = 300, crouched = 95, jump = 320, crouchHeight = 40, standHeight = 72;
        int ways = 8, ticks = 12;            // of a step; more and shorter ones get through narrower gaps
        float cell = 20;                     // places closer to each other than this are the same
        float tick = 1.0f / 60, drop = 500;  // it does not jump down farther than that
    };

    OnFoot(const Rules& r, const SolidQuery& solid) : r_(r), solid_(solid) {}

    // Until `there`, or `most` places were looked at. nearest() is then the place closest to `goal`.
    bool find(Vec3 from, Vec3 goal, const std::function<bool(Vec3)>& there, size_t most) {
        nodes_.clear();
        std::priority_queue<Open> open;
        std::unordered_set<uint64_t> seen;
        Node first;
        first.m.feet = from;
        for (int i = 0; i < 60 && !first.m.grounded; ++i) first.m.step(r_.tick, {}, 0, r_.tuning, solid_);
        const auto rate = [&](const Node& n) { return n.cost * 0.35f + length(goal - n.m.feet); };
        nodes_.push_back(first), seen.insert(key(first)), open.push({rate(first), 0});
        best_ = 0;
        while (!open.empty() && nodes_.size() < most) {
            const size_t at = open.top().node;
            open.pop();
            bool free = false;  // straight on was no trouble: then neither a jump nor a stoop leads anywhere else
            for (int k = 0; k < r_.ways * 4; ++k) {
                Node n = nodes_[at];
                n.from = int(at);
                const int way = k % 4;
                if (way == 0) free = false;
                if (way > 0 && free) continue;
                n.by = {float(k / 4) * (2 * kPi / float(r_.ways)), way == 1 || way == 2, way == 2, way == 3, 0, {}};
                const bool went = go(n);
                if (way == 0) free = went && length(n.m.feet - nodes_[at].m.feet) > r_.run * r_.tick * float(r_.ticks) * 0.8f && n.m.feet.z > nodes_[at].m.feet.z - 30;
                if (!went) continue;
                if (!seen.insert(key(n)).second) continue;
                nodes_.push_back(n);
                const size_t me = nodes_.size() - 1;
                if (length(goal - n.m.feet) < length(goal - nodes_[best_].m.feet)) best_ = me;
                if (there(n.m.feet)) return best_ = me, true;
                open.push({rate(n), me});
            }
        }
        return false;
    }
    Vec3 nearest() const { return nodes_[best_].m.feet; }
    size_t places() const { return nodes_.size(); }
    std::vector<Step> way() const {
        std::vector<Step> all;
        for (int n = int(best_); nodes_[size_t(n)].from >= 0; n = nodes_[size_t(n)].from) all.push_back(nodes_[size_t(n)].by);
        std::reverse(all.begin(), all.end());
        return all;
    }

private:
    struct Node {
        CharacterMotion m;
        bool crouched = false;
        float cost = 0;
        int from = -1;
        Step by;
    };
    struct Open {
        float rate;
        size_t node;
        bool operator<(const Open& o) const { return rate > o.rate; }
    };
    uint64_t key(const Node& n) const {
        const auto part = [](float v, float cell) { return uint64_t(int64_t(std::floor(v / cell)) & 0xfffff); };
        return part(n.m.feet.x, r_.cell) << 41 | part(n.m.feet.y, r_.cell) << 21 | part(n.m.feet.z, 20) << 1 | uint64_t(n.crouched);
    }
    bool go(Node& n) const {
        MotionTuning t = r_.tuning;
        if (n.by.crouch != n.crouched) {
            Contact c;
            Capsule tall = t.capsule;
            tall.height = r_.standHeight;
            if (!n.by.crouch && solid_.deepest(tall, n.m.feet, 3, c)) return false;
            n.crouched = n.by.crouch;
        }
        t.capsule.height = n.crouched ? r_.crouchHeight : r_.standHeight;
        if (n.by.jump && !n.m.canJump()) return false;
        const Vec3 was = n.m.feet, wish = Vec3{std::cos(n.by.yaw), std::sin(n.by.yaw), 0} * (n.by.crouch ? r_.crouched : n.by.sprint ? r_.sprint : r_.run);
        const int least = n.by.crouch ? r_.ticks * 5 / 3 : r_.ticks;
        for (; n.by.ticks < 150; ++n.by.ticks) {
            if (n.by.ticks >= least && n.m.grounded) break;
            n.m.step(r_.tick, wish, n.by.jump && n.by.ticks == 0 ? r_.jump : 0, t, solid_);
        }
        n.by.end = n.m.feet;
        n.cost += float(n.by.ticks) * r_.run * r_.tick;
        return n.m.grounded && was.z - n.m.feet.z < r_.drop && length(n.m.feet - was) > 6;
    }

    Rules r_;
    const SolidQuery& solid_;
    std::vector<Node> nodes_;
    size_t best_ = 0;
};

}  // namespace rage::game
