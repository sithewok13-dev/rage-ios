// The mutant cave: its charges and the plunger, its arenas, gates and what a function remembers.
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

const char* const kMap = "game/wasteland2/mutantcave";

std::string relay(const std::string& name, const std::string& more = "") { return entity(name, "idTarget_Count", "repeat = true; " + more); }
std::string calls(const std::string& name, const std::string& function) { return relay(name, "call = \"" + function + "\";"); }
std::string charge(const char* name) {
    return entity(name, "idProp_Explosive", "requiredInvDecl = \"inventory/bomb\"; sndPreExplode = \"laid\"; sndExplode = \"boom\";");
}
std::string plunger() {
    return charge("c1") + charge("c2") + entity("prop", "idProp_ExplosivePlunger", "explosivePacks = { num = 2; item[0] = \"c1\"; item[1] = \"c2\"; } activateList = { num = 1; item[0] = \"told\"; }") +
           calls("told", "bombs_are_planted") + entity("handle_use", "idMover", "scriptObject = { type = \"plunger_activate\"; }") + entity("game_func_mover_plunger_handle", "idMover", at(0, 0, 50)) +
           entity("game_info_null_plungerdown", "idInfo", at(0, 0, 40)) + entity("game_info_null_plungerup", "idInfo", at(0, 0, 50)) + entity("game_func_mover_blockenc4", "idMover", "hide = true;") +
           entity("game_target_jobs_setstate_return", "idTarget_Show", targets({"over"})) + entity("over", "idDynamicEntity", "hide = true;") + entity("game_plunger_add_red", "idMover", "");
}

struct CaveRig : Rig {
    int bombs = 0;
    bool load(const std::string& level, WorldOptions o = {}) { return Rig::load(entity("world", "idWorldspawn", "") + level, std::move(o), kMap); }
    CaveRig() {
        files["entitydef/guy"] = "{ class = \"idAI2\"; edit = { health = 50; } }";
        PlayerQuery q;
        q.items = [this](const std::string& item) { return item == "inventory/bomb" ? bombs : 0; };
        world.setPlayerQuery(q);
    }
    void set(const std::string& name) { world.activateByName(name, world.player()); }
    void use(const char* name) { world.use(world.find(name)->id, world.player()); }
    const char* prompt(const char* name) { return world.promptOf(*world.find(name)); }
    int alive() {
        int n = 0;
        for (const Entity& e : world.entities()) n += e.active && e.className == "idAI2" && e.actor && !e.actor->dead;
        return n;
    }
    // Kills one of them. False if there is none.
    bool kill() {
        for (const Entity& e : world.entities())
            if (e.active && e.className == "idAI2" && e.actor && !e.actor->dead) return world.damage(e.id, 1000, world.player()), true;
        return false;
    }
};

// A door: a relay and its spawner.
std::string door(const std::string& name) {
    return relay(name, "targets = { num = 1; item[0] = \"" + name + "x\"; }") +
           entity(name + "x", "idTarget_Spawn", "spawnEditable = { maxCount = 0; } targets = { num = 1; item[0] = \"guy\"; } entityDefs = { num = 1; item[0] = { name = \"guy\"; text = \"guy\"; } }" + at(int(name.size()) * 300, int(name.back()) * 200, 0));
}

}  // namespace

TEST(charges_and_the_plunger) {
    CaveRig r;
    CHECK(r.load(plunger()));
    r.world.spawnPlayer();
    CHECK(!r.prompt("c1") && r.prompt("handle_use"));  // no charge at hand
    // Too early: down with a spark, and up again.
    r.use("handle_use");
    r.steps(20);
    CHECK(!r.prompt("handle_use") && r.world.find("game_func_mover_plunger_handle")->origin.z < 50);
    r.steps(90);
    CHECK(r.prompt("handle_use") && r.world.find("game_func_mover_plunger_handle")->origin.z > 49.9f && r.world.find("over")->hidden);

    r.bombs = 2;
    CHECK(r.prompt("c1"));
    r.use("c1");
    r.steps(2);
    r.take();
    CHECK(!r.prompt("c1") && r.prompt("c2") && r.count(Type::JobReward, "JOBREWARD_ITEM_REMOVE") == 1 && r.count(Type::DoorSound, "laid") == 1);
    CHECK(r.world.find("c1")->logic->idle() && !r.world.find("c2")->logic->idle() && r.world.find("game_plunger_add_red")->active);
    r.use("c2");
    r.steps(3);
    CHECK(!r.world.find("game_plunger_add_red") || !r.world.find("game_plunger_add_red")->active);

    // In between the game is left and begun again.
    const std::vector<uint8_t> saved = r.world.saveState();
    CaveRig s;
    WorldOptions o;
    o.state = &saved, o.resume = true;
    CHECK(s.load(plunger(), o));
    CHECK(!s.prompt("c1") && !s.prompt("c2"));
    s.use("handle_use");
    s.steps(60);
    s.take();
    CHECK(s.count(Type::DoorSound, "boom") == 2 && s.world.find("over")->hidden);
    CHECK(s.world.find("c1")->hidden && s.world.find("c2")->hidden);
    s.steps(80);
    CHECK(!s.world.find("over")->hidden);
}

