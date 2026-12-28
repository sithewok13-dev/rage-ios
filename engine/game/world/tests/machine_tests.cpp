// The levels' own scripts: what the reader understands and what scripts can have done. All the scripts here are made up.
#include "engine/game/world/script_machine.h"
#include "engine/game/world/entities_regime.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

std::string script(const std::string& type, const std::string& more = {}) { return "scriptObject = { type = \"" + type + "\"; " + more + " }\n"; }
double number(Rig& r, const char* global) { return scriptGlobal(r.world, global).asNumber(); }
bool clean(Rig& r) {
    const std::vector<std::string> all = scriptComplaints(r.world);
    for (const std::string& c : all) std::printf("%s\n", c.c_str());
    return all.empty();
}
Entity& the(Rig& r, const char* name) { return *r.world.find(name); }

}  // namespace

TEST(scripts_have_defines_and_names_with_slashes) {
    Rig r;
    const auto p = useLevelScript(r.world, R"(
#define HOW_LONG 1.5
#define	TURN_IT	'0 0 38'   // a comment
#define TWICE(x) x
float a; float b; string c; vector v;
void main() {
    a = HOW_LONG * 2;
    v = TURN_IT;
    if (a > 1) { float inner = 7; }
    b = inner + 6 / a;
    c = FX_SOMETHING_HAPPENS;
    $smoke/puff_1.hide();
})");
    CHECK(p->problems().empty());
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("smoke/puff_1", "idDynamicEntity", "")));
    r.steps(2);
    CHECK(number(r, "a") == 3 && number(r, "b") == 9 && scriptGlobal(r.world, "c").asText() == "FX_SOMETHING_HAPPENS" && scriptGlobal(r.world, "v").vector.z == 38);
    CHECK(the(r, "smoke/puff_1").hidden && clean(r));
}

TEST(scripts_move_things_along_their_own_axes) {
    Rig r;
    useLevelScript(r.world, R"(
void main() {
    $slab.setParmsForTime( 0.5, 0, 0 );
    $slab.move( DIR_REL_UP, 100 );
    sys.waitFor( $slab );
    $slab.setOrigin( $slab.getOrigin() + '0 0 5' );
})");
    // Lies on its side: its z axis is the y axis of the level.
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("slab", "idMover", "spawnOrientation = { mat = { mat[0] = { x = 1; y = 0; z = 0; } mat[1] = { x = 0; y = 0; z = -1; } mat[2] = { x = 0; y = 1; z = 0; } } }\n")));
    r.steps(60);
    CHECK(length(the(r, "slab").origin - Vec3{0, 100, 5}) < 0.1f && clean(r));
}

TEST(scripts_ask_about_people_and_places) {
    Rig r;
    useLevelScript(r.world, R"(
float inside; float near; float there; float gone; float same; float high; float open;
void main() {
    while (true) {
        inside = $room.numAIsInVolume();
        near = $player1.touches( $room );
        high = $player1.getJointPos( $player1.getJointHandle( "head" ) ) * '0 0 1';
        gone = sys.isEntityValid( $nobody );
        there = $room.distanceTo( $player1 );
        same = sys.strLeft( $room.getName(), 2 ) == "ro";
        open = $player1.isJobComplete( @job( "fetch" ) );
        sys.waitFrame();
    }
})");
    r.files["job/fetch"] = "{ edit = { } }";
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("room", "idTrigger", kBox)));
    r.world.spawnPlayer();
    r.steps(3);
    CHECK(number(r, "inside") == 0 && number(r, "near") == 0 && number(r, "there") > 4000 && number(r, "gone") == 0 && number(r, "same") == 1 && number(r, "high") > 40 && number(r, "open") == 0);
    r.put(10);
    r.world.jobs().setState("fetch", JobState::Completed, "game/test");
    r.steps(3);
    CHECK(number(r, "near") == 1 && number(r, "there") < 60 && number(r, "open") == 1);
}

