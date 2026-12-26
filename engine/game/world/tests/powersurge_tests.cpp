// The machines of entities_powersurge_machines.cpp, in made-up levels that bear the name of the power plant.
#include "engine/game/world/tests/world_rig.h"

#include <cmath>
#include <vector>

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

const std::string kHide = "flags = { hide = true; }\n";
const std::string kHurts = kBox + "triggerFirst = true; triggerOnce = false; wait = 0.1; aiCanActivate = true; damageDecl = \"zap\";\n";

std::string script(const std::string& type, const std::string& more = {}) { return "scriptObject = { type = \"" + type + "\"; " + more + " }\n"; }
std::string mover(const std::string& name, const std::string& more = {}) { return entity(name, "idMover", more); }
std::string thing(const std::string& name, const std::string& more = {}) { return entity(name, "idDynamicEntity", more); }
std::string light(const std::string& name, bool off = false) { return entity(name, "idLight", off ? "startOff = true;" : ""); }
std::string speaker(const std::string& name) { return entity(name, "idSound", "waitForTrigger = true; soundShader = \"" + name + "\";"); }
// Counts how often it is set off, in calls of its own name.
std::string bell(const std::string& name) { return entity(name, "idTarget_Count", "repeat = true; call = \"" + name + "\";"); }
std::string call(const std::string& function) { return entity("do_" + function, "idTarget_Count", "repeat = true; call = \"" + function + "\";"); }
std::string somebody(const std::string& name, const std::string& more = {}) { return entity(name, "idAI2", more); }
std::string rail(const std::string& name, std::initializer_list<Vec3> points) {
    std::string s = "controlPoints = { num = " + std::to_string(points.size()) + ";";
    int i = 0;
    for (const Vec3& p : points)
        s += " item[" + std::to_string(i++) + "] = { x = " + std::to_string(p.x) + "; y = " + std::to_string(p.y) + "; z = " + std::to_string(p.z) + "; }";
    return entity(name, "idSplinePath", s + " }");
}

struct Plant : Rig {
    std::string level;

    Plant() { files["damage/zap"] = "{ edit = { minDamage = 1000; maxDamage = 1000; } }"; }
    bool put_up(const std::string& text, WorldOptions o = {}) {
        level = text;
        const auto clips = [](const std::string& name, ClipVolume& v) {
            if (name != "test/box") return false;
            v.pieces.push_back({{{-50, -50, 0}, {50, 50, 100}}, {}});
            return true;
        };
        const bool resumes = o.resume;
        const bool ok = world.load("Version 3\n" + entity("start", "idPlayerStart", at(5000, 0, 0)) + text, "game/wasteland2/power_surge", clips, std::move(o), error);
        if (!ok) std::printf("%s\n", error.c_str());
        if (ok && !resumes) world.spawnPlayer();
        return ok;
    }
    // Puts the level away and takes it up again where it was.
    void reload() {
        const std::vector<uint8_t> state = world.saveState();
        WorldOptions o;
        o.state = &state, o.resume = true;
        CHECK(put_up(std::string(level), o) && world.stateProblem().empty());
        CHECK(world.saveState() == state);
    }
    bool there(const std::string& name) {
        const Entity* e = world.find(name);
        return e && e->present();
    }
    void set(const std::string& name) { world.activateByName(name, world.player()); }
    void use(const std::string& name) { world.use(world.find(name)->id, world.player()); }
    bool offers(const std::string& name) { return world.promptOf(*world.find(name)) != nullptr; }
    void run(float seconds) { steps(int(std::lround(seconds * kTicksPerSecond))); }
    Vec3 pos(const std::string& name) { return world.find(name)->origin; }
    const Axis& axis(const std::string& name) { return world.find(name)->axis; }
    bool isAt(const std::string& name, Vec3 p, float within = 0.1f) { return length(pos(name) - p) < within; }
    int rung(const std::string& name) { return count(Type::ScriptCall, name); }
    // What was said of one entity.
    int told(const std::string& name, Type type, const std::string& text = {}) {
        int n = 0;
        for (const Event& e : seen) {
            const Entity* s = world.get(e.entity);
            n += e.type == type && s && s->name == name && (text.empty() || e.text == text);
        }
        return n;
    }
};

float roll(const Axis& a) { return std::atan2(a.y.z, a.z.z) * 180 / kPi; }
float yaw(const Axis& a) { return std::atan2(a.x.y, a.x.x) * 180 / kPi; }
float pitch(const Axis& a) { return std::asin(clampf(-a.x.z, -1, 1)) * 180 / kPi; }
bool near(float a, float b, float within = 0.3f) { return std::fabs(a - b) < within; }

}  // namespace

TEST(plant_names_belong_to_the_plant) {
    Rig r;
    CHECK(r.load(entity("lever", "idMover", script("lever"))));
    r.world.spawnPlayer();
    CHECK(r.world.promptOf(*r.world.find("lever")) == nullptr);
}

TEST(plant_levers_work_once_or_to_and_fro) {
    const std::string lamps = "e_Green_Light = \"green\"; e_Red_Light = \"red\"; ";
    Plant r;
    CHECK(r.put_up(mover("lever", script("lever", lamps + "bToggleMode = \"1\"; bReTriggerOnClose = \"1\";") + targets({"n"})) + thing("green", kHide) + thing("red") + bell("n") +
                   mover("again", script("lever", "bControlLever = \"1\";") + targets({"n"})) + mover("lift", script("lever", "bElevatorLever = \"1\"; bDisabled = \"1\";")) +
                   mover("box", script("use_extend", "lever_ref = \"lever\";")) + mover("lost", script("use_extend", "lever_ref = \"nothing\";")) +
                   mover("own", script("use_extend", "lever_ref = \"own\";"))));
    CHECK(r.offers("lever") && r.offers("box") && !r.offers("lost") && !r.offers("own") && !r.offers("lift"));
    r.use("lost"), r.use("own"), r.use("lift");
    r.use("box");
    CHECK(!r.offers("box") && !r.offers("lever"));
    r.steps(10);
    r.reload();
    r.run(0.6f);
    r.take();
    CHECK(near(roll(r.axis("lever")), -38) && r.there("green") && !r.there("red") && r.rung("n") == 1);
    r.use("lever");
    r.run(0.6f);
    CHECK(near(roll(r.axis("lever")), -38));
    // Something else sets it off: it goes back, tells its targets, and is of use again.
    r.set("lever");
    r.run(0.6f);
    r.take();
    CHECK(near(roll(r.axis("lever")), 0) && !r.there("green") && r.rung("n") == 1 && r.offers("lever"));
    r.use("again");
    r.run(0.6f);
    CHECK(near(pitch(r.axis("again")), 75.5f) && r.offers("again"));
    r.use("again");
    r.run(0.6f);
    CHECK(near(pitch(r.axis("again")), 0));
    r.set("lift");
    r.run(0.6f);
    CHECK(near(roll(r.axis("lift")), 53));
}

