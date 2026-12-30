#include <algorithm>

#include "engine/game/play/openers.h"
#include "engine/game/world/entities_regime.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;

namespace {

using test::at;
using test::entity;
using test::kBox;
using test::targets;

}  // namespace

TEST(the_functions_that_open_doors_are_found) {
    Openers o;
    o.read("float x = 1;\n// $door.open( $player1 );\nvoid Let_In( entity a, entity b ) {\n  if ( x ) { $Door.open( $player1 ); }\n  sys.trigger( $lamp, $player1 ); /* $gate.open() */ $hatch.openness( 1 );\n}\n"
           "void shut( entity a, entity b ) { $door.close( $player1 ); }\nvoid thing::init() { $well.open( $player1 ); }\n");
    CHECK(o.functions().size() == 2 && o.functions().at("door") == std::vector<std::string>{"let_in"} && o.functions().count("lamp"));
    o.read("{ } } $x.open( void {");  // nonsense
    CHECK(o.functions().empty());
}

TEST(what_an_object_does_by_its_own_functions_counts_for_who_uses_it) {
    Openers o;
    o.read("boolean Wheel::use( entity a, float b ) { work(); }\nvoid wheel::onTrigger( entity a ) { self.work(); }\nvoid wheel::work() { thread lift(); }\n"
           "void wheel::lift() { $gate.moveTo( $up ); work(); }\nvoid wheel::init() { reset(); }\nvoid wheel::reset() { $lid.hide(); }\nvoid lamp::use() { lift(); }\n");
    CHECK(o.functions().size() == 1 && o.functions().count("gate"));
    std::vector<std::string> by = o.functions().at("gate");
    std::sort(by.begin(), by.end());
    CHECK((by == std::vector<std::string>{"wheel::ontrigger", "wheel::use"}));
}

TEST(a_lift_that_only_a_script_knows_is_found_with_its_height) {
    Openers o;
    o.read("void pump::onTrigger( entity a ) { if( up ) { self.move( DIR_DOWN, 176 ); } else { self.move( DIR_UP, 176 ); } }\nvoid lid::onTrigger( entity a ) { self.move( DIR_UP, 40 ); }\n"
           "void odd::onTrigger( entity a ) { self.move( DIR_UP, 40 ); self.move( DIR_DOWN, 20 ); self.move( DIR_UP }\n");
    CHECK(o.lifts().size() == 1 && o.lifts().count("pump") && o.lifts().at("pump") == 176);
}

TEST(a_door_may_wait_until_enough_of_a_group_are_dead) {
    test::Rig r;
    const auto one = [](const char* name, int x) { return entity(name, "idAI2", at(x, 0, 0) + "health = 10; aiEditable = { groupName = \"Yard\"; }"); };
    CHECK(r.load(entity("door", "idDoor_Animated", at(1000, 0, 0) + "locked = true; playerUsable = false;") + one("a", 100) + one("b", 200) + one("c", 300) +
                 entity("orders", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"yard\"; triggers = { num = 2;"
                        " item[0] = { value = 2; op = \"TRIGGEROP_GREATER_THAN_EQUAL\"; type = \"GROUP_MEMBERS_DEAD\"; target = \"door\"; }"
                        " item[1] = { value = 1; op = \"TRIGGEROP_GREATER_THAN_EQUAL\"; type = \"NUM_IN_COMBAT\"; target = \"door\"; } } } }")));
    r.steps(2);
    const Openers o;
    const auto next = [&] {
        const Entity* e = r.world.get(o.find(r.world, *r.world.find("door"), {}));
        return e ? e->name : std::string();
    };
    CHECK(next() == "a");
    r.world.damage(r.world.find("a")->id, 100, kNoEntity);
    r.steps(2);
    CHECK(next() == "b");
    r.world.damage(r.world.find("b")->id, 100, kNoEntity);
    r.steps(2);
    CHECK(next().empty());
}

