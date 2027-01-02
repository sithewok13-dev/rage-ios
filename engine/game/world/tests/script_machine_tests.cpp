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

// Whoever kicks a door in needs no key.
TEST(a_script_has_a_locked_door_kicked_in) {
    Rig r;
    useLevelScript(r.world, "void push( entity activatedEntity, entity activator ) { $door.open( $player1 ); }\nvoid kick( entity activatedEntity, entity activator ) { $door.kickOpen( $player1, 1.0 ); }\n");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("door", "idDoor_Parametric", at(100, 0, 0) + "locked = true; playerUsable = false; close_time = 0; kick_open_sound = \"thud\";") + relay("pushes", "push") + relay("kicks", "kick")));
    const auto door = [&] { return doorOf(r.world.find("door")); };
    r.world.activateByName("pushes", kNoEntity);
    r.steps(60);
    CHECK(door()->locked() && door()->state() == DoorLogic::State::Closed);
    r.world.activateByName("kicks", kNoEntity);
    r.steps(60);
    CHECK(!door()->locked() && door()->state() == DoorLogic::State::Open);
    CHECK(scriptComplaints(r.world).empty());
}

// To and fro about where it was, with whatever hangs on it, and on from there in a saved game. Nobody waits for the end.
TEST(a_script_has_a_balloon_bob) {
    const std::string script = "void main() { $across.bob( 1, 0, '100 0 0' ); $balloon.bob( 2, 0, '0 0 10' ); sys.waitFor( $across ); $told.move( DIR_UP, 5 ); }";
    const std::string level = entity("world", "idWorldspawn", "") + entity("across", "idMover", at(50, 0, 0)) + entity("balloon", "idMover", at(50, 0, 200) + "bindInfo = { bindParent = \"across\"; }") + entity("told", "idMover", at(0, 0, 0));
    Rig r;
    useLevelScript(r.world, script);
    CHECK(r.load(level));
    float least = 1e9f, most = -1e9f;
    for (int i = 0; i < 400; ++i) r.steps(1), least = std::min(least, r.world.find("across")->origin.x), most = std::max(most, r.world.find("across")->origin.x);
    CHECK_NEAR(least, -50, 1);
    CHECK_NEAR(most, 150, 1);
    CHECK_NEAR(r.world.find("told")->origin.z, 5, 0.1);
    CHECK_NEAR(r.world.find("balloon")->origin.x, r.world.find("across")->origin.x, 0.01);
    CHECK(std::fabs(r.world.find("balloon")->origin.z - 200) <= 10.01f && scriptComplaints(r.world).empty());
    Rig s;
    useLevelScript(s.world, script);
    WorldOptions o;
    const std::vector<uint8_t> bytes = r.world.saveState();
    o.state = &bytes, o.resume = true;
    CHECK(s.load(level, o));
    r.steps(50), s.steps(50);
    CHECK_NEAR(r.world.find("balloon")->origin.x, s.world.find("balloon")->origin.x, 0.01);
    CHECK_NEAR(r.world.find("balloon")->origin.z, s.world.find("balloon")->origin.z, 0.01);
}

TEST(what_is_sent_along_a_path_again_begins_where_it_began) {
    Rig r;
    useLevelScript(r.world, "void main() { while ( 1 ) { $dust.time( 1 ); $dust.startSpline( $path ); sys.waitFor( $dust ); sys.wait( 0.5 ); } }");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("dust", "idMover", at(10, 0, 0)) + entity("path", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 0; y = 0; z = 0; } item[1] = { x = 300; y = 0; z = 0; } }")));
    float least = 1e9f, most = -1e9f;
    int starts = 0;
    float before = 0;
    for (int i = 0; i < 600; ++i) {
        r.steps(1);
        const float x = r.world.find("dust")->origin.x;
        starts += x < before - 100, before = x;
        least = std::min(least, x), most = std::max(most, x);
    }
    CHECK(starts >= 4);
    CHECK_NEAR(least, 10, 0.5);
    CHECK_NEAR(most, 310, 0.5);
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

