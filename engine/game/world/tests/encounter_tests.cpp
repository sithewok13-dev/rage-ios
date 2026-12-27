// Encounter groups: what they count, and the orders their stages give.
#include "engine/game/world/encounters.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

std::string man(const std::string& name) { return entity(name, "idAI2", at(100, 0, 0) + "aiEditable = { groupName = \"gate\"; }"); }
std::string condition(const std::string& type, const std::string& op, int value, const std::string& target) {
    return "{ type = \"" + type + "\"; " + (op.empty() ? "" : "op = \"TRIGGEROP_" + op + "\"; ") + (value ? "value = " + std::to_string(value) + "; " : "") +
           "target = \"" + target + "\"; }";
}
std::string manager(const std::string& group) { return entity("orders", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"gate\"; " + group + " } }"); }
std::string relay(const std::string& name) { return entity(name, "idTarget_Count", "repeat = true; call = \"" + name + "\";"); }
std::string hint(const std::string& name, int x, const std::string& more) { return entity(name, "idAICombatHint", at(x, 0, 0) + more); }

}  // namespace

TEST(group_kinds) {
    Rig r;
    const std::string triggers = "triggers = { num = 6; item[0] = " + condition("HAS_ENEMY", "", 1, "any") + " item[1] = " +
                                 condition("NUM_WITH_ENEMY", "GREATER_THAN_EQUAL", 2, "two") + " item[2] = " +
                                 condition("NUM_WITH_PLAYER_ENEMY", "GREATER_THAN_EQUAL", 1, "player_seen") + " item[3] = " +
                                 condition("NUM_IN_COMBAT", "GREATER_THAN", 1, "fight") + " item[4] = " + condition("GROUP_MEMBERS_ALIVE", "", 0, "all_dead") + " item[5] = " +
                                 condition("GROUP_MEMBERS_DEAD", "GREATER_THAN_EQUAL", 1, "one_dead") + " }";
    std::string level = man("a") + man("b") + man("c") + manager(triggers);
    for (const char* n : {"any", "two", "player_seen", "fight", "all_dead", "one_dead"}) level += relay(n);
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.steps(3), r.take();
    CHECK(r.count(Type::ScriptCall) == 0);
    const auto id = [&](const char* n) { return r.world.find(n)->id; };
    // They fight each other: enemies, but not the player. Three at once are still "has an enemy = 1".
    r.world.setEnemy(id("a"), id("b")), r.world.setEnemy(id("b"), id("a")), r.world.setEnemy(id("c"), id("a"));
    r.steps(3), r.take();
    CHECK(r.count(Type::ScriptCall, "any") == 1 && r.count(Type::ScriptCall, "two") == 1);
    CHECK(r.count(Type::ScriptCall, "player_seen") == 0 && r.count(Type::ScriptCall, "fight") == 0);
    r.world.setEnemy(id("c"), r.world.player());
    r.world.setInCombat(id("a"), true), r.world.setInCombat(id("b"), true);
    r.steps(3), r.take();
    CHECK(r.count(Type::ScriptCall, "player_seen") == 1 && r.count(Type::ScriptCall, "fight") == 1 && r.count(Type::ScriptCall, "any") == 0);
    for (const char* n : {"a", "b", "c"}) r.world.damage(id(n), 1000, r.world.player());
    r.steps(3), r.take();
    CHECK(r.count(Type::ScriptCall, "one_dead") == 1 && r.count(Type::ScriptCall, "all_dead") == 1);
}

// Whoever fights without saying whom counts as fighting the player, as before there was a word for it.
TEST(group_unsaid_enemy) {
    Rig r;
    CHECK(r.load(man("a") + manager("triggers = { num = 1; item[0] = " + condition("NUM_WITH_PLAYER_ENEMY", "", 1, "seen") + " }") + relay("seen")));
    r.world.spawnPlayer();
    r.world.setInCombat(r.world.find("a")->id, true);
    r.steps(3), r.take();
    CHECK(r.count(Type::ScriptCall, "seen") == 1);
}

