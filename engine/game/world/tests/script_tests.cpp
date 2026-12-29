// The script objects and the small classes of entities_script.cpp and entities_effects.cpp, in made-up levels.
#include "engine/game/world/script_machine.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

const std::string kHide = "flags = { hide = true; }\n";

std::string script(const std::string& type, const std::string& more = {}) { return "scriptObject = { type = \"" + type + "\"; " + more + " }\n"; }

// Puts the level away and takes it up again where it was.
void reload(Rig& r, const std::string& level) {
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(level, o) && r.world.stateProblem().empty());
    CHECK(r.world.saveState() == state);
}
bool there(Rig& r, const char* name) {
    const Entity* e = r.world.find(name);
    return e && e->present();
}
void set(Rig& r, const char* name) { r.world.activateByName(name, r.world.player()); }
void use(Rig& r, const char* name) { r.world.use(r.world.find(name)->id, r.world.player()); }
bool offers(Rig& r, const char* name) { return r.world.promptOf(*r.world.find(name)) != nullptr; }

}  // namespace

TEST(a_charge_waits_for_its_sounds_to_end) {
    for (const bool known : {false, true}) {
        Rig r;
        if (known) r.world.setSoundSeconds([](const std::string& name, bool voiceOver) { return voiceOver ? 0 : name == "weapon/grenades/pin" ? 1.5 : name == "weapon/dropbomb/bell" ? 3 : 0; });
        CHECK(r.load(entity("charge", "idMover", at(10, 0, 0) + script("c4", "e_SolidC4 = \"solid\"; f_TimerLength = 2;")) + entity("solid", "idDynamicEntity", kHide)));
        r.world.spawnPlayer();
        use(r, "charge");
        const int gone = int((known ? 1.5 + 2.1 + 3 + 1 : 0.7 + 2.1 + 1 + 1) * 60);
        r.steps(gone - 6);
        CHECK(there(r, "solid"));
        r.steps(12);
        CHECK(!there(r, "solid"));
    }
}

TEST(a_charge_is_laid_and_a_chain_of_explosions_follows) {
    const auto emitter = [](const char* name, const char* next, const char* more) {
        return entity(name, "idParticleEmitter", "startOff = true; cycleTrigger = true; startDelay = 150; particleSystem = \"boom\"; " + targets({next}) + more);
    };
    const std::string level = entity("charge", "idMover", at(10, 0, 0) + kHide + script("c4", "e_SolidC4 = \"solid\"; f_TimerLength = 2;") + targets({"never"})) +
                              entity("solid", "idDynamicEntity", kHide) + entity("func_dynamic_133", "idDynamicEntity", kHide) + entity("func_dynamic_134", "idDynamicEntity", "") +
                              entity("func_mover_1", "idMover", "") + entity("never", "idTarget_Count", "call = \"never\";") +
                              entity("fx_barricade_explosion_relay", "idTarget_Count", targets({"e1"})) + emitter("e1", "e2", "") + emitter("e2", "e3", "") + emitter("e3", "last", "") +
                              entity("last", "idTarget_Count", targets({"wall", "take", "job"})) + entity("wall", "idDynamicEntity", "") +
                              entity("take", "idTarget_RemoveItems", "itemList = { num = 1; item[0] = { item = \"pack\"; } }") + entity("job", "idTarget_Job", "jobDecl = \"bridge\";") +
                              entity("show", "idTarget_Show", targets({"charge"}));
    Rig r;
    r.files["job/bridge"] = "{ edit = { } }";
    PlayerQuery q;
    q.items = [](const std::string& item) { return item == "pack" ? 3 : 0; };
    r.world.setPlayerQuery(q);
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(!offers(r, "charge"));
    use(r, "charge");
    r.steps(60);
    CHECK(there(r, "func_mover_1"));
    set(r, "show");
    r.steps(1);
    CHECK(offers(r, "charge"));
    use(r, "charge");
    CHECK(!there(r, "charge") && !there(r, "func_mover_1") && !there(r, "func_dynamic_134") && there(r, "solid") && there(r, "func_dynamic_133"));
    r.steps(100);
    reload(r, level);
    r.world.setPlayerQuery(q);
    r.world.takeEvents();
    r.steps(150);
    CHECK(there(r, "solid") && there(r, "wall"));
    r.steps(60);
    r.take();
    CHECK(!there(r, "solid") && !there(r, "func_dynamic_133") && r.count(Type::Signal, "effect") >= 1);
    r.steps(60);
    r.take();
    CHECK(!there(r, "wall") && r.jobs.state("bridge") == JobState::Completed && r.count(Type::JobReward, "JOBREWARD_ITEM_REMOVE") == 1 && r.count(Type::ScriptCall, "never") == 0);
    for (const Event& e : r.seen)
        if (e.type == Type::JobReward) CHECK(e.text2 == "pack" && e.value == 3);
}

