// A scripted driver for the tools.
#pragma once
#include <algorithm>
#include <cfloat>
#include <random>
#include <vector>

#include "engine/game/vehicle/roads.h"
#include "engine/game/vehicle/vehicle.h"

namespace rage::game {

// Someone with a thumb on the stick: looks ahead along the road, reacts late and not very precisely.
class Thumb {
public:
    Thumb(float clumsy, uint32_t seed) : clumsy_(clumsy), random_(seed) {}

    // False once there.
    bool drive(const Vehicle& v, const std::vector<RoadPoint>& way, bool boost, DriveInput& in) {
        const Vec3 p = v.position();
        // The nearest point of the way, not far from the last one.
        float best = FLT_MAX;
        size_t at = at_;
        for (size_t i = at_ > 3 ? at_ - 3 : 0; i < std::min(way.size(), at_ + 12); ++i)
            if (const float d = length(way[i].position - p); d < best) best = d, at = i;
        at_ = at;
        off = best;
        const Vec3 end = way.back().position - p;
        if (length(Vec3{end.x, end.y, 0}) < 130) return false;
        due_ -= Vehicle::kStep;
        if (due_ <= 0) {
            due_ = 0.05f + 0.2f * clumsy_;
            const float ahead = 170 + 0.55f * std::fabs(v.speed());
            size_t k = at_;
            float left = ahead;
            while (k + 1 < way.size() && left > 0) left -= length(way[k + 1].position - way[k].position), ++k;
            const auto bearing = [&](Vec3 q) { return std::remainder(std::atan2(q.y - p.y, q.x - p.x) - v.yaw(), 2 * kPi); };
            const float turn = bearing(way[k].position);
            // How sharp is the road further on?
            size_t far = k;
            for (left = ahead * 0.9f; far + 1 < way.size() && left > 0; ++far) left -= length(way[far + 1].position - way[far].position);
            const Vec3 a = way[k].position - way[at_].position, b = way[far].position - way[k].position;
            const float bend = lengthSq(a) > 1 && lengthSq(b) > 1 ? std::fabs(std::remainder(std::atan2(b.y, b.x) - std::atan2(a.y, a.x), 2 * kPi)) : 0;
            std::uniform_real_distribution<float> miss(-1, 1);
            const float side = clampf(-turn * 1.9f, -1, 1) + miss(random_) * 0.16f * clumsy_;
            const float narrow = clampf(way[std::min(k, way.size() - 1)].width / 250, 0.55f, 1);
            float wish = (1 - 0.45f * clampf(bend - 0.25f, 0, 1) - 0.35f * clampf(std::fabs(turn) - 0.3f, 0, 1)) * narrow;
            if (length(end) < 700) wish = std::min(wish, 0.45f);
            const float share = v.speed() / v.spec().maxSpeed;
            stick_.x = clampf(side, -1, 1);
            stick_.y = share > wish + 0.25f ? -0.7f : share > wish + 0.05f ? 0.0f : clampf(0.5f + (wish - share) * 2, 0, 1);
            if (std::fabs(turn) > 2.2f && v.speed() < 200) stick_ = {turn > 0 ? 0.9f : -0.9f, -0.7f};  // back out
            boost_ = boost && std::fabs(turn) < 0.12f && bend < 0.2f && v.boostLeft() > (boost_ ? 0.02f : 0.6f) && length(end) > 2500;
        }
        in = driveFromStick(stick_);
        in.engine = true, in.boost = boost_;
        return true;
    }
    void restart() { at_ = 0; }
    Vec2 stick() const { return stick_; }  // what drive() came to
    bool boosting() const { return boost_; }
    float off = 0;

private:
    float clumsy_, due_ = 0;
    std::minstd_rand random_;
    size_t at_ = 0;
    Vec2 stick_;
    bool boost_ = false;
};

}  // namespace rage::game
