// Classes that many levels share and that came after entities.cpp: triggers that want to be looked at or shot, choices
// by chance, things that break, and what a level tells the game about itself. See entities_common2.cpp.
#pragma once
#include "engine/game/world/world.h"

namespace rage::game {

// All of it at `at`, nothing at `radius`, for everybody and everything there. Walls do not matter. What `damage` names
// says how much and how far, unless there is a radius here.
void blast(World& world, Vec3 at, const std::string& damage, EntityId by, float radius = 0, EntityId except = kNoEntity, bool sparesFriends = false);

// Those in the volume of an entity right now, dead ones too. Only for classes that have one.
std::vector<EntityId> actorsIn(World& world, const Entity& volume);
// Takes characters in it out of the level, as scripts do with those the player has left behind. The number of them.
int removeAiIn(World& world, const Entity& volume);

// What somebody triggers in the course of the orders that an idTarget_ActionScript holds; nothing for any other class.
std::vector<std::string> orderedTriggers(const Entity& e);

// idProp_Breakable, idDamageableEntity, idBreakable: breaks when it has taken enough, or when it is activated.
class BreakableLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override;
    void activate(World& world, Entity& self, EntityId activator) override;
    void timer(World& world, Entity& self, int token, EntityId activator) override;
    bool struck(World& world, Entity& self, const Strike& strike) override;
    void state(StateIo& io) override { io.io(health_), io.io(going_), io.io(broken_); }
    bool broken() const { return broken_; }

private:
    void go(World& world, Entity& self, double delay, EntityId by);
    float health_ = 0;
    bool going_ = false, broken_ = false;
};

// idTarget_HideShowMesh: a part of a figure comes or goes, such as the thing in its hand.
class MeshSwitchLogic : public EntityLogic {
public:
    void activate(World& world, Entity& self, EntityId activator) override;
    void state(StateIo& io) override { io.io(turn_); }
    int32_t turn() const { return turn_; }  // of those that switch something, which one this was; 0: not yet

private:
    int32_t turn_ = 0;
};
// The parts of a figure that are not to be seen now, in lower case.
std::vector<std::string> hiddenMeshes(const World& world, const Entity& figure);

// idElectricBoltEmitter: lightning from it to its targets, or along the path that controlPath names.
class BoltLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override;
    void activate(World& world, Entity& self, EntityId activator) override;
    void state(StateIo& io) override { io.io(on_); }
    void setPower(World& world, Entity& self, bool on);
    bool powered() const { return on_; }

private:
    bool on_ = true;
};
BoltLogic* boltOf(Entity* e);

// idTarget_ShowTargetHealth: the health of somebody the player has to look after, or to beat, is to be seen.
class TargetHealthLogic : public EntityLogic {
public:
    void activate(World& world, Entity& self, EntityId activator) override;
    void state(StateIo& io) override { io.io(on_); }
    // Those who are there and alive, while it is on.
    std::vector<EntityId> tracked(World& world, const Entity& self) const;

private:
    bool on_ = false;
};

}  // namespace rage::game