// The same said the other way round, by how many are left, and by what belongs to one stage of the fight.
TEST(a_door_may_wait_until_only_so_many_of_a_group_are_left) {
    test::Rig r;
    const auto one = [](const char* name, int x) { return entity(name, "idAI2", at(x, 0, 0) + "health = 10; aiEditable = { groupName = \"yard\"; }"); };
    const auto door = [](const char* name) { return entity(name, "idDoor_Animated", at(1000, 0, 0) + "locked = true; playerUsable = false;"); };
    CHECK(r.load(door("few") + door("one_left") + door("many") + door("staged") + one("a", 100) + one("b", 200) + one("c", 300) +
                 entity("orders", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"yard\"; triggers = { num = 3;"
                        " item[0] = { value = 2; op = \"TRIGGEROP_LESS_THAN\"; type = \"GROUP_MEMBERS_ALIVE\"; target = \"few\"; }"
                        " item[1] = { value = 1; type = \"GROUP_MEMBERS_ALIVE\"; target = \"one_left\"; }"
                        " item[2] = { value = 1; op = \"TRIGGEROP_GREATER_THAN\"; type = \"GROUP_MEMBERS_ALIVE\"; target = \"many\"; } }"
                        " combatStages = { num = 1; item[0] = { name = \"first\"; stageTriggers = { num = 1;"
                        " item[0] = { value = 1; op = \"TRIGGEROP_GREATER_THAN_EQUAL\"; type = \"GROUP_MEMBERS_DEAD\"; target = \"staged\"; } } } } } }")));
    r.steps(2);
    const Openers o;
    const auto next = [&](const char* door) {
        const Entity* e = r.world.get(o.find(r.world, *r.world.find(door), {}));
        return e ? e->name : std::string();
    };
    CHECK(next("few") == "a" && next("one_left") == "a" && next("staged") == "a" && next("many").empty());
    r.world.damage(r.world.find("a")->id, 100, kNoEntity);
    r.steps(2);
    CHECK(next("few") == "b" && next("one_left") == "b" && next("staged").empty());
    r.world.damage(r.world.find("b")->id, 100, kNoEntity);
    r.steps(2);
    CHECK(next("few").empty() && next("one_left").empty());
}

TEST(those_yet_to_come_are_brought_by_what_makes_them) {
    // The waves of a hall: a console brings the first ones, and once two are dead the next door is open.
    test::Rig r;
    CHECK(r.load(entity("done", "idTarget_Count", at(1000, 0, 0)) + entity("maker", "idTarget_Spawn", at(100, 0, 0) + "spawnEditable = { spawnAt = \"place\"; groupName = \"wave\"; }") + entity("place", "idInfo", at(100, 0, 0)) +
                 entity("one", "idInfo", at(200, 0, 0) + "spawner = \"maker\";") + entity("start", "idTarget_Count", at(300, 0, 0) + targets({"one"})) +
                 entity("console", "idGuiEntity", at(900, 200, 0) + "initialState = \"INIT_STATE_READY\"; usable = true; target = \"start\";") +
                 entity("orders", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"Wave\"; triggers = { num = 1; item[0] = { value = 2; op = \"TRIGGEROP_GREATER_THAN_EQUAL\"; type = \"GROUP_MEMBERS_DEAD\"; target = \"done\"; } } } }")));
    r.steps(2);
    const Entity* e = r.world.get(Openers().find(r.world, *r.world.find("done"), {}));
    CHECK(e && e->name == "console");
}

TEST(a_screen_that_is_off_leads_to_what_switches_it_on) {
    test::Rig r;
    CHECK(r.load(entity("last", "idGuiEntity", at(900, 200, 0) + "initialState = \"INIT_STATE_STANDBY\"; usable = true; target = \"x\";") + entity("goes", "idTarget_Count", at(0, 0, 0) + "call = \"power_on\";") +
                 entity("off", "idTarget_Count", at(0, 0, 0) + "call = \"power_off\";") + entity("first", "idGuiEntity", at(300, 0, 0) + "initialState = \"INIT_STATE_READY\"; usable = true; target = \"goes\";") +
                 entity("never", "idGuiEntity", at(100, 0, 0) + "initialState = \"INIT_STATE_READY\"; usable = true; target = \"off\";")));
    r.steps(2);
    Openers o;
    o.read("void power_on( entity a, entity b ) { $last.enableInteract( true ); }\nvoid power_off( entity a, entity b ) { $last.enableInteract( false ); }\n");
    CHECK(o.functions().at("last") == std::vector<std::string>{"power_on"});
    CHECK(o.find(r.world, *r.world.find("last"), {}) == r.world.find("first")->id);
}

