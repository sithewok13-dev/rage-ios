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
    // Straight at a place, with a jump where something is in the way.
    GameInput straight(Vec3 goal);
    // Walks up to a thing, looks at it and uses it.
    GameInput reach(Vec3 thing);
    // Walks up to somebody and looks at them.
    GameInput meet(Vec3 head);
    GameInput look(Vec3 at);  // only turns
    // Only defends itself.
    GameInput stay() { return toward(game_.playerFeet()); }
    // Stays where it is and shoots at the enemies that can be seen, however far, through the sights of the weapon.
    GameInput fromStand();
    bool arrived(Vec3 goal, float within = 40) const;
    // The nearest bandit that is there, alive, and `seen` or not.
    Bandit* nearest(bool seen) const;
    bool noWay() const { return noWay_; }

private:
    void watchProgress();
    void startAround();
    void goAround(GameInput& in);
    void turn(GameInput& in, float yaw, float pitch, float rate);

    Game& game_;
    NavScratch scratch_;
    NavPath path_;
    size_t next_ = 0;
    Vec3 pathGoal_, lastFeet_;
    float repath_ = 0, watching_ = 0, trigger_ = 0, stuck_ = 0, strafe_ = 1, strafeFor_ = 0;
    float around_ = 0, sideways_ = 0, side_ = 1, yaw_ = 0;
    float vain_ = 0, closer_ = 0;
    int tries_ = 0;
    bool noWay_ = false;
};

}  // namespace rage::game
