// Plays a level through the same input as a person: finds its way, opens doors, aims, shoots and reloads.
// It turns at a limited rate and takes a moment to react.
#pragma once
#include <optional>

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
    // Against HudState::foe: runs about where it stands, and shoots while there is a weak spot.
    GameInput foe(const HudState& hud);
    // A place to walk to from where `thing` can be hit, somewhat away from it. Moves `thing` up to what is seen of it.
    bool sightOf(Vec3& thing, Vec3& from);
    GameInput shootAt(Vec3 thing, Vec3 from);
    // Only defends itself.
    GameInput stay() { return toward(game_.playerFeet()); }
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
    int tries_ = 0;
    bool noWay_ = false;
    std::optional<Vec3> foeHome_;
};

}  // namespace rage::game
