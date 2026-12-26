// The scripts of levels, with made-up ones.
#include "engine/game/world/game_level.h"
#include "engine/game/world/script_machine.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

std::string calls(const char* function) { return std::string("call = \"") + function + "\";"; }
std::string relay(const char* name, const char* function) { return entity(name, "idTarget_Count", at(0, 0, 0) + calls(function)); }

}  // namespace

TEST(a_script_opens_locks_and_shuts_doors) {
    const std::string script =
        "void let_in( entity activatedEntity, entity activator ) { $door.setLocked( 0 ); $door.open( $player1 ); }\n"
        "void shut( entity activatedEntity, entity activator ) { $door.close( $null ); sys.wait( 3 ); $door.setLocked( 1 ); $door.setPlayerUsable( 0 ); }\n"
        "void wrong( entity activatedEntity, entity activator ) { $box.open( $player1 ); }\n";
    const std::string level = entity("door", "idDoor_Animated", at(100, 0, 0) + "locked = true;") + entity("box", "idMover", at(0, 0, 0)) + relay("in", "let_in") + relay("out", "shut") + relay("odd", "wrong");
    const auto prepare = [&](Rig& r) {
        useLevelScript(r.world, script);
    };
    Rig r;
    prepare(r);
    CHECK(r.load(entity("world", "idWorldspawn", "") + level));
    const auto door = [](Rig& w) { return doorOf(w.world.find("door")); };
    r.steps(2);
    r.world.activateByName("in", kNoEntity);
    r.steps(180);
    CHECK(!door(r)->locked() && door(r)->state() == DoorLogic::State::Open);
    r.world.activateByName("out", kNoEntity);
    r.steps(170);
    CHECK(door(r)->state() == DoorLogic::State::Closed && !door(r)->locked() && door(r)->usable());
    r.steps(15);
    CHECK(door(r)->locked() && !door(r)->usable() && !r.world.promptOf(*r.world.find("door")));
    CHECK(scriptComplaints(r.world).empty());
    r.world.activateByName("odd", kNoEntity);
    r.steps(2);
    CHECK(scriptComplaints(r.world).size() == 1);

    // It stays like that in a saved game.
    Rig s;
    prepare(s);
    WorldOptions o;
    const std::vector<uint8_t> bytes = r.world.saveState();
    o.state = &bytes, o.resume = true;
    CHECK(s.load(entity("world", "idWorldspawn", "") + level, o));
    CHECK(door(s)->locked() && !door(s)->usable());
}

TEST(a_script_sends_a_lift_by_speed_and_by_time) {
    Rig r;
    useLevelScript(r.world,
                   "object lift {\n entity platform; entity top; float state;\n void init(); void onTrigger( entity activator );\n boolean use( entity actor, float usableState ); boolean isCrosshairDisabled( entity actor, float usableState );\n};\n"
                   "void lift::init() { state = 0; }\n"
                   "void lift::onTrigger( entity activator ) { state = 1; platform.setParmsForSpeed( 100, 0, 0 ); platform.moveTo( top ); sys.waitFor( platform ); vector p; p = platform.getWorldOrigin(); state = p_z; "
                   "platform.setParmsForTime( 0.5, 0.1, 0.1 ); platform.move( DIR_DOWN, 50 ); }\n"
                   "boolean lift::use( entity actor, float usableState ) { onTrigger( actor ); return true; }\n"
                   "boolean lift::isCrosshairDisabled( entity actor, float usableState ) { return state != 0; }\n");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("platform", "idMover", at(0, 0, 0)) + entity("top", "idInfo", at(0, 0, 200)) +
                 entity("lever", "idMover", at(40, 0, 60) + "scriptObject = { type = \"lift\"; platform = \"platform\"; top = \"top\"; }")));
    r.steps(2);
    const auto height = [&] { return r.world.find("platform")->origin.z; };
    const EntityId lever = r.world.find("lever")->id;
    CHECK(r.world.promptOf(*r.world.get(lever)) != nullptr);
    r.world.use(lever, kNoEntity);
    r.steps(60);
    CHECK(!r.world.promptOf(*r.world.get(lever)));
    CHECK_NEAR(height(), 100, 5);
    r.steps(64);
    CHECK(height() > 185);
    r.steps(40);
    CHECK_NEAR(height(), 150, 1);
    CHECK_NEAR(scriptMember(r.world, lever, "state").number, 200, 0.5);
    CHECK(scriptComplaints(r.world).empty());
}

