// Power nets, laser gates and screens.
#include "engine/game/world/entities_regime.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

std::string tile(const char* name, std::initializer_list<const char*> to, const std::string& more = {}) {
    return entity(name, "idRegimeTile", "powerDownTime = -1; propogationDelay = 100; fadeTime = 1000; damageable = false; " + more + targets(to));
}
std::string core(const char* name, std::initializer_list<const char*> to, const std::string& more = {}) {
    return entity(name, "idRegimeTile", "damageable = true; maxHealth = 300; nonEMPDamageScale = 1; powerDownTime = -1; propogationDelay = 10; clipModelInfo = { type = \"CLIPMODEL_CYLINDER\"; size = { x = 64; y = 64; z = 128; } } " + more + targets(to));
}
std::string relay(const char* name, std::initializer_list<const char*> to) { return entity(name, "idTarget_Count", "repeat = true; " + targets(to)); }
std::string gate(const char* name, const std::string& more = {}) {
    return entity(name, "idLaserGate",
                  "laserGateInfo = \"gate\"; laserEndPoints = { num = 2; item[0] = { point1 = { x = -50; z = 20; } point2 = { x = 50; z = 20; } } item[1] = { point1 = { x = -50; z = 60; } point2 = { x = 50; z = 60; } } } " + more);
}

struct NetRig : Rig {
    NetRig() {
        files["lasergate/gate"] = "{ edit = { timeBetweenPoweringUpBeams = 100; beamPowerUpTime = 100; activationSound = \"on\"; deactivationSound = \"off\"; } }";
        files["damage/emp"] = "{ edit = { damageTypes = \"DAMAGETYPE_EMP\"; maxDamage = 200; } }";
        files["damage/bullet"] = "{ edit = { damageTypes = \"DAMAGETYPE_HEALTH\"; maxDamage = 10; } }";
    }
    bool powered(const char* name) { return tileOf(world.find(name))->powered(); }
    bool gateOn(const char* name) { return laserGateOf(world.find(name))->powered(); }
    bool shoot(const char* name, float amount, const char* damage = "bullet") {
        const Vec3 at = world.find(name)->origin + Vec3{0, 0, 60};
        return world.strikeAlong(at - Vec3{300, 0, 0}, at, {amount, damage, world.player()});
    }
};

}  // namespace

TEST(a_destroyed_core_opens_its_gate_through_the_net) {
    NetRig r;
    CHECK(r.load(core("core", {"t1"}) + tile("t1", {"t2"}) + tile("t2", {"relay"}) + relay("relay", {"gate"}) + gate("gate")));
    r.world.spawnPlayer();
    CHECK(r.shoot("core", 200));
    r.steps(60);
    CHECK(r.gateOn("gate"));
    CHECK(r.shoot("core", 200));
    CHECK(!r.shoot("core", 200));  // it is off
    r.steps(5);
    CHECK(!r.powered("t1") && r.powered("t2") && r.gateOn("gate"));  // it takes its time
    r.steps(30);
    CHECK(!r.powered("t2") && !r.gateOn("gate"));
    r.take();
    CHECK(r.count(Type::Signal, "power off") == 3);
    CHECK(r.count(Type::Signal, "lasers off") == 1);
    CHECK(r.count(Type::DoorSound, "off") == 1);
    CHECK(!r.world.find("t1")->hidden);
    r.steps(60);
    CHECK(r.world.find("t1")->hidden);
}

TEST(one_emp_is_enough_for_a_core) {
    NetRig r;
    CHECK(r.load(core("core", {"gate"}) + gate("gate")));
    r.world.spawnPlayer();
    CHECK(r.shoot("core", 120, "emp"));  // less than it holds
    r.steps(60);
    CHECK(!r.powered("core") && !r.gateOn("gate"));
}

TEST(circles_and_several_ways_switch_a_gate_once) {
    NetRig r;
    CHECK(r.load(core("core", {"a", "b"}) + tile("a", {"c", "b"}) + tile("b", {"c", "a"}) + tile("c", {"a", "gate"}) + gate("gate")));
    r.world.spawnPlayer();
    r.shoot("core", 1000);
    r.steps(200);
    r.take();
    CHECK(!r.gateOn("gate"));
    CHECK(r.count(Type::Signal, "lasers off") == 1 && r.count(Type::Signal, "lasers on") == 0);
}

