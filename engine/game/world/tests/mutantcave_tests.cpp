// The mutant cave: its charges and the plunger, the fuse box, and that its script runs beside them.
#include "engine/game/world/script_machine.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

const char* const kMap = "game/wasteland2/mutantcave";

// Of our own making: a handle that goes down for good once it has been told that all is laid.
const char* const kScript = R"(
boolean ready = false;
void all_laid( entity a, entity b ) { ready = true; }
object handle { boolean use( entity actor, float state ); };
boolean handle::use( entity actor, float state ) {
    if ( ready == true ) { $game_func_dynamic_447.show(); }
    return true;
}
void main() { sys.wait( 0.1 ); $lamp.setHighlight( 1 ); $lamp.setLinearVelocity( '10 20 30' ); $lamp.setAngularVelocity( '1 2 3' ); }
)";

std::string charge(const char* name) {
    return entity(name, "idProp_Explosive", "requiredInvDecl = \"inventory/bomb\"; sndPreExplode = \"laid\"; sndExplode = \"boom\";");
}
std::string plunger() {
    return charge("c1") + charge("c2") + entity("prop", "idProp_ExplosivePlunger", "explosivePacks = { num = 2; item[0] = \"c1\"; item[1] = \"c2\"; } activateList = { num = 1; item[0] = \"told\"; }") +
           entity("told", "idTarget_Count", "repeat = true; call = \"all_laid\";") + entity("handle_use", "idMover", "scriptObject = { type = \"handle\"; }") +
           entity("game_func_dynamic_447", "idDynamicEntity", "hide = true;") + entity("lamp", "idDynamicEntity", "");
}

struct CaveRig : Rig {
    int bombs = 0;
    bool load(const std::string& level, WorldOptions o = {}) { return Rig::load(entity("world", "idWorldspawn", "") + level, std::move(o), kMap); }
    CaveRig() {
        PlayerQuery q;
        q.items = [this](const std::string& item) { return item == "inventory/bomb" ? bombs : 0; };
        world.setPlayerQuery(q);
    }
    void set(const std::string& name) { world.activateByName(name, world.player()); }
    void use(const char* name) { world.use(world.find(name)->id, world.player()); }
    const char* prompt(const char* name) { return world.promptOf(*world.find(name)); }
};

}  // namespace

TEST(the_cave_runs_its_script) { CHECK(runsLevelScript(kMap)); }

TEST(charges_and_the_plunger) {
    CaveRig r;
    useLevelScript(r.world, kScript);
    CHECK(r.load(plunger()));
    r.world.spawnPlayer();
    r.steps(10);
    r.take();
    CHECK(r.count(Type::Signal, "throw") == 1 && scriptComplaints(r.world).empty());
    CHECK(!r.prompt("c1") && r.prompt("handle_use"));  // no charge at hand
    r.use("handle_use");  // too early
    r.steps(90);
    CHECK(r.world.find("game_func_dynamic_447")->hidden && !r.world.find("c1")->hidden);

    r.bombs = 2;
    CHECK(r.prompt("c1"));
    CHECK(nextForCharges(r.world, {}) && nextForCharges(r.world, {})->className == "idProp_Explosive");
    r.use("c1");
    r.steps(2);
    r.take();
    CHECK(!r.prompt("c1") && r.prompt("c2") && r.count(Type::JobReward, "JOBREWARD_ITEM_REMOVE") == 1 && r.count(Type::DoorSound, "laid") == 1);
    CHECK(r.world.find("c1")->logic->idle() && !r.world.find("c2")->logic->idle());
    CHECK(nextForCharges(r.world, {}) == r.world.find("c2"));
    r.use("c2");
    r.steps(3);
    const Entity* last = nextForCharges(r.world, {});
    CHECK(last && last->className == "idProp_ExplosivePlunger");

    // In between the game is left and begun again.
    const std::vector<uint8_t> saved = r.world.saveState();
    CaveRig s;
    useLevelScript(s.world, kScript);
    WorldOptions o;
    o.state = &saved, o.resume = true;
    CHECK(s.load(plunger(), o));
    CHECK(!s.prompt("c1") && !s.prompt("c2"));
    s.steps(60);
    CHECK(!s.world.find("c1")->hidden);
    s.use("handle_use");
    s.steps(30);
    CHECK(!s.world.find("game_func_dynamic_447")->hidden && !s.world.find("c1")->hidden);  // the handle is still on its way
    s.steps(30);
    s.take();
    CHECK(s.count(Type::DoorSound, "boom") == 2 && s.world.find("c1")->hidden && s.world.find("c2")->hidden);
}