TEST(a_hidden_emitter_is_lit_first_whatever_it_starts_as) {
    Rig r;
    CHECK(r.load(entity("a", "idParticleEmitter", "startOff = true; flags = { hide = true; } particleSystem = \"fire\";") + entity("b", "idParticleEmitter", "startOff = false; flags = { hide = true; } particleSystem = \"fire\";")));
    r.world.spawnPlayer();
    for (const bool on : {true, false}) {
        set(r, "a"), set(r, "b");
        r.steps(2);
        r.take();
        CHECK(r.count(Type::Signal, on ? "effect on" : "effect off") == 2);
        CHECK(r.world.find("a")->present() && r.world.find("b")->present());
    }
}

TEST(emitters_switch_repeat_and_pass_on) {
    const std::string level = entity("fire", "idParticleEmitter", "startOff = true; flags = { hide = true; } cycleTrigger = false; particleSystem = \"fire\"; " + targets({"n"})) +
                              entity("smoke", "idParticleEmitter", "startOff = false; cycleTrigger = false; particleSystem = \"smoke\";") +
                              entity("spark", "idEntityFx", "startOff = true; cycleTrigger = true; actionDelay = 1; fxEffect = \"fx/spark\";") + entity("n", "idTarget_Count", "repeat = true; call = \"n\";");
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(!r.world.find("fire")->present());
    for (const char* n : {"fire", "smoke", "spark", "spark"}) set(r, n);
    r.steps(2);
    CHECK(r.world.find("fire")->present());
    r.take();
    CHECK(r.count(Type::Signal, "effect on") == 1 && r.count(Type::Signal, "effect off") == 1 && r.count(Type::Signal, "effect") == 0 && r.count(Type::ScriptCall, "n") == 1);
    set(r, "fire");
    r.steps(70);
    r.take();
    CHECK(r.count(Type::Signal, "effect off") == 1 && r.count(Type::Signal, "effect") == 1 && r.count(Type::Unhandled) == 0);
}

TEST(a_dish_turns_only_for_its_job) {
    const std::string level = entity("switch", "idMover", script("dish_switch", "switch_handle = \"handle\";") + targets({"call", "ready"})) + entity("handle", "idMover", "") +
                              entity("call", "idTarget_Count", "call = \"radio_dish_rotate\";") + entity("radio_tower_dish", "idMover", "") +
                              entity("ready", "idTarget_Job", "jobDecl = \"jobs/wasteland1/outrigger/repair_radio_tower\"; action = \"TARGETJOB_READYTOTURNIN\";");
    Rig r;
    r.files["job/jobs/wasteland1/outrigger/repair_radio_tower"] = "{ edit = { } }";
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(!offers(r, "switch"));
    use(r, "switch");
    r.world.applyJob("jobs/wasteland1/outrigger/repair_radio_tower", JobState::Accepted);
    CHECK(offers(r, "switch"));
    use(r, "switch");
    CHECK(!offers(r, "switch"));
    r.steps(120);
    CHECK(r.jobs.state("jobs/wasteland1/outrigger/repair_radio_tower") == JobState::ReadyToTurnIn && r.world.find("handle")->axis.z.z < -0.99f);
    r.steps(420);
    const Vec3 x = r.world.find("radio_tower_dish")->axis.x;
    CHECK(std::fabs(std::atan2(x.y, x.x) * 180 / kPi - 110) < 0.5f);
}

