// The scripts of entities_errands.cpp and what coming back to a level needs, in made-up levels.
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

const std::string kHide = "flags = { hide = true; }\n";

std::string script(const std::string& type, const std::string& more = {}) { return "scriptObject = { type = \"" + type + "\"; " + more + " }\n"; }
void set(Rig& r, const char* name) { r.world.activateByName(name, r.world.player()); }
void use(Rig& r, const char* name) { r.world.use(r.world.find(name)->id, r.world.player()); }
bool offers(Rig& r, const char* name) { return r.world.promptOf(*r.world.find(name)) != nullptr; }
bool there(Rig& r, const char* name) {
    const Entity* e = r.world.find(name);
    return e && e->present();
}
void reload(Rig& r, const std::string& level) {
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(level, o) && r.world.stateProblem().empty() && r.world.saveState() == state);
}
std::string counter(const char* name) { return entity(name, "idTarget_Count", std::string("repeat = true; call = \"") + name + "\";"); }

}  // namespace

TEST(a_dead_lever_wakes_and_brings_up_the_machine) {
    const std::string level = entity("wake", "idTarget_Count", script("leverToggle", "fm_lever = \"panel\";")) +
                              entity("panel", "idMover", script("leverPanel", "e_Light = \"light\"; fm_lever = \"lever\"; bDisabled = 1;") + targets({"msf_func_mover_exterior_tube", "told"})) +
                              entity("lever", "idMover", "") + entity("light", "idDynamicEntity", kHide) + counter("told") + entity("msf_target_relay_spawn_backup_vehicle", "idTarget_Count", "call = \"car\";") +
                              entity("msf_func_mover_exterior_tube", "idMover", at(0, 0, 100) + script("feltriteDigger")) + entity("msf_func_mover_left_door", "idMover", "") +
                              entity("msf_func_mover_right_door", "idMover", "") + entity("msf_func_mover_interior_top_tube", "idMover", "") + entity("msf_func_mover_interior_bottom_tube", "idMover", "");
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(!offers(r, "panel"));
    use(r, "panel");
    r.steps(60);
    CHECK(!there(r, "light"));
    set(r, "wake");
    r.steps(1);
    CHECK(offers(r, "panel"));
    use(r, "panel"), use(r, "panel");
    r.steps(60);
    r.take();
    CHECK(!offers(r, "panel") && there(r, "light") && !r.world.find("msf_target_relay_spawn_backup_vehicle"));
    CHECK(r.count(Type::ScriptCall, "car") == 1 && r.count(Type::ScriptCall, "told") == 1);
    const Vec3 up = r.world.find("lever")->axis.z;
    CHECK(std::fabs(up.z - std::cos(51 * kPi / 180)) < 0.001f);
    reload(r, level);
    r.steps(60 * 20);
    const auto yaw = [&](const char* n) { return std::atan2(r.world.find(n)->axis.x.y, r.world.find(n)->axis.x.x) * 180 / kPi; };
    CHECK(std::fabs(r.world.find("msf_func_mover_exterior_tube")->origin.z - 228) < 0.1f);
    CHECK(std::fabs(yaw("msf_func_mover_left_door") + 59) < 0.1f && std::fabs(yaw("msf_func_mover_right_door") - 59) < 0.1f);
    CHECK(std::fabs(r.world.find("msf_func_mover_interior_top_tube")->origin.z - 14) < 0.1f && std::fabs(r.world.find("msf_func_mover_interior_bottom_tube")->origin.z + 14) < 0.1f);
}

TEST(a_sample_calls_its_guards_and_a_hatch_falls_open) {
    Rig r;
    CHECK(r.load(entity("sample", "idProp_Moveable", script("feltriteSample") + targets({"note"})) + counter("note") + entity("msf_triggers_trigger_8", "idTarget_Count", "call = \"guards\";") +
                 entity("hatch", "idMover", script("ms_trailer_hatch"))));
    r.world.spawnPlayer();
    set(r, "hatch"), set(r, "hatch");
    r.steps(120);
    CHECK(std::fabs(std::fabs(std::atan2(r.world.find("hatch")->axis.y.z, r.world.find("hatch")->axis.y.y)) * 180 / kPi - 80.93f) < 0.1f);
    // Not through the machine, before that is open.
    CHECK(r.world.find("sample")->script->idle());
    set(r, "sample");
    r.steps(1);
    CHECK(!r.world.find("sample")->script->idle());
    r.world.itemTaken(r.world.find("sample")->id);
    r.steps(2);
    r.take();
    CHECK(r.count(Type::ScriptCall, "guards") == 1 && r.count(Type::ScriptCall, "note") == 0 && !there(r, "sample"));
}

