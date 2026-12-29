// The scripts of entities_deadcity.cpp and triggers that wait for a look, in made-up levels.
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
bool there(Rig& r, const std::string& name) {
    const Entity* e = r.world.find(name);
    return e && e->present();
}
Vec3 where(Rig& r, const char* name) { return r.world.find(name)->origin; }
void reload(Rig& r, const std::string& level) {
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(level, o) && r.world.stateProblem().empty() && r.world.saveState() == state);
}
std::string counter(const char* name) { return entity(name, "idTarget_Count", std::string("repeat = true; call = \"") + name + "\";"); }
std::string call(const char* name, const char* function) { return entity(name, "idTarget_Count", std::string("repeat = true; call = \"") + function + "\";"); }
std::string mover(const char* name, const std::string& more = {}) { return entity(name, "idMover", more); }
std::string lamps(const char* prefix) {
    std::string s;
    for (const char* color : {"red", "green"})
        for (int i = 1; i <= 6; ++i) s += entity(std::string(prefix) + color + std::to_string(i), "idDynamicEntity", kHide);
    return s;
}
std::string lampFields(const char* prefix) {
    std::string s;
    for (const char* color : {"red", "green"})
        for (int i = 1; i <= 6; ++i) s += std::string(color) + "_light" + std::to_string(i) + " = \"" + prefix + color + std::to_string(i) + "\"; ";
    return s;
}

}  // namespace

TEST(a_facing_trigger_wants_a_look) {
    Rig r;
    CHECK(r.load(entity("look", "idTrigger_Facing", kBox + "facingTarget = \"spot\";\n" + targets({"seen"})) + entity("spot", "idInfo_Trigger_Facing_Target", at(1000, 0, 40) + "radius = { value = 400; }") +
                 entity("asleep", "idTrigger_Facing", kBox + "triggerFirst = true; facingTarget = \"spot\";\n" + targets({"woken"})) + counter("seen") + counter("woken")));
    r.world.spawnPlayer();
    r.world.setTransform(r.world.player(), {0, 0, 0}, Axis::fromAngles(0, 90, 0));
    r.steps(5);
    r.take();
    CHECK(r.count(Type::ScriptCall) == 0);
    r.world.setTransform(r.world.player(), {0, 0, 0}, Axis::fromAngles(0, 20, 0));
    r.steps(5);
    r.take();
    CHECK(r.count(Type::ScriptCall, "seen") == 1 && r.count(Type::ScriptCall, "woken") == 0);
    set(r, "asleep");
    r.steps(3);
    r.take();
    CHECK(r.count(Type::ScriptCall, "seen") == 0 && r.count(Type::ScriptCall, "woken") == 1);
}

TEST(the_store_gate_breaks_the_power_and_opens_once_it_is_back) {
    const std::string level = mover("gate", script("convenience_store_gate_switch", "red_light = \"red\"; green_light = \"green\"; door = \"leaf\"; generator = \"power\"; gate_swtich = \"lever\"; switch_state = 1; first_use = 1;")) +
                              mover("power", script("convenience_store_electrical_switch", lampFields("p") + "gate_switch = \"gate\"; electrical_switch = \"breaker\"; enabled = 0;")) + mover("leaf") + mover("lever") + mover("breaker") +
                              lamps("p") + entity("red", "idDynamicEntity", "") + entity("green", "idDynamicEntity", kHide) + entity("market_mutants_enable_relay_1", "idTarget_Count", "call = \"wave\";");
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(offers(r, "gate") && !offers(r, "power"));
    use(r, "power"), use(r, "gate"), use(r, "gate");
    r.steps(60 * 3);
    CHECK(std::fabs(where(r, "leaf").x - 16) < 0.1f && !offers(r, "gate") && offers(r, "power") && there(r, "pred6") && !there(r, "green"));
    reload(r, level);
    use(r, "power");
    r.steps(60 * 5);
    r.take();
    CHECK(r.count(Type::ScriptCall, "wave") == 1 && there(r, "pgreen3") && !there(r, "pgreen4") && !offers(r, "power") && !offers(r, "gate"));
    reload(r, level);
    r.steps(60 * 19);
    CHECK(!there(r, "pred6") && offers(r, "gate") && there(r, "red"));
    r.steps(60 * 3);
    CHECK(there(r, "red"));  // it does not blink any more
    use(r, "gate");
    r.steps(60 * 4);
    CHECK(std::fabs(where(r, "leaf").x - 96) < 0.1f && there(r, "green") && !there(r, "red") && !offers(r, "gate"));
}