TEST(gates_and_doors_of_scripts_move) {
    const std::string level = entity("up", "idMover", at(0, 0, 10) + script("damdoor", "distance = 90;")) + entity("down", "idMover", script("damdoor", "distance = -90;")) +
                              entity("secret", "idMover", script("wolf_secret_door")) + entity("wolf", "idMover", script("wolf_door")) + entity("kick", "idTarget_Count", "call = \"kickdooropen\";") +
                              entity("door_industrial_44", "idDoor_Parametric", "locked = true;") + entity("box", "idMover", script("shakebox")) +
                              entity("bridge", "idTarget_Count", "call = \"lower_outrigger_bridge\";") + entity("func_dynamic_osbridge_downposition", "idDynamicEntity", "") +
                              entity("func_dynamic_osbridge_upposition", "idDynamicEntity", "") + entity("tap", "idMover", script("rotatingSwitch", "waterSoundOn = \"\";") + targets({"n"})) +
                              entity("blocker", "idDoor_Blocker", "isActuallyUseable = true; useSound = \"creak\"; " + targets({"n"})) + entity("sheet", "idDoor_Blocker", "locked_sound = \"no\";") +
                              entity("n", "idTarget_Count", "repeat = true; call = \"n\";") + entity("once", "idMover", script("switch_single_use") + targets({"n"}));
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(!there(r, "func_dynamic_osbridge_downposition") && offers(r, "wolf") && offers(r, "blocker") && !offers(r, "sheet"));
    for (const char* n : {"up", "down", "secret", "kick", "bridge"}) set(r, n);
    use(r, "wolf"), use(r, "tap"), use(r, "blocker"), use(r, "once"), use(r, "once");
    r.steps(45);
    CHECK(!offers(r, "wolf") && offers(r, "tap") && !offers(r, "once"));
    reload(r, level);
    r.steps(75);
    const auto pos = [&](const char* n) { return r.world.find(n)->origin; };
    CHECK(std::fabs(pos("up").z - 100) < 0.1f && std::fabs(pos("down").z + 90) < 0.1f);
    CHECK(length(pos("secret") - Vec3{8, 136, 0}) < 0.1f && length(pos("wolf") - Vec3{0, 136, 0}) < 0.1f);
    CHECK(!doorOf(r.world.find("door_industrial_44"))->locked() && there(r, "func_dynamic_osbridge_downposition") && !r.world.find("func_dynamic_osbridge_upposition"));
    set(r, "secret"), set(r, "up");
    r.steps(360);
    CHECK(length(pos("secret")) < 0.1f && length(pos("wolf")) < 0.1f && std::fabs(pos("up").z - 100) < 0.1f);
    set(r, "box");
    r.steps(2);
    const Vec3 x = r.world.find("box")->axis.x;
    CHECK(length(x - Vec3{1, 0, 0}) < 0.001f);
    r.steps(3);
    CHECK(length(r.world.find("box")->axis.x - x) < 1e-6f);
}

TEST(a_sheet_gives_what_it_covers_only_once) {
    const std::string level = entity("sheet", "idDoor_Blocker", "isActuallyUseable = true; " + targets({"take", "n"})) + entity("take", "idTarget_Remove", targets({"case"})) +
                              entity("case", "idMover", "") + entity("n", "idTarget_Count", "repeat = true; call = \"n\";");
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(offers(r, "sheet"));
    use(r, "sheet");
    r.steps(5);
    CHECK(!r.world.find("case") && !offers(r, "sheet"));
    reload(r, level);
    CHECK(!offers(r, "sheet"));
}