TEST(what_the_net_took_away_does_not_come_back_alone) {
    NetRig r;
    CHECK(r.load(core("core", {"glow"}, "shouldFadeOnActivate = false; fadeTime = 100; ") + tile("glow", {}, "powerDownTime = 500; ") + tile("alone", {}, "powerDownTime = 500; ")));
    r.world.spawnPlayer();
    r.shoot("core", 1000);
    r.world.activateByName("alone", kNoEntity);
    r.steps(10);
    CHECK(!r.powered("glow") && !r.powered("alone"));
    r.steps(110);
    CHECK(!r.powered("glow") && r.powered("alone"));
    CHECK(!r.world.find("core")->hidden && r.world.find("glow")->hidden);  // the core itself stays to be seen
    r.world.activateByName("core", kNoEntity);
    r.steps(20);
    CHECK(r.powered("core") && r.powered("glow") && !r.world.find("glow")->hidden);
}

TEST(only_emp_hurts_some_and_they_come_back) {
    NetRig r;
    CHECK(r.load(core("core", {"next"}, "nonEMPDamageScale = 0; maxHealth = 70; powerDownTime = 2000; ") + tile("next", {}) + tile("deaf", {})));
    r.world.spawnPlayer();
    CHECK(!r.shoot("core", 5000));
    CHECK(r.shoot("core", 100, "emp"));
    CHECK(!r.shoot("deaf", 1000, "emp"));
    r.steps(60);
    CHECK(!r.powered("core") && !r.powered("next"));
    r.steps(90);
    CHECK(r.powered("core") && r.powered("next") && r.powered("deaf"));
    CHECK(!r.world.find("core")->hidden);
    CHECK_NEAR(tileOf(r.world.find("core"))->health(), 70, 0.01);
}

TEST(a_shot_that_misses_does_nothing) {
    NetRig r;
    CHECK(r.load(core("core", {}, at(0, 0, 0))));
    r.world.spawnPlayer();
    CHECK(!r.world.strikeAlong({-300, 0, 60}, {-50, 0, 60}, {1000, {}, kNoEntity}));
    CHECK(!r.world.strikeAlong({-300, 50, 60}, {300, 50, 60}, {1000, {}, kNoEntity}));
    CHECK(!r.world.strikeAlong({-300, 0, 140}, {300, 0, 140}, {1000, {}, kNoEntity}));
    CHECK(!r.world.strikeAlong({NAN, 0, 60}, {300, 0, 60}, {1000, {}, kNoEntity}));
    CHECK(r.world.strikeAlong({-300, 0, 60}, {-20, 0, 60}, {1000, {}, kNoEntity}));
}

TEST(a_net_goes_on_after_loading) {
    NetRig r;
    const std::string level = core("core", {"t1"}) + tile("t1", {"gate"}, "propogationDelay = 1000; ") + gate("gate");
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.shoot("core", 1000);
    r.steps(20);
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(level, o));
    CHECK(r.world.stateProblem().empty());
    CHECK(!r.powered("core") && !r.powered("t1") && r.gateOn("gate"));
    r.steps(80);
    CHECK(!r.gateOn("gate"));
}

TEST(beams_come_on_one_by_one) {
    NetRig r;
    CHECK(r.load(gate("gate", "startsOn = false; ")));
    r.world.spawnPlayer();
    r.steps(1);
    const LaserGateLogic* g = laserGateOf(r.world.find("gate"));
    CHECK(!g->powered() && g->beams().size() == 2 && g->strength(r.world, 0) == 0);
    r.world.activateByName("gate", kNoEntity);
    r.steps(1);
    r.steps(6);
    CHECK_NEAR(g->strength(r.world, 0), 1, 0.01);
    CHECK_NEAR(g->strength(r.world, 1), 0, 0.01);
    r.steps(6);
    CHECK_NEAR(g->strength(r.world, 1), 1, 0.01);
    CHECK(g->strength(r.world, 7) == 0);
    const Entity& e = *r.world.find("gate");
    CHECK(g->crossed(e, {0, -10, 0}, {0, 10, 0}));
    CHECK(!g->crossed(e, {0, -10, 0}, {0, -2, 0}));
    CHECK(!g->crossed(e, {200, -10, 0}, {200, 10, 0}));
}

