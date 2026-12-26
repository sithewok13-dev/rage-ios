// What the level about the poisoned well needs besides what others have: a question to a group that is asked at once,
// and tremors.
#include "engine/game/world/contest.h"

namespace rage::game {
namespace {

// idTarget_GroupExpression: whenever it is activated it looks at its group and sets off what fits.
class GroupQuestionLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        const World::GroupCount n = world.countGroup(self.fields.text("groupName"));
        std::vector<std::string> then;
        for (const Field* e : self.fields.list("expressions")) {
            const std::string type = e->text("type"), op = e->text("op");
            const int have = type == "GROUP_MEMBERS_DEAD" ? n.dead : type == "GROUP_MEMBERS_ALIVE" ? n.alive : n.inCombat, value = int(e->number("value"));
            const bool met = op == "TRIGGEROP_GREATER_THAN_EQUAL" ? have >= value
                             : op == "TRIGGEROP_GREATER_THAN"     ? have > value
                             : op == "TRIGGEROP_LESS_THAN_EQUAL"  ? have <= value
                             : op == "TRIGGEROP_LESS_THAN"        ? have < value
                                                                  : have == value;
            if (met) then.push_back(e->text("target"));
        }
        for (const std::string& t : then) world.activateByName(t, activator);
    }
};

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
    w.registerClass("idTarget_GroupExpression", [] { return std::make_unique<GroupQuestionLogic>(); });
    w.registerClass("idTarget_ShakeTrigger", [] { return std::make_unique<ShakeTriggerLogic>(); });
    for (const char* name : {"idTarget_ModifyTraversalClass", "idAIHintGroup", "idAICombatHint"}) w.registerClass(name, [] { return std::make_unique<NoLogic>(); });
}

}  // namespace rage::game