TEST(a_bottle_travels_along_its_rail) {
    const auto spawner = [](const char* name, const char* what) {
        return entity(name, "idTarget_Spawn", targets({what}) + "spawnEditable = { maxCount = 0; }\nentityDefs = { num = 1; item[0] = { name = \"" + what + "\"; text = \"generated/maps/game/test/" + what + ".decl\"; } }\n");
    };
    const std::string level = entity("box", "idMover", script("tankspline_switch", "lever = \"lever\"; cagelight_red = \"red\"; cagelight_green = \"green\";") + targets({"tank"})) + entity("lever", "idMover", "") +
                              entity("red", "idDynamicEntity", kHide) + entity("green", "idDynamicEntity", "") +
                              entity("tank", "idInfo", script("tankonspline", "anchor_spawner = \"anchor_spawn\"; tank_spawner = \"tank_spawn\";")) + spawner("anchor_spawn", "anchor") + spawner("tank_spawn", "bottle") +
                              entity("tank_point1", "idInfo", at(100, 0, 0)) + entity("rotate_tank1", "idMover", at(100, 50, 0)) + entity("tank_point2", "idInfo", at(150, 300, 0)) +
                              entity("rotate_tank2", "idMover", at(100, 300, 0)) + entity("tank_point_end", "idInfo", at(-50, 350, 0));
    Rig r;
    r.files["maps/game/test/anchor"] = "{ class = \"idMover\"; edit = { } }";
    r.files["maps/game/test/bottle"] = "{ class = \"idBreakable\"; edit = { } }";
    CHECK(r.load(level));
    r.world.spawnPlayer();
    use(r, "box");
    CHECK(!offers(r, "box") && there(r, "red") && !there(r, "green"));
    r.steps(400);
    reload(r, level);
    r.steps(500);
    const Entity* bottle = r.world.find("bottle");
    CHECK(bottle && bottle->bindParent != kNoEntity && length(bottle->origin - Vec3{100, 0, 0}) < 60 && bottle->origin.x > 90);
    r.steps(520);
    CHECK(bottle->active && bottle->origin.y > 250 && !offers(r, "box"));
    r.steps(200);
    CHECK(!r.world.find("bottle") && !r.world.find("anchor") && offers(r, "box") && there(r, "green") && !there(r, "red"));
    use(r, "box");
    r.steps(60);
    CHECK(!offers(r, "box") && moverOf(r.world.find("anchor_spawn")) == nullptr);
}

TEST(it_gets_dark_before_the_buggys_film_and_light_with_it) {
    Rig r;
    CHECK(r.load(entity("film", "idTarget_Count", "call = \"durar_start_cinematic\";")));
    r.world.spawnPlayer();
    set(r, "film");
    r.steps(80), r.take();
    CHECK(r.count(Type::Signal, "fade") == 1);
    r.steps(20), r.take();
    CHECK(r.count(Type::Signal, "fade") == 1 && std::any_of(r.seen.begin(), r.seen.end(), [](const Event& e) { return e.text == "fade" && e.value == 0; }));
}

TEST(the_buggy_is_handed_over) {
    const std::string level = entity("ask", "idTarget_Count", "call = \"durar_repeat_get_radio\";") + entity("target_actionscript_repeat_durar_pickupradio", "idTarget_Count", "repeat = true; call = \"asks\";") +
                              entity("film_over", "idTarget_Count", "call = \"durar_enable_vehicle_cinematic\";") +
                              entity("target_assign_vehicle_buggy", "idTarget_AssignVehicle", "keyDecl = \"inventory/keys/dunebuster\"; " + targets({"bay"})) + entity("bay", "idInfoGarageBay", at(7, 8, 9)) +
                              entity("target_relay_opendurargaragedoors", "idTarget_Count", "call = \"garage_open_durar\";") + entity("func_dynamic_dr_door_open_hiden_1", "idDynamicEntity", kHide) +
                              entity("func_dynamic_dr_door_closed_1", "idDynamicEntity", "");
    Rig r;
    r.files["job/jobs/wasteland1/hagar/hidden/pickup_towtruckradio"] = "{ edit = { } }";
    int radio = 0;
    PlayerQuery q;
    q.gameState = [&](const std::string& name) { return name == "gamestateint/wasteland1/firstvehicle/waitforradiopickup" ? radio : 0; };
    r.world.setPlayerQuery(q);
    CHECK(r.load(level));
    r.world.spawnPlayer();
    set(r, "ask");
    r.steps(1300);
    r.take();
    CHECK(r.jobs.state("jobs/wasteland1/hagar/hidden/pickup_towtruckradio") == JobState::Accepted && r.count(Type::ScriptCall, "asks") == 2);
    radio = 1;
    set(r, "film_over");
    r.steps(1300);
    r.take();
    CHECK(r.count(Type::ScriptCall, "asks") == 0 && r.count(Type::ItemGiven, "inventory/keys/dunebuster") == 1);
    CHECK(there(r, "func_dynamic_dr_door_open_hiden_1") && !there(r, "func_dynamic_dr_door_closed_1"));
    bool told = false;
    for (const Event& e : r.seen)
        if (e.type == Type::Signal && e.text == "vehicle") told = e.text2 == "inventory/keys/dunebuster" && e.entity == r.world.find("bay")->id;
    CHECK(told);
}