TEST(scripts_open_doors) {
    Rig r;
    useLevelScript(r.world, "void go( entity a, entity b ) { $gate.setLocked( false ); $gate.open( $player1 ); sys.wait( 3 ); $gate.close( $player1 ); $gate.setLocked( true ); }");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("gate", "idDoor_Parametric", "locked = true;") + entity("go", "idTarget_Count", "call = \"go\";")));
    r.world.spawnPlayer();
    r.world.activateByName("go", r.world.player());
    r.steps(150);
    CHECK(doorOf(&the(r, "gate"))->state() == DoorLogic::State::Open);
    r.steps(300);
    CHECK(doorOf(&the(r, "gate"))->state() == DoorLogic::State::Closed && doorOf(&the(r, "gate"))->locked() && clean(r));
}

TEST(scripts_hold_the_player_also_after_loading) {
    const std::string text = "void go( entity a, entity b ) { $player1.inhibitControl( true ); $player1.setTakesDamage( false ); $player1.fadeView( '0 0 0', 1, 500 ); sys.wait( 5 ); "
                             "$player1.inhibitControl( false ); $player1.setTakesDamage( true ); $player1.fadeView( '0 0 0', 0, 0 ); }";
    const std::string level = entity("world", "idWorldspawn", "") + entity("go", "idTarget_Count", "call = \"go\";");
    Rig r;
    useLevelScript(r.world, text);
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.world.activateByName("go", r.world.player());
    r.steps(60);
    r.take();
    CHECK(r.count(Type::Signal, "hold player") == 1 && r.count(Type::Signal, "fade") == 1);
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(level, o) && r.world.stateProblem().empty());
    r.take();
    CHECK(r.count(Type::Signal, "hold player") == 1 && r.count(Type::Signal, "fade") == 1);
    r.world.damage(r.world.player(), 30, kNoEntity);
    CHECK(the(r, "player1").actor->health == the(r, "player1").actor->maxHealth);
    r.steps(300);
    r.take();
    CHECK(r.count(Type::Signal, "hold player") == 1 && r.seen.back().value == 0);
    r.world.damage(r.world.player(), 30, kNoEntity);
    CHECK(the(r, "player1").actor->health < the(r, "player1").actor->maxHealth);
    // Whoever has left the level in between is neither held nor blind when he comes back.
    o.resume = false;
    CHECK(r.load(level, o));
    r.world.spawnPlayer();
    r.take();
    CHECK(r.count(Type::Signal, "hold player") == 0 && r.count(Type::Signal, "fade") == 0);
}

TEST(what_a_script_disables_can_still_be_set_off_by_others) {
    const std::string level = entity("world", "idWorldspawn", "") + entity("pad", "idTrigger", "spawnPosition = { x = 0; y = 0; z = 0; } clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 400; y = 400; z = 200; } } triggerOnce = false; "
                             "targets = { num = 1; item[0] = \"m\"; }") + entity("m", "idTarget_Count", "count = 1; call = \"heard\";");
    const std::string text = "void main() { $pad.disable(); sys.wait( 1 ); }";
    Rig r;
    useLevelScript(r.world, text);
    CHECK(r.load(level));
    CHECK(the(r, "pad").activatable);
    r.steps(2);
    CHECK(the(r, "pad").activatable && !the(r, "pad").touchable);
    r.world.spawnPlayer();
    r.take();
    r.steps(30);
    r.take();
    CHECK(std::none_of(r.seen.begin(), r.seen.end(), [](const Event& e) { return e.type == Event::Type::ScriptCall; }));
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(level, o) && !the(r, "pad").touchable);
    r.world.activateByName("pad", r.world.player());
    r.steps(2);
    r.take();
    CHECK(std::any_of(r.seen.begin(), r.seen.end(), [](const Event& e) { return e.type == Event::Type::ScriptCall && e.text == "heard"; }));
}

