// The sides of everybody in a level, and the entities with which a level changes them:
//   idTarget_SwapFaction      its targets go over to another faction
//   idTarget_FakeEnemy        a spot that a group is to fire at, by order of its combat stage
//   idTarget_ClearFakeEnemy   its targets have had enough of that
//   idTarget_AIEvent          a noise that alerts: Signal "aiEvent", text2 the kind, value how far it is heard
//   idTarget_GroupMessage     Signal "groupMessage", text2 the group: it learns where the player is
// The last two are for whoever runs the fighters.
#pragma once
#include <optional>

#include "engine/game/play/factions.h"
#include "engine/game/world/encounters.h"
#include "engine/game/world/world.h"

namespace rage::game {

class Allegiance {
public:
    explicit Allegiance(DeclLibrary& decls) : factions_(decls) {}

    static void classes(World& world);  // before the level loads
    void event(World& world, const Event& event);

    // Of somebody in the level or the player. The reference is good until the next event().
    const Side& side(World& world, EntityId who);
    bool hostile(World& world, EntityId a, EntityId b) { return a != b && factions_.hostile(side(world, a), side(world, b)); }
    bool friends(World& world, EntityId a, EntityId b) { return a == b || factions_.friends(side(world, a), side(world, b)); }
    Attitude attitude(World& world, EntityId a, EntityId b) { return factions_.attitude(side(world, a), side(world, b)); }
    void swap(EntityId who, const Side& to);

    // Where `who` is to fire although nobody is there. Empty: nowhere, or not at one of its friends.
    std::optional<Vec3> fakeEnemy(World& world, EntityId who, const CombatOrders* orders);

    Factions& factions() { return factions_; }
    uint32_t version() const { return version_; }  // changes with the sides
    void state(StateIo& io);  // of this level

private:
    Factions factions_;
    std::map<EntityId, Side> sides_;            // worked out so far
    std::map<EntityId, Side> swapped_;
    std::map<EntityId, std::string> cleared_;   // the stage whose fake enemy it has done with
    std::map<EntityId, std::string> stages_;    // last seen
    uint32_t version_ = 0;
};

}  // namespace rage::game