TEST(only_who_brings_the_sample_gets_over_the_bridge) {
    const std::string job = "jobs/wasteland1/wellspring/feltritesample", open = "jobs/wasteland1/hidden/kvasir_entrance_open";
    const std::string level = entity("box", "idMover", script("mover_kvasir_intercom")) + counter("target_relay_startbridge") + counter("target_jobs_givenote_kvs_bridge") + counter("speaker_bridge_rotors") +
                              counter("target_jobs_givenote_kvasirelevator") + entity("bridge_collision", "idDynamicEntity", kHide);
    Rig r;
    r.files["job/" + job] = r.files["job/" + open] = "{ edit = { } }";
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(offers(r, "box"));
    use(r, "box");
    CHECK(!offers(r, "box"));
    r.steps(60 * 8);
    r.take();
    CHECK(offers(r, "box") && r.count(Type::Signal, "voice") == 1 && r.count(Type::ScriptCall) == 0 && r.jobs.state(open) == JobState::None);
    r.world.applyJob(job, JobState::Accepted);
    use(r, "box");
    CHECK(r.jobs.state(open) == JobState::Completed);
    r.steps(60);
    CHECK(!there(r, "bridge_collision"));
    reload(r, level);
    r.steps(60 * 40);
    r.take();
    CHECK(there(r, "bridge_collision") && r.count(Type::ScriptCall, "speaker_bridge_rotors") == 1 && r.count(Type::ScriptCall, "target_jobs_givenote_kvasirelevator") == 1);
    CHECK(!offers(r, "box"));
}

TEST(a_place_on_the_table_waits_to_be_asked_for) {
    Rig r;
    CHECK(r.load(entity("place", "idMover", script("feltrite_down")) + counter("target_actionscript_introvo") + counter("target_jobs_givenote_give") + counter("target_jobs_givenote_analyze")));
    r.world.spawnPlayer();
    use(r, "place");
    r.steps(2);
    r.take();
    CHECK(!there(r, "place") && !offers(r, "place") && r.count(Type::ScriptCall) == 0);
    set(r, "place");
    r.steps(2);
    CHECK(there(r, "place") && offers(r, "place"));
    use(r, "place");
    r.steps(2);
    r.take();
    CHECK(!there(r, "place") && r.count(Type::ScriptCall, "target_actionscript_introvo") == 1 && r.count(Type::ScriptCall, "target_jobs_givenote_give") == 1 && r.count(Type::ScriptCall, "target_jobs_givenote_analyze") == 1);
}

TEST(he_asks_until_the_crossbow_is_taken) {
    int taken = 0;
    Rig r;
    PlayerQuery q;
    q.gameState = [&](const std::string&) { return taken; };
    r.world.setPlayerQuery(q);
    CHECK(r.load(entity("ask", "idTarget_Count", "call = \"dan_pickup_repeat\";") + counter("target_actionscript_repeat_crossbow")));
    r.world.spawnPlayer();
    set(r, "ask");
    r.steps(60 * 15);
    r.take();
    CHECK(r.count(Type::ScriptCall, "target_actionscript_repeat_crossbow") == 2);
    taken = 1;
    r.steps(60 * 30);
    r.take();
    CHECK(r.count(Type::ScriptCall, "target_actionscript_repeat_crossbow") == 0);
}

TEST(a_trigger_works_again_for_what_came_since) {
    const std::string level = entity("near", "idTrigger", at(0, 0, 0) + kBox + targets({"first", "second"})) + entity("other", "idTrigger", at(1000, 0, 0) + kBox + targets({"always"})) + counter("always") +
                              entity("first", "idTarget_Count", "repeat = true; call = \"first\";", "lay/a") + entity("second", "idTarget_Count", "repeat = true; call = \"second\";", "lay/b");
    Rig r;
    const auto visit = [&] {
        for (float x : {0.f, 1000.f, 3000.f}) r.put(x), r.steps(5);
        r.take();
    };
    WorldOptions o;
    o.layers = std::vector<std::string>{"lay/a"};
    CHECK(r.load(level, o));
    r.world.spawnPlayer();
    visit();
    CHECK(r.count(Type::ScriptCall, "first") == 1 && r.count(Type::ScriptCall, "always") == 1);
    for (const char* layer : {"lay/a", "lay/b"}) {
        const std::vector<uint8_t> state = r.world.saveState();
        o.state = &state;
        o.layers = std::vector<std::string>{layer};
        CHECK(r.load(level, o) && r.world.stateProblem().empty());
        r.world.spawnPlayer();
        visit();
        CHECK(r.count(Type::ScriptCall, "first") == 0 && r.count(Type::ScriptCall, "always") == 0);
        CHECK(r.count(Type::ScriptCall, "second") == (std::string(layer) == "lay/b" ? 1 : 0));
    }
}

TEST(a_place_to_arrive_at_may_lack_its_number) {
    Rig r;
    CHECK(r.load(entity("gate_1", "idPlayerStart", at(70, 0, 0)) + entity("box_1", "idMover", "")));
    CHECK(r.world.spawnPlayer("gate") != kNoEntity && r.world.get(r.world.player())->origin.x == 70);
    CHECK(r.world.spawnPlayer("box") == kNoEntity && r.world.spawnPlayer("nowhere") == kNoEntity);
}