TEST(the_way_to_the_charges_is_through_the_gate_of_the_fuse_box) {
    CaveRig r;
    CHECK(r.load(plunger() + entity("box", "idTrigger_Hurt", "scriptObject = { type = \"electric_box\"; trigger_take_damage = \"feels\"; }") + entity("feels", "idTrigger_TakeDamage", at(50, 0, 50)) +
                 entity("game_burrito_gate", "idMover", at(0, 0, 10)) + entity("game_burrito_open_node", "idInfo", at(0, 0, 144)) + entity("game_func_mover_doorblock", "idMover", at(0, 0, 816)) +
                 entity("enc3_finale_trigger_facing", "idTrigger_Facing", at(5000, 0, 744) + "triggerFirst = true; clipModelInfo = { clipModelName = \"test/box\"; }")));
    r.world.spawnPlayer();
    r.steps(3);
    r.bombs = 2;
    CHECK(nextForCharges(r.world, {}) == r.world.find("feels"));
    r.world.find("game_burrito_gate")->origin.z = 140;
    // The hall is fought out from its middle, until the end of that is due.
    CHECK(nextForCharges(r.world, {0, 0, 640}) == r.world.find("enc3_finale_trigger_facing"));
    r.set("enc3_finale_trigger_facing");
    r.steps(2);
    // That begins for whoever looks ahead from there, not for somebody who is past it already.
    CHECK(nextForCharges(r.world, {0, 0, 640}) == r.world.find("enc3_finale_trigger_facing"));
    CHECK(nextForCharges(r.world, {5000, 0, 744})->className == "idProp_Explosive");
    CHECK(nextForCharges(r.world, {})->className == "idProp_Explosive");
}

TEST(the_fuse_box_does_no_harm_before_it_blows) {
    CaveRig r;
    CHECK(r.load(entity("box", "idTrigger_Hurt", "scriptObject = { type = \"electric_box\"; fd_pre_door = \"lid\"; pmg_post_door = \"flies\"; fx_electric = \"none\"; }") + entity("lid", "idDynamicEntity", "") +
                     entity("flies", "idProp_Moveable", "hide = true;") + entity("game_burrito_gate", "idMover", at(0, 0, 10)) + entity("game_burrito_open_node", "idInfo", at(0, 0, 100))));
    r.world.spawnPlayer();
    CHECK(r.world.find("box")->hidden);
    r.set("box");
    r.steps(20);
    CHECK(!r.world.find("box")->hidden && r.world.find("lid")->hidden && !r.world.find("flies")->hidden);
    r.steps(200);
    CHECK(r.world.find("box")->hidden && r.world.find("game_burrito_gate")->origin.z == 100);
    r.set("box");
    r.steps(20);
    CHECK(r.world.find("box")->hidden);
}

// Saved when nothing ran the script of the level yet.
TEST(a_save_from_before_the_script_ran_loads) {
    CaveRig r;
    CHECK(r.load(plunger()));
    r.world.spawnPlayer();
    r.steps(10);
    const std::vector<uint8_t> saved = r.world.saveState();
    CaveRig s;
    useLevelScript(s.world, kScript);
    WorldOptions o;
    o.state = &saved, o.resume = true;
    CHECK(s.load(plunger(), o));
    s.steps(10);
    s.take();
    CHECK(s.count(Type::Signal, "throw") == 1);
}