TEST(group_orders) {
    Rig r;
    const std::string stages =
        "maxSimultaneousFirers = 1; minGrenadeRethrowTime = 5; ownGroupAlertState = { state = \"COMBAT\"; } goodWillSettings = { surroundTrigger = false; }"
        " combatStages = { num = 3; item[0] = { name = \"front\"; hintGroup = \"front_hints\"; rolePriorityList = { num = 2; item[0] = \"ROLE_DEFEND\"; item[1] = \"ROLE_ASSAULT\"; }"
        " stayInCombat = true; assaultBreachRules = { num = 1; item[0] = " +
        condition("GROUP_MEMBERS_DEAD", "GREATER_THAN", 0, "") +
        " } } item[1] = { name = \"back\"; stageType = \"COMBAT_STAGE_FALLBACK\"; hintGroup = \"back_hints\"; stageTriggers = { num = 1; item[0] = " +
        condition("GROUP_MEMBERS_DEAD", "GREATER_THAN_EQUAL", 2, "beaten") + " } } item[2] = { stageType = \"COMBAT_STAGE_RETREAT\"; fakeEnemy = \"dummy\"; } }";
    const std::string level =
        man("a") + man("b") + man("c") + manager(stages) + relay("beaten") + entity("front_hints", "idAIHintGroup", targets({"h1", "h2", "nothing"})) +
        entity("back_hints", "idAIHintGroup", targets({"h3"})) + hint("h1", 500, "combatHintType = \"COMBAT_HINT_DEFENSE_POINT\"; primitive = { radius = 180; }") +
        hint("h2", 900, "combatHintType = \"COMBAT_HINT_GRENADE_POINT\"; hintClass = \"CLASS_B\"; delay = 5000;") + hint("h3", -900, "combatHintType = \"COMBAT_HINT_ASSAULT_POINT\";") +
        entity("fall_back", "idTarget_SetGroupCombatStage", "groupName = \"gate\"; combatStage = \"back\"; delay = 500;");
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.steps(2);
    EncounterBoard board;
    CHECK(!board.orders(r.world, "nobody") && !board.orders(r.world, ""));
    const CombatOrders* o = board.orders(r.world, "GATE");
    CHECK(o && o->stage == "front" && o->stayInCombat && o->maxFirers == 1 && !o->surround && o->perfectAim && !o->breached);
    CHECK(o && o->grenadeInterval == 5 && o->together == CombatOrders::Alert::Combat && o->onSpawn == CombatOrders::Alert::None);
    CHECK(o && o->role(0) == CombatRole::Defend && o->role(1) == CombatRole::Assault && o->role(7) == CombatRole::Assault);
    CHECK(o && o->hints.size() == 2 && o->hints[0].radius == 180 && o->hints[0].origin.x == 500 && o->hints[1].kind == CombatHint::Kind::Grenade && o->hints[1].only == 'B' &&
          o->hints[1].delay == 5);
    const uint32_t version = o ? o->version : 0;
    r.steps(200);
    CHECK(board.orders(r.world, "gate") == o && o->version == version);
    r.world.damage(r.world.find("a")->id, 1000, r.world.player());
    r.world.damage(r.world.find("b")->id, 1000, r.world.player());
    r.steps(2), r.take();
    CHECK(board.orders(r.world, "gate")->breached);
    CHECK(r.count(Type::ScriptCall, "beaten") == 0);  // belongs to the next stage
    r.world.activateByName("fall_back", kNoEntity);
    r.steps(20);
    CHECK(board.orders(r.world, "gate")->stage == "front");  // it waits half a second
    r.steps(20), r.take();
    CHECK(r.count(Type::ScriptCall, "beaten") == 1);
    o = board.orders(r.world, "gate");
    CHECK(o->stage == "back" && o->type == StageType::Fallback && o->version != version && o->hints.size() == 1 && o->hints[0].origin.x == -900 && !o->stayInCombat && !o->breached);
    CHECK(!o->role(0));

    // The stage and what it has fired are kept.
    const std::vector<uint8_t> saved = r.world.saveState();
    Rig again;
    WorldOptions options;
    options.state = &saved, options.resume = true;
    CHECK(again.load(level, options) && again.world.stateProblem().empty());
    again.steps(3), again.take();
    EncounterBoard other;
    CHECK(other.orders(again.world, "gate")->stage == "back" && again.count(Type::ScriptCall, "beaten") == 0);
}

TEST(group_first_stage_and_expression) {
    Rig r;
    CHECK(r.load(man("a") + manager("initialCombatStage = 1; combatStages = { num = 2; item[0] = { name = \"x\"; } item[1] = { name = \"y\"; } }") + relay("alone") + relay("many") +
                 entity("ask", "idTarget_GroupExpression", "groupName = \"gate\"; expressions = { num = 2; item[0] = " + condition("GROUP_MEMBERS_ALIVE", "LESS_THAN_EQUAL", 1, "alone") +
                                                               " item[1] = " + condition("GROUP_MEMBERS_ALIVE", "GREATER_THAN", 1, "many") + " }")));
    r.world.spawnPlayer();
    r.steps(2), r.take();
    EncounterBoard board;
    CHECK(board.orders(r.world, "gate")->stage == "y");
    CHECK(r.count(Type::ScriptCall) == 0);
    r.world.activateByName("ask", kNoEntity), r.steps(2);
    r.world.activateByName("ask", kNoEntity), r.steps(2), r.take();
    CHECK(r.count(Type::ScriptCall, "alone") == 2 && r.count(Type::ScriptCall, "many") == 0);
}

