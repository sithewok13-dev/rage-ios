// Scripts of levels, read and run: see script_program.h and script_machine.h. All scripts here are made up.
#include "engine/game/world/contest.h"
#include "engine/game/world/script_machine.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage::game;
using namespace rage::game::test;

namespace {

const std::string kWorld = entity("world", "idWorldspawn", "");  // which runs the script
double number(Rig& r, const char* global) { return scriptGlobal(r.world, global).asNumber(); }
std::string scripted(const std::string& type, const std::string& more = {}) { return "scriptObject = { type = \"" + type + "\"; " + more + " }\n"; }

}  // namespace

TEST(a_script_reckons_like_c) {
    Rig r;
    const auto program = useLevelScript(r.world, R"(
        /* a comment */ #define NOTHING
        float a = 2 + 3 * 4; int b; float c, d; string s = "x" + 1; vector v = '1 2 3';
        float sum;
        float half( float x ) { return x / 2; }
        int count( int n ) { if ( n <= 0 ) { return 0; } return 1 + count( n - 1 ); }
        void main() {
            int i;
            b = 7 / 2;
            c = half( 5 );
            for ( i = 0; i < 5; i++ ) { if ( i == 3 ) { continue; } sum += i; }
            while ( true ) { d++; if ( d >= 4 && !( d < 4 ) ) { break; } }
            v_y = v_x + 10;
            b += count( 6 );
        }
    )");
    CHECK(program->problems().empty());
    CHECK(r.load(kWorld));
    r.steps(2);
    CHECK(number(r, "a") == 14 && number(r, "b") == 9 && number(r, "c") == 2.5 && number(r, "sum") == 7 && number(r, "d") == 4);
    CHECK(scriptGlobal(r.world, "s").text == "x1" && scriptGlobal(r.world, "v").vector.y == 11);
    CHECK(scriptComplaints(r.world).empty());
}

TEST(a_list_that_stays_empty_does_not_cost_the_function_it_is_in) {
    Rig r;
    const auto program = useLevelScript(r.world, "float a; object box { list things; void init(); }; void box::init() { a = 1; } void main() { list mine; mine.size(); a = 2; }");
    CHECK(program->problems().empty());
    CHECK(r.load(kWorld));
    r.steps(2);
    CHECK(number(r, "a") == 2);
}

TEST(a_function_that_cannot_be_read_costs_only_itself) {
    Rig r;
    const auto program = useLevelScript(r.world, "float a; void broken() { a = = ; }\nvoid main() { a = 1; broken(); sys.noSuchThing( 1 ); $nobody.hide(); a = 2; }");
    CHECK(program->problems().size() == 1);
    CHECK(r.load(kWorld));
    r.steps(2);
    CHECK(number(r, "a") == 2 && !scriptComplaints(r.world).empty());
    // Rubbish of any kind only leaves nothing behind.
    for (const char* bad : {"", "{", "}", "void", "float x = ", "object o {", "void f( {", "\"", "/*", "'1 2", "void main() { for(;;", "((((((((", "object a { void m(); }; void a::", "\xff\xfe"}) {
        Rig q;
        useLevelScript(q.world, bad);
        CHECK(q.load(kWorld));
        q.steps(3);
    }
    // One that never ends does not stop the game.
    Rig e;
    useLevelScript(e.world, "float n; float f() { return f(); } void main() { f(); while ( 1 ) { n++; } }");
    CHECK(e.load(kWorld));
    e.steps(3);
}

