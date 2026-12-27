// Drives the round of a job that counts places against the clock as somebody does who knows the way: along the roads
// that the arrow takes, across the inside of bends, with boost on the straights and the handbrake where it leads back.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

#include "engine/game/vehicle/roads.h"
#include "engine/game/vehicle/vehicle.h"

namespace rage::game {

class Courier {
public:
    // How fast it dares to go round a bend, in units per second squared, and how much of the bend it cuts.
    Courier(float grip, int cuts) : grip_(grip), cuts_(cuts) {}

    // To a place, and from there on to the next one if it knows of any.
    void set(const RoadNetwork& roads, Vec3 from, Vec3 to, const Vec3* next) {
        line_ = line(roads, from, to);
        here_ = 0, gear_ = 0, tries_ = 0, turned_ = back_ = 0, stood_ = -0.5f, boosting_ = false, arrive_ = kAny;
        if (!next) return;
        if (const std::vector<Vec3> on = line(roads, to, *next); on.size() > 8 && line_.size() > 8) {
            const float bend = std::fabs(angle(on[7] - on[0]) - angle(line_.back() - line_[line_.size() - 7]));
            const float round = std::fabs(std::remainder(bend, 2 * kPi));
            arrive_ = round > 1.9f ? 450 : round > 1.1f ? 800 : kAny;
        }
    }

    DriveInput step(const Vehicle& v) {
        DriveInput in;
        in.engine = true;
        const Vec3 p = v.position();
        const float now = v.speed();
        float best = kAny;
        for (size_t k = here_, to = std::min(line_.size(), here_ + 14); k < to; ++k)
            if (const float d = std::hypot(line_[k].x - p.x, line_[k].y - p.y); d < best) best = d, here_ = k;
        const size_t look = std::min(line_.size() - 1, here_ + size_t(std::max(2.0f, (160 + 0.36f * std::fabs(now)) / kEach)));
        const float turn = std::remainder(angle(line_[look] - p) - v.yaw(), 2 * kPi);
        stood_ = std::fabs(now) < 70 && gear_ == 0 && back_ <= 0 ? stood_ + Vehicle::kStep : 0;
        if (stood_ > 0.6f) back_ = 0.9f + 0.3f * float(++tries_ % 3), stood_ = 0;
        if (back_ > 0) {  // held up by something
            back_ -= Vehicle::kStep, boosting_ = false;
            in.throttle = -1, in.steer = tries_ % 3 == 2 ? 0.0f : turn > 0 ? 0.9f : -0.9f;
        } else if (std::fabs(turn) > 1.5f || gear_ != 0) {
            // Round: on the handbrake while fast, then to and fro.
            turned_ += Vehicle::kStep, boosting_ = false;
            if (now > 260 && gear_ == 0) in.handbrake = true, in.steer = turn > 0 ? -1.0f : 1.0f;
            else {
                if (gear_ == 0) gear_ = -1, turned_ = 0;
                if (turned_ > (gear_ < 0 ? 1.5f : 1.2f)) gear_ = -gear_, turned_ = 0;
                in.steer = (turn > 0) == (gear_ < 0) ? 1.0f : -1.0f, in.throttle = float(gear_);
                if (std::fabs(turn) < 0.7f) gear_ = 0;
            }
        } else {
            const float most = allowed() * (1 - 0.4f * clampf(std::fabs(turn) - 0.35f, 0, 1));
            in.steer = clampf(-turn * 2.4f, -1, 1);
            in.throttle = now > most + 250 ? -1.0f : now > most + 60 ? 0.0f : 1.0f;
            boosting_ = most > now + (boosting_ ? 60 : 200) && std::fabs(turn) < 0.25f && v.boostLeft() > (boosting_ ? 0.02f : 0.15f);
            in.boost = boosting_;
        }
        return in;
    }

private:
    static constexpr float kEach = 100, kBrake = 900, kAny = 1e9f;

    static float angle(Vec3 d) { return std::atan2(d.y, d.x); }

    std::vector<Vec3> line(const RoadNetwork& roads, Vec3 from, Vec3 to) const {
        std::vector<Vec3> even{from};
        const auto add = [&](Vec3 q) {
            while (std::hypot(q.x - even.back().x, q.y - even.back().y) > kEach) {
                const Vec3 d = q - even.back();
                even.push_back(even.back() + d * (kEach / std::hypot(d.x, d.y)));
            }
        };
        for (const RoadPoint& q : roads.route(from, to, RoadNetwork::Use::LeapThenWalk)) add(q.position);
        add(to);
        for (int n = 0; n < cuts_; ++n) {
            const std::vector<Vec3> was = even;
            for (size_t k = 1; k + 1 < was.size(); ++k) even[k] = was[k - 1] * 0.25f + was[k] * 0.5f + was[k + 1] * 0.25f;
        }
        even.push_back(to);
        return even;
    }

    // How fast it may go here, so that it still gets round every bend ahead.
    float allowed() const {
        float most = std::sqrt(std::min(kAny * kAny, arrive_ * arrive_ + 2 * kBrake * std::max(0.0f, float(line_.size() - here_) * kEach - 250)));
        for (size_t k = std::max<size_t>(here_, 3); k + 3 < line_.size() && k < here_ + 45; ++k) {
            const Vec3 a = line_[k] - line_[k - 3], b = line_[k + 3] - line_[k];
            const float bend = std::fabs(std::remainder(angle(b) - angle(a), 2 * kPi)) / (0.5f * (std::hypot(a.x, a.y) + std::hypot(b.x, b.y)) + 1);
            if (bend > 0.0003f) most = std::min(most, std::sqrt(grip_ / bend + 2 * kBrake * kEach * std::max(0.0f, float(k) - float(here_) - 1.5f)));
        }
        return most;
    }

    float grip_;
    int cuts_;
    std::vector<Vec3> line_;
    size_t here_ = 0;
    float arrive_ = kAny, turned_ = 0, stood_ = 0, back_ = 0;
    int gear_ = 0, tries_ = 0;
    bool boosting_ = false;
};

}  // namespace rage::game
