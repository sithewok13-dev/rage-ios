// Functions of a map's script, and the things in the sewers that are used by hand.
#include "engine/game/world/map_script.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

std::string relay(const std::string& name) { return entity(name, "idTarget_Count", "repeat = true; call = \"told_" + name + "\";"); }
int told(Rig& r, const std::string& name) { return r.count(Type::ScriptCall, "told_" + name); }
std::string calls(const std::string& function) { return entity("go", "idTarget_Count", "repeat = true; call = \"" + function + "\";"); }
const std::string kWorld = entity("world", "idWorldspawn", "");

bool loadWith(Rig& r, const std::string& script, const std::string& entities, WorldOptions o = {}) {
    const auto s = MapScript::parse(script);
    CHECK(s->problems().empty());
    for (const std::string& p : s->problems()) std::printf("%s\n", p.c_str());
    installMapScript(r.world, s);
    return r.load(kWorld + entities, std::move(o));
}

}  // namespace

TEST(map_script_runs_main_and_calls) {
    const std::string script = R"(
        /* made up */
        int Level = 0;
        void later( float a );  // only said to exist
        float twice( float a ) { return a * 2; }
        void main() {
            float n;
            n = twice( 3 ) - 1;             // 5
            if ( ( n > 4 ) && ( n < 6 ) ) { sys.trigger( $yes, $player1 ); } else { sys.trigger( $no, $player1 ); }
            if ( n < .5 ) sys.trigger( $no, $player1 );
            else if ( !( n == 5 ) || Level != 0 ) { sys.trigger( $no, $player1 ); }
            else { $gone.remove(); $nobody.remove(); }
            while ( n > 0 ) { n = n - 1; sys.trigger( $count, $player1 ); }
            thread later( -1 );
            sys.trigger( $yes, $player1 );
            $speaker.setSoundShader( @sound( "music/made_up/level_two" ) );
        }
        void later( float a ) { sys.wait( .5 ); if ( a == -1 ) sys.trigger( $late, $player1 ); }
        void open_it( entity self, entity by ) {
            $door.time( .5 ); $door.accelTime( .1 ); $door.decelTime( 0 );
            sys.wait( .25 );
            $door.rotateOnce( '0 -90 0' );
            self.hide();
            if ( by == $player1 ) $late.hide();
        })";
    Rig r;
    CHECK(loadWith(r, script, relay("yes") + relay("no") + relay("count") + relay("late") + entity("gone", "idTarget_Count", "") + entity("speaker", "idSound", "") + entity("door", "idMover", "") + calls("open_it")));
    r.world.spawnPlayer();
    CHECK(!r.world.find("gone") && !r.world.find("speaker"));
    r.steps(20);
    r.take();
    CHECK(told(r, "yes") == 2 && told(r, "no") == 0 && told(r, "count") == 5 && told(r, "late") == 0 && r.count(Type::ScriptCall, "music_level_2") == 1);
    r.steps(20);
    r.take();
    CHECK(told(r, "late") == 1);
    r.world.activateByName("go", r.world.player());
    r.steps(10);
    CHECK(r.world.find("door")->axis.x.x > 0.999f && !r.world.find("go")->hidden);
    r.steps(60);
    CHECK(r.world.find("door")->axis.x.y < -0.999f && r.world.find("go")->hidden && r.world.find("late")->hidden);
}

TEST(map_script_waits_across_a_save) {
    const std::string script = "void main() { $a.remove(); } void f( entity s, entity by ) { float k = 7; sys.wait( 1 ); if ( k == 7 && s == $go ) sys.trigger( $late, by ); }";
    const std::string level = relay("late") + relay("a") + calls("f");
    Rig r;
    CHECK(loadWith(r, script, level));
    r.world.spawnPlayer();
    r.world.activateByName("go", r.world.player());
    r.steps(30);
    std::vector<uint8_t> state = r.world.saveState();
    const auto again = [&](const std::string& text, bool resume) {
        WorldOptions o;
        o.state = &state, o.resume = resume;
        Rig n;
        CHECK(loadWith(n, text, level, std::move(o)) && n.world.stateProblem().empty());
        n.steps(20);
        n.take();
        CHECK(told(n, "late") == 0);
        n.steps(20);
        n.take();
        CHECK(!n.world.find("a"));
        return told(n, "late");
    };
    CHECK(again(script, true) == 1);
    CHECK(again(script + " ", true) == 0);  // another script forgets what it was doing, and nothing else
    // Whatever is damaged must do no harm.
    const std::vector<uint8_t> good = state;
    for (size_t i = 0; i < good.size(); ++i) {
        state = good, state[i] ^= 0xff;
        WorldOptions o;
        o.state = &state, o.resume = true;
        Rig n;
        CHECK(loadWith(n, script, level, std::move(o)));
        n.steps(40);
    }
}