TEST(what_is_written_by_hand_stays_out_of_the_script) {
    struct Hand : EntityLogic {
        void activate(World& w, Entity& self, EntityId) override { w.setHidden(self.id, true); }
    };
    Rig r;
    r.world.registerScript("box", [] { return std::make_unique<Hand>(); }, "test");
    useLevelScript(r.world, "float ran; object box { void init(); void onTrigger( entity a ); }; object other { void init(); };\n"
                            "void box::init() { ran = ran + 1; } void box::onTrigger( entity a ) { ran = ran + 10; } void other::init() { ran = ran + 100; }");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("b", "idMover", script("box")) + entity("c", "idMover", script("other"))));
    r.steps(2);
    r.world.activateByName("b", kNoEntity);
    r.steps(2);
    CHECK(number(r, "ran") == 100 && the(r, "b").hidden);
}

TEST(a_save_from_before_the_script_is_taken_up) {
    const std::string level = entity("world", "idWorldspawn", "") + entity("b", "idMover", script("box"));
    std::vector<uint8_t> state;
    {
        Rig r;
        CHECK(r.load(level));
        r.world.spawnPlayer();
        r.steps(100);
        state = r.world.saveState();
    }
    Rig r;
    useLevelScript(r.world, "float ran; object box { void init(); }; void box::init() { ran = ran + 1; } void main() { sys.wait( 0.5 ); ran = ran + 10; }");
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(level, o) && r.world.stateProblem().empty());
    r.steps(60);
    CHECK(number(r, "ran") == 11);
}

// What the script writes last came later than the rest; after it only the entity's two flags follow.
TEST(a_save_from_before_the_script_led_people_loads) {
    const std::string level = entity("world", "idWorldspawn", ""), text = "float ran; void main() { ran = 7; }";
    Rig a;
    useLevelScript(a.world, text);
    CHECK(a.load(level));
    a.steps(5);
    StateIo out;
    the(a, "world").logic->state(out);
    std::vector<uint8_t> bytes = out.bytes();
    bytes.resize(bytes.size() - 4);  // nobody was told anything: only their number
    bytes.push_back(1), bytes.push_back(1);
    Rig b;
    useLevelScript(b.world, text);
    CHECK(b.load(level));
    StateIo in(bytes);
    the(b, "world").logic->state(in);
    CHECK(!in.failed() && in.left() == 2 && number(b, "ran") == 7);
}

TEST(people_get_their_orders_by_name) {
    Rig r;
    useLevelScript(r.world, "float done; void go( entity a, entity b ) { $guard.action_StartAnim( \"wave\", true, true ); done = 1; $guard.action_MoveToEntity( $spot, 0 ); $guard.action_LoopAnim( \"idle\", 2000 ); done = 2; }");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("guard", "idDynamicEntity", "") + entity("spot", "idInfoNull", "") + entity("go", "idTarget_Count", "call = \"go\";")));
    r.world.activateByName("go", kNoEntity);
    r.steps(60);
    r.take();
    CHECK(r.count(Type::Signal, "script action_StartAnim") == 1 && number(r, "done") == 0);
    r.steps(180);
    r.take();
    CHECK(number(r, "done") == 1 && r.count(Type::Signal, "script action_MoveToEntity") == 1);
    for (const Event& e : r.seen) CHECK(e.text != "script action_MoveToEntity" || e.text2 == "spot|0");
    r.steps(120);
    CHECK(number(r, "done") == 2 && clean(r));
}

namespace {

// Two things to do, one after the other, and a third instead of them.
const std::string kActing = R"(
float at;
object soldier { void init(); void walk(); void stay(); };
void soldier::init() { at = 1; action_SetWalkState( 2 ); action_MoveToEntity( $spot, 0 ); at = 2; action_Wait( 1000 ); at = 3; action_Wait( -1 ); at = 4; }
void soldier::stay() { at = 10; action_PlayVoiceOver( "hello" ); at = 11; }
void other( entity a, entity b ) { sys.threadCall( $guard, "stay" ); at = at + 0.5; }
)";
const std::string kActors = entity("world", "idWorldspawn", "") + entity("guard", "idAI2", at(100, 0, 0) + "health = 100; " + script("soldier")) + entity("spot", "idInfoNull", "") + entity("other", "idTarget_Count", "call = \"other\";");
// Whoever moves him: takes what he is told, and is done with it.
void take(Rig& r) {
    Actor& a = *the(r, "guard").actor;
    if (a.order == Actor::Order::Given) a.order = Actor::Order::Taken;
}
void finish(Rig& r) { the(r, "guard").actor->order = Actor::Order::None; }

}  // namespace