TEST(threads_wait_and_movers_move) {
    const char* const script = R"(
        float stage; float ticks;
        void clock() { while ( true ) { sys.wait( 0.5 ); ticks++; } }
        void main() {
            thread clock();
            $gate.time( 1 );
            $gate.move( DIR_UP, 100 );
            stage = 1;
            sys.waitFor( $gate );
            stage = 2;
            $lamp.hide();
        }
    )";
    const std::string level = kWorld + entity("gate", "idMover", at(0, 0, 0)) + entity("lamp", "idStaticEntity", at(0, 0, 0));
    Rig r;
    useLevelScript(r.world, script);
    CHECK(r.load(level));
    r.steps(30);
    const Entity* gate = r.world.find("gate");
    CHECK(number(r, "stage") == 1 && gate->origin.z > 20 && gate->origin.z < 80 && scriptMoves(r.world, gate->id));
    // Saved in the middle, it goes on as it would have.
    const std::vector<uint8_t> state = r.world.saveState();
    Rig q;
    useLevelScript(q.world, script);
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(q.load(level, o) && q.world.stateProblem().empty());
    CHECK(q.world.saveState() == state);
    for (Rig* x : {&r, &q}) {
        x->steps(60);
        CHECK(number(*x, "stage") == 2 && number(*x, "ticks") == 2 && std::fabs(x->world.find("gate")->origin.z - 100) < 0.01f && x->world.find("lamp")->hidden);
    }
    CHECK(q.world.saveState() == r.world.saveState());
}

TEST(scripts_wait_until_it_was_said) {
    const char* const script = R"(
        float stage;
        void main() {
            sys.wait( $box.playVoiceOver( @voiceover( "vo/hello" ), 3, "#str_who" ) );
            stage = 1;
            sys.wait( $box.startSoundShader( @sound( "door/shut" ), 0 ) + 0.5 );
            stage = 2;
            sys.wait( $box.startSoundShader( @sound( "door/unknown" ), 0 ) );
            stage = 3;
            sys.wait( $box.startSoundShader( @sound( "door/endless" ), 0 ) );
            stage = 4;
        }
    )";
    Rig r;
    r.world.setSoundSeconds([](const std::string& name, bool voiceOver) { return voiceOver ? (name == "vo/hello" ? 7 : 0) : name == "door/shut" ? 1 : name == "door/endless" ? 1e9 : 0; });
    useLevelScript(r.world, script);
    CHECK(r.load(kWorld + entity("box", "idStaticEntity", at(0, 0, 0))));
    const auto after = [&](float seconds) { return r.steps(int(seconds * 60)), number(r, "stage"); };
    CHECK(after(6.8f) == 0);
    CHECK(after(0.4f) == 1);
    CHECK(after(1.2f) == 1);
    CHECK(after(0.3f) == 2);
    CHECK(after(1.8f) == 2);  // a guess, where it is not known
    CHECK(after(0.4f) == 3);
    CHECK(after(59) == 3);
    CHECK(after(2) == 4);
}

TEST(a_lever_of_the_script_wants_its_key) {
    // Maps write every member of the object, a 0 for false too.
    Rig r;
    useLevelScript(r.world, R"(
        boolean busy = false; float pulls;
        object lever {
            boolean moving; float state; entity lamp;
            boolean use( entity actor, float usableState );
            boolean isCrosshairDisabled( entity actor, float usableState );
        };
        boolean lever::use( entity actor, float usableState ) {
            pulls++; state = 1; moving = true;
            self.time( 0.5 ); self.move( DIR_DOWN, 10 ); sys.waitFor( self );
            moving = false; lamp.hide(); self.activateTargets( actor );
            return true;
        }
        boolean lever::isCrosshairDisabled( entity actor, float usableState ) {
            if ( actor.isDead() ) { return true; } if ( moving ) { return true; } if ( busy ) { return true; }
            if ( actor.numOfItemTypeInInventory( "inventory/jobitems/key" ) < 1 ) { return true; }
            return false;
        }
        void set( entity on, entity by ) { busy = true; }
    )");
    int keys = 0;
    PlayerQuery query;
    query.items = [&](const std::string& item) { return item == "inventory/jobitems/key" ? keys : 0; };
    r.world.setPlayerQuery(query);
    CHECK(r.load(kWorld + entity("lever", "idMover", at(0, 0, 50) + targets({"done"}) + scripted("lever", "moving = \"0\"; state = \"0\"; lamp = \"lamp\";")) + entity("lamp", "idStaticEntity", at(0, 0, 0)) +
                     entity("done", "idTarget_Count", "call = \"set\";")));
    r.world.spawnPlayer("start");
    r.steps(2);
    const Entity& lever = *r.world.find("lever");
    CHECK(!r.world.promptOf(lever));
    r.world.use(lever.id, r.world.player());
    CHECK(number(r, "pulls") == 0);
    keys = 1;
    CHECK(r.world.promptOf(lever));
    r.world.use(lever.id, r.world.player());
    r.steps(10);
    CHECK(!r.world.promptOf(lever) && scriptMember(r.world, lever.id, "state").asNumber() == 1);  // on its way
    r.steps(40);
    CHECK(number(r, "pulls") == 1 && r.world.find("lamp")->hidden && scriptGlobal(r.world, "busy").truth() && !r.world.promptOf(lever));
}

