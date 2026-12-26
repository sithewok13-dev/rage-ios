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
    // Another weapon when this one has no rounds left; false if all are empty.
    bool rearm(GameInput& in);
    // The nearest thing worth picking up: rounds, bandages, and the dead that nobody has searched.
    bool find(float within, const std::vector<Vec3>& except, Vec3& at) const;

    bool careful = false;  // aims at heads, goes where nobody sees it when hurt, and looks for a view of those it cannot get to
    bool able = false;     // fights as a person does: keeps the trigger of an automatic down, hides when hurt and while it reloads
    bool thrifty = false;  // changes weapon by itself, and keeps out of what would hurt it

private:
    // Out of everybody's sight until it is well again; false: nothing to hide from, or nowhere.
    bool hides(GameInput& in);
    bool seenFrom(Vec3 feet) const;
    void follow(GameInput& in, Vec3 goal);
    void watchProgress();
    void startAround();
    void goAround(GameInput& in);
    // Live barriers, fire and the like.
    std::vector<Aabb> dangers() const;
    void keepOut(GameInput& in, const std::vector<Aabb>& of) const;
    // The nearest place it can walk to that no enemy sees (`hidden`), or from which one is to be seen.
    bool spot(bool hidden, Vec3& at);
    bool headOf(Bandit& b, Vec3& at) const;
    void turn(GameInput& in, float yaw, float pitch, float rate);

    Game& game_;
    NavScratch scratch_;
    NavPath path_;
    size_t next_ = 0;
    Vec3 pathGoal_, lastFeet_;
    float repath_ = 0, watching_ = 0, trigger_ = 0, stuck_ = 0, strafe_ = 1, strafeFor_ = 0;
    float change_ = 0;
    bool hiding_ = false;
    Vec3 hideAt_;
    float hideFor_ = 0, noHide_ = 0;
    float around_ = 0, sideways_ = 0, side_ = 1, yaw_ = 0;
    float vain_ = 0, closer_ = 0;
    int tries_ = 0;
    bool noWay_ = false;
    bool away_ = false, viewing_ = false;
    Vec3 hide_, view_;
    float seek_ = 0, viewFor_ = 0;
};

}  // namespace rage::game