TEST(a_garage_lets_out_but_not_who_just_came) {
    Rig r;
    CHECK(r.load(entity("camera", "idTownGarageCamera", "wastelandExitMap = \"game/out\"; wastelandExitLocation = \"gate_vehicle\";") + entity("by_car", "idPlayerStart", at(9, 0, 0) + targets({"camera"}))));
    r.world.spawnPlayer("by_car");
    r.steps(30);
    r.take();
    CHECK(r.count(Type::LevelTransition) == 0);
    set(r, "camera");
    r.steps(2);
    r.take();
    CHECK(r.count(Type::LevelTransition, "game/out") == 1);
}

// Crossed before the story was that far: on the next visit it asks again. One that sets off anything else stays used up.
TEST(a_trigger_that_only_asks_works_again_on_the_next_visit) {
    const std::string level = entity("hatch", "idTrigger", at(0, 0, 0) + kBox + targets({"ask"})) + entity("ask", "idTarget_TestPlayerState", targets({"way"})) + counter("way") +
                              entity("other", "idTrigger", at(1000, 0, 0) + kBox + targets({"bang"})) + counter("bang");
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    for (const int visit : {0, 1}) {
        for (float x : {0.f, 1000.f, 3000.f, 0.f, 3000.f}) r.put(x), r.steps(5);
        r.take();
        CHECK(r.count(Type::ScriptCall, "way") == 1 && r.count(Type::ScriptCall, "bang") == (visit ? 0 : 1));
        const std::vector<uint8_t> state = r.world.saveState();
        WorldOptions o;
        o.state = &state;
        CHECK(r.load(level, o));
        r.world.spawnPlayer();
    }
}

TEST(a_trigger_that_only_asks_is_not_used_up_by_a_no) {
    const auto box = [](const char* name, const char* asks, const char* job, const std::string& more) {
        return entity(name, "idTrigger", at(0, 0, 0) + kBox + targets({asks})) + entity(asks, "idTarget_TestPlayerState", "requiredJobsList = { num = 1; item[0] = { job = \"" + std::string(job) + "\"; minStatus = \"JOBSTATUS_READYTOTURNIN\"; } } " + more);
    };
    Rig r;
    r.files["job/first"] = r.files["job/second"] = "{ edit = { } }";
    CHECK(r.load(box("one", "ask_one", "first", targets({"talk_one"})) + box("two", "ask_two", "second", targets({"talk_two"})) + counter("talk_one") + counter("talk_two")));
    r.world.spawnPlayer();
    const auto pass = [&](const char* ready) {
        r.world.jobs().setState(ready, JobState::ReadyToTurnIn, "test");
        r.put(3000, 0), r.steps(60), r.put(0, 0), r.steps(60), r.put(3000, 0), r.steps(60);
        r.take();
    };
    pass("first");
    CHECK(r.count(Type::ScriptCall, "talk_one") == 1 && r.count(Type::ScriptCall, "talk_two") == 0);
    pass("second");
    CHECK(r.count(Type::ScriptCall, "talk_two") == 1 && r.count(Type::ScriptCall, "talk_one") == 0);
    pass("second");
    CHECK(r.count(Type::ScriptCall, "talk_two") == 0);
}

TEST(nor_is_a_relay_on_the_way_to_the_question) {
    Rig r;
    r.files["job/first"] = "{ edit = { } }";
    const std::string asks = entity("ask", "idTarget_TestPlayerState", "requiredJobsList = { num = 1; item[0] = { job = \"first\"; minStatus = \"JOBSTATUS_READYTOTURNIN\"; } } " + targets({"talk"}));
    CHECK(r.load(entity("late", "idTarget_Count", "delay = 0.5; " + targets({"ask"})) + entity("more", "idTarget_Count", targets({"ask", "door"})) + asks + counter("talk") + counter("door")));
    r.world.spawnPlayer();
    const auto call = [&](const char* name) {
        set(r, name), r.steps(60);
        r.take();
        return r.count(Type::ScriptCall, "talk");
    };
    CHECK(call("late") == 0);
    CHECK(call("more") == 0 && r.count(Type::ScriptCall, "door") == 1);
    r.world.jobs().setState("first", JobState::ReadyToTurnIn, "test");
    CHECK(call("more") == 0);  // that one did something: once
    CHECK(call("late") == 1);
    CHECK(call("late") == 0);
}

TEST(a_gate_asks_again_on_the_next_visit) {
    const std::string level = entity("ask", "idTarget_TestPlayerState", targets({"way"})) + counter("way");
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    for (const bool resume : {true, false}) {
        set(r, "ask"), set(r, "ask");
        r.steps(3);
        r.take();
        CHECK(r.count(Type::ScriptCall, "way") == (resume ? 1 : 0));  // resumed the second time round: still used up
        const std::vector<uint8_t> state = r.world.saveState();
        WorldOptions o;
        o.state = &state, o.resume = resume;
        CHECK(r.load(level, o));
        if (!resume) r.world.spawnPlayer();
    }
    set(r, "ask");
    r.steps(3);
    r.take();
    CHECK(r.count(Type::ScriptCall, "way") == 1);
}