TEST(the_distillery_works_again_after_a_jug_was_taken_early) {
    for (const bool inside : {false, true}) {
        Rig r;
        useLevelScript(r.world,
                       "float distMachineState = 2; float filled = 0;\n"
                       "object distillery_machine {\n boolean use( entity actor, float usableState );\n};\n"
                       "boolean distillery_machine::use( entity actor, float usableState ) { if ( distMachineState == 0 ) { filled = 1; } return true; }\n");
        CHECK(r.load(entity("world", "idWorldspawn", "") + entity("holder", "idMover", at(0, 0, 0) + "scriptObject = { type = \"distillery_machine\"; }") +
                     (inside ? entity("jug", "idProp_Moveable", at(0, 0, 0) + "inventoryDecl = \"inventory/jobitems/fullbottle\";") : "")));
        r.steps(2);
        CHECK(scriptGlobal(r.world, "distMachineState").number == 2);
        r.world.use(r.world.find("holder")->id, kNoEntity);
        r.steps(2);
        CHECK((scriptGlobal(r.world, "filled").number == 1) == !inside);
    }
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

TEST(a_script_waits_for_the_player_and_knows_where_they_are) {
    Rig r;
    useLevelScript(r.world,
                   "float seen; float angle; float way; float came;\n"
                   "object watch { void init(); void onTrigger( entity activator ); entity who; };\n"
                   "void watch::init() { while( 1 ) { sys.waitForFlags( AIEVENT_PLAYER_INTERACTION ); who = getLastAIEventOriginator(); came = came + 1; } }\n"
                   "void watch::onTrigger( entity activator ) { seen = self.isEntityVisible( $player1 ); angle = angleTo( $player1 ); way = self.shouldTurnTo( $player1, 0.5, 0.5, 60 ); }\n");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("guard", "idAI2", at(1000, 0, 0) + "health = 100; scriptObject = { type = \"watch\"; }")));
    r.world.spawnPlayer();
    const auto stand = [&](Vec3 p) { r.world.setTransform(r.world.player(), p, Axis()), r.steps(3); };
    const auto value = [&](const char* n) { return scriptGlobal(r.world, n).asNumber(); };
    stand({0, 0, 0});
    CHECK(value("came") == 0);
    stand({1000, 300, 0});
    const double before = value("came");
    CHECK(before > 0 && before < 5);  // once a step at most
    const auto look = [&] { r.world.activateByName("guard", kNoEntity), r.steps(2); };
    look();
    CHECK(std::fabs(value("angle") - 90) < 0.01 && value("way") == 1);
    stand({1300, 0, 0}), look();
    CHECK(value("angle") == 0 && value("seen") == 1);
    stand({1000, -300, 0}), look();
    CHECK(std::fabs(value("angle") - 270) < 0.01 && value("way") == 0);
    stand({700, -10, 0}), look();
    CHECK(value("seen") == 0 && value("way") == 2);
    r.world.get(r.world.find("guard")->id)->actor->yaw = kPi;  // he has turned round on the spot
    look();
    CHECK(value("seen") == 1);
    CHECK(scriptComplaints(r.world).empty());
}