TEST(enemies_recover_while_the_volume_has_power) {
    NetRig r;
    CHECK(r.load(core("core", {"zone"}) + entity("zone", "idVolume_RegimeRegenerate", at(1000, 0, 0) + kBox + "baseEntity = \"fx\";") +
                 entity("fx", "idEntityFx", "fxEffect = \"glow\";") + entity("guard", "idAI2", "health = 100; " + at(1000, 0, 0)) + entity("other", "idAI2", "health = 100; " + at(3000, 0, 0))));
    r.world.spawnPlayer();
    const auto health = [&](const char* n) { return r.world.find(n)->actor->health; };
    r.world.damage(r.world.find("guard")->id, 50, kNoEntity), r.world.damage(r.world.find("other")->id, 50, kNoEntity);
    r.steps(60);
    CHECK(health("guard") > 60 && health("guard") < 100);
    CHECK_NEAR(health("other"), 50, 0.01);
    r.shoot("core", 1000);
    r.steps(10);
    const float then = health("guard");
    r.steps(60);
    CHECK_NEAR(health("guard"), then, 0.01);
    r.take();
    CHECK(r.count(Type::Signal, "effect off") == 1);
}

TEST(a_screen_is_used_once_until_it_is_ready_again) {
    NetRig r;
    CHECK(r.load(entity("gui", "idGuiEntity", "usable = true; initialState = \"INIT_STATE_STANDBY\"; target = \"relay\"; triggeredSound = \"beep\";") +
                 entity("poster", "idGuiEntity", "") + relay("relay", {"gate"}) + gate("gate")));
    r.world.spawnPlayer();
    Entity& gui = *r.world.find("gui");
    CHECK(!r.world.promptOf(gui) && !r.world.promptOf(*r.world.find("poster")));
    r.world.use(gui.id, r.world.player());
    r.steps(2);
    CHECK(r.gateOn("gate"));
    r.world.activate(gui.id, kNoEntity);
    r.steps(1);
    CHECK(r.world.promptOf(gui) != nullptr);
    r.world.use(gui.id, r.world.player());
    CHECK(!r.world.promptOf(gui));
    r.world.use(gui.id, r.world.player());
    r.steps(2);
    CHECK(!r.gateOn("gate"));
    r.take();
    CHECK(r.count(Type::DoorSound, "beep") == 1);
    screenOf(&gui)->enableInteract(r.world, gui, true);
    CHECK(screenOf(&gui)->usable());
    screenOf(&gui)->enableInteract(r.world, gui, false);
    CHECK(screenOf(&gui)->state() == ScreenLogic::State::Offline && !screenOf(&gui)->usable());
}

TEST(a_turret_is_switched_by_its_net) {
    NetRig r;
    CHECK(r.load(core("core", {"turret"}) + entity("turret", "idTurret", "health = 800;") + entity("asleep", "idTurret", "startOff = true;")));
    r.world.spawnPlayer();
    CHECK(poweredOf(r.world.find("turret"))->powered() && !poweredOf(r.world.find("asleep"))->powered());
    r.shoot("core", 1000);
    r.world.activateByName("asleep", kNoEntity);
    r.steps(10);
    CHECK(!poweredOf(r.world.find("turret"))->powered() && poweredOf(r.world.find("asleep"))->powered());
}

TEST(a_turret_without_power_cannot_be_switched_on) {
    NetRig r;
    CHECK(r.load(core("core", {"turret"}, "maxHealth = 100; powerDownTime = 2000; ") + entity("turret", "idTurret", "startOff = true;")));
    r.world.spawnPlayer();
    const auto on = [&] { return poweredOf(r.world.find("turret"))->powered(); };
    r.shoot("core", 1000);
    r.steps(10);
    CHECK(!on());
    r.world.activateByName("turret", kNoEntity);
    r.steps(10);
    CHECK(!on());
    r.steps(120);
    CHECK(on());  // the core is back
}

TEST(a_script_name_can_belong_to_one_level) {
    struct Say : EntityLogic {
        explicit Say(const char* w) : what(w) {}
        void activate(World& w, Entity& e, EntityId) override { w.emit(Type::Signal, e.id, kNoEntity, what); }
        const char* what;
    };
    for (const char* map : {"test", "elsewhere"}) {
        Rig r;
        r.world.registerScript("lever", [] { return std::make_unique<Say>("everywhere"); });
        r.world.registerScript("lever", [] { return std::make_unique<Say>("here"); }, map);
        CHECK(r.load(entity("a", "idMover", "scriptObject = { type = \"lever\"; }")));
        r.world.activateByName("a", kNoEntity);
        r.steps(1);
        r.take();
        CHECK(r.count(Type::Signal, std::string(map) == "test" ? "here" : "everywhere") == 1);
        CHECK(r.count(Type::Signal) == 1);
    }
}