TEST(somebody_does_one_thing_after_the_other) {
    Rig r;
    useLevelScript(r.world, kActing);
    CHECK(r.load(kActors));
    r.steps(3);
    Actor& a = *the(r, "guard").actor;
    CHECK(a.scripted && a.order == Actor::Order::Given && number(r, "at") == 1);
    take(r), finish(r), r.steps(2);  // how he walks
    take(r), r.steps(300);           // under way for as long as it takes
    r.take();
    CHECK(number(r, "at") == 1 && r.count(Type::Signal, "script action_MoveToEntity") == 1);
    finish(r), r.steps(2);
    CHECK(number(r, "at") == 2);
    // Something else comes up: what is left of the first is forgotten.
    r.world.activateByName("other", kNoEntity);
    r.steps(1);
    r.take();
    CHECK(r.count(Type::Signal, "script drops orders") == 1 && r.count(Type::Signal, "script action_PlayVoiceOver") == 1 && number(r, "at") == 10.5);
    r.steps(120);  // nobody takes that order
    CHECK(number(r, "at") == 11 && !a.scripted && clean(r));
}

TEST(somebody_who_breaks_off_leaves_his_script) {
    Rig r;
    useLevelScript(r.world, kActing);
    CHECK(r.load(kActors));
    r.steps(3);
    the(r, "guard").actor->order = Actor::Order::BrokenOff;
    r.steps(200);
    CHECK(number(r, "at") == 1 && !the(r, "guard").actor->scripted && the(r, "guard").actor->order == Actor::Order::None);
}

TEST(a_loaded_game_tells_people_again_what_they_were_at) {
    Rig r;
    useLevelScript(r.world, kActing);
    CHECK(r.load(kActors));
    r.steps(3);
    take(r), finish(r), r.steps(2), take(r), r.steps(20);
    const std::vector<uint8_t> state = r.world.saveState();
    r.take();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(kActors, o) && r.world.stateProblem().empty());
    r.take();
    CHECK(r.count(Type::Signal, "script action_SetWalkState") == 1 && r.count(Type::Signal, "script action_MoveToEntity") == 1);
    take(r), r.steps(100);
    CHECK(number(r, "at") == 1 && the(r, "guard").actor->scripted);
    finish(r), r.steps(2);
    CHECK(number(r, "at") == 2);
    r.steps(90);
    CHECK(number(r, "at") == 3);
    r.steps(600);
    CHECK(number(r, "at") == 3);  // waits for good
}

TEST(scripts_know_the_colour_of_lights_and_switch_screens) {
    Rig r;
    useLevelScript(r.world, R"(
vector before; vector after;
void go( entity a, entity b ) {
    before = $lamp.getColor();
    $lamp.setColor( 0.5, 0.25, 0 );
    after = $lamp.getColor();
    $screen.enableInteract( false );
})");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("lamp", "idLight", "lightColor = { r = 1; g = 0.75; b = 0.5; }") +
                 entity("screen", "idGuiEntity", "usable = true; initialState = \"INIT_STATE_READY\"; guiSwf = \"x\";") + entity("go", "idTarget_Count", "call = \"go\";")));
    CHECK(screenOf(&the(r, "screen"))->usable());
    r.world.activateByName("go", kNoEntity);
    r.steps(3);
    CHECK(scriptGlobal(r.world, "before").vector.y == 0.75f && scriptGlobal(r.world, "after").vector.y == 0.25f);
    CHECK(!screenOf(&the(r, "screen"))->usable() && clean(r));
}