TEST(small_targets_do_their_part) {
    const std::string level = entity("t", "idTrigger", at(0, 0, 0) + "flags = { isActivatable = false; } playerCanActivate = false; playerVehicleCanActivate = true; triggerOnce = false; call = \"t\";" + kBox) +
                              entity("on", "idTarget_EnableTarget", targets({"t"})) + entity("off", "idTarget_MakeActivatable", "makeActivatable = false; " + targets({"t"})) +
                              entity("place", "idTarget_GiveSpecialEvent_Area", "areaDecl = \"areas/x\";") + entity("nowhere", "idTarget_GiveSpecialEvent_Area", "") +
                              entity("fan", "idFuncRotate", "rotateSpeed = { pitch = 0; yaw = 90; }") +
                              entity("blast", "idTarget_ApplyExplosionImpulse", at(1000, 0, 48) + "impulse = 0; radius = { value = 500; } damageDecl = \"damage/big\";") + entity("near", "idAI2", at(1100, 0, 0)) + entity("board", "idProp_Breakable", at(1200, 0, 0) + kBox) +
                              entity("far", "idAI2", at(1600, 0, 0)) + entity("page", "idTarget_TutorialGui", "declTutorial = \"x\"; " + targets({"voice"})) +
                              entity("voice", "idTarget_StartSoundShader", "soundToPlay = \"NULL\"; voToPlay = \"somebody/line\";") + entity("hold", "idTarget_EquipItem", "itemToEquip = \"weapon/pistol\";");
    Rig r;
    r.files["specialevent_area/areas/x"] = "{ edit = { areaHudText = \"#str_x\"; } }";
    r.files["damage/damage/big"] = "{ edit = { minDamage = 1000; maxDamage = 1000; } }";
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.put(0);
    r.world.setPlayerDriving(true);
    set(r, "t");
    r.steps(10);
    r.take();
    CHECK(r.count(Type::ScriptCall, "t") == 0);
    for (const char* n : {"on", "place", "nowhere", "blast", "page", "hold"}) set(r, n);
    r.steps(1);
    r.world.setPlayerDriving(false);
    r.steps(30);
    r.take();
    CHECK(r.count(Type::ScriptCall, "t") == 0 && r.count(Type::Signal, "area") == 1 && r.count(Type::Signal, "voice") == 1 && r.count(Type::Signal, "equip") == 1);
    CHECK(r.world.find("near")->actor->dead && !r.world.find("far")->actor->dead && !r.world.find("board")->present());
    reload(r, level);  // it is still on
    r.world.setPlayerDriving(true);
    r.steps(5);
    set(r, "off");
    r.steps(100);
    r.take();
    CHECK(r.count(Type::ScriptCall, "t") == 1);
    const Vec3 before = r.world.find("fan")->axis.x;
    r.steps(60);
    CHECK(std::fabs(dot(before, r.world.find("fan")->axis.x)) < 0.01f);
    set(r, "fan");
    r.steps(1);
    const Vec3 stopped = r.world.find("fan")->axis.x;
    r.steps(20);
    CHECK(length(stopped - r.world.find("fan")->axis.x) < 1e-6f);
}