TEST(the_way_to_a_door_leads_to_whoever_opens_it) {
    // The door opens by a trigger that waits until a guard is dead, who only comes when another trigger is touched.
    test::Rig r;
    const std::string touch = kBox + "triggerFirst = true;\n";
    CHECK(r.load(entity("door", "idDoor_Animated", at(1000, 0, 0) + "locked = true; playerUsable = false;") + entity("last", "idTrigger", at(900, 0, 0) + touch + "call = \"let_in\";") +
                 entity("count", "idTarget_Count", at(0, 0, 0) + targets({"last"})) + entity("guard", "idAI2", at(500, 0, 0) + "health = 10; startHidden = true; aiEditable = { death = { trigger = \"count\"; } }") +
                 entity("show", "idTarget_Show", at(0, 0, 0) + targets({"guard"})) + entity("first", "idTrigger", at(-900, 0, 0) + kBox + targets({"show"})) + entity("lonely", "idDoor_Animated", at(0, 900, 0) + "locked = true;")));
    r.steps(2);
    Openers o;
    o.read("void let_in( entity a, entity b ) { $door.open( $player1 ); }");
    const auto next = [&](const char* door) {
        const Entity* e = r.world.get(o.find(r.world, *r.world.find(door), {}));
        return e ? e->name : std::string();
    };
    CHECK(next("lonely").empty());
    r.world.setHidden(r.world.find("guard")->id, true);
    CHECK(next("door") == "first");
    r.world.setHidden(r.world.find("guard")->id, false);
    CHECK(next("door") == "guard");
    r.world.damage(r.world.find("guard")->id, 100, kNoEntity);
    r.steps(2);
    CHECK(next("door") == "last");
}

TEST(the_way_to_a_gate_leads_to_the_lever_of_a_script) {
    struct Lever : EntityLogic {
        const char* prompt(World&, const Entity&) override { return "Use"; }
    };
    test::Rig r;
    r.world.registerScript("gate_lever", [] { return std::make_unique<Lever>(); });
    CHECK(r.load(entity("gate", "idMover", at(1000, 0, 0)) + entity("other", "idMover", at(1000, 500, 0)) +
                 entity("lever", "idMover", at(300, 0, 0) + "scriptObject = { type = \"gate_lever\"; bDisabled = \"0\"; fm_gate = \"Gate\"; }") +
                 // This one only gets the lever ready.
                 entity("ready", "idTrigger", at(10, 0, 0) + kBox + targets({"lever"}))));
    r.steps(2);
    const Openers o;
    CHECK(o.find(r.world, *r.world.find("gate"), {}) == r.world.find("lever")->id);
    CHECK(o.find(r.world, *r.world.find("other"), {}) == kNoEntity);
}

TEST(a_dead_lever_leads_to_the_breaker_that_powers_it) {
    struct Lever : EntityLogic {
        const char* prompt(World&, const Entity& self) override { return self.fields.boolean("scriptObject.enabled") && !used ? "Use" : nullptr; }
        void use(World&, Entity&, EntityId) override { used = true; }
        bool used = false;
    };
    test::Rig r;
    for (const char* type : {"gate_switch", "breaker"}) r.world.registerScript(type, [] { return std::make_unique<Lever>(); });
    CHECK(r.load(entity("gate", "idMover", at(1000, 0, 0)) + entity("gate_goes", "idTarget_Count", at(0, 0, 0) + "call = \"open_gate\";") + entity("power", "idTarget_Count", at(0, 0, 0) + targets({"lever"})) +
                 entity("lever", "idMover", at(300, 0, 0) + "scriptObject = { type = \"gate_switch\"; enabled = \"0\"; }") +
                 entity("breaker_1", "idMover", at(-900, 0, 0) + "scriptObject = { type = \"breaker\"; enabled = \"1\"; }")));
    r.steps(2);
    Openers o;
    o.read("void open_gate( entity a, entity b ) { $gate.moveTo( $there ); }\nboolean Gate_Switch::use( entity a, float b ) { sys.trigger ( $gate_goes, self ); }\n"
           "boolean breaker::use ( entity a, float b ) { sys.trigger ( $power, a ); }\nvoid breaker::init() { $gate.hide(); }");
    CHECK(o.find(r.world, *r.world.find("gate"), {}) == r.world.find("breaker_1")->id);
}