TEST(plant_lever_blinks_for_an_enemy_in_the_machine) {
    Plant r;
    CHECK(r.put_up(mover("lever", script("lever", "e_Red_Light = \"red\"; e_IndicatorTrigger = \"zone\";")) + thing("red", kHide) + somebody("orc") +
                   entity("zone", "idTrigger", kBox + "playerCanActivate = false; aiCanActivate = true; triggerOnce = false; " + targets({"lever"}))));
    r.run(0.5f);
    CHECK(r.there("red"));
    r.reload();
    r.run(1);
    CHECK(!r.there("red"));
    r.run(1);
    CHECK(r.there("red") && near(roll(r.axis("lever")), 0));
    r.world.setTransform(r.world.find("orc")->id, {900, 0, 0}, Axis());
    r.run(3);
    CHECK(!r.there("red"));
}

TEST(plant_flame_lever_burns_one_place_after_the_other) {
    std::string fields = "bControlLever = \"0\"; fHurtDelayTime = \"0.6\"; e_HurtTrigger = \"h1\"; e_HurtTrigger_2 = \"nowhere\"; e_HurtTrigger_3 = \"h3\"; e_FlameLight = \"glow\"; ";
    fields += "e_SteamOffRelay = \"steam\"; e_GLight = \"green\"; e_RLight = \"red\"; e_S_Flame_Loop = \"loop\"; e_S_Flame_Stop = \"stop\"; e_S_Flame_Start = \"begin\";";
    const auto level = [&](const std::string& f) {
        return mover("lever", script("lever_flame", f) + targets({"n"})) + entity("h1", "idTrigger_Hurt", kHurts) + entity("h3", "idTrigger_Hurt", at(500, 0, 0) + kHurts) + light("glow", true) +
               bell("steam") + bell("n") + thing("green", kHide) + thing("red") + speaker("loop") + speaker("stop") + speaker("begin") + somebody("orc", at(500, 0, 0)) + somebody("ogre", at(0, 0, 0)) +
               mover("box", script("use_extend_flame", "lever_ref = \"lever\";")) + entity("break", "idTarget_Count", "repeat = true; " + script("disableElectricMachine", "fm_lever = \"lever\";")) +
               entity("vain", "idTarget_Count", script("disableElectricMachine", "fm_lever = \"nothing\";"));
    };
    const auto dead = [](Plant& r, const char* n) { return r.world.find(n)->actor->dead; };
    Plant r;
    CHECK(r.put_up(level(fields)));
    r.run(0.1f);
    r.take();
    CHECK(r.rung("steam") == 1 && !r.there("glow"));
    r.reload();
    r.run(0.1f);
    r.take();
    CHECK(r.rung("steam") == 0);
    r.use("box");
    r.run(0.6f);
    r.take();
    CHECK(near(roll(r.axis("lever")), -38) && r.there("green") && !r.there("red") && r.rung("n") == 1 && r.count(Type::SoundStart, "loop") == 1 && !dead(r, "ogre"));
    r.run(0.8f);
    CHECK(dead(r, "ogre") && !dead(r, "orc") && r.there("glow"));
    r.reload();
    r.run(1.3f);
    CHECK(dead(r, "orc"));
    r.run(1.4f);
    r.take();
    CHECK(!r.there("h1") && !r.there("h3") && !r.there("green") && r.rung("n") == 1 && r.count(Type::SoundStart, "stop") == 1 && !r.offers("lever"));
    r.run(6);
    CHECK(near(roll(r.axis("lever")), 0) && r.offers("lever") && r.offers("box"));
    // A second time, and broken while it runs: it stays down and is of no more use.
    r.use("lever");
    r.run(1);
    r.set("break"), r.set("vain");
    r.run(12);
    CHECK(near(roll(r.axis("lever")), -38) && !r.offers("lever") && !r.there("h1"));

    // Without a delay it burns until it is pulled again.
    Plant s;
    const std::string on = std::string(fields).replace(fields.find("0.6"), 3, "0");
    CHECK(s.put_up(level(on)));
    s.use("lever");
    s.run(9);
    CHECK(s.there("h1") && s.offers("lever") && dead(s, "orc"));
    s.use("lever");
    s.run(1);
    CHECK(!s.there("h1") && near(roll(s.axis("lever")), 0));
}

TEST(plant_lever_is_taken_out_of_use_for_a_while) {
    Plant r;
    CHECK(r.put_up(mover("lever", script("lever", "e_Green_Light = \"green\"; e_Red_Light = \"red\";")) + thing("green") + thing("red", kHide) +
                   entity("lock", "idTarget_Count", "repeat = true; " + script("tempDisable", "fm_lever = \"lever\";")) + entity("vain", "idTarget_Count", script("tempDisable", "fm_lever = \"no\";"))));
    r.use("lever");
    r.set("lock"), r.set("vain");
    r.steps(5);
    r.reload();
    r.run(1);
    CHECK(!r.offers("lever") && r.there("red") && !r.there("green"));
    r.reload();
    r.set("lock");
    r.steps(2);
    CHECK(r.offers("lever") && !r.there("red"));
}

