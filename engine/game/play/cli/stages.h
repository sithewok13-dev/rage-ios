// When to take which picture so that all that is staged can be looked at afterwards: the first seconds in a level, the films,
// and who speaks to the player, from in front. It only looks: the game goes on just the same.
#pragma once
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "engine/game/play/game.h"

namespace rage::game {

class Stages {
public:
    struct Shot {
        std::string name;
        std::optional<GameView> from;  // without: what the player sees
    };

    void begin(const std::string& level) {
        ++level_, at_ = 0, talks_.clear(), film_ = false, since_ = -1;
        const size_t cut = level.find_last_of('/');
        map_ = cut == std::string::npos ? level : level.substr(cut + 1);
    }

    // After every step.
    std::vector<Shot> step(Game& g, double seconds) {
        std::vector<Shot> out;
        const auto name = [&](const std::string& what) {
            char s[160];
            std::snprintf(s, sizeof s, "%03d_%s_%07.2f_%s", level_, map_.c_str(), at_, what.c_str());
            for (char* c = s; *c; ++c)
                if (*c == '/' || *c == ' ') *c = '-';
            return std::string(s);
        };
        for (const double t : {0.0, 0.25, 1.0, 3.0})
            if (at_ <= t && t < at_ + seconds) out.push_back({name("arrives"), {}});
        at_ += seconds;
        const bool film = g.phase() == Game::Phase::Cinematic;
        if (film != film_) film_ = film, since_ = 0, films_ += film;
        if (since_ >= 0) {
            const double before = since_ - seconds;
            const std::string n = "film" + std::to_string(films_) + (film ? "" : "-after");
            if (film ? std::floor(since_ / kFilm) != std::floor(before / kFilm) : (before < 0 || (before < 0.8 && since_ >= 0.8))) out.push_back({name(n), {}});
            since_ += seconds;
            if (!film && since_ > 1) since_ = -1;
        }
        if (g.people() && !film) people(g, seconds, name, out);
        return out;
    }

private:
    static constexpr double kFilm = 1.2, kLine = 4;  // seconds between two pictures

    struct Talk {
        double since = 0;
        bool wanted = false;
        int others = 0;
    };

    template <class Name> void people(Game& g, double seconds, const Name& name, std::vector<Shot>& out) {
        for (Person& p : g.people()->all()) {
            if (!p.talking()) {
                const auto it = talks_.find(p.entity());
                if (it == talks_.end()) continue;
                if (it->second.wanted) out.push_back({name(p.name() + "-end"), face(g, p)});
                talks_.erase(it);
                continue;
            }
            const auto [it, fresh] = talks_.try_emplace(p.entity());
            Talk& t = it->second;
            const double before = t.since;
            t.since += seconds;
            if (before < 0.5 && t.since >= 0.5) {
                const std::string line = g.people()->subtitle().sample;
                t.wanted = lengthSq(p.feet() - g.playerFeet()) < kNear * kNear && seen_.insert(map_ + p.name() + line).second;
                if (t.wanted) std::printf("%8.2f  STAGE %s: %s\n", at_, p.name().c_str(), line.c_str()), out.push_back({name(p.name() + "-player"), {}});
            }
            if (t.wanted && std::floor((t.since + kLine - 0.5) / kLine) != std::floor((before + kLine - 0.5) / kLine)) out.push_back({name(p.name()), face(g, p)});
        }
    }

    // From half a step to the side of where he looks; from wherever nothing is in between.
    static GameView face(Game& g, Person& p) {
        const Vec3 head = p.head();
        GameView v = g.picture();
        for (const float side : {0.45f, -0.45f, 0.9f, -0.9f, 1.5f, -1.5f, 0.0f}) {
            const float yaw = p.facing() + side;
            v.eye = head + Vec3{std::cos(yaw), std::sin(yaw), 0} * 105.0f, v.yaw = yaw + kPi, v.pitch = -0.12f, v.fovY = radians(55);
            if (g.solids().sees(head, v.eye)) break;
        }
        return v;
    }

    static constexpr float kNear = 900;
    int level_ = 0, films_ = 0;
    std::string map_;
    double at_ = 0, since_ = -1;
    bool film_ = false;
    std::map<EntityId, Talk> talks_;
    std::set<std::string> seen_;
};

}  // namespace rage::game