TEST(map_script_draws_by_chance) {
    const std::string script = "void main() { float x; x = sys.random( 1 ); if ( x < .5 ) { $low.remove(); } else { $high.remove(); } if ( x > 1 || x < 0 ) { $low.remove(); $high.remove(); } }";
    int low = 0;
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        Rig r;
        WorldOptions o;
        o.seed = seed;
        CHECK(loadWith(r, script, relay("low") + relay("high"), std::move(o)));
        CHECK(!r.world.find("low") != !r.world.find("high"));
        low += !r.world.find("low");
    }
    CHECK(low > 8 && low < 32);
}

TEST(map_script_leaves_out_what_it_cannot_read) {
    const auto s = MapScript::parse("object thing { void init(); }; void thing::init() { x = 1; } void bad() { $a.fly( 3 ); } void worse() { if ( } void missing() { nothing(); } void good() { ; } void open( ");
    CHECK(s->has("good") && !s->functions().empty() && s->problems().size() >= 3);
    const std::vector<std::string> f = s->functions();
    CHECK(std::find(f.begin(), f.end(), "good") != f.end() && std::find(f.begin(), f.end(), "missing") == f.end() && std::find(f.begin(), f.end(), "bad") != f.end());
    // No end to these, but the game goes on.
    Rig r;
    CHECK(loadWith(r, "void main() { again(); thread more(); while ( 1 ) { } } void again() { again(); } void more() { thread more(); }", ""));
    r.world.spawnPlayer();
    r.steps(3);
    for (const std::string text : {"", "{", "}}}", "void", "void f(", "void f() {", "void f() { \"", "void f() { /*", "float x", "void f() { x = = 1; }", "@", "void f() { sys. }"}) MapScript::parse(text);
    std::string deep = "void f() { x = ";
    for (int i = 0; i < 5000; ++i) deep += "(";
    CHECK(MapScript::parse(deep)->functions().empty());
    CHECK(runsMapScript("game/wasteland1/sewer_level_01") && !runsMapScript("game/wasteland1/wellspring") && !runsMapScript(""));
}

TEST(facing_trigger_wants_a_look) {
    Rig r;
    CHECK(r.load(relay("seen") + entity("trigger", "idTrigger_Facing", kBox + "facingTarget = \"target\"; " + targets({"seen"})) + entity("target", "idInfo_Trigger_Facing_Target", at(0, 400, 0) + "radius = { value = 65; }")));
    r.world.spawnPlayer();
    r.put(0);
    r.steps(5);
    r.take();
    CHECK(told(r, "seen") == 0);
    r.world.setTransform(r.world.player(), {0, 0, 0}, Axis::fromAngles(0, 80, 0));
    r.steps(5);
    r.take();
    CHECK(told(r, "seen") == 1);
}

TEST(lever_and_heap_by_hand) {
    const std::string level = relay("on") + entity("lever", "idAnimatedInteractable", "onAnim = \"lever_on\"; offAnim = \"\"; " + targets({"on"})) +
                              entity("heap", "idProp_BreakableLoot", "inventoryDef = { randomLootPool = { num = 2; item[0] = \"inventory/a\"; item[1] = \"inventory/b\"; } randomLootQuantity = 3; }") +
                              entity("closed", "idProp_BreakableLoot", "inventoryDef = { requiredJobDecl = \"jobs/x\"; }");
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(r.world.promptOf(*r.world.find("lever")) && r.world.promptOf(*r.world.find("heap")) && !r.world.promptOf(*r.world.find("closed")));
    for (int i = 0; i < 2; ++i) r.world.use(r.world.find("lever")->id, r.world.player());
    r.world.use(r.world.find("heap")->id, r.world.player());
    r.steps(2);
    r.take();
    float n = 0;
    for (const Event& e : r.seen) n += e.type == Type::ItemGiven ? e.value : 0;
    CHECK(told(r, "on") == 1 && n == 3 && !r.world.find("heap") && !r.world.promptOf(*r.world.find("lever")));
}

TEST(map_script_asks_for_layers) {
    const std::string script = "void main() { if ( sys.isLayerActive( \"lay/Made/up\" ) ) $on.remove(); if ( sys.isLayerActive( \"lay/other\" ) == true ) $off.remove(); $on.setNonLooping(); }";
    Rig r;
    WorldOptions o;
    o.layers = {{"lay/made/up"}};
    CHECK(loadWith(r, script, relay("on") + relay("off"), std::move(o)));
    r.world.spawnPlayer();
    r.steps(2);
    CHECK(!r.world.find("on") && r.world.find("off"));
}
