// What rage_play --company counts in each level: how those on the player's side fare in a fight, and whom of the others the
// player has to look for once it is quiet, and how long he has no round for any gun. One line for each, for counting; nothing of it
// changes the game.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>

#include "engine/game/play/game.h"

namespace rage::game {

class Company {
public:
    void step(Game& g, const GameInput& in, const std::string& level) {
        if (level_.empty()) level_ = level;
        const double now = g.seconds();
        if (now < last_) end();
        last_ = now;
        fired_ |= in.fire;
        if (++steps_ % kEvery) return;
        const bool fired = std::exchange(fired_, false);
        World& w = g.world();
        const Vec3 eye = g.playerEye(), feet = g.playerFeet(), ahead = forwardFromAngles(g.yaw(), g.pitch());
        const float health = w.get(w.player()) && w.get(w.player())->actor ? w.get(w.player())->actor->health : 0;
        if (health < health_) contact_ = now;
        health_ = health;
        const bool playing = g.playerAlive() && g.phase() == Game::Phase::Playing;

        int awake = 0;
        for (const auto& b : g.bandits()) {
            const Entity* e = w.get(b->entity());
            if (!e || !e->actor) continue;
            if (b->friendly()) continue;
            Foe& f = foes_[e->id];
            if (f.name.empty()) f.name = e->name, f.group = e->actor->group;
            const bool dead = b->dead() || e->actor->dead;
            if (!e->present() && !dead) continue;
            f.up = !dead, f.awake = !dead && b->fighting(), f.at = b->feet(), f.state = dead ? "dead" : b->facts().substr(0, b->facts().find(' '));
            if (dead) {
                if (!f.dead) f.dead = true, ++fallen_[f.group], contact_ = now;
                continue;
            }
            awake += f.awake;
            if (f.awake) f.awakeFor += kSpan;
            const Vec3 to = b->chest() - eye;
            const bool seen = playing && length(to) < 6000 && dot(normalize(to), ahead) > 0.75f && g.solids().sees(eye, b->chest());
            if (seen && !f.seen && contact_ >= 0 && now - contact_ > kLong && (f.awake || fallen_[f.group] > 0))
                std::printf("%8.2f  COMPANY sought %s for %.0f s, group %s with %d dead, %s, %.0f units away\n", now, f.name.c_str(), now - contact_, f.group.empty() ? "none" : f.group.c_str(), fallen_[f.group], f.awake ? "in the fight" : "not in it", double(length(to)));
            f.seen |= seen;
            if (seen && f.awake) contact_ = now;
        }
        // The music of a fight without one.
        const bool loud = g.music().find("level_two") != std::string::npos || g.music().find("level_three") != std::string::npos || g.music().find("level_2") != std::string::npos || g.music().find("level_3") != std::string::npos;
        const bool quiet = contact_ < 0 || now - contact_ > kLong;
        if (loud && quiet && playing) loudFor_ += kSpan;
        if (awake && quiet && playing) aloneFor_ += kSpan;

        for (const auto& b : g.bandits()) {
            const Entity* e = w.get(b->entity());
            if (!e || !e->actor || !b->friendly() || (!e->present() && !friends_.count(e->id))) continue;
            Friend& f = friends_[e->id];
            if (f.name.empty()) f.name = e->name, f.first = b->feet(), f.health = e->actor->health, f.quarry = b->quarry(), f.unhurt = e->actor->unhurt;
            if (b->dead() || e->actor->dead) {
                if (!f.dead) f.dead = true, std::printf("%8.2f  COMPANY lost %s%s\n", now, f.name.c_str(), f.quarry ? ", who is the player's quarry" : "");
                continue;
            }
            if (!e->present()) continue;
            f.up += kSpan, f.last = b->feet();
            if (e->actor->health < f.health) f.hurt += f.health - e->actor->health;
            f.health = e->actor->health;
            const float away = length(b->feet() - feet);
            f.furthest = std::max(f.furthest, away);
            // Somebody of the other side near him who is in the fight.
            const Bandit* near = nullptr;
            float best = kNear;
            for (const auto& o : g.bandits()) {
                const Entity* oe = w.get(o->entity());
                if (o.get() == b.get() || !oe || !oe->present() || o->dead() || !g.hostile(b->entity(), o->entity()) || !o->fighting()) continue;
                if (const float d = length(o->feet() - b->feet()); d < best) best = d, near = o.get();
            }
            if (near) {
                f.danger += kSpan;
                const bool sees = g.solids().sees(b->eye(), near->chest());
                if (sees) f.sees += kSpan;
                if (!b->fighting() && sees) f.idle += kSpan;
                if (b->coverSpot()) f.cover += kSpan;
                if (b->firing()) f.fires += kSpan;
            }
            // He runs or walks and does not get on.
            const std::string clip = b->moves().clip() ? lowerName(b->moves().clip()->name()) : "";
            const bool goes = clip.find("run") != std::string::npos || clip.find("walk") != std::string::npos;
            if (!goes || length(b->feet() - f.from) > 24) f.from = b->feet(), f.since = now;
            if (goes && now - f.since > 2) f.stuck += kSpan, f.stuckAt = b->feet();
            // Between the player and whom he fires at.
            if (fired && playing && !g.driving()) {
                const Vec3 to = b->chest() - eye;
                const float along = dot(to, ahead);
                if (along > 20 && along < 1500 && length(to - ahead * along) < 22 && std::fabs(to.z - ahead.z * along) < 45) f.inLine += kSpan;
            }
            if (fired) f.playerFires += kSpan;
        }
    }