TEST(plant_box_bursts_and_kills) {
    const std::string fields = "fd_pre_door = \"before\"; pmg_post_door = \"after\"; fx_electric = \"bolt\"; trigger_take_damage = \"weak\"; light_bolt = \"flash\"; trigger_hurt_ai = \"zone\";";
    Plant r;
    CHECK(r.put_up(entity("box", "idTrigger_Hurt", at(300, 0, 0) + kHurts + script("electric_box", fields)) + thing("before") +
                   entity("after", "idProp_Moveable", kHide + targets({"n"})) + entity("bolt", "idElectricBoltEmitter", "") + light("flash", true) + bell("n") +
                   entity("weak", "idTrigger_TakeDamage", kBox + "damageDef = \"zap\"; " + targets({"box", "zone"})) + somebody("orc") +
                   entity("zone", "idTrigger_Hurt", kHurts + script("electric_box", "fx_electric = \"bolt\"; trigger_take_damage = \"weak\";"))));
    r.run(0.5f);
    CHECK(!r.there("box") && !r.there("zone") && !r.there("flash") && !r.world.find("orc")->actor->dead);
    CHECK(r.world.strike(r.world.find("weak")->id, {10, "zap", r.world.player()}));
    r.steps(3);
    CHECK(r.world.find("orc")->actor->dead && !r.there("weak") && r.there("flash") && r.world.find("bolt")->targets.size() == 1);
    r.reload();
    r.run(0.3f);
    r.take();
    CHECK(!r.there("before") && r.there("after") && r.rung("n") == 1 && r.told("after", Type::Signal, "throw") == 1);
    for (const Event& e : r.seen)
        if (float x = 0, y = 0, z = 1; e.text == "throw") CHECK(std::sscanf(e.text2.c_str(), "%f %f %f", &x, &y, &z) == 3 && near(x, 0) && y <= -200 && y >= -264 && z == 0);
    r.run(1.5f);
    CHECK(!r.there("box") && !r.world.find("zone") && !r.there("flash") && r.world.find("player1")->actor->health > 0);
    Plant bare;
    CHECK(bare.put_up(entity("box", "idTrigger_Hurt", kHurts + script("electric_box", "trigger_hurt_ai = \"gone\"; fd_pre_door = \"gone\";"))));
    bare.set("box");
    bare.run(2);
    CHECK(bare.there("box"));
}

TEST(plant_node_goes_in_and_out) {
    Plant r;
    CHECK(r.put_up(mover("node", at(100, 0, 0) + script("node", "e_MovePosition = \"out\"; e_StartPosition = \"in\"; light_glow = \"glow\"; light_subtract = \"dark\"; fd_boltglow = \"shine\"; bOpen = \"1\"; "
                                                                "bManageBolt = \"1\"; emitter_bolt = \"bolt\"; s_Loop = \"gone\";") + targets({"n"})) +
                   thing("out", at(100, 0, 0)) + thing("in", at(60, 0, 0)) + light("glow") + light("dark", true) + thing("shine") + bell("bolt") + bell("n")));
    r.set("node");
    r.run(2);
    r.take();
    CHECK(!r.there("glow") && r.there("dark") && !r.there("shine") && r.rung("bolt") == 1 && r.rung("n") == 1 && r.pos("node").x < 90 && r.pos("node").x > 61);
    r.reload();
    r.run(3);
    CHECK(r.isAt("node", {60, 0, 0}));
    r.set("node");
    r.run(0.5f);
    r.take();
    CHECK(r.there("glow") && !r.there("dark") && !r.there("shine") && r.rung("n") == 0);
    r.run(0.5f);
    r.take();
    CHECK(r.isAt("node", {100, 0, 0}) && r.there("shine") && r.rung("bolt") == 1 && r.rung("n") == 1);
}

TEST(plant_blocker_and_its_triggers_change_together) {
    Plant r;
    CHECK(r.put_up(thing("wall", script("blocker_toggle", "bOff = \"0\"; trigger_hurt = \"hurt\"; trigger_voice = \"voice\";")) + entity("hurt", "idTrigger_Hurt", kHurts) +
                   entity("voice", "idTrigger", kBox)));
    r.set("wall");
    r.steps(2);
    CHECK(!r.there("wall") && !r.world.find("hurt")->activatable && r.world.find("voice")->activatable);
    r.reload();
    r.set("wall");
    r.steps(2);
    CHECK(r.there("wall") && r.world.find("hurt")->activatable && !r.world.find("voice")->activatable);
}

TEST(plant_piston_draws_back_and_bursts_out) {
    Plant r;
    CHECK(r.put_up(mover("base", script("ambient_piston", "fm_mid = \"mid\"; fm_base_2 = \"base2\"; fm_top = \"nothing\"; fBaseMoveDistance = \"26\"; fMidMoveDistance = \"8\"; spk_stress = \"creak\";") + targets({"n"})) +
                   mover("mid", at(0, 50, 0)) + mover("base2", at(0, 100, 0)) + bell("n") + bell("creak")));
    r.set("base");
    r.run(2);
    r.reload();
    r.run(2.3f);
    r.take();
    CHECK(r.isAt("base", {0, -26, 0}) && r.isAt("base2", {0, 74, 0}) && r.isAt("mid", {0, 42, 0}) && r.rung("creak") == 1 && r.rung("n") == 0);
    r.set("base");  // off: it ends this round
    r.run(6);
    r.take();
    CHECK(r.isAt("base", {}) && r.isAt("mid", {0, 50, 0}) && r.rung("n") == 1);
    r.run(20);
    r.take();
    CHECK(r.isAt("base", {}) && r.rung("n") == 0);
    r.set("base");
    r.run(4);
    CHECK(r.isAt("base", {0, -26, 0}));
}

TEST(plant_box_trembles_only_when_told) {
    Plant r;
    CHECK(r.put_up(mover("box", script("shakebox"))));
    r.run(1);
    CHECK(r.axis("box").x.x == 1);
    r.set("box");
    float most = 0;
    for (int i = 0; i < 40; ++i) {
        r.steps(1);
        most = std::max(most, std::fabs(pitch(r.axis("box"))));
        if (i == 20) r.reload();
    }
    CHECK(near(most, 0.4f, 0.02f));
    r.set("box");
    r.run(1);
    CHECK(near(pitch(r.axis("box")), 0, 0.001f) && near(yaw(r.axis("box")), 0, 0.001f));
}

TEST(plant_camera_turns_and_looks_about) {
    Plant r;
    CHECK(r.put_up(mover("camera", script("camera", "e_Light = \"lamp\"; fPitch = \"-15\"; fYaw = \"-60\"; fYawIdle = \"11\";")) + light("lamp")));
    r.set("camera");
    r.run(1);
    CHECK(near(yaw(r.axis("camera")), -60) && near(roll(r.axis("camera")), -15) && !r.there("lamp"));
    r.reload();
    bool there = false, back = false;
    for (int i = 0; i < 44; ++i) {
        r.run(0.5f);
        const float y = yaw(r.axis("camera"));
        CHECK(y > -60.5f && y < -48.5f);
        there |= near(y, -49), back |= there && near(y, -60);
    }
    CHECK(there && back);
    r.set("camera");
    r.run(1);
    const float y = yaw(r.axis("camera"));
    r.run(20);
    CHECK(near(yaw(r.axis("camera")), y, 0.01f));
}