// The second wave wants two, but one of its doors was busy: the way on would stay shut.
TEST(who_is_missing_from_a_wave_comes_later) {
    const auto level = [](const char* wave) {
        return man("a") + man("b") + relay("door") + relay("open") + entity("wave", "idTarget_Count_Random", std::string("repeat = true; targets = { num = 1; item[0] = \"door\"; } ") + wave) +
               manager("triggers = { num = 2; item[0] = " + condition("GROUP_MEMBERS_DEAD", "GREATER_THAN_EQUAL", 1, "wave") + " item[1] = " + condition("GROUP_MEMBERS_DEAD", "GREATER_THAN_EQUAL", 3, "open") + " }");
    };
    Rig r;
    CHECK(r.load(level("numToActivate = 2;")));
    r.world.spawnPlayer();
    r.world.damage(r.world.find("a")->id, 1000, r.world.player());
    r.steps(60 * 20), r.take();
    CHECK(r.count(Type::ScriptCall, "door") == 1);  // the wave itself; somebody is still there
    r.world.damage(r.world.find("b")->id, 1000, r.world.player());
    r.steps(60 * 6), r.take();
    CHECK(r.count(Type::ScriptCall, "door") == 0);
    r.steps(60 * 4), r.take();
    CHECK(r.count(Type::ScriptCall, "door") == 1 && r.count(Type::ScriptCall, "open") == 0);
    // A wave that was never meant to be enough: something else comes first.
    Rig s;
    CHECK(s.load(level("numToActivate = 1;")));
    s.world.spawnPlayer();
    for (const char* n : {"a", "b"}) s.world.damage(s.world.find(n)->id, 1000, s.world.player());
    s.steps(60 * 30), s.take();
    CHECK(s.count(Type::ScriptCall, "door") == 1);
}

// The flames go out once three are dead, but two of them come only by a trigger that another one has to wake, and that
// one can be passed by.
TEST(the_hidden_rest_of_a_group_comes_even_if_its_trigger_sleeps) {
    const auto level = [](const char* first) {
        std::string hidden;
        for (const char* n : {"c", "d"}) hidden += entity(n, "idAI2", at(200, 0, 0) + "hide = true; aiEditable = { groupName = \"gate\"; }");
        return man("a") + man("b") + hidden + relay("open") + entity("show", "idTarget_Show", "targets = { num = 2; item[0] = \"c\"; item[1] = \"d\"; }") +
               entity("between", "idTarget_Count", "count = 1; targets = { num = 1; item[0] = \"show\"; }") +
               entity("sleeper", "idTrigger", std::string("targets = { num = 1; item[0] = \"between\"; } ") + first) +
               manager("triggers = { num = 1; item[0] = " + condition("GROUP_MEMBERS_DEAD", "GREATER_THAN_EQUAL", 3, "open") + " }");
    };
    Rig r;
    CHECK(r.load(level("triggerFirst = true;")));
    r.world.spawnPlayer();
    r.steps(60 * 40);
    CHECK(r.world.find("c")->hidden);  // nobody has died yet
    r.world.damage(r.world.find("a")->id, 1000, r.world.player());
    r.steps(60 * 40);
    CHECK(r.world.find("c")->hidden);  // somebody is still about
    r.world.damage(r.world.find("b")->id, 1000, r.world.player());
    r.steps(60 * 15);
    CHECK(r.world.find("c")->hidden);
    r.steps(60 * 8), r.take();
    CHECK(!r.world.find("c")->hidden && !r.world.find("d")->hidden && r.count(Type::ScriptCall, "open") == 0);
    r.world.damage(r.world.find("c")->id, 1000, r.world.player());
    r.steps(2), r.take();
    CHECK(r.count(Type::ScriptCall, "open") == 1);
    // Woken, but he leapt over it: that takes longer.
    Rig l;
    CHECK(l.load(level("triggerFirst = true;")));
    l.world.spawnPlayer();
    l.world.activateByName("sleeper", l.world.player());
    for (const char* n : {"a", "b"}) l.world.damage(l.world.find(n)->id, 1000, l.world.player());
    l.steps(60 * 50);
    CHECK(l.world.find("c")->hidden);
    l.steps(60 * 15);
    CHECK(!l.world.find("c")->hidden && !l.world.find("d")->hidden);
    // One that is awake can be walked into: nothing comes by itself.
    Rig s;
    CHECK(s.load(level("")));
    s.world.spawnPlayer();
    for (const char* n : {"a", "b"}) s.world.damage(s.world.find(n)->id, 1000, s.world.player());
    s.steps(60 * 100);
    CHECK(s.world.find("c")->hidden);
}