TEST(the_mall_gate_folds_up_once_there_is_power) {
    const std::string level = mover("breaker", script("mall_breaker_switch", "enabled = 1; switch = \"lever\"; " + lampFields("m"))) + mover("lever") + lamps("m") +
                              entity("mall_power_start", "idTarget_Count", "call = \"started\";") + entity("mall_power_finish", "idTarget_Count", targets({"switch"})) +
                              mover("switch", script("mall_gate_switch", "enabled = 0; switch = \"lever2\"; red_light1 = \"red\"; green_light1 = \"green\";")) + mover("lever2") + entity("red", "idDynamicEntity", "") +
                              entity("green", "idDynamicEntity", kHide) + entity("mall_gate_switch_activated", "idTarget_Count", "call = \"told\";") + call("accordian_gate", "accordian_gate") + mover("func_mover_90", at(0, 0, 0)) +
                              entity("func_dynamic_365", "idDynamicEntity", at(0, 200, 50) + kHide) + mover("func_mover_52") + entity("func_dynamic_98", "idDynamicEntity", at(0, -100, 0), "lay/off");
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(offers(r, "breaker") && !offers(r, "switch"));
    r.steps(45);
    CHECK(!there(r, "red"));
    r.steps(30);
    CHECK(there(r, "red"));
    use(r, "breaker");
    r.steps(60 * 21);
    CHECK(!offers(r, "switch"));
    r.steps(60 * 3);
    CHECK(offers(r, "switch") && there(r, "red") && !offers(r, "breaker"));
    r.steps(45);
    CHECK(there(r, "red"));
    use(r, "switch");
    r.steps(60 * 5);
    r.take();
    CHECK(r.count(Type::ScriptCall, "started") == 1 && r.count(Type::ScriptCall, "told") == 1 && there(r, "green") && !offers(r, "switch"));
    reload(r, level);
    r.steps(60 * 30);
    CHECK(lengthSq(where(r, "func_mover_90") - Vec3{0, 200, 50}) < 0.1f && lengthSq(where(r, "func_mover_52") - Vec3{0, -100, 0}) < 0.1f);
    CHECK(std::fabs(r.world.find("func_mover_90")->axis.x.x - std::cos(30 * kPi / 180)) < 0.001f);
}

TEST(two_triggers_take_turns_at_a_heavy_door) {
    const std::string level = mover("mri_door1", at(-2656, 702, 3208) + script("mri_door_1", "current_state = 0; desired_state = 0; red_light = \"red\"; green_light = \"green\";")) + entity("red", "idDynamicEntity", "") +
                              entity("green", "idDynamicEntity", kHide) + entity("in", "idTrigger", kBox + "triggerOnce = false;\n" + script("toggle_trigger", "enabled = 1; target = \"out\";") + targets({"mri_door1"})) +
                              entity("out", "idTrigger", at(500, 0, 0) + kBox + "triggerOnce = false;\n" + script("toggle_trigger", "enabled = 0; target = \"in\";") + targets({"mri_door1"}));
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.put(500);
    r.steps(180);
    CHECK(where(r, "mri_door1").y == 702 && !r.world.find("out")->activatable);
    r.put(0);
    r.steps(180);
    CHECK(std::fabs(where(r, "mri_door1").y - 631.38f) < 0.1f && there(r, "green") && !there(r, "red"));
    reload(r, level);
    CHECK(!r.world.find("in")->activatable && r.world.find("out")->activatable);
    r.put(500);
    r.steps(180);
    CHECK(std::fabs(where(r, "mri_door1").y - 702.63f) < 0.1f && there(r, "red"));
}