TEST(a_script_counts_vehicles_where_it_needs_the_room) {
    Rig r;
    float n = -1;
    useLevelScript(r.world, "float n;\nvoid look( entity activatedEntity, entity activator ) { n = $room.numVehiclesInVolume(); }");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("room", "idVolume", at(500, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }") + entity("asks", "idTarget_Count", "repeat = true; " + calls("look"))));
    const auto ask = [&] { return r.world.activateByName("asks", kNoEntity), r.steps(2), n = scriptGlobal(r.world, "n").asNumber(); };
    CHECK(ask() == 0);
    Vec3 car{500, 60, 20};
    r.world.setVehicles([&] { return std::vector<Vec3>{car}; });
    CHECK(ask() == 1);
    car.x = 900;
    CHECK(ask() == 0 && scriptComplaints(r.world).empty());
}

TEST(of_some_levels_only_parts_of_the_script_are_run) {
    Rig r;
    useLevelScript(r.world,
                   "float n;\nobject gate { entity clip; void onTrigger( entity activator ); };\nobject other { void onTrigger( entity activator ); };\n"
                   "void gate::onTrigger( entity activator ) { clip.hide(); n = n + 1; }\nvoid other::onTrigger( entity activator ) { n = n + 100; }\nvoid main() { n = 1000; }\n",
                   {"gate"});
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("clip", "idDynamicEntity", "") + entity("a", "idMover", "scriptObject = { type = \"gate\"; clip = \"clip\"; }") + entity("b", "idMover", "scriptObject = { type = \"other\"; }")));
    r.steps(2);
    r.world.activateByName("a", kNoEntity), r.world.activateByName("b", kNoEntity);
    r.steps(3);
    CHECK(scriptGlobal(r.world, "n").asNumber() == 1 && !r.world.find("clip")->present());
}

TEST(what_a_part_of_a_script_begins_with_is_run_if_asked_for) {
    for (const bool asked : {false, true}) {
        Rig r;
        useLevelScript(r.world, "float n;\nvoid calm() { n = n + 1; }\nvoid main() { calm(); }\n", asked ? std::vector<std::string>{"calm", "main"} : std::vector<std::string>{"calm"});
        CHECK(r.load(entity("world", "idWorldspawn", "") + entity("again", "idTarget_Count", "call = \"calm\";")));
        r.steps(3);
        CHECK(scriptGlobal(r.world, "n").asNumber() == (asked ? 1 : 0));
        r.world.activateByName("again", kNoEntity), r.steps(3);
        CHECK(scriptGlobal(r.world, "n").asNumber() == (asked ? 2 : 1));
    }
}

TEST(arriving_opens_a_gate_but_never_closes_it) {
    Rig r;
    useLevelScript(r.world, "object gate { boolean doorIsClosed; void onTrigger( entity activator ); };\nvoid gate::onTrigger( entity activator ) { doorIsClosed = !doorIsClosed; }\n");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("a", "idMover", "scriptObject = { type = \"gate\"; doorIsClosed = \"1\"; }") + entity("relay", "idTarget_Count", "repeat = true; count = 1; targets = { num = 1; item[0] = \"a\"; }") +
                 entity("back", "idPlayerStart", "targets = { num = 1; item[0] = \"relay\"; }")));
    const EntityId gate = r.world.find("a")->id;
    const auto closed = [&] { return scriptMember(r.world, gate, "doorIsClosed").truth(); };
    r.steps(2);
    CHECK(closed());
    r.world.spawnPlayer("back"), r.steps(3);
    CHECK(!closed());
    r.world.spawnPlayer("back"), r.steps(3);
    CHECK(!closed());
    r.world.activateByName("relay", kNoEntity), r.steps(3);
    CHECK(closed());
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

TEST(what_waits_for_somebody_who_is_gone_does_not_keep_the_level_busy) {
    Rig r;
    useLevelScript(r.world, "float n; boolean more = true; void search( entity a, entity b ) { while ( more ) { n = n + 1; $guard.action_StartAnim( \"look\", true, true ); } n = -1; }\nvoid enough( entity a, entity b ) { more = false; }\n");
    CHECK(r.load(entity("world", "idWorldspawn", "") + relay("one", "search") + relay("two", "enough")));
    r.world.activateByName("one", kNoEntity);
    r.steps(3);
    const double once = scriptGlobal(r.world, "n").number;
    CHECK(once > 100);
    r.steps(120);
    CHECK(scriptGlobal(r.world, "n").number < 7 * once);
    r.world.activateByName("two", kNoEntity);
    r.steps(40);
    CHECK(scriptGlobal(r.world, "n").number == -1);
}

