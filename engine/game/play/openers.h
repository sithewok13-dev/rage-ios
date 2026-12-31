// Doors that only the mission opens: who has to do with that, and so where the player has to go first. The search goes
// from the door backwards, over the level's script, over targets, and over what sets off something when it dies, or
// when enough of its group have, up to a trigger that waits for the player, a switch to use, a core to shoot, something
// that has to be shot to pieces or taken, or somebody who has to die.
#pragma once
#include <array>
#include <map>
#include <string>
#include <set>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <functional>

#include "engine/game/world/world.h"

namespace rage::game {

class Openers {
public:
    // Which functions of a level's script open, activate or trigger what.
    void read(std::string_view script);
    // Lists who has to do with whom. Asked anything, it does so by itself when there is more in the level than before.
    void know(const World& world) const;
    // Of those equally far from the door, the one nearest to `from`; kNoEntity if there is none.
    EntityId find(World& world, const Entity& door, Vec3 from, const std::set<EntityId>& except = {}) const;
    bool scripted(const std::string& name) const { return functions_.count(lowerName(name)) != 0; }  // that the script opens it at all
    // The triggers whose own function of the script opens it, also those that still wait for something else to wake them.
    std::vector<EntityId> callers(const World& world, const Entity& door) const;
    // And those whose function shows it, as it does with a bar that falls behind him; also when they have been set off.
    std::vector<EntityId> showers(const World& world, const Entity& bar) const;
    // An energy core that has power and that shots can take it from.
    static bool isLiveCore(World& world, const Entity& e);
    static bool isTarget(World& world, const Entity& e);
    static bool isBomb(World& world, const Entity& e);  // a gas cylinder, say, that is still whole
    static bool isShot(World& world, const Entity& e) { return isLiveCore(world, e) || isTarget(world, e) || isBomb(world, e); }
    static bool shot(const Entity& e);  // breaking it sets something off
    static bool taken(const Entity& e);  // or to take it does
    // What bars the way until somebody turns this switch, a valve of a flame for one; null if there is no such thing.
    static const Entity* gateOf(World& world, const Entity& turned);

    const std::map<std::string, std::vector<std::string>>& functions() const { return functions_; }  // by what they open
    // Whether a script moves it: by its name, or as a part of another thing that has a script.
    bool scripted(World& world, const Entity& e) const;
    // A part of the level that neither the script nor anything else in there knows by name: it stays as it is.
    bool untouched(const World& world, const Entity& e) const;
    // What is such an item, and the boxes with one in them, by their ids; also those that are not there now.
    const std::vector<EntityId>& things(const World& world, const std::string& item) const { return of(world, things_, item); }
    const std::vector<EntityId>& boxesWith(const World& world, const std::string& item) const { return of(world, boxes_, item); }
    // The objects of the script, in lower case, that go up when they are set off and down the next time, and how far.
    const std::map<std::string, float>& lifts() const { return lifts_; }

    // The locked doors that a lock hangs on which one grinds open: as a rule one.
    static std::vector<EntityId> heldBy(World& world, const Entity& lock);
    // And the other way round: the lock on this door, if `has` says that the player carries what it takes.
    static EntityId lockOn(World& world, const Entity& door, const std::function<bool(const std::string& item)>& has);

private:
    using ByName = std::unordered_map<std::string, std::vector<EntityId>>;
    const std::vector<EntityId>& of(const World& world, const ByName& all, const std::string& item) const;

    std::map<std::string, std::vector<std::string>> functions_;  // all lower case
    std::map<std::string, std::set<std::string>> shows_;         // what is shown, by which functions
    std::map<std::string, float> lifts_;
    std::unordered_set<std::string> mentioned_;                  // by the script, for whatever reason
    mutable std::unordered_set<std::string> named_;              // of the parts of the level, by anything else
    mutable const World* known_ = nullptr;
    mutable size_t count_ = 0;
    mutable std::vector<size_t> pointsAt_;              // how many targets each of those had
    mutable std::unordered_set<std::string, NameHash, SameName> parts_;  // of the level
    mutable std::array<bool, 256> begins_{};            // hardly anything that is written in a level begins like one of them
    // What a group sets off once so many of it are dead, or only so many still alive.
    struct Losses {
        EntityId manager;
        std::string group, target;  // in lower case
        bool alive;
        int count;
    };
    mutable std::vector<Losses> losses_;
    mutable std::vector<std::pair<EntityId, std::string>> spawns_, grouped_;  // what makes the members of groups, and who is in one
    mutable std::unordered_map<std::string, std::vector<EntityId>> by_, calls_;  // who has it for a target, and who calls it
    mutable ByName things_, boxes_;  // in lower case
};

}  // namespace rage::game