TEST(plant_small_things) {
    Plant r;
    CHECK(r.put_up(mover("bow", script("crossbow_pickup", "s_InventoryItem = \"bolts\";") + targets({"n"})) + mover("door", script("no_use")) + bell("n") + bell("slow") +
                   entity("later", "idTarget_Count", "repeat = true; " + script("target_relay_random_delay", "e_Target = \"slow\"; fMin = \"2\"; fMax = \"3\";")) +
                   entity("relay", "idTarget_Count", "repeat = true; " + script("activatorRelay", "eActivator = \"\"; eTarget = \"n\"; fWaitInterval = \"4\";")) +
                   entity("other", "idTarget_Count", "repeat = true; " + script("activatorRelay", "eActivator = \"orc\"; eTarget = \"n\"; fWaitInterval = \"4\";")) + somebody("orc", at(900, 0, 0))));
    CHECK(r.offers("bow") && !r.offers("door"));
    r.use("bow"), r.use("door"), r.use("door");
    r.steps(2);
    r.take();
    CHECK(!r.world.find("bow") && r.count(Type::ItemGiven, "bolts") == 1 && r.rung("n") == 1 && r.told("door", Type::DoorSound) == 1);
    r.reload();
    r.run(1.1f);
    r.use("door");
    r.take();
    CHECK(r.told("door", Type::DoorSound) == 1);

    r.set("later");
    r.run(1.9f);
    r.reload();
    r.take();
    CHECK(r.rung("slow") == 0);
    r.run(1.2f);
    r.take();
    CHECK(r.rung("slow") == 1);

    r.set("relay"), r.set("relay"), r.set("other");
    r.steps(2);
    r.take();
    CHECK(r.rung("n") == 2);
    for (const Event& e : r.seen)
        if (e.type == Type::ScriptCall && e.other != r.world.player()) CHECK(r.world.get(e.other)->name == "orc");
    r.reload();
    r.set("relay");
    r.run(4);
    r.take();
    CHECK(r.rung("n") == 0);
    r.world.activateByName("relay", r.world.find("orc")->id);
    r.steps(30);
    r.take();
    CHECK(r.rung("n") == 0);
    r.run(0.6f);
    r.take();
    CHECK(r.rung("n") == 1);
}

TEST(plant_some_people_are_not_there) {
    std::string level;
    for (int i = 0; i < 40; ++i) {
        const std::string n = std::to_string(i);
        level += somebody("a" + n, at(i * 300, 900, 0) + script("random_remove", "e_AI_Buddy = \"b" + n + "\";")) + somebody("b" + n, at(i * 300, 1900, 0));
    }
    Plant r;
    CHECK(r.put_up(level));
    r.steps(3);
    const auto left = [&] {
        int n = 0;
        for (int i = 0; i < 40; ++i) {
            CHECK(r.there("a" + std::to_string(i)) == r.there("b" + std::to_string(i)));
            n += r.there("a" + std::to_string(i));
        }
        return n;
    };
    const int n = left();
    CHECK(n > 5 && n < 35);
    r.reload();
    r.steps(3);
    CHECK(left() == n);
}

TEST(plant_spider_drops_at_the_end_of_its_rail) {
    Plant r;
    CHECK(r.put_up(thing("drop", script("spiderDrop", "ai_Spider = \"spider\"; eSplineStart = \"in\"; eSplineEnd = \"out\"; fm_hook = \"hook\"; fm_hook_h = \"runner\"; spk_track = \"noise\"; "
                                                      "fBindPositionTime = \"0\"; fFinishTime = \"4\";")) +
                   thing("vain", script("spiderDrop", "fm_hook_h = \"no\";")) + rail("in", {{0, 0, 300}, {400, 0, 300}, {400, 600, 300}}) + rail("out", {{400, 600, 300}, {400, 900, 300}}) +
                   mover("runner", at(-10, 0, 300) + "move_time = 5; acceltime = 1; deceltime = 1;") + mover("hook", at(-10, 0, 300) + "bindInfo = { bindParent = \"runner\"; }") +
                   somebody("spider", at(-10, 0, 250) + kHide + "bindInfo = { bindParent = \"hook\"; }") + speaker("noise")));
    r.set("drop"), r.set("vain");
    r.run(2);
    CHECK(r.there("spider") && r.pos("spider").x > 200 && r.pos("spider").x < 401 && near(r.pos("spider").z, 250));
    r.reload();
    r.set("drop");
    r.run(3.1f);
    r.take();
    CHECK(r.isAt("spider", {400, 600, 250}) && near(yaw(r.axis("hook")), 90) && r.told("spider", Type::Signal, "animation") == 1 && r.told("noise", Type::Signal, "volume") == 1);
    CHECK(r.world.find("spider")->bindParent == kNoEntity);
    r.run(1.3f);
    r.take();
    CHECK(r.told("spider", Type::Signal, "let go") == 1);
    r.run(2);
    CHECK(r.isAt("spider", {400, 600, 250}) && r.pos("hook").y > 700);
    r.reload();
    r.run(2.2f);
    CHECK(r.isAt("hook", {-10, 0, 300}) && near(yaw(r.axis("hook")), 0));
}