// What has to be shot, or taken, or looked at from the right place, opens things as well as a switch does.
TEST(not_only_switches_open_things) {
    test::Rig r;
    CHECK(r.load(entity("wall", "idDynamicEntity", at(500, 0, 0)) + entity("gone", "idTarget_Hide", targets({"wall"})) + entity("tank", "idProp_Breakable", at(100, 0, 0) + "health = 5;" + targets({"gone"})) +
                 entity("rubble", "idDynamicEntity", at(500, 500, 0)) + entity("away", "idTarget_Hide", targets({"rubble"})) + entity("launcher", "idProp_Moveable", at(200, 0, 0) + "inventoryDecl = \"weapon/a\";" + targets({"away"})) +
                 entity("gate", "idDynamicEntity", at(900, 0, 0)) + entity("falls", "idTarget_Hide", targets({"gate"})) + entity("spot", "idTrigger_Facing", at(300, 0, 0) + kBox + "facingTarget = \"gate\";" + targets({"falls"}))));
    r.steps(2);
    const Openers o;
    const auto by = [&](const char* name) {
        const Entity* e = r.world.get(o.find(r.world, *r.world.find(name), {}));
        return e ? e->name : std::string();
    };
    CHECK(by("wall") == "tank" && by("rubble") == "launcher" && by("gate") == "spot");
    r.world.setHidden(r.world.find("tank")->id, true);
    CHECK(by("wall").empty());
}

TEST(a_gate_in_the_open_is_opened_at_its_console) {
    test::Rig r;
    r.world.registerScript("big_gate", [] { return std::make_unique<EntityLogic>(); });
    CHECK(r.load(entity("clip", "idDynamicEntity", at(1000, 0, 0)) + entity("gate", "idMover", at(1000, 0, 0) + "scriptObject = { type = \"big_gate\"; pclip = \"clip\"; }") +
                 entity("relay", "idTarget_Count", at(900, 0, 0) + targets({"gate"})) + entity("console", "idGuiEntity", at(900, 200, 0) + "initialState = \"INIT_STATE_READY\"; usable = true; target = \"relay\";")));
    r.steps(2);
    const Entity* e = r.world.get(Openers().find(r.world, *r.world.find("clip"), {}));
    CHECK(e && e->name == "console");
}

TEST(what_an_object_does_when_it_is_used_may_take_several_steps) {
    struct Lever : EntityLogic {
        const char* prompt(World&, const Entity&) override { return "Use"; }
    };
    test::Rig r;
    r.world.registerScript("valve_wheel", [] { return std::make_unique<Lever>(); });
    CHECK(r.load(entity("upper", "idMover", at(1000, 0, 0)) + entity("shown", "idMover", at(1000, 300, 0)) + entity("wheel", "idMover", at(300, 0, 0) + "scriptObject = { type = \"valve_wheel\"; }")));
    r.steps(2);
    Openers o;
    o.read("void valve_wheel::raise() { $upper.moveTo( $there ); lift(); }\nvoid valve_wheel::lift() { raise(); }\nvoid valve_wheel::init() { $shown.moveTo( $there ); }\n"
           "boolean valve_wheel::use( entity a, float b ) { if ( ready ) { thread lift(); } return true; }\n");
    CHECK(o.functions().at("upper") == std::vector<std::string>{"valve_wheel::use"} && !o.functions().count("shown"));
    CHECK(o.find(r.world, *r.world.find("upper"), {}) == r.world.find("wheel")->id);
}