TEST(the_dispenser_makes_rockets_when_there_are_none_left) {
    const std::string level = mover("box", script("rocket_dispenser", "rocket = \"rocket\"; cover1 = \"lid\"; cover1_light = \"l1\"; cover2 = \"flap\"; cover2_light = \"l2\"; lights = \"l3\"; gui = \"screen\"; active = 0; enabled = 0; first_use = 1;")) +
                              mover("lid") + mover("flap") + entity("rocket", "idDynamicEntity", "") + entity("l1", "idRegimeTile", "") + entity("l2", "idRegimeTile", "") + entity("l3", "idRegimeTile", "") + entity("screen", "idGuiEntity", "") +
                              entity("here", "idTarget_Count", "", "lay/job/dc/upgrade_defib");
    Rig r;
    int rockets = 0;
    r.world.setPlayerQuery({[&](const std::string& item) { return item == "ammo/regimerocketlauncher/standard" ? rockets : 0; }, {}});
    WorldOptions o;
    o.layers = {"lay/job/dc/upgrade_defib"};
    CHECK(r.load(level, o));
    r.world.spawnPlayer();
    r.steps(150);
    CHECK(!there(r, "box") && std::fabs(where(r, "flap").z + 8) < 0.1f);
    set(r, "box");
    r.steps(2);
    r.take();
    CHECK(r.count(Type::ItemGiven, "ammo/regimerocketlauncher/standard") == 1 && !there(r, "rocket") && there(r, "box") && !offers(r, "box"));
    r.steps(60 * 14);
    CHECK(offers(r, "box") && there(r, "rocket"));
    use(r, "box");
    rockets = 4;
    r.steps(60 * 20);
    r.take();
    CHECK(r.count(Type::ItemGiven) == 1 && !offers(r, "box"));
    rockets = 0;
    r.steps(60 * 16);
    CHECK(offers(r, "box") && std::fabs(where(r, "flap").z + 8) < 0.1f);
    set(r, "box");
    r.steps(2);
    CHECK(!offers(r, "box") && !there(r, "l1") && !there(r, "screen"));
}

TEST(gates_fall_boards_shake_and_floors_come_down) {
    Rig r;
    std::string floors;
    for (const char* n : {"func_mover_4", "func_mover_5", "func_mover_6", "func_mover_7"}) floors += mover(n, at(0, 0, 300) + kHide);
    CHECK(r.load(mover("gate", script("streets_gate_1")) + mover("kick", script("highway_door_kick")) + mover("boards", at(10, 0, 0) + script("window_boards")) + mover("leaf", script("hospital_exterior_door", "state = 1;")) + floors +
                 call("fall", "apartment_collapse") + entity("mri_wall_clean", "idDynamicEntity", "") + entity("mri_wall_broken", "idDynamicEntity", kHide) + entity("mri_wall_stage2", "idDynamicEntity", kHide) +
                 entity("mri_wall_clip", "idDynamicEntity", "") + call("wall", "mri_mutant_seq") + entity("mri_mutant_spawn", "idTarget_Count", "call = \"comes\";")));
    r.world.spawnPlayer();
    for (const char* n : {"gate", "gate", "kick", "boards", "leaf", "fall", "wall"}) set(r, n);
    r.steps(3);
    CHECK(where(r, "boards").x > 10.1f);
    r.steps(5);
    CHECK(where(r, "func_mover_7").z > 440);
    r.steps(90);
    const auto turned = [&](const char* n) { return std::acos(clampf((r.world.find(n)->axis.x.x + r.world.find(n)->axis.y.y + r.world.find(n)->axis.z.z - 1) / 2, -1, 1)) * 180 / kPi; };
    CHECK(std::fabs(turned("gate") - 95) < 0.1f && std::fabs(turned("kick") - 100) < 0.1f && std::fabs(where(r, "boards").x - 10) < 0.01f);
    CHECK(std::fabs(where(r, "func_mover_7").z - 300) < 0.1f && there(r, "func_mover_4") && std::fabs(where(r, "leaf").y + 64) < 0.1f);
    set(r, "leaf");
    r.steps(60 * 10);
    r.take();
    CHECK(std::fabs(where(r, "leaf").y) < 0.1f && there(r, "mri_wall_broken") && !there(r, "mri_wall_clean") && !there(r, "mri_wall_clip") && r.count(Type::ScriptCall, "comes") == 1);
}