TEST(plant_spiders_hang_past_until_told_to_stop) {
    std::string level = call("spiderLoop") + call("endSpiderLoop") + call("restartSpiderLoop") + thing("game_func_animweb_5") + thing("game_func_animweb_4");
    level += rail("game_spline_path_5", {{0, 0, 0}, {700, 0, 0}}) + rail("game_spline_path_3", {{0, 100, 0}, {700, 100, 0}});
    for (const char* n : {"5", "2"}) {
        const std::string runner = std::string("game_func_mover_hidden_hook_") + n;
        level += mover(runner, at(0, n[0] == '5' ? 0 : 100, 0) + "move_time = 7;") + mover(std::string("game_func_mover_hook_") + n, at(0, n[0] == '5' ? 0 : 100, 0));
    }
    Plant r;
    CHECK(r.put_up(level));
    r.set("do_spiderLoop");
    r.run(3.5f);
    CHECK(near(r.pos("game_func_mover_hook_5").x, 350, 5) && near(r.pos("game_func_mover_hook_2").x, 350, 5));
    r.reload();
    r.run(3.6f);
    CHECK(near(r.pos("game_func_mover_hook_2").x, 700));
    r.run(5);
    const float x = r.pos("game_func_mover_hook_2").x;
    CHECK(x > 50 && x < 650);
    r.set("do_endSpiderLoop");
    r.run(12);
    CHECK(!r.there("game_func_animweb_5") && near(r.pos("game_func_mover_hook_2").x, 700));
    r.run(8);
    CHECK(near(r.pos("game_func_mover_hook_2").x, 700));
    r.reload();
    r.set("do_restartSpiderLoop");
    r.run(5);
    CHECK(r.there("game_func_animweb_5") && r.pos("game_func_mover_hook_2").x < 650);
}

TEST(plant_cutter_folds_out_runs_and_folds_in) {
    std::string fields = "e_trigger = \"duck\"; e_player_trigger = \"touch\"; fm_shoulder = \"shoulder\"; fm_upperarm = \"arm\"; fm_forearm = \"fore\"; fm_blade_1 = \"blade\"; ";
    fields += "fm_initialize_1 = \"mount\"; fm_wheel_1 = \"wheel\"; e_Speaker_spin = \"spin\"; e_aas = \"way\"; e_duck_1 = \"hint\"; fMoveDistance = \"-400\";";
    Plant r;
    CHECK(r.put_up(mover("body", "move_time = 4; acceltime = 1; deceltime = 1;" + script("decapitator", fields) + targets({"n"})) + mover("shoulder", "bindInfo = { bindParent = \"body\"; }") +
                   mover("arm", at(0, 0, 50) + "bindInfo = { bindParent = \"shoulder\"; }") + mover("fore", at(0, 0, 50) + "bindInfo = { bindParent = \"arm\"; }") + mover("blade", at(30, 0, 50) + "bindInfo = { bindParent = \"fore\"; }") +
                   mover("mount") + mover("wheel", "bindInfo = { bindParent = \"mount\"; } move_time = 4;") + entity("duck", "idTrigger", at(0, 3000, 0) + kBox) +
                   entity("touch", "idTrigger", at(0, 3000, 0) + kBox + "triggerFirst = true;") + entity("hint", "idTrigger", kBox) + speaker("spin") + bell("way") + bell("n")));
    r.run(1);
    CHECK(near(roll(r.axis("shoulder")), 0) && !r.there("duck") && r.world.find("mount")->bindParent == r.world.find("body")->id);
    r.set("body");
    r.run(1);
    CHECK(near(roll(r.axis("shoulder")), 83));
    r.run(0.5f);
    r.take();
    CHECK(r.rung("way") == 1);
    r.reload();
    r.run(4.6f);
    CHECK(r.isAt("body", {-400, 0, 0}, 0.5f));
    const Axis fore = r.axis("fore");
    r.steps(3);
    CHECK(dot(fore.x, r.axis("fore").x) < 0.6f);  // 75 degrees on
    r.set("body");
    r.run(8);
    r.take();
    CHECK(r.isAt("body", {}, 0.5f) && r.told("spin", Type::SoundStart) >= 1);
    r.reload();
    r.run(6);
    r.take();
    CHECK(r.rung("n") == 1 && near(roll(r.axis("shoulder")), 0) && r.isAt("arm", {0, 0, 50}, 0.2f) && !r.there("touch"));
    r.run(10);
    CHECK(r.isAt("body", {}, 0.5f) && near(length(r.axis("fore").x), 1, 0.001f));
    r.set("body");
    r.run(1);
    CHECK(near(roll(r.axis("shoulder")), 83));
}

TEST(plant_lift_lamps_go_down_and_up) {
    std::string lamps, names;
    for (const char* n : {"3", "4", "5", "6", "7"}) lamps += thing(std::string("f") + n, kHide), names += std::string("e_F") + n + " = \"f" + n + "\"; ";
    Plant r;
    CHECK(r.put_up(lamps + thing("down", script("elev_progress", names + "fTime = \"20\"; fBlinkTime = \"0.5\"; bGoUp = \"0\";")) +
                   thing("up", script("elev_progress", names + "fTime = \"15\"; fBlinkTime = \"0.75\"; bGoUp = \"1\";") + targets({"n"})) + bell("func_mover_elev_panel") + bell("n")));
    r.set("down");
    r.run(12.6f);
    r.take();
    CHECK(r.rung("func_mover_elev_panel") == 1 && !r.there("f7"));
    r.reload();
    r.run(11);
    CHECK(r.there("f3") && !r.there("f4") && !r.there("f5") && !r.there("f6"));
    r.set("up");
    r.run(14.8f);
    r.take();
    CHECK(r.rung("n") == 0);
    r.run(0.4f);
    r.take();
    CHECK(r.rung("n") == 1 && r.there("f3") && !r.there("f7"));
}

