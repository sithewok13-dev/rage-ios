#include "engine/game/play/openers.h"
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
