// What led to a fall of the test player (rage_play --log): who hit it in the last seconds, with what, from how far and from
// where, and what it did meanwhile. One line for each fall, for counting.
#pragma once
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <string>

#include "engine/game/play/game.h"

namespace rage::game {

class FallReport {
public:
    // Before a step of the game.
    void before(Game& g) {
        // The clock starts again with each level, and nobody of the last one had a hand in it.
        if (const double now = time(g); now < seen_) last_.clear(), trail_.clear(), woke_ = now, wokeAt_ = g.playerFeet();
        seen_ = time(g), health_ = healthOf(g), hits_ = 0;
    }
    // A line of its log.
    void hear(Game& g, const std::string& line) {
        const size_t at = line.find("Damaged player1 by ");
        if (at == line.npos) return;
        Hit h{time(g), line.substr(at + 19), "", 0, 0, false, false};
        for (const auto& b : g.bandits()) {
            const Entity* const e = g.world().get(b->entity());
            if (!e || e->name != h.by) continue;
            const Vec3 to = b->chest() - g.playerEye();
            h.gun = b->weapon().name, h.away = length(to);
            h.outside = std::fabs(std::remainder(std::atan2(to.y, to.x) - g.view().yaw, 2 * kPi)) > radians(38.0f);
            const Vec3 feet = g.playerFeet();
            h.through = !g.solids().sees(b->eye(), g.playerEye()) && !g.solids().sees(b->eye(), feet + Vec3{0, 0, 40}) && !g.solids().sees(b->eye(), feet + Vec3{0, 0, 15});
        }
        last_.push_back(h), ++hits_;
    }
    // After it.
    void after(Game& g) {
        const float lost = std::max(0.0f, health_ - healthOf(g));
        for (int i = 0; i < hits_; ++i) last_[last_.size() - 1 - size_t(i)].cost = lost / float(hits_);
        const double now = time(g);
        while (!last_.empty() && last_.front().at < now - kSeconds) last_.pop_front();
        const bool alive = g.playerAlive();
        if (alive && !alive_) woke_ = now, wokeAt_ = g.playerFeet(), trail_.clear();
        if (alive) {
            trail_.push_back({now, g.playerFeet()});
            while (trail_.front().first < now - kSeconds) trail_.pop_front();
        } else if (alive_) {
            say(g, now);
        }
        alive_ = alive;
    }

private:
    static constexpr double kSeconds = 8;
    struct Hit {
        double at;
        std::string by, gun;
        float cost, away;
        bool outside, through;
    };
    static double time(Game& g) { return g.seconds(); }
    static float healthOf(Game& g) {
        const Entity* const e = g.world().get(g.world().player());
        return e && e->actor ? std::max(0.0f, float(e->actor->health)) : 0;
    }
    void say(Game& g, double now) const {
        struct Sum {
            std::string gun;
            float cost = 0, away = 0;
            int hits = 0, outside = 0, through = 0;
        };
        std::map<std::string, Sum> by;
        for (const Hit& h : last_) {
            Sum& s = by[h.by];
            s.gun = h.gun, s.cost += h.cost, s.away += h.away, ++s.hits, s.outside += h.outside, s.through += h.through;
        }
        float walked = 0;
        for (size_t i = 1; i < trail_.size(); ++i) walked += length(trail_[i].second - trail_[i - 1].second);
        const HudState hud = g.hud();
        const Vec3 p = g.playerFeet();
        std::printf("FALL %.1f at %.0f %.0f %.0f woke %.0f away %.0f walked %.0f gun %s %d %d bandages %d by %zu :", now, double(p.x), double(p.y), double(p.z), now - woke_, double(length(p - wokeAt_)), double(walked),
                    g.inventory().heldName().c_str(), hud.clip, hud.reserve, g.inventory().bandages(), by.size());
        for (const auto& [name, s] : by)
            std::printf(" %s,%s,%.0f,%d,%.0f,%d,%d", name.c_str(), s.gun.empty() ? "-" : s.gun.c_str(), double(s.cost), s.hits, double(s.away) / s.hits, s.outside, s.through);
        std::printf("\n");
    }

    std::deque<Hit> last_;
    std::deque<std::pair<double, Vec3>> trail_;
    float health_ = 0;
    int hits_ = 0;
    bool alive_ = true;
    double woke_ = 0, seen_ = 0;
    Vec3 wokeAt_;
};

}  // namespace rage::game