TEST(a_trigger_wants_to_be_shot) {
    Rig r;
    const std::string shot = at(300, 0, 0) + kBox + targets({"hit"});
    CHECK(r.load(entity("mark", "idTrigger_TakeDamage", shot + "triggerOnce = false; wait = 1;") + entity("late", "idTrigger_TakeDamage", at(300, 500, 0) + kBox + "triggerFirst = true;" + targets({"hit"})) +
                 entity("hit", "idTarget_JobTimerGiveMoney", "cashAmount = 25;")));
    r.steps(2);
    r.world.takeEvents();
    const auto shoot = [&](float y, float z) { return r.world.strikeAlong({0, y, z}, {1000, y, z}, {10, "", r.world.player()}); };
    CHECK(!shoot(0, 150));
    CHECK(!shoot(500, 50));  // not before it was set off
    CHECK(shoot(0, 50));
    shoot(0, 50);  // too soon
    r.steps(1), r.take();
    CHECK(r.count(Type::Signal, "contest money") == 1);
    const EntityId mark = r.world.find("mark")->id;
    const auto near = [&](float distance) { const std::vector<EntityId> all = r.world.strikeablesNear({200, 0, 50}, distance); return std::find(all.begin(), all.end(), mark) != all.end(); };
    CHECK(near(60) && !near(40));
}

TEST(a_group_is_asked_how_many_are_left) {
    Rig r;
    const auto one = [](const char* name) { return entity(name, "idAI2", at(0, 0, 0) + "aiEditable = { groupName = \"gang\"; }"); };
    CHECK(r.load(one("a") + one("b") +
                 entity("ask", "idTarget_GroupExpression",
                        "groupName = \"gang\"; expressions = { num = 2; item[0] = { value = 2; op = \"TRIGGEROP_LESS_THAN\"; type = \"GROUP_MEMBERS_ALIVE\"; target = \"few\"; }"
                        " item[1] = { value = 1; op = \"TRIGGEROP_GREATER_THAN_EQUAL\"; type = \"GROUP_MEMBERS_DEAD\"; target = \"lost\"; } }") +
                 entity("few", "idTarget_Hide", targets({"lamp"})) + entity("lost", "idTarget_Hide", targets({"sign"})) + entity("lamp", "idStaticEntity", "") + entity("sign", "idStaticEntity", "")));
    r.steps(2);
    r.world.activateByName("ask", r.world.player());
    r.steps(2);
    CHECK(!r.world.find("lamp")->hidden && !r.world.find("sign")->hidden);
    r.world.damage(r.world.find("a")->id, 1000, r.world.player());
    r.steps(2);
    r.world.activateByName("ask", r.world.player());
    r.steps(2);
    CHECK(r.world.find("lamp")->hidden && r.world.find("sign")->hidden);
}

TEST(a_trigger_waits_until_the_player_looks) {
    Rig r;
    CHECK(r.load(entity("see", "idTrigger_Facing", at(0, 0, 0) + kBox + "facingTarget = \"sight\";" + targets({"seen"})) + entity("sight", "idInfo_Trigger_Facing_Target", at(0, 1000, 80) + "radius = { value = 200; }") +
                 entity("seen", "idTarget_Hide", targets({"lamp"})) + entity("lamp", "idStaticEntity", "")));
    r.world.spawnPlayer("start");
    r.put(0);  // turned along x
    r.steps(10);
    CHECK(!r.world.find("lamp")->hidden);
    r.world.setTransform(r.world.player(), {0, 0, 0}, Axis::fromAngles(0, 80, 0));
    r.steps(10);
    CHECK(r.world.find("lamp")->hidden);
}