TEST(plant_lift_comes_goes_and_falls) {
    std::string fields = "e_Body = \"body\"; e_Cage = \"cage\"; e_Cage2 = \"cage2\"; e_Cage_B = \"gate1\"; e_Cage_B2 = \"gate2\"; e_F3_TDoor = \"t3\"; e_F3_BDoor = \"b3\"; e_F1_TDoor = \"t1\"; e_F1_BDoor = \"b1\"; ";
    fields += "e_F1_Pos = \"p1\"; e_F3_Pos = \"p3\"; e_F8_Pos = \"p8\"; ";
    std::string level;
    for (int i = 1; i <= 8; ++i) fields += "e_F" + std::to_string(i) + "_L = \"l" + std::to_string(i) + "\"; ", level += thing("l" + std::to_string(i), i == 5 || i == 3 ? "" : kHide);
    level += mover("panel", at(0, 0, 1000) + "bindInfo = { bindParent = \"body\"; }" + script("elevator", fields)) + mover("body", at(0, 0, 1000)) + mover("cage", "bindInfo = { bindParent = \"body\"; }") + mover("cage2") +
             mover("gate1", at(10, 0, 0)) + mover("gate2", at(-10, 0, 0)) + mover("t3", at(200, 0, 0)) + mover("b3", at(200, 0, 0)) + mover("t1", at(300, 0, 0)) + mover("b1", at(300, 0, 0) + "move_time = 4;");
    for (const char* n : {"right", "left"})
        for (const char* k : {"1", "2", "3"}) level += entity(std::string("game_info_null_") + n + "_door_front_" + k, "idInfo", at((n[0] == 'r' ? 10 : -10) * (k[0] == '2' ? 5 : 1), k[0] == '3' ? 0 : 4, 0));
    level += entity("p1", "idInfo", at(0, 0, -900)) + entity("p3", "idInfo", at(0, 0, 0)) + entity("p8", "idInfo", at(0, 0, 1000)) + entity("info_null_player_teleport_pos", "idInfo", at(7000, 0, -900));
    level += thing("func_dynamic_elev_blocker", kHide) + somebody("ai_elev_mechanic", at(4000, 4000, 0)) + bell("game_target_relay_music_level_0_1") + bell("game_target_relay_music_level_2_3") + light("game_light_falling", true);
    level += light("game_light_point_3") + speaker("speaker_elev_fail_3");
    Plant r;
    CHECK(r.put_up(level));
    r.run(0.5f);
    CHECK(!r.offers("panel") && r.there("func_dynamic_elev_blocker") && !r.there("game_light_point_3"));
    r.use("panel");
    r.set("panel");
    r.run(0.2f);
    CHECK(r.there("game_light_point_3"));
    r.run(11.1f);
    CHECK(r.isAt("body", {}) && r.isAt("t3", {200, 0, 69}) && r.isAt("b3", {200, 0, -67}) && r.isAt("gate1", {50, 4, 0}) && r.isAt("gate2", {-50, 4, 0}) && !r.there("game_light_point_3"));
    r.set("panel");
    r.run(2);
    r.reload();
    r.set("panel");  // already called for again
    r.run(10.6f);
    CHECK(r.pos("body").z > 1100 && r.isAt("t3", {200, 0, 0}) && !r.there("l5") && r.isAt("gate1", {10, 0, 0}));
    r.run(11);
    CHECK(r.isAt("body", {}) && r.there("l3") && !r.offers("panel"));
    r.run(8);
    CHECK(r.offers("panel") && !r.there("func_dynamic_elev_blocker") && r.isAt("t3", {200, 0, 69}));
    r.reload();
    r.take();
    r.use("panel");
    r.run(18);
    r.take();
    CHECK(!r.offers("panel") && r.there("func_dynamic_elev_blocker") && r.isAt("t3", {200, 0, 0}) && r.pos("body").z > 300 && r.there("l5") && !r.there("l3") && r.rung("game_target_relay_music_level_0_1") == 1);
    r.run(10);
    CHECK(r.isAt("body", {0, 0, 1000}));
    r.reload();
    r.run(25.4f);
    r.take();
    CHECK(r.count(Type::Signal, "voice") == 5 && r.count(Type::Signal, "spare player") == 1 && r.there("game_light_falling") && r.pos("body").z < 1000);
    r.run(6);
    r.reload();
    r.take();
    CHECK(r.count(Type::Signal, "spare player") == 1 && r.pos("player1").x < 6000);
    r.run(2);
    r.take();
    CHECK(r.count(Type::Teleported) == 1 && r.isAt("player1", {7000, 0, -900}) && r.count(Type::Signal, "fade out") == 1 && r.count(Type::Signal, "hold player") == 1 && !r.world.find("cage") && !r.there("ai_elev_mechanic"));
    r.reload();
    r.take();
    CHECK(r.count(Type::Signal, "hold player") == 1 && r.count(Type::Signal, "fade out") == 1);
    r.run(20);
    r.take();
    CHECK(r.isAt("body", {0, 0, -900}) && r.rung("game_target_relay_music_level_2_3") == 1 && r.count(Type::Signal, "fade in") == 1 && r.count(Type::Signal, "spare player") == 1);
    r.run(8);
    CHECK(r.isAt("b1", {300, 0, -68}) && r.pos("t1").z > 7 && r.pos("t1").z < 12.1f);
    r.reload();
    for (int i = 0; i < 40; ++i) {
        r.run(0.5f);
        CHECK(r.pos("t1").z > 7.5f && r.pos("t1").z < 12.5f);
    }
    r.take();
    CHECK(r.told("speaker_elev_fail_3", Type::SoundStart) >= 2);
}

namespace {
// The way out: the gate, the pistons, the switch, and the job.
std::string finale(bool gateStarts) {
    std::string s = mover("gate", script("finalDoor", "fm_right = \"right\";")) + mover("right", at(0, 100, 0)) + entity("shut", "idTarget_Count", gateStarts ? targets({"gate", "game_func_mover_piston_left"}) : targets({"gate"}));
    s += entity("game_info_null_fdoor_left_end", "idInfo", at(0, 40, 0)) + entity("game_info_null_fdoor_right_end", "idInfo", at(0, 60, 0)) + thing("game_func_dynamic_12", kHide);
    s += mover("game_func_mover_close_behind") + entity("game_door_well_door1_5", "idDoor_Parametric", "locked = true;");
    s += mover("game_func_mover_3", script("finallever", "fm_lever = \"game_func_mover_finalswitch\";")) + mover("game_func_mover_finalswitch", targets({"game_target_relay_45"}));
    s += entity("game_target_relay_45", "idTarget_Count", "delay = 0.7; " + targets({"game_func_mover_piston_left"})) + light("game_light_3", true) + thing("game_func_dynamic_13", kHide);
    s += mover("game_func_mover_piston_left", at(100, 0, 0) + script("final_piston", "fm_right_piston = \"p2\"; fm_left_gear = \"g1\"; fm_right_gear = \"g2\";") + targets({"steam"})) + mover("p2", at(200, 0, 400)) + mover("g1") + mover("g2");
    s += entity("steam", "idParticleEmitter", "startOff = true; cycleTrigger = true; particleSystem = \"steam\";") + speaker("game_speaker_stop_piston");
    s += entity("game_target_relay_complete_job_delay", "idTarget_Count", "delay = 1; " + targets({"ready"})) + entity("ready", "idTarget_Job", "jobDecl = \"plant\"; action = \"TARGETJOB_READYTOTURNIN\";");
    return s;
}
}  // namespace

