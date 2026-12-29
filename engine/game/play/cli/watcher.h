// Looks at everybody of a level in every step for what somebody who plays would find wrong with them: who slides, stands in
// a wall or for nothing under fire, shoots through closed things, appears or goes away before one's eyes. It changes nothing.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "engine/game/play/game.h"

namespace rage::game {

class Watcher {
public:
    void step(Game& game);
    // A line of the game's log. Before step(), as what it tells of has just happened.
    void hear(Game& game, const std::string& line);
    void report() const;

private:
    struct One {
        Vec3 feet, stoodAt;
        float yaw = 0;
        bool known = false, there = false, dead = false, gone = false, seen = false;
        double died = 0, slid = -1, walled = -1, stood = 0, noFloor = -1, hung = -1;
        float slide = 0, fell = 0;
        double shotSince = 0, shotLast = -9;  // the player fires at him, with no long rest in between
        int shots = 0;
        std::map<std::string, double> told;   // the last time of each kind of fault
        double watched = 0;                   // seconds he was seen, alive
    };
    void tell(Game& game, const Bandit& who, One& one, const char* what, const std::string& more, double again = 20);
    bool visible(Game& game, Vec3 at) const;
    One& of(const Bandit& b) { return all_[b.entity()]; }

    std::string map_;
    const World* world_ = nullptr;
    std::map<EntityId, One> all_;
    std::map<std::string, int> counts_[2];   // not seen, seen
    std::map<std::string, std::map<std::string, int>> says_;  // by event: in what state
    std::vector<double> lay_;
    double down_ = -9, since_ = 0, seconds_ = 0, seconds1_ = 0;
    int clip_ = 0, steps_ = 0, bodiesLeft_ = 0;
};

}  // namespace rage::game