TEST(an_arena_fills_up_from_where_one_looks) {
    CaveRig r;
    std::string level = calls("look1", "enc4_mutant_trigger_1") + calls("go1", "enc4_mutant_spawn_1") + calls("look6", "enc4_mutant_trigger_6") + calls("go6", "enc4_mutant_spawn_6");
    for (const char* n : {"encounter_4_crawlbuilding_spawn_1", "encounter_4_aware_spawn_1", "encounter_4_aware_spawn_2", "encounter_4_crawlbuilding_spawn_7", "encounter_4_floorroundpanelup0_spawn_6"}) level += door(n);
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.steps(60);
    CHECK(r.alive() == 0);
    r.set("look1"), r.set("go1");
    r.steps(400);
    CHECK(r.alive() == 3);  // no more at a time
    r.take();
    CHECK(r.count(Type::Signal, "let go") >= 3);
    // The other side has one door here, which opens twice.
    r.set("look6"), r.set("go6");
    int killed = 0;
    while (killed < 40 && r.kill()) ++killed, r.steps(120);
    CHECK(killed == 5);
    r.set("look1");
    r.steps(120);
    while (killed < 40 && r.kill()) ++killed, r.steps(120);
    CHECK(killed == 10);  // four doors twice, and the two
}

TEST(an_arena_has_an_end) {
    CaveRig r;
    std::string level = calls("look", "enc3_mutant_trigger_1") + calls("go", "enc3_mutant_spawn_1") + calls("end", "enc3_kill_main_cue_finale");
    for (int i = 1; i <= 4; ++i) level += door("encounter_3_crawlbuilding_spawn_" + std::to_string(i));
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.set("look"), r.set("go");
    r.steps(200);
    CHECK(r.alive() >= 2);
    r.set("end");
    // Who was called before still comes, as soon as nobody stands in his door; then it is quiet.
    for (int i = 0; i < 3; ++i) {
        while (r.kill()) {}
        r.steps(60);
    }
    r.steps(600);
    CHECK(r.alive() == 0);
}

TEST(callers_of_one_function_share_what_it_remembers) {
    CaveRig r;
    CHECK(r.load(calls("a", "enc1_spawn_pacer") + calls("b", "enc1_spawn_pacer") + relay("encounter_1_crawlbuilding_spawn_1", targets({"one"})) + relay("encounter_1_floorroundpanelup0_spawn_1", targets({"two"})) +
                 entity("one", "idTarget_Remove", targets({"x1"})) + entity("two", "idTarget_Remove", targets({"x2"})) + entity("x1", "idDynamicEntity", "") + entity("x2", "idDynamicEntity", "")));
    r.world.spawnPlayer();
    const auto there = [&](const char* n) { const Entity* e = r.world.find(n); return e && e->active; };
    r.set("a");
    r.steps(170);
    CHECK(there("x1"));
    r.steps(20);
    CHECK(!there("x1") && there("x2"));
    r.set("b");
    r.steps(100);
    CHECK(!there("x2"));
}

TEST(the_gate_of_the_cave_falls_and_jumps_up) {
    CaveRig r;
    CHECK(r.load(calls("game_pc_trap_mutant_trigger", "enc1_gateClose") + entity("game_enc1_gate", "idMover", at(0, 0, 680)) + entity("game_gate_closed_node", "idInfo", at(0, 0, 510)) + entity("game_func_mover_gateshield", "idMover", "hide = true;")));
    r.world.spawnPlayer();
    r.set("game_pc_trap_mutant_trigger");  // which goes away over it
    r.steps(15);
    CHECK(r.world.find("game_enc1_gate")->origin.z == 680);
    r.steps(50);
    CHECK(r.world.find("game_enc1_gate")->origin.z < 515 && !r.world.find("game_func_mover_gateshield")->hidden);
    r.steps(70);
    CHECK(std::fabs(r.world.find("game_enc1_gate")->origin.z - 534) < 0.1f);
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
