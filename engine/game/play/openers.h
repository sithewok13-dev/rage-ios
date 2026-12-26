// Doors that only the mission opens: who has to do with that, and so where the player has to go first. The search goes
// from the door backwards, over the level's script, over targets, and over what sets off something when it dies, up to a
// trigger that waits for the player, a switch that he can use, or somebody who has to die.
#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "engine/game/world/world.h"

namespace rage::game {

class Openers {
public:
    // Which functions of a level's script open, activate or trigger what.
    void read(std::string_view script);
    // Of those equally far from the door, the one nearest to `from`; kNoEntity if there is none.
    EntityId find(World& world, const Entity& door, Vec3 from) const;

    const std::map<std::string, std::vector<std::string>>& functions() const { return functions_; }  // by what they open

private:
    std::map<std::string, std::vector<std::string>> functions_;  // all lower case
};

}  // namespace rage::game