TEST(plant_final_chain_ends_the_job) {
    Plant r;
    r.files["job/plant"] = "{ edit = { } }";
    CHECK(r.put_up(finale(true)));
    r.world.applyJob("plant", JobState::Accepted);
    r.run(2);
    CHECK(r.isAt("gate", {0, -53.5f, 0}) && r.isAt("right", {0, 153.5f, 0}) && near(yaw(r.axis("game_func_mover_close_behind")), 93.75f) && !doorOf(r.world.find("game_door_well_door1_5"))->locked());
    r.reload();
    r.run(1);
    CHECK(r.isAt("gate", {0, -53.5f, 0}));
    r.run(3);
    r.take();
    CHECK(r.rung("music_level_1") == 1);
    r.set("gate");
    r.run(8.05f);
    CHECK(r.pos("gate").y > -37.5f && r.pos("gate").y < -36.4f);
    for (int i = 0; i < 20; ++i) {  // jammed
        r.run(0.5f);
        CHECK(r.pos("gate").y > -40.7f && r.pos("gate").y < -36.3f && near(r.pos("gate").y + r.pos("right").y, 100, 0.1f));
    }
    r.reload();
    CHECK(r.offers("game_func_mover_3"));
    r.set("shut");
    r.run(0.5f);
    CHECK(r.isAt("gate", {0, 40, 0}) && r.isAt("right", {0, 60, 0}) && r.there("game_func_dynamic_12"));
    r.run(5.7f);
    CHECK(r.isAt("gate", {0, 40, 0}) && r.isAt("game_func_mover_piston_left", {100, 0, 378}) && r.isAt("p2", {200, 0, 22}));
    r.run(3);
    r.reload();
    r.run(3.9f);
    CHECK(r.isAt("game_func_mover_piston_left", {100, 0, 0}) && r.isAt("p2", {200, 0, 400}));
    r.run(3);
    r.use("game_func_mover_3");
    CHECK(!r.offers("game_func_mover_3"));
    r.use("game_func_mover_3");
    r.run(0.8f);
    const Vec3 stopped = r.pos("game_func_mover_piston_left");
    CHECK(near(roll(r.axis("game_func_mover_finalswitch")), -44.8f) && r.there("game_light_3") && r.there("game_func_dynamic_13") && stopped.z > 50 && stopped.z < 370);
    r.set("game_func_mover_piston_left");  // does not mind
    r.run(3);
    r.reload();
    CHECK(r.isAt("game_func_mover_piston_left", stopped, 0.001f) && r.jobs.state("plant") == JobState::Accepted);
    r.run(6.5f);
    CHECK(r.jobs.state("plant") == JobState::ReadyToTurnIn && !r.isAt("game_func_mover_piston_left", stopped, 1));
    r.run(20);
    r.take();
    CHECK(r.told("steam", Type::Signal) > 0 && r.jobs.state("plant") == JobState::ReadyToTurnIn);
}