    // He has not one round for whatever gun: how long, how long of it with somebody after him, and what he has instead.
    // `lies` tells whether there are some that he could walk to.
    template <class Lies>
    void rounds(Game& g, bool any, Lies lies) {
        const double now = g.seconds();
        if (now < dryLast_) endDry(dryLast_, dryThrows_, 0);
        dryLast_ = now;
        const bool dry = !any && g.playerAlive() && g.phase() == Game::Phase::Playing && !g.driving();
        if (dry && dryFrom_ < 0) dryFrom_ = now, dryWith_ = 0, dryFound_ = false;
        if (dry && steps_ % kEvery == 0)
            for (const auto& b : g.bandits())
                if (!b->dead() && !b->friendly() && b->fighting()) {
                    dryWith_ += kSpan;
                    break;
                }
        if (dry && now - dryFrom_ > kDry && !dryFound_) dryFound_ = true, dryLies_ = lies();
        if (dry) dryThrows_ = g.hud().throwables;
        if (dry || dryFrom_ < 0) return;
        endDry(now, g.hud().throwables, g.inventory().count("inventory/currency/currency_unit"));
    }

    // The level is over.
    void end() {
        endDry(dryLast_, dryThrows_, 0);
        for (const auto& [id, f] : friends_)
            std::printf("  COMPANY friend %s %s%s%s: up %.0f s, danger %.0f, sees it %.0f, idle then %.0f, fires %.0f, cover %.0f, stuck %.0f at (%.0f %.0f %.0f), in the line %.1f of %.0f, hurt %.0f, furthest %.0f, went %.0f, %s\n", level_.c_str(), f.name.c_str(), f.quarry ? " quarry" : "",
                        f.unhurt ? " unhurt" : "", f.up, f.danger, f.sees, f.idle, f.fires, f.cover, f.stuck, double(f.stuckAt.x), double(f.stuckAt.y), double(f.stuckAt.z), f.inLine, f.playerFires, double(f.hurt), double(f.furthest), double(length(f.last - f.first)), f.dead ? "DEAD" : "alive");
        for (const auto& [id, f] : foes_)
            if (f.up && f.awakeFor > 0)
                std::printf("  COMPANY left %s %s: %s, group %s, in the fight for %.0f s, %s, at (%.0f %.0f %.0f)\n", level_.c_str(), f.name.c_str(), f.state.c_str(), f.group.empty() ? "none" : f.group.c_str(), f.awakeFor, f.seen ? "seen" : "never seen", double(f.at.x), double(f.at.y), double(f.at.z));
        if (!level_.empty()) std::printf("  COMPANY quiet %s: music of a fight for %.0f s, somebody still in the fight for %.0f s, after a minute without contact\n", level_.c_str(), loudFor_, aloneFor_);
        friends_.clear(), foes_.clear(), fallen_.clear(), level_.clear();
        contact_ = -1, loudFor_ = aloneFor_ = 0, health_ = 0;
    }

private:
    void endDry(double now, int throws, int money) {
        if (dryFrom_ >= 0 && now - dryFrom_ > kDry)
            std::printf("%8.2f  COMPANY dry in %s for %.0f s, %.0f of them with somebody after him; after %.0f s rounds to walk to: %s; %d to throw, %d of money\n", now, level_.c_str(), now - dryFrom_, dryWith_, kDry, dryLies_ ? "yes" : "no", throws, money);
        dryFrom_ = -1;
    }

    static constexpr int kEvery = 6;
    static constexpr double kSpan = double(kEvery) / kTicksPerSecond, kLong = 60;
    static constexpr double kDry = 10;
    static constexpr float kNear = 1500;
    struct Friend {
        std::string name;
        bool quarry = false, unhurt = false, dead = false;
        double up = 0, danger = 0, sees = 0, idle = 0, fires = 0, cover = 0, stuck = 0, inLine = 0, playerFires = 0, since = 0;
        float hurt = 0, health = 0, furthest = 0;
        Vec3 first, last, from, stuckAt;
    };
    struct Foe {
        std::string name, group, state;
        bool up = false, awake = false, seen = false, dead = false;
        double awakeFor = 0;
        Vec3 at;
    };
    std::map<EntityId, Friend> friends_;
    std::map<EntityId, Foe> foes_;
    std::map<std::string, int> fallen_;
    std::string level_;
    double last_ = 0, contact_ = -1, loudFor_ = 0, aloneFor_ = 0;
    float health_ = 0;
    int steps_ = 0;
    bool fired_ = false;
    double dryFrom_ = -1, dryLast_ = 0, dryWith_ = 0;
    bool dryFound_ = false, dryLies_ = false;
    int dryThrows_ = 0;
};

}  // namespace rage::game
