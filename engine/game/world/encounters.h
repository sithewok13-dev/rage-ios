// Encounter groups: the orders a level gives to those who fight together. An idEncounterGroupMgr counts its groups,
// fires targets when a count reaches a condition, and has a list of combat stages for each: where to stand, who holds
// back and who goes forward. Fighters ask orders() what applies to their group now.
//
//   const CombatOrders* o = board.orders(world, actor.group);     // null: no orders, fight as you like
//   if (o && o->version != seen) ... pick a place among o->hints by o->role(place in the group)
#pragma once
#include <algorithm>

#include "engine/game/world/world.h"

namespace rage::game {

enum class CombatRole : uint8_t { Defend, Assault, Flank, Charge };
enum class StageType : uint8_t {
    Default,
    Fallback,    // go back to the new places, firing on the way
    Retreat,     // run there first, then fight
    NoGoodwill,  // fight without the holding back that makes a fight fair
};

// idAICombatHint
struct CombatHint {
    enum class Kind : uint8_t { Defend, Assault, Flank, Grenade, Recharge };
    Kind kind = Kind::Defend;
    char only = 0;  // 'A', 'B' or 'C': for those of this class; 0: anybody
    EntityId entity = kNoEntity;
    Vec3 origin;
    float radius = 128, height = 0;  // height 0: any
    float delay = 0;                 // seconds between two uses, for grenades
};

struct CombatOrders {
    std::string group, stage;
    uint32_t version = 0;  // another one when the stage, or what is active of it, has changed
    StageType type = StageType::Default;
    std::vector<CombatRole> roles;  // of the first, second... member; empty: as each prefers
    std::vector<CombatHint> hints;
    std::string fakeEnemy;      // an idTarget_FakeEnemy to fire at
    bool stayInCombat = false;  // never calm down
    bool breached = false;      // the condition for an all-out assault is met
    // Those of the group, whatever the stage:
    int maxFirers = -1;             // at the same time; -1: no limit of its own
    float grenadeInterval = 0;      // seconds between two of the group; 0: as each likes
    int rushUnits = -1;             // when so few are left they all charge; -1: never
    float rushTime = -1;            // the same after this many seconds of fighting; -1: never
    int noRageMembers = 0;          // with so many alive nobody rages
    bool surround = true, perfectAim = true, coverFire = true, holdTrigger = true;  // see goodWillSettings
    std::vector<std::string> searchHints;
    std::string leader;
    enum class Alert : uint8_t { None, Search, Combat };
    Alert onSpawn = Alert::None;  // how newcomers arrive
    Alert together = Alert::None;  // what the group does when one member notices something

    // The role of the member at this place in the group, counted from 0. Beyond the list the last role goes on.
    std::optional<CombatRole> role(size_t place) const {
        if (roles.empty()) return {};
        return roles[std::min(place, roles.size() - 1)];
    }
};

// Finds the orders among all the managers of a level.
class EncounterBoard {
public:
    // The pointer is good until the next step of the world. Null without orders for this group.
    const CombatOrders* orders(World& world, std::string_view group);

private:
    std::vector<EntityId> managers_;
    uint64_t looked_ = ~0ull;
};

}  // namespace rage::game
