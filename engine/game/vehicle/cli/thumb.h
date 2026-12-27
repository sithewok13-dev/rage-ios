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
        // The way leads off behind it: to and fro until it does not, as there may be no room to turn round in one go.
        const Vec3 on = way[std::min(at_ + 2, way.size() - 1)].position;
        const float away = std::remainder(std::atan2(on.y - p.y, on.x - p.x) - v.yaw(), 2 * kPi);
        if (round_ == 0 && std::fabs(away) > 1.6f && std::fabs(v.speed()) < 200 && length(on - p) > 100) round_ = -1, turning_ = here_ = 0, spot_ = p;
        if (round_ != 0) {
            turning_ += Vehicle::kStep, here_ = length(p - spot_) > 12 ? 0 : here_ + Vehicle::kStep;
            if (here_ == 0) spot_ = p;
            if (turning_ > 1.8f || here_ > 0.6f) round_ = -round_, turning_ = here_ = 0;
            still_ = back_ = 0, last_ = p, due_ = 0;
            if (std::fabs(away) < 0.6f) round_ = 0;
        }
        if (round_ != 0) {
            const bool slow = std::fabs(v.speed()) < 170;
            stick_ = {(away > 0) == (round_ < 0) ? 0.95f : -0.95f, slow ? 0.6f * float(round_) : 0.0f};
            in = driveFromStick(stick_);
            in.engine = true;
            boost_ = false;
            return true;
        }
        // Against a wall: away from it, with the wheels turned the other way, and once more.
        still_ = length(p - last_) > 40 ? 0 : still_ + Vehicle::kStep;
        if (still_ == 0) last_ = p;
        if (back_ <= 0 && still_ > 1.2f) ahead_ = stick_.y < 0, back_ = 1.3f + 0.4f * float(++backed_ % 3), still_ = -back_;
        if (back_ > 0) {
            back_ -= Vehicle::kStep, due_ = 0;
            const Vec3 q = way[std::min(at_ + 1, way.size() - 1)].position;
            const float turn = std::remainder(std::atan2(q.y - p.y, q.x - p.x) - v.yaw(), 2 * kPi);
            stick_ = {backed_ % 4 == 3 ? 0.0f : (turn > 0) != ahead_ ? 0.9f : -0.9f, ahead_ ? 0.8f : -0.8f};
            in = driveFromStick(stick_);
            in.engine = true;
            return true;
        }
        due_ -= Vehicle::kStep;
        if (due_ <= 0) {
            due_ = 0.05f + 0.2f * clumsy_;
            // Where the way hugs a corner, a look past it helps after some attempts.
            if (at_ > since_ + 6) since_ = at_, backed_ = 0;
            const float ahead = 170 + 0.55f * std::fabs(v.speed()) + 130 * float(backed_ / 2 % 4);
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
            if (length(end) < 700 && !through) wish = std::min(wish, 0.45f);
            // Between houses, at walking pace round the corners.
            const bool straight = std::fabs(turn) < 0.2f && bend < 0.3f;
            if (racing && straight) wish = 1;
            else if (way[k].width < 170 || way[at_].width < 170) wish = std::min(wish, (std::fabs(turn) > 0.4f || bend > 0.4f ? 260 : 420) / v.spec().maxSpeed);
            if (racing) wish = std::min(wish, allowed(way) / v.spec().maxSpeed);
            const float share = v.speed() / v.spec().maxSpeed;
            stick_.x = clampf(side, -1, 1);
            stick_.y = share > wish + 0.25f ? -0.7f : share > wish + 0.05f ? 0.0f : clampf(0.5f + (wish - share) * 2, 0, 1);
            if (std::fabs(turn) > 2.2f && v.speed() < 200) stick_ = {turn > 0 ? 0.9f : -0.9f, -0.7f};  // back out
            boost_ = boost && (!racing || wish > 0.95f) && std::fabs(turn) < (racing ? 0.16f : 0.12f) && bend < 0.2f && v.boostLeft() > (boost_ ? 0.02f : racing ? 0.2f : 0.6f) && (through || length(end) > (racing ? 1200 : 2500));
        }
        in = driveFromStick(stick_);
        in.engine = true, in.boost = boost_;
        return true;
    }
    void restart() { at_ = 0; }
    Vec2 stick() const { return stick_; }  // what drive() came to
    bool boosting() const { return boost_; }
    float off = 0;
    bool racing = false;  // keeps its foot down where others slow down
    bool through = false;  // does not stop at the end

private:
    // How fast it may go now, so that it can still brake for every bend ahead.
    float allowed(const std::vector<RoadPoint>& way) const {
        constexpr float kGrip = 3000, kBrake = 1800, kAround = 260, kFar = 3000;
        float least = FLT_MAX, along = 0;
        for (size_t i = at_ + 1; i + 1 < way.size() && along < kFar; ++i) {
            along += length(way[i].position - way[i - 1].position);
            size_t a = i, b = i;
            float before = 0, after = 0;
            while (a > 0 && before < kAround) before += length(way[a].position - way[a - 1].position), --a;
            while (b + 1 < way.size() && after < kAround) after += length(way[b + 1].position - way[b].position), ++b;
            const Vec3 in = way[i].position - way[a].position, out = way[b].position - way[i].position;
            const float bend = std::fabs(std::remainder(std::atan2(out.y, out.x) - std::atan2(in.y, in.x), 2 * kPi));
            if (bend < 0.2f) continue;
            const float corner = kGrip * (before + after) / 2 / bend;  // the square of what it holds
            least = std::min(least, std::sqrt(corner + 2 * kBrake * std::max(0.0f, along - 150)));
        }
        return std::max(least, 250.0f);
    }

    float clumsy_, due_ = 0;
    std::minstd_rand random_;
    size_t at_ = 0;
    Vec3 last_;
    float still_ = 0, back_ = 0;
    int backed_ = 0;
    bool ahead_ = false;  // it was held from behind
    int round_ = 0;  // turning round: -1 backwards, 1 forwards
    float turning_ = 0, here_ = 0;
    Vec3 spot_;
    size_t since_ = 0;  // where it last got on
    Vec2 stick_;
    bool boost_ = false;
};

}  // namespace rage::game