TEST(a_job_can_say_with_which_to_go_on) {
    Rig r;
    const auto note = [](const char* job) { return "{ edit = { jobDeclReference = \"" + std::string(job) + "\"; } }"; };
    r.files["jobnotes/a1"] = note("a"), r.files["jobnotes/a2"] = note("a"), r.files["jobnotes/b1"] = note("b");
    r.files["job/a"] = "{ edit = { readyRewards = { num = 1; item[0] = { reward = \"JOBREWARD_ACTIVATE_JOB\"; jobDecl = \"b\"; } } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"a1\"; } readyJobNotes = { num = 1; item[0] = \"a2\"; } } } }";
    r.files["job/b"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"b1\"; } } } }";
    CHECK(r.load(""));
    r.world.applyJob("b", JobState::Accepted), r.world.applyJob("a", JobState::Accepted);
    CHECK(r.jobs.notes().back() == "a1");
    r.world.applyJob("a", JobState::ReadyToTurnIn);
    CHECK(r.jobs.notes().size() == 3 && r.jobs.notes().back() == "b1" && r.jobs.notes()[1] == "a2");
}

// Both are done: what tells the way back from there comes before the news of the other.
TEST(a_job_does_not_go_on_with_one_that_is_done) {
    for (const bool way : {true, false}) {
        Rig r;
        r.files["jobnotes/a1"] = std::string("{ edit = { jobDeclReference = \"a\"; ") + (way ? "waypointEntOverride = \"line\"; " : "") + "} }", r.files["jobnotes/b1"] = "{ edit = { jobDeclReference = \"b\"; } }";
        r.files["job/a"] = "{ edit = { readyRewards = { num = 1; item[0] = { reward = \"JOBREWARD_ACTIVATE_JOB\"; jobDecl = \"b\"; } } jobNoteInfo = { readyJobNotes = { num = 1; item[0] = \"a1\"; } } } }";
        r.files["job/b"] = "{ edit = { jobNoteInfo = { readyJobNotes = { num = 1; item[0] = \"b1\"; } } } }";
        CHECK(r.load(""));
        r.world.applyJob("b", JobState::ReadyToTurnIn), r.world.applyJob("a", JobState::ReadyToTurnIn);
        CHECK(r.jobs.notes().size() == 2 && r.jobs.notes().back() == (way ? "a1" : "b1"));
    }
}

TEST(a_script_switches_screens_and_fades_colours) {
    const std::string level = entity("world", "idWorldspawn", "") + entity("screen", "idGuiEntity", "initialState = \"INIT_STATE_OFFLINE\"; usable = true; target = \"used\";") +
                              entity("used", "idTarget_Count", "call = \"used\";") + entity("lamp", "idDynamicEntity", "renderModelInfo = { color = { r = 0.5; g = 0.25; } }") +
                              entity("wake", "idTarget_Count", "call = \"wake\";") + entity("dim", "idTarget_Count", "repeat = true; call = \"dim\";");
    const std::string script = "void wake( entity a, entity b ) { $screen.enableInteract( true ); $lamp.moveToState( 1 ); }\n"
                               "void used( entity a, entity b ) { $screen.moveToState( 2 ); }\n"
                               "void dim( entity a, entity b ) { vector c; c = $lamp.getColor(); $lamp.setColor( c_x * 0.5, c_y, c_z ); }\n";
    Rig r;
    const auto load = [&](const WorldOptions& o) {
        useLevelScript(r.world, script);
        return r.load(level, o);
    };
    CHECK(load({}));
    r.world.spawnPlayer();
    CHECK(!offers(r, "screen"));
    set(r, "wake");
    r.steps(1);
    CHECK(offers(r, "screen"));
    use(r, "screen");
    CHECK(!offers(r, "screen"));
    CHECK(scriptComplaints(r.world).size() == 1);  // the lamp is no screen
    r.take();
    set(r, "dim"), set(r, "dim");
    r.steps(1);
    const auto colour = [&] {
        std::string last;
        r.take();
        for (const Event& e : r.seen)
            if (e.text == "script color") last = e.text2;
        return last;
    };
    CHECK(colour() == "0.125 0.25 1");
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(load(o) && r.world.stateProblem().empty());
    CHECK(colour() == "0.125 0.25 1");  // told again to those who draw it
}

TEST(a_script_with_the_files_it_includes) {
    std::map<std::string, std::string> files{{"script/a.script", "a\n#include \"script/B.script\"\n"}, {"script/b.script", "b\n#include \"script/a.script\"\n"}};
    std::vector<std::string> asked;
    const auto read = [&](const std::string& path) { return asked.push_back(path), files[path]; };
    const std::string all = withIncludes("one\n  #include \"base/script/a.script\"\n#include \"script/a.script\"\n#include nothing\n#include \"script/gone.script\"\nlast", read);
    CHECK((asked == std::vector<std::string>{"script/a.script", "script/b.script", "script/gone.script"}));
    CHECK(all.find("one") < all.find("a\n") && all.find("a\n") < all.find("b\n") && all.find("b\n") < all.find("last") && all.find("#include") == std::string::npos);
    CHECK(withIncludes("", read).empty());
}