TEST(a_trigger_for_somebody_else_opens_nothing_for_the_player) {
    for (const bool other : {true, false}) {
        test::Rig r;
        CHECK(r.load(entity("door", "idDoor_Animated", at(1000, 0, 0) + "locked = true; playerUsable = false;") +
                     entity("touch", "idTrigger", at(900, 0, 0) + kBox + (other ? "entityCanActivate = \"friend\"; " : "") + "call = \"let_in\";") + entity("friend", "idAI2", at(500, 0, 0) + "health = 10;")));
        r.steps(2);
        Openers o;
        o.read("void let_in( entity a, entity b ) { $door.open( $player1 ); }");
        CHECK(o.find(r.world, *r.world.find("door"), {}) == (other ? kNoEntity : r.world.find("touch")->id));
    }
}

TEST(the_way_through_a_field_leads_to_the_core_that_feeds_it) {
    // Panels of the same net cannot be shot, nor can what only a grenade harms.
    test::Rig r;
    CHECK(r.load(entity("field", "idDynamicEntity", at(1000, 0, 0)) + entity("off", "idTarget_Remove", at(0, 0, 0) + targets({"field"})) + entity("relay", "idTarget_Count", at(0, 0, 0) + targets({"off"})) +
                 entity("panel", "idRegimeTile", at(990, 0, 0) + "damageable = false; " + targets({"relay"})) + entity("hard", "idRegimeTile", at(980, 0, 0) + "damageable = true; nonEMPDamageScale = 0; " + targets({"relay"})) +
                 entity("core", "idRegimeTile", at(300, 0, 0) + "damageable = true; nonEMPDamageScale = 1; maxHealth = 20; powerDownTime = -1; " + targets({"relay"}))));
    r.steps(2);
    const Openers o;
    CHECK(o.find(r.world, *r.world.find("field"), {}) == r.world.find("core")->id);
    tileOf(r.world.find("core"))->setPower(r.world, *r.world.find("core"), false, kNoEntity);
    CHECK(o.find(r.world, *r.world.find("field"), {}) == kNoEntity);
}

TEST(a_core_may_feed_a_field_along_a_whole_corridor) {
    std::string all = entity("field", "idDynamicEntity", at(1000, 0, 0)) + entity("off", "idTarget_Remove", at(0, 0, 0) + targets({"field"})) +
                      entity("core", "idRegimeTile", at(300, 0, 0) + "damageable = true; nonEMPDamageScale = 1; maxHealth = 20; powerDownTime = -1; " + targets({"panel_0"}));
    for (int i = 0; i < 40; ++i) all += entity("panel_" + std::to_string(i), "idRegimeTile", at(i * 10, 0, 0) + "targets = { num = 2; item[0] = \"" + (i < 39 ? "panel_" + std::to_string(i + 1) : std::string("off")) + "\"; item[1] = \"panel_0\"; }");
    test::Rig r;
    CHECK(r.load(all));
    r.steps(2);
    CHECK(Openers().find(r.world, *r.world.find("field"), {}) == r.world.find("core")->id);
}

TEST(a_fence_is_switched_off_by_a_shot_where_its_lever_is_behind_it) {
    test::Rig r;
    CHECK(r.load(entity("fence", "idTrigger_Hurt", at(1000, 0, 0) + kBox) + entity("wire", "idDynamicEntity", at(1000, 0, 0) + "scriptObject = { type = \"toggle\"; trigger_hurt = \"fence\"; }") +
                 entity("lever", "idTrigger", at(1100, 0, 0) + kBox + targets({"wire"})) + entity("box", "idTrigger_TakeDamage", at(1200, 0, 0) + kBox + "damageDef = \"damage/bolt\"; triggerOnce = true; " + targets({"lever"}))));
    r.steps(2);
    const Openers o;
    Entity &lever = *r.world.find("lever"), &box = *r.world.find("box");
    CHECK(o.find(r.world, *r.world.find("fence"), {}) == lever.id);
    CHECK(Openers::isTarget(r.world, box) && Openers::isShot(r.world, box) && !Openers::isTarget(r.world, lever));
    CHECK(o.find(r.world, *r.world.find("fence"), {}, {lever.id}) == box.id);
    CHECK(o.find(r.world, *r.world.find("fence"), {}, {lever.id, box.id}) == kNoEntity);
    box.activatable = false;
    CHECK(o.find(r.world, *r.world.find("fence"), {}, {lever.id}) == kNoEntity);
}