TEST(the_screens_of_the_scanner_go_out) {
    Rig r;
    CHECK(r.load(entity("mri_screen", "idDynamicEntity", "") + entity("mri_glowy", "idDynamicEntity", "") + call("taken", "mri_room_screen_fade")));
    r.world.spawnPlayer();
    set(r, "taken");
    r.steps(60 * 3);
    CHECK(there(r, "mri_screen") && there(r, "mri_glowy"));
    r.steps(70);
    CHECK(!there(r, "mri_screen") && !there(r, "mri_glowy"));
}

TEST(only_strangers_are_sent_away) {
    Rig r;
    CHECK(r.load(entity("out", "idTrigger", kBox + "aiCanActivate = true; triggerOnce = false; wait = 0.05; call = \"removeEntity\";") + entity("mutant", "idAI2", at(300, 0, 0)) + call("run", "spawnFleeingMutants") +
                 entity("target_spawn_23", "idTarget_Count", "repeat = true; call = \"one\";") + entity("target_spawn_24", "idTarget_Count", "repeat = true; call = \"two\";") + entity("target_spawn_26", "idTarget_Count", "repeat = true; call = \"three\";")));
    r.world.spawnPlayer();
    r.put(0);
    r.steps(10);
    CHECK(r.world.player() != kNoEntity && r.world.find("mutant"));
    r.world.setTransform(r.world.find("mutant")->id, {0, 0, 0}, Axis());
    r.steps(10);
    CHECK(r.world.player() != kNoEntity && !r.world.find("mutant"));
    set(r, "run");
    r.steps(60 * 40);
    r.take();
    CHECK(r.count(Type::ScriptCall, "one") == 4 && r.count(Type::ScriptCall, "two") == 4 && r.count(Type::ScriptCall, "three") == 3);
}

TEST(a_gas_bottle_breaks_once_and_opens_the_way) {
    const std::string bottle = "breakFromTrigger = true; explodes = true; explodeDamage = \"damage/bang\"; health = 20;\n";
    Rig r;
    CHECK(r.load(entity("one", "idProp_Breakable", at(0, 0, 0) + bottle + targets({"door"})) + entity("two", "idProp_Breakable", at(2000, 0, 0) + bottle + targets({"door"})) + entity("firm", "idProp_Breakable", at(4000, 0, 0) + "breakFromTrigger = false; explodes = true;") +
                 entity("door", "idTarget_Count", "count = 1; delay = 0.2; call = \"open\";" + targets({"one", "two", "firm"}))));
    r.world.spawnPlayer();
    const auto hit = [&](const char* name) { r.world.strike(r.world.find(name)->id, {25, "", r.world.player()}); };
    hit("one"), hit("one");
    r.steps(8);
    CHECK(!there(r, "one") && there(r, "two"));
    r.steps(60);
    r.take();
    CHECK(r.count(Type::Signal, "break") == 2 && r.count(Type::ScriptCall, "open") == 1);
    CHECK(!there(r, "one") && !there(r, "two") && there(r, "firm"));
}

TEST(a_door_falls_outwards_and_is_a_bridge) {
    // It stands across a way that leads along x, and leans over a little already.
    const std::string leans = "spawnOrientation = { mat = { mat[0] = { x = 0; y = -1; z = 0; } mat[1] = { x = 0.9659; y = 0; z = -0.2588; } mat[2] = { x = 0.2588; y = 0; z = 0.9659; } } }\n";
    Rig r;
    CHECK(r.load(mover("door", leans + script("apartment_gate_1"))));
    r.world.spawnPlayer();
    CHECK(std::fabs(r.world.find("door")->axis.z.x - 0.2588f) < 0.001f);
    set(r, "door");
    r.steps(90);
    const Axis& a = r.world.find("door")->axis;
    CHECK(a.z.x > 0.99f && std::fabs(a.z.y) < 0.01f && a.z.z > 0.05f && a.x.y < -0.999f);
}
