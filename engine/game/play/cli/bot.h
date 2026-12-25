// Plays a level through the same input as a person: finds its way, opens doors, aims, shoots and reloads.
// It turns at a limited rate and takes a moment to react.
#pragma once
#include "engine/game/play/game.h"

namespace rage::game {

class Bot {
public:
    explicit Bot(Game& game) : game_(game) {}

    // The next step's input for walking to `goal` while dealing with whoever is in the way. `fight` false:
    // runs on regardless.
    GameInput toward(Vec3 goal, bool fight = true);
    // Only defends itself.
    GameInput stay() { return toward(game_.playerFeet()); }
    bool arrived(Vec3 goal, float within = 40) const;
    // The nearest bandit that is there, alive, and `seen` or not.
    Bandit* nearest(bool seen) const;
    bool noWay() const { return noWay_; }

private:
    void turn(GameInput& in, float yaw, float pitch, float rate);

    Game& game_;
    NavScratch scratch_;
    NavPath path_;
    size_t next_ = 0;
    Vec3 pathGoal_, lastFeet_;
    float repath_ = 0, watching_ = 0, trigger_ = 0, stuck_ = 0, strafe_ = 1, strafeFor_ = 0;
    bool noWay_ = false;
};

}  // namespace rage::game