TEST(what_a_job_brings_while_nobody_is_there_has_its_object) {
    const std::string script = "object charge { float ready; void init(); boolean use( entity actor, float state ); };\n"
                               "void charge::init() { ready = 1; }\nboolean charge::use( entity actor, float state ) { ready = 2; return true; }\n";
    const std::string level = entity("world", "idWorldspawn", "") + entity("here", "idMover", "scriptObject = { type = \"charge\"; }") +
                              "entity { layers { \"lay/later\" } entityDef later { class = \"idMover\"; edit = { scriptObject = { type = \"charge\"; } } } }\n";
    Rig r;
    useLevelScript(r.world, script, {});
    WorldOptions o;
    o.layers = std::vector<std::string>{};
    CHECK(r.load(level, o));
    r.world.spawnPlayer(), r.steps(30);
    r.world.use(r.world.find("here")->id, r.world.player()), r.steps(3);
    const std::vector<uint8_t> bytes = r.world.saveState();
    Rig s;
    useLevelScript(s.world, script, {});
    o.state = &bytes, o.layers = std::vector<std::string>{"lay/later"};
    CHECK(s.load(level, o));
    s.world.spawnPlayer(), s.steps(3);
    CHECK(s.world.stateProblem().empty() && scriptMember(s.world, s.world.find("here")->id, "ready").number == 2);
    const EntityId later = s.world.find("later")->id;
    CHECK(scriptMember(s.world, later, "ready").number == 1 && s.world.promptOf(*s.world.get(later)));
}

TEST(a_level_saved_without_a_script_gets_its_parts) {
    const std::string level = entity("world", "idWorldspawn", "") + entity("gate", "idMover", "scriptObject = { type = \"gate\"; shut = \"1\"; }") + entity("crate", "idDynamicEntity", "");
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer(), r.steps(30);
    r.world.find("crate")->hidden = true;
    const std::vector<uint8_t> bytes = r.world.saveState();
    Rig s;
    useLevelScript(s.world, "object gate { float shut; void onTrigger( entity a ); };\nvoid gate::onTrigger( entity a ) { shut = 0; }\n", {"gate"});
    WorldOptions o;
    o.state = &bytes, o.resume = true;
    CHECK(s.load(level, o));
    CHECK(s.world.stateProblem().empty() && s.world.find("crate")->hidden);
    const EntityId gate = s.world.find("gate")->id;
    CHECK(scriptMember(s.world, gate, "shut").truth());
    s.world.activateByName("gate", s.world.player()), s.steps(3);
    CHECK(!scriptMember(s.world, gate, "shut").truth());
}

// Where the levels for two are scripted, one object has all that another has, and some of it in its own way.
TEST(an_object_made_from_another_has_what_that_has) {
    const std::string script =
        "object counts {\n float n;\n void init(); void add( float by ); void tell(); };\n"
        "void counts::init() { n = 2; }\nvoid counts::add( float by ) { n = n + by; tell(); }\nvoid counts::tell() { sys.trigger( $plain ); }\n"
        "object more : counts {\n float m;\n void tell(); };\n"
        "void more::tell() { if ( n == 5 ) { sys.trigger( $own ); } }\n";
    ScriptProgram with, without;
    with.read(script, true), without.read(script);
    const int base = with.object("counts"), made = with.object("more");
    CHECK(base >= 0 && made >= 0 && with.is(made, base) && with.is(made, made) && !with.is(base, made));
    CHECK(with.objects()[size_t(made)].members.size() == 2 && with.objects()[size_t(made)].members[0].name == "n");
    CHECK(with.method(made, "add") == with.method(base, "add") && with.method(made, "tell") != with.method(base, "tell"));
    CHECK(with.overridden(with.method(base, "tell"), made) == with.method(made, "tell") && with.overridden(with.method(base, "add"), made) == with.method(base, "add"));
    // The levels of the story are read as ever.
    const int alone = without.object("more");
    CHECK(alone >= 0 && without.method(alone, "add") < 0 && without.objects()[size_t(alone)].members.size() == 1);
}