TEST(somebody_with_orders_may_be_the_one_who_opens) {
    test::Rig r;
    CHECK(r.load(entity("door", "idDoor_Animated", at(1000, 0, 0) + "locked = true; playerUsable = false;") + entity("step", "idTrigger", at(300, 0, 0) + kBox + targets({"orders"})) +
                 entity("orders", "idTarget_ActionScript", at(0, 0, 0) + "actionScript = { num = 3; item[0] = { eventName = \"action_Wait\"; parms = { num = 1; item[0] = { type = 2; } } } item[1] = { eventName = \"action_Trigger\"; parms = { num = 1; item[0] = { type = 3; strVal = \"$door\"; } } } item[2] = { eventName = \"action_Trigger\"; } }")));
    r.steps(2);
    CHECK(Openers().find(r.world, *r.world.find("door"), {}) == r.world.find("step")->id);
}

TEST(a_gate_that_one_of_the_enemies_opens_waits_for_those_who_bring_him) {
    // He comes once the guard is dead, and has orders to go to where only his kind sets anything off.
    test::Rig r;
    const std::string go = "actionScript = { num = 1; item[0] = { eventName = \"action_MoveToEntity\"; parms = { num = 1; item[0] = { type = 3; strVal = \"spot\"; } } } }";
    for (const bool there : {true, false}) {
        CHECK(r.load(entity("gate", "idMover", at(1000, 0, 0)) + entity("plate", "idTrigger", at(1000, 100, 0) + kBox + "playerCanActivate = false; aiCanActivate = true;" + targets({"gate"})) +
                     entity("spot", "idInfo", at(1000, there ? 100 : 900, 0)) + entity("orders", "idTarget_ActionScript", at(0, 0, 0) + go + targets({"maker"})) + entity("maker", "idTarget_Spawn", at(1000, 400, 0)) +
                     entity("fallen", "idTarget_Count", at(0, 0, 0) + targets({"maker"})) + entity("guard", "idAI2", at(300, 0, 0) + "aiEditable = { death = { trigger = \"fallen\"; } }")));
        r.steps(2);
        CHECK(Openers().find(r.world, *r.world.find("gate"), {}) == (there ? r.world.find("guard")->id : kNoEntity));
    }
}

TEST(what_puts_a_barrier_there_does_not_take_it_away) {
    test::Rig r;
    CHECK(r.load(entity("bar", "idDynamicEntity", at(1000, 0, 0)) + entity("puts", "idTarget_Show", at(0, 0, 0) + targets({"bar"})) + entity("takes", "idTarget_Hide", at(0, 0, 0) + targets({"bar"})) +
                 entity("behind", "idTrigger", at(900, 0, 0) + kBox + targets({"puts"})) + entity("before", "idTrigger", at(300, 0, 0) + kBox + targets({"takes"}))));
    r.steps(2);
    CHECK(Openers().find(r.world, *r.world.find("bar"), {1000, 0, 0}) == r.world.find("before")->id);
}

TEST(what_blows_up_and_what_is_picked_up_open_things_too) {
    test::Rig r;
    const std::string gas = "explodes = true; health = 20; ";
    CHECK(r.load(entity("rubble", "idDynamicEntity", at(500, 0, 0)) + entity("clear", "idTarget_Hide", targets({"rubble"})) +
                  entity("gas", "idProp_Breakable", at(480, 0, 0) + gas + targets({"clear"})) + entity("vase", "idProp_Breakable", at(100, 0, 0) + "health = 20; ") +
                  entity("wall", "idDynamicEntity", at(900, 0, 0)) + entity("fall", "idTarget_Hide", targets({"wall"})) + entity("gun", "idProp_Moveable", at(300, 0, 0) + "inventoryDecl = \"weapon/pistol\"; " + targets({"fall"})) +
                  entity("stool", "idProp_Moveable", at(200, 0, 0) + targets({"fall"}))));
    World& w = r.world;
    w.spawnPlayer();
    const Openers o;
    CHECK(Openers::isBomb(w, *w.find("gas")) && Openers::isShot(w, *w.find("gas")) && !Openers::isBomb(w, *w.find("vase")));
    CHECK(o.find(w, *w.find("rubble"), {}) == w.find("gas")->id && o.find(w, *w.find("wall"), {}) == w.find("gun")->id);
    CHECK(o.find(w, *w.find("rubble"), {}, {w.find("gas")->id}) == kNoEntity);
    w.activateByName("gas", w.player());
    r.steps(60);
    CHECK(!w.find("gas") || !Openers::isBomb(w, *w.find("gas")));
}

