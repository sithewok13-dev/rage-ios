// What the level about the poisoned well needs besides what others have: tremors.
#include "engine/game/world/contest.h"

namespace rage::game {
namespace {

// idTarget_ShakeTrigger: the ground shakes, and what hangs from the ceiling lets go of its dust.
class ShakeTriggerLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override { world.activateTargets(self, activator); }
};

// Told to entities that have no such choice here.
class NoLogic : public EntityLogic {
    void activate(World&, Entity&, EntityId) override {}
};

}  // namespace

void registerWellClasses(World& w) {
    w.registerClass("idTarget_ShakeTrigger", [] { return std::make_unique<ShakeTriggerLogic>(); });
    for (const char* name : {"idTarget_ModifyTraversalClass", "idAIHintGroup"}) w.registerClass(name, [] { return std::make_unique<NoLogic>(); });
}

}  // namespace rage::game