TEST(a_script_turns_a_lift_to_where_it_stops) {
    Rig r;
    useLevelScript(r.world, "void down( entity activatedEntity, entity activator ) { $lift.setParmsForTime( 2, 0, 0 ); $lift.moveTo( $below ); sys.wait( 0.5 ); $lift.setParmsForTime( 1, 0, 0 ); $lift.rotateTo( $below.getAngles() ); }\n");
    // The shorter way there is over 180 degrees.
    CHECK(r.load(entity("world", "idWorldspawn", "") + relay("go", "down") + entity("lift", "idMover", at(0, 0, 500) + "spawnOrientation = { mat = { mat[0] = { x = -0.9848; y = 0.1736; } mat[1] = { x = -0.1736; y = -0.9848; } mat[2] = { z = 1; } } }") +
                 entity("below", "idInfo", at(0, 0, 0) + "spawnOrientation = { mat = { mat[0] = { x = -0.9848; y = -0.1736; } mat[1] = { x = 0.1736; y = -0.9848; } mat[2] = { z = 1; } } }")));
    r.steps(2);
    r.world.activateByName("go", kNoEntity);
    r.steps(60);
    const Entity& lift = *r.world.find("lift");
    CHECK(lift.axis.x.x < -0.99f && lift.origin.z > 100);  // on the way
    r.steps(90);
    CHECK(length(lift.axis.x - Vec3{-0.9848f, -0.1736f, 0}) < 0.01f && std::fabs(lift.origin.z) < 1);
    CHECK(scriptComplaints(r.world).empty());
}

TEST(a_script_includes_others) {
    const std::map<std::string, std::string> files = {
        {"maps/game/one/one.script", "// #include \"no.script\"\n#include \"../../../script/jobs/Bridge.script\" // of the bridge\n  #include \"missing.script\"\n#include \"../../../../../outside.script\"\nvoid main() { b = b + 1; }\n"},
        {"script/jobs/bridge.script", "#include \"bridge.script\"\nfloat b;"},
    };
    std::vector<std::string> asked;
    const std::string text = withIncludes("maps/game/one/one.script", [&](const std::string& file, std::string& into) {
        asked.push_back(file);
        const auto it = files.find(file);
        return it != files.end() && (into = it->second, true);
    });
    CHECK(text == "// #include \"no.script\"\nfloat b;\nvoid main() { b = b + 1; }\n");
    CHECK((asked == std::vector<std::string>{"maps/game/one/one.script", "script/jobs/bridge.script", "maps/game/one/missing.script"}));
}

TEST(a_level_saved_with_a_part_of_its_script_goes_on_with_all_of_it) {
    const std::string part = "float n; void go( entity a, entity b ) { n = n + 1; sys.wait( 2 ); }", rest = "object box { float opened; void init(); void onTrigger( entity a ); }; void box::init() { opened = 1; } void box::onTrigger( entity a ) { opened = 2; }\nvoid main() { n = 100; }";
    const std::string level = entity("world", "idWorldspawn", "") + relay("one", "go") + entity("crate", "idDynamicEntity", "scriptObject = { type = \"box\"; }");
    for (const float seconds : {3.0f, 0.5f}) {
        Rig r;
        useLevelScript(r.world, part, {"go"});
        CHECK(r.load(level));
        r.world.spawnPlayer();
        r.world.activateByName("one", r.world.player());
        r.steps(int(seconds * 60));
        r.world.find("crate")->hidden = true;
        const std::vector<uint8_t> bytes = r.world.saveState();
        Rig s;
        useLevelScript(s.world, part + rest);
        WorldOptions o;
        o.state = &bytes, o.resume = true;
        CHECK(s.load(level, o));
        // Only while nothing of it is going on.
        CHECK(s.world.stateProblem().empty() == (seconds > 2) && s.world.find("crate")->hidden == (seconds > 2));
        if (seconds < 2) continue;
        s.steps(5);
        CHECK(scriptGlobal(s.world, "n").number == 100 && scriptMember(s.world, s.world.find("crate")->id, "opened").number == 1);
        s.world.activateByName("crate", s.world.player());
        s.steps(5);
        CHECK(scriptMember(s.world, s.world.find("crate")->id, "opened").number == 2);
    }
}