// The door goes when the friend gets there, and he is sent there by a console.
TEST(what_only_a_friend_sets_off_leads_to_what_sends_him_there) {
    for (const bool there : {true, false}) {
        test::Rig r;
        struct Switch : EntityLogic {
            const char* prompt(World&, const Entity&) override { return "Use"; }
        };
        r.world.registerScript("switch", [] { return std::make_unique<Switch>(); });
        const std::string to = there ? "x = 480; y = 0; z = 0;" : "x = -900; y = 0; z = 0;";
        CHECK(r.load(entity("door", "idDynamicEntity", at(500, 0, 0)) + entity("gone", "idTarget_Hide", targets({"door"})) + entity("friend", "idAI2", at(-400, 0, 0)) +
                     entity("plant", "idTrigger", at(470, 0, 0) + kBox + targets({"gone"}) + "entityCanActivate = \"friend\"; playerCanActivate = false; ") +
                     entity("orders", "idTarget_ActionScript", targets({"friend"}) + "actionScript = { num = 1; item[0] = { eventName = \"action_MoveToPoint\"; parms = { num = 1; item[0] = { type = 2; subType = 18; floatVal = { " + to + " } } } } }") +
                     entity("tried", "idTrigger", at(0, 0, 0) + kBox + targets({"orders"}) + "playerCanActivate = false; ") +
                     entity("panel", "idMover", at(-100, 0, 0) + targets({"orders"}) + "scriptObject = { type = \"switch\"; }")));
        World& w = r.world;
        w.spawnPlayer();
        const Openers o;
        CHECK(o.find(w, *w.find("door"), {}) == (there ? w.find("panel")->id : kNoEntity));
    }
}

TEST(things_and_boxes_are_known_by_what_is_in_them) {
    test::Rig r;
    CHECK(r.load(entity("one", "idItem", "inventoryDecl = \"Inventory/Key\";") + entity("box", "idMover", "scriptObject = { type = \"b\"; s_InventoryItem = \"ammo/bolt\"; }") +
                 entity("two", "idItem", "inventoryDecl = \"inventory/key\";") + entity("none", "idItem", "")));
    const Openers o;
    const auto id = [&](const char* name) { return r.world.find(name)->id; };
    CHECK((o.things(r.world, "inventory/KEY") == std::vector<EntityId>{id("one"), id("two")}));
    CHECK((o.boxesWith(r.world, "Ammo/Bolt") == std::vector<EntityId>{id("box")}));
    CHECK(o.things(r.world, "ammo/bolt").empty() && o.things(r.world, "").empty());
}

// By name, in whatever case it is written, and also when much else begins like it.
TEST(a_part_of_the_level_that_something_names_is_not_untouched) {
    test::Rig r;
    CHECK(r.load(entity("Wall_1", "idDynamicEntity", "") + entity("wall_2", "idDynamicEntity", "look = \"wall_2\"; other = \"wall_22\";") +
                 entity("lamp", "idTarget_Count", "deep = { deeper = { by = \"WALL_1\"; } } also = \"wa\"; empty = \"\";")));
    const Openers o;
    CHECK(!o.untouched(r.world, *r.world.find("wall_1")));
    CHECK(o.untouched(r.world, *r.world.find("wall_2")));  // its own name does not count
    CHECK(!o.untouched(r.world, *r.world.find("lamp")));
}
