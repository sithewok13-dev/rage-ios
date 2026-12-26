// What fighters set off by the script that they come with; fields named as the maps write them.
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

std::string order(int i, const std::string& name, const std::string& more = {}) {
    return "item[" + std::to_string(i) + "] = { eventName = \"action_" + name + "\"; parms = { num = 1; item[0] = { type = 3; " + more + " } } }\n";
}
std::string mutant(const char* name, int x, const std::string& orders, const std::string& more = {}) {
    return entity(name, "idAI2", at(x, 0, 0) + facing(-1, 0) + more + "factionType = \"FACTIONTYPE_MUTANT\";\naiEditable = { spawnSettings = { actionScript = {\n" + orders + "} } }");
}
std::string call(const char* name) { return entity(name, "idTarget_Count", std::string("repeat = true; call = \"") + name + "\";"); }

}  // namespace

TEST(a_fighter_kicks_the_gate_in_where_he_was_to_go) {
    Rig r;
    CHECK(r.start(mutant("kicker", 1000, order(0, "SetScriptFlag", "intVal = 64;") + order(1, "MoveToPathPoint", "strVal = \"spot\";") + order(2, "Trigger", "strVal = \"gate\";") + order(3, "WaitForAnim", "strVal = \"any\";") +
                                               order(4, "Wait", "intVal = 2000;") + order(5, "Trigger", "strVal = \"later\";") + order(6, "ForceOpenCombat"), "flags = { hide = true; }\n") +
                  entity("spot", "idInfoPath", at(1000, 520, 0)) + entity("show", "idTarget_Show", target("kicker")) + call("gate") + call("later")));
    r.run(5);
    CHECK(r.logged("errand: ") == 0);  // he is not there yet
    r.game->world().activateByName("show", r.game->world().player());
    r.run(0.5);
    CHECK(r.logged("errand: ") == 0);
    r.run(3);
    CHECK(r.logged("ScriptCall gate") == 1 && r.logged("ScriptCall later") == 0);
    r.run(4);
    CHECK(r.logged("ScriptCall gate") == 1 && r.logged("ScriptCall later") == 1);
}

TEST(who_dies_before_that_has_set_it_off) {
    Rig r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    const std::string level = mutant("kicker", 1000, order(0, "Wait", "intVal = 9000;") + order(1, "Trigger", "strVal = \"gate\";") + order(2, "Trigger", "strVal = \"gate\";") + order(3, "Trigger", "strVal = \"later\";")) + call("gate") + call("later");
    CHECK(r.start(level, o));
    r.run(1);
    r.game->world().damage(r.game->world().find("kicker")->id, 1000, r.game->world().player());
    r.run(0.2);
    CHECK(r.logged("ScriptCall gate") == 1 && r.logged("ScriptCall later") == 1);
    // Not again after loading.
    r.game->store(), r.log.clear();
    CHECK(r.start(level, o));
    r.run(12);
    CHECK(r.logged("ScriptCall") == 0);
}
