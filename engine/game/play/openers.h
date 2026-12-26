// Doors that only the mission opens: who has to do with that, and so where the player has to go first. The search goes
// from the door backwards, over the level's script, over targets, and over what sets off something when it dies, or
// when enough of its group have, up to a trigger that waits for the player, a switch to use, something that has to
// be shot to pieces or taken, or somebody who has to die.
#pragma once
#include <map>
#include <string>
#include <unordered_map>
#include <string_view>
#include <vector>

#include <functional>

#include "engine/game/world/world.h"

namespace rage::game {

class Openers {
public:
    // Which functions of a level's script open, activate or trigger what.
    void read(std::string_view script);
    // Of those equally far from the door, the one nearest to `from`; kNoEntity if there is none.
    EntityId find(World& world, const Entity& door, Vec3 from) const;
    // Who points at whom takes a while to list. Between these two calls, while nothing happens in the world, it is listed once.
    void hold() { held_ = true, links_ = {}; }
    void release() { held_ = false; }
    static bool shot(const Entity& e);  // breaking it sets something off
    static bool taken(const Entity& e);  // or to take it does
    // What bars the way until somebody turns this switch, a valve of a flame for one; null if there is no such thing.
    static const Entity* gateOf(World& world, const Entity& turned);

    const std::map<std::string, std::vector<std::string>>& functions() const { return functions_; }  // by what they open
    // The objects of the script, in lower case, that go up when they are set off and down the next time, and how far.
    const std::map<std::string, float>& lifts() const { return lifts_; }

    // The locked doors that a lock hangs on which one grinds open: as a rule one.
    static std::vector<EntityId> heldBy(World& world, const Entity& lock);
    // And the other way round: the lock on this door, if `has` says that the player carries what it takes.
    static EntityId lockOn(World& world, const Entity& door, const std::function<bool(const std::string& item)>& has);

private:
    std::map<std::string, std::vector<std::string>> functions_;  // all lower case
    std::map<std::string, float> lifts_;
    struct Links {
        std::unordered_map<std::string, std::vector<EntityId>> by, calls;
        bool known = false;
    };
    static Links linksOf(World& world);
    mutable Links links_;
    bool held_ = false;
};

}  // namespace rage::game