TEST(plant_final_switch_works_without_the_gate) {
    Plant r;
    r.files["job/plant"] = "{ edit = { } }";
    CHECK(r.put_up(finale(false)));
    r.world.applyJob("plant", JobState::Accepted);
    r.run(1);
    r.use("game_func_mover_3");
    r.run(11);
    CHECK(r.jobs.state("plant") == JobState::ReadyToTurnIn);
    Plant bare;  // nothing of what they name is there
    CHECK(bare.put_up(mover("a", script("finallever", "fm_lever = \"x\";")) + mover("b", script("final_piston", "fm_right_piston = \"x\";")) + mover("c", script("finalDoor", "fm_right = \"x\";")) +
                      mover("d", script("elevator")) + mover("e", script("decapitator")) + thing("f", script("elev_progress")) + mover("g", script("node")) + mover("h", script("ambient_piston")) +
                      mover("i", script("lever_flame")) + mover("j", script("lever")) + thing("k", script("elevator")) + entity("m", "idTarget_Count", script("activatorRelay"))));
    for (const char* n : {"a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "m"}) bare.set(n), bare.use(n);
    bare.run(30);
    bare.reload();
    for (const char* n : {"b", "c", "d", "e", "h"}) bare.set(n);
    bare.run(120);
    for (const char* n : {"d", "k", "i"}) bare.use(n);
    bare.run(90);
}

TEST(plant_save_from_before_the_scripts_is_taken_up) {
    // Such an entity has only its last flag after what its class keeps, as if the script kept nothing.
    const std::string plain = mover("gate", at(0, 0, 0)) + mover("right", at(0, 100, 0)) + mover("lever", at(500, 0, 0)) + somebody("orc", at(900, 0, 0));
    const std::string now = mover("gate", at(0, 0, 0) + script("finalDoor", "fm_right = \"right\";")) + mover("right", at(0, 100, 0)) + mover("lever", at(500, 0, 0) + script("lever", "bDisabled = \"0\";")) +
                            somebody("orc", at(900, 0, 0) + script("random_remove"));
    Plant r;
    CHECK(r.put_up(plain));
    r.world.setTransform(r.world.find("lever")->id, {500, 0, 7}, Axis());
    for (const char* n : {"gate", "orc"}) r.world.setHidden(r.world.find(n)->id, true), r.world.setHidden(r.world.find(n)->id, false);
    r.world.find("gate")->activatable = false;
    r.run(1);
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.put_up(now, o) && r.world.stateProblem().empty());
    CHECK(r.isAt("lever", {500, 0, 7}) && r.offers("lever") && !r.world.find("gate")->activatable);
    r.run(1);
    CHECK(r.isAt("gate", {0, -53.5f, 0}));
    r.reload();
    r.run(1);
    CHECK(r.isAt("gate", {0, -53.5f, 0}));
}

TEST(plant_traps_open_a_way_round) {
    Plant r;
    std::string level = mover("gate", script("finalDoor")) + call("setBlocked6") + call("setBlocked8") + call("decapActive");
    for (const char* n : {"game_aas_obstacle_37", "game_target_group_set_cs_gh_frc_p1i_retreat", "game_target_group_set_cs_gh_frc_p1i_impaleeme"}) level += bell(n);
    CHECK(r.put_up(level));
    r.set("do_setBlocked6"), r.set("do_setBlocked8");
    r.run(4.5f);
    r.take();
    CHECK(r.rung("game_aas_obstacle_37") == 1 && r.rung("game_target_group_set_cs_gh_frc_p1i_retreat") == 2 && r.rung("game_target_group_set_cs_gh_frc_p1i_impaleeme") == 0);
    r.reload();
    r.run(1.6f);
    r.take();
    CHECK(r.rung("game_aas_obstacle_37") == 1 && r.rung("game_target_group_set_cs_gh_frc_p1i_impaleeme") == 1);
    r.set("do_decapActive");
    r.run(12.9f);
    r.take();
    CHECK(r.rung("game_aas_obstacle_37") == 1 && r.rung("game_target_group_set_cs_gh_frc_p1i_retreat") == 0);
    r.run(0.2f);
    r.take();
    CHECK(r.rung("game_aas_obstacle_37") == 1);
}

TEST(plant_doors_and_flames_of_functions) {
    std::string level = mover("game_func_mover_tubedoor_left") + mover("game_func_mover_tubedoor_right") + mover("game_func_mover_close_behind") + mover("game_func_mover_control_door") +
                        mover("func_mover_spider_table") + thing("game_door_trace_volume_16") + speaker("game_speaker_whistle") + bell("game_target_relay_start_last_flame") + bell("target_relay_flame_4") +
                        light("game_light_flame_light_exp_seq2", true) + light("game_light_flame_light_exp_seq3") + light("game_light_flame_light_exp_seq4") + light("game_light_300", true) +
                        speaker("speaker_flameloop_3") + speaker("speaker_flamestart_3") + bell("target_remove_flame_wall4") + entity("game_trigger_ai_remove_1", "idTrigger", at(0, 900, 0) + kBox + "triggerFirst = true; aiCanActivate = true; playerCanActivate = false; call = \"removeAI\";") +
                        somebody("orc", at(0, 900, 0)) + somebody("game_ai_bandits_gearhead_gearhead_soldier_assaultrifle_5", at(900, 900, 0)) + thing("geo_func_flare_6") + bell("fx_func/emitter_23") + bell("game_aas_obstacle_33");
    for (const char* n : {"game_door_hospital2_1", "game_door_hospital2_25", "game_door_well_door1_2"}) level += entity(n, "idDoor_Parametric", at(0, 2000, 0) + "locked = true;");
    for (const char* n : {"closeTubeDoors", "mechanicSequence", "close_subway_guy_door", "unlockFinal", "openSpiderTable", "stopWhistle", "start_flame_wall_3", "start_flame_wall_4", "propane_destroyed_3",
                          "disableFlame", "lockDown", "kickDoor", "aiShutDoor", "openMindDartDoor", "reduceParticles"})
        level += call(n);
    Plant r;
    CHECK(r.put_up(level));
    const auto locked = [&](const char* n) { return doorOf(r.world.find(n))->locked(); };
    r.set("do_mechanicSequence"), r.set("do_unlockFinal"), r.set("do_openSpiderTable"), r.set("do_stopWhistle"), r.set("do_start_flame_wall_3"), r.set("do_propane_destroyed_3"), r.set("do_disableFlame");
    r.set("do_kickDoor"), r.set("do_openMindDartDoor"), r.set("do_reduceParticles"), r.set("do_close_subway_guy_door"), r.set("do_aiShutDoor");
    r.run(0.4f);
    CHECK(!locked("game_door_well_door1_2") && !locked("game_door_hospital2_1") && locked("game_door_hospital2_25") && r.there("game_light_flame_light_exp_seq2") && !r.there("game_light_flame_light_exp_seq3"));
    r.reload();
    r.take();
    r.run(2.8f);
    r.take();
    CHECK(near(yaw(r.axis("game_func_mover_tubedoor_left")), -45) && near(yaw(r.axis("game_func_mover_tubedoor_right")), 45) && near(yaw(r.axis("game_func_mover_control_door")), -90));
    CHECK(near(roll(r.axis("func_mover_spider_table")), 90) && locked("game_door_hospital2_1") && !r.world.find("game_door_trace_volume_16"));
    CHECK(r.rung("game_target_relay_start_last_flame") == 1 && r.rung("target_remove_flame_wall4") == 1 && !r.there("geo_func_flare_6") && r.rung("fx_func/emitter_23") == 1 && r.there("orc"));
    r.set("do_closeTubeDoors"), r.set("do_lockDown"), r.set("do_start_flame_wall_4");
    r.run(2.5f);
    CHECK(near(yaw(r.axis("game_func_mover_tubedoor_left")), 0) && r.there("game_light_300") && r.there("game_light_flame_light_exp_seq3") && !r.world.find("orc"));
    r.run(1);
    CHECK(!r.world.find("game_trigger_ai_remove_1"));
}

TEST(plant_people_at_their_machines) {
    const std::string smith = "game_ai_bandits_gearhead_gearhead_soldier_assaultrifle_59", seeker = "game_ai_bandits_gearhead_gearhead_soldier_assaultrifle_43";
    Plant r;
    CHECK(r.put_up(call("machineWork") + call("searchLoop") + call("endSearchLoop") + call("blowTorchLoop") + somebody(smith, at(900, 0, 0)) + somebody(seeker, at(1900, 0, 0)) +
                   somebody("ai_gearhead_blowtorcher", at(2900, 0, 0)) + speaker("game_speaker_blowtorch_loop") + speaker("game_speaker_blowtorch_stop") +
                   somebody("game_ai_bandits_gearhead_gearhead_soldier_pipe_1", at(3900, 0, 0) + kHide)));
    r.set("do_machineWork"), r.set("do_searchLoop"), r.set("do_blowTorchLoop");
    r.run(5);
    r.reload();
    r.run(6);
    r.take();
    CHECK(r.told(smith, Type::DoorSound) >= 4 && r.told(seeker, Type::Signal, "animation") >= 1 && r.told("game_speaker_blowtorch_stop", Type::SoundStart) >= 1);
    r.set("do_machineWork"), r.set("do_endSearchLoop");
    r.run(9);
    r.take();
    CHECK(!r.world.find(seeker) && r.there("game_ai_bandits_gearhead_gearhead_soldier_pipe_1"));
    r.world.damage(r.world.find("ai_gearhead_blowtorcher")->id, 1e6f, r.world.player());
    r.run(12);
    r.take();
    CHECK(r.told(smith, Type::DoorSound) == 0);
    r.run(12);
    r.take();
    CHECK(r.told("ai_gearhead_blowtorcher", Type::Signal, "animation") == 0 && r.told("game_speaker_blowtorch_loop", Type::SoundStart) == 0);
}
