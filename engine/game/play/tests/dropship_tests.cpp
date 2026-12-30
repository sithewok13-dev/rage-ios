// Drop ships and drones, in levels that are made up.
#include <deque>

#include "engine/game/play/drone.h"
#include "engine/game/play/dropship.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

std::string points(const std::vector<Vec3>& list) {
    std::string s = "controlPoints = { num = " + std::to_string(list.size()) + ";";
    for (size_t i = 0; i < list.size(); ++i)
        s += " item[" + std::to_string(i) + "] = { x = " + std::to_string(list[i].x) + "; y = " + std::to_string(list[i].y) + "; z = " + std::to_string(list[i].z) + "; }";
    return s + " }\n";
}
Field fields(const std::string& text) {
    static std::deque<Decl> kept;
    std::string error;
    CHECK(kept.emplace_back().parse(text, error));
    return fieldsFrom(&kept.back().root());
}

const char* kShip =
    "renderModelInfo = { model = \"ship.md6\"; } speedTable = { num = 2; item[0] = { distance = 0; speed = 0.05; } item[1] = { distance = 1000; speed = 0.6; } }"
    " splines = { num = 2; item[0] = { spline = \"way_in\"; type = \"DPST_STARTSPLINE\"; speed = 2; } item[1] = { spline = \"way_out\"; type = \"DPST_ENDSPLINE\"; } }"
    " cargo = { num = 2; item[0] = { targetSpawn = \"barracks\"; count = 2; } item[1] = { targetSpawn = \"barracks\"; count = 1; waitTillClear = true; } }"
    " timeBetweenDrops = 0.5; soundFadeTime = 1; dropShipSound = { num = 1; item[0] = { sound = \"hum\"; minVolume = -6; maxVolume = 0; } }";

struct ShipRig : Rig {
    ShipRig() { files["maps/test/raider"] = "{ class = \"idAI2\"; expandInheritance = false; edit = { health = 50; " + carries("weapon/pistol") + " } }"; }
    static std::string level(const std::string& ship = kShip, const std::string& more = "flags = { hide = true; }") {
        return entity("ship", "idDropShip", at(-4000, 900, 900) + ship + more) + entity("way_in", "idSplinePath", points({{-4000, 900, 900}, {-1500, 800, 800}, {900, 600, 700}})) +
               entity("way_out", "idSplinePath", points({{900, 600, 700}, {2500, 0, 900}, {5000, 0, 1500}})) + entity("bring", "idTarget_Show", target("ship")) +
               entity("barracks", "idTarget_Spawn", at(0, 900, 0) + target("raider") + "entityDefs = { num = 1; item[0] = { name = \"raider\"; text = \"generated/maps/test/raider.decl\"; } }");
    }
    const Entity* ship() { return game->world().find("ship"); }
    void set(const std::string& name) { game->world().activateByName(name, game->world().player()); }
    void killAll() {
        for (const Entity& e : game->world().entities())
            if (e.className == "idAI2" && e.actor && !e.actor->dead) game->world().damage(e.id, 1000, game->world().player());
    }
    void heal() { game->world().get(game->world().player())->actor->health = 100; }
};

const char* kDrone =
    "renderModelInfo = { model = \"drone.md6\"; } initialPath = \"road_a\"; initialWaypoint = \"stop_1\"; deathTrigger = \"drone_down\";"
    " behaviorPoints = { num = 2; item[0] = { entityToScan = \"flower\"; distanceToScan = 150; forcedCuriosity = 2; maxNumScans = 1; startScanTrigger = \"scan_on\"; endScanTrigger = \"scan_off\";"
    " exitScanState = \"DS_RETREATING\"; } item[1] = { entityToScan = \"nest\"; distanceToScan = 80; exitScanState = \"DS_HIDE\"; } }";

struct DroneRig : ShipRig {
    static std::string level(const std::string& drone = kDrone) {
        return entity("drone", "idDrone", at(-1000, 600, 150) + drone) + entity("road_a", "idAISplinePath", points({{-1000, 600, 150}, {-500, 600, 150}, {0, 600, 150}})) +
               entity("road_b", "idAISplinePath", points({{0, 1200, 150}, {0, 900, 150}, {0, 600, 150}})) +
               entity("stop_1", "idDroneSplineWaypoint", at(-100, 600, 150) + "targets = { num = 2; item[0] = \"road_a\"; item[1] = \"stop_2\"; }") +
               entity("stop_2", "idDroneSplineWaypoint", at(0, 1200, 150) + "targets = { num = 2; item[0] = \"road_b\"; item[1] = \"stop_1\"; }") + entity("flower", "idInfo", at(-500, 700, 100)) +
               entity("scan_on", "idTarget_Count", "call = \"scan_on\";") + entity("scan_off", "idTarget_Count", "call = \"scan_off\";") +
               entity("drone_down", "idTarget_Count", "call = \"drone_down\";");
    }
    const Entity* drone() { return game->world().find("drone"); }
};

GameOptions told(Story& s) {
    GameOptions o;
    o.story = &s;
    return o;
}

// Saves, and loads that.
void keep(Rig& r, Story& s) {
    std::string error;
    r.game->store();
    CHECK(s.load(s.save(r.game->world()), error));
}

}  // namespace

TEST(curves_of_ships_and_drones) {
    const Curve through = flightCurve(fields(points({{0, 0, 0}, {100, 100, 0}, {200, 0, 0}})));
    float away = 0;
    const float s = nearestOn(through, {100, 100, 0}, &away);
    CHECK(away < 1 && s > 100 && s < through.length() - 100);
    // Of the other kind it only goes near the points in between.
    const Curve pulled = flightCurve(fields("type = \"NURBS\"; " + points({{0, 0, 0}, {100, 100, 0}, {200, 0, 0}})));
    nearestOn(pulled, {100, 100, 0}, &away);
    CHECK(away > 15 && length(pulled.point(0)) < 1 && length(pulled.point(pulled.length()) - Vec3{200, 0, 0}) < 1);
    CHECK(flightCurve(fields("")).empty() && flightCurve(fields(points({{1, 2, 3}}))).empty() && flightCurve(fields(points({{1, 2, 3}, {1, 2, 3}}))).empty());
    CHECK(flightCurve(fields(points({{0, 0, 0}, {3e30f, 0, 0}}))).empty());
    CHECK(flightCurve(fields(points(std::vector<Vec3>(2000, Vec3{1, 1, 1})))).empty());
}

TEST(orders_of_ships_are_read_and_rubbish_is_not) {
    Rig r;
    const ShipOrders o = readShip(*r.assets.decls, fields(kShip));
    CHECK(o.model == "ship.md6" && o.inName == "way_in" && o.outName == "way_out" && o.inSpeed == 2 && o.outSpeed == 1 && o.cargo.size() == 2 && o.cargo[1].whenClear && !o.waits);
    CHECK(std::fabs(o.speedAt(0) - 50) < 0.1f && std::fabs(o.speedAt(500) - 325) < 1 && std::fabs(o.speedAt(9000) - 600) < 0.1f);
    const ShipOrders bad = readShip(*r.assets.decls, fields("speedTable = { num = 3; item[0] = { distance = 100; speed = 1; } item[1] = { distance = 50; speed = 1; } item[2] = { distance = -3; speed = 1000000; } }"
                                                            " cargo = { num = 1; item[0] = { targetSpawn = \"x\"; count = 305419896; } } timeBetweenDrops = -5; powerDownAtEndOfSpline = true; timeToPowerDown = 0;"));
    CHECK(bad.speeds.size() == 1 && bad.cargo.size() == 1 && bad.cargo[0].count == 1 && bad.between == 1 && bad.powerDown == 0.5f && bad.speedAt(0) > 0);
}

TEST(a_ship_brings_its_men_and_leaves) {
    ShipRig r;
    CHECK(r.start(ShipRig::level()));
    r.run(2);
    CHECK(r.logged("sets off") == 0 && length(r.ship()->origin - Vec3{-4000, 900, 900}) < 1);
    r.set("bring");
    r.run(2);
    const float x = r.ship()->origin.x;
    CHECK(x > -3900 && x < 0 && !r.game->hums().empty());
    for (int i = 0; i < 60 && !r.logged("has arrived"); ++i) r.run(0.25);
    CHECK(length(r.ship()->origin - Vec3{900, 600, 700}) < 3);
    r.run(1.4);
    // More than the spawner alone would have made, and they fall for a while.
    CHECK(r.logged("Spawned raider") == 2 && r.logged("has landed") == 0);
    Bandit& first = r.bandit("raider");
    CHECK(first.feet().z > 100 && first.feet().z < 700);
    r.run(4);
    CHECK(r.logged("has landed") == 2 && std::fabs(first.feet().z) < 3 && r.logged("Spawned raider") == 2 && r.logged("leaves") == 0);
    // On the ground they fight like all others.
    for (int i = 0; i < 20 && !r.logged("Damaged player1 by raider"); ++i) r.heal(), r.run(1);
    CHECK(r.logged("Damaged player1 by raider") > 0);
    r.killAll();
    r.run(1);
    CHECK(r.logged("Spawned raider") == 3 && r.logged("Died raider") == 2);
    for (int i = 0; i < 30 && !r.logged("is gone"); ++i) r.heal(), r.run(1);
    CHECK(r.logged("leaves") == 1 && r.logged("is gone") == 1 && r.logged("has landed") == 3 && !r.ship());
    r.run(1);
    CHECK(r.game->hums().empty());
}

// As a glass roof does while they are under way.
TEST(whoever_comes_down_on_a_roof_that_bursts_falls_through) {
    for (const bool bursts : {false, true}) {
        ShipRig r;
        CHECK(r.start(ShipRig::level(kShip, "") + entity("roof", "idDynamicEntity", at(900, 600, 288) + "solid = true; clipModelInfo = { clipModelName = \"test/hall\"; }")));
        for (int i = 0; i < 160 && !r.logged("Spawned raider"); ++i) r.run(0.1);
        r.run(0.4);
        const Bandit& first = r.bandit("raider");
        CHECK(first.feet().z > 310 && !r.logged("has landed"));
        if (bursts) r.game->world().setHidden(r.game->world().find("roof")->id, true);
        for (int i = 0; i < 60 && !r.logged("has landed"); ++i) r.run(0.1);
        CHECK(r.logged("has landed") > 0 && std::fabs(first.feet().z - (bursts ? 0 : 300)) < 5);
    }
}

TEST(somebody_shot_in_the_air_falls_down) {
    ShipRig r;
    CHECK(r.start(ShipRig::level(kShip, "")));
    for (int i = 0; i < 80 && !r.logged("Spawned raider"); ++i) r.run(0.25);
    r.run(0.4);
    Bandit& who = r.bandit("raider");
    CHECK(who.feet().z > 200);
    r.killAll();
    r.run(4);
    CHECK(who.dead() && who.feet().z < 5 && who.feet().z > -5 && r.logged("Died raider") >= 1);
}

TEST(a_ship_that_hovers_waits_for_the_level) {
    ShipRig r;
    CHECK(r.start(ShipRig::level("splines = { num = 1; item[0] = { spline = \"way_out\"; type = \"DPST_ENDSPLINE\"; } } startOffHovering = true; powerDownAtEndOfSpline = true; timeToPowerDown = 1;", "")));
    r.run(5);
    CHECK(length(r.ship()->origin - Vec3{-4000, 900, 900}) < 1);
    r.set("ship");
    // It was elsewhere than where its way starts, and does not jump.
    Vec3 last = r.ship()->origin;
    for (int i = 0; i < 60 * 60 && !r.logged("has landed"); ++i) {
        r.run(1 / 60.0);
        CHECK(length(r.ship()->origin - last) < 200);
        last = r.ship()->origin;
    }
    CHECK(r.logged("has landed") == 1 && length(last - Vec3{5000, 0, 1500}) < 2);
    r.run(3);
    CHECK(r.ship() && r.logged("missing model") == 1);
}

TEST(ships_and_drones_without_sense_do_no_harm) {
    ShipRig r;
    const std::string cargo = "cargo = { num = 2; item[0] = { targetSpawn = \"nobody\"; count = 3; } item[1] = { targetSpawn = \"lamp\"; } }";
    CHECK(r.start(entity("a", "idDropShip", at(0, 0, 900)) + entity("b", "idDropShip", "splines = { num = 1; item[0] = { spline = \"b\"; type = \"DPST_STARTSPLINE\"; } }" + cargo) + entity("lamp", "idLight", "") +
                  entity("c", "idDrone", "") + entity("d", "idDrone", "initialPath = \"d\"; initialWaypoint = \"w\";") + entity("w", "idDroneSplineWaypoint", at(100, 0, 200) + target("w")) +
                  entity("v", "idDroneSplineWaypoint", target("nothing"))));
    r.run(10);
    r.set("a"), r.set("c"), r.set("d");
    r.run(5);
    CHECK(r.game->world().find("a") && r.game->world().find("d"));
}

TEST(a_ship_goes_on_after_loading) {
    ShipRig r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    CHECK(r.start(ShipRig::level(kShip, ""), told(story)));
    r.run(1.5);
    const Vec3 midway = r.ship()->origin;
    keep(r, story);
    CHECK(r.start(ShipRig::level(kShip, ""), told(story)));
    r.run(1 / 60.0);
    CHECK(length(r.ship()->origin - midway) < 60);
    r.log.clear();
    for (int i = 0; i < 80 && r.logged("Spawned raider") < 2; ++i) r.run(0.25);
    r.run(0.3);
    CHECK(r.logged("sets off") == 0 && r.logged("Spawned raider") == 2 && r.logged("has landed") == 0);
    keep(r, story);  // both are in the air
    CHECK(r.start(ShipRig::level(kShip, ""), told(story)));
    r.log.clear();
    r.run(5);
    CHECK(r.logged("Spawned raider") == 0 && r.logged("has landed") == 2);
    r.killAll();
    for (int i = 0; i < 40 && !r.logged("is gone"); ++i) r.heal(), r.run(1);
    CHECK(r.logged("Spawned raider") == 1 && r.logged("is gone") == 1);
    keep(r, story);
    CHECK(r.start(ShipRig::level(kShip, ""), told(story)));
    r.log.clear();
    r.run(5);
    CHECK(!r.ship() && r.logged("Spawned") == 0);
}

// One that has landed is quiet, and does not run down once more after each load.
TEST(a_ship_that_has_landed_stays_quiet_after_loading) {
    ShipRig r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    const std::string level = ShipRig::level("splines = { num = 1; item[0] = { spline = \"way_out\"; type = \"DPST_ENDSPLINE\"; } } startOffHovering = true; powerDownAtEndOfSpline = true; timeToPowerDown = 4;"
                                             " dropShipSound = { num = 1; item[0] = { sound = \"hum\"; minVolume = 0; maxVolume = 0; } }", "");
    CHECK(r.start(level, told(story)));
    const auto loud = [&] { return r.game->hums().empty() ? -100.0f : r.game->hums()[0].volume; };
    r.run(2);
    CHECK(loud() > -0.1f);
    r.set("ship");
    for (int i = 0; i < 60 && !r.logged("has landed"); ++i) r.run(1);
    r.run(1.5);  // it runs down
    const float before = loud();
    CHECK(before < -2 && before > -20);
    keep(r, story);
    CHECK(r.start(level, told(story)));
    r.run(1 / 60.0);
    CHECK(std::fabs(loud() - before) < 0.5f);
    r.run(4);
    CHECK(loud() < -90);
    keep(r, story);
    CHECK(r.start(level, told(story)));
    for (int i = 0; i < 60; ++i) r.run(1 / 60.0), CHECK(loud() < -90);
    CHECK(length(r.ship()->origin - Vec3{5000, 0, 1500}) < 2);
}

TEST(damaged_or_old_saves_of_ships_and_drones) {
    DroneRig r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    const std::string level = ShipRig::level(kShip, "") + DroneRig::level();
    CHECK(r.start(level, told(story)));
    r.run(8);
    keep(r, story);
    const std::map<std::string, std::vector<uint8_t>> good = story.extras();
    CHECK(good.count("part drop ships game/test") == 1 && good.count("part drones game/test") == 1);
    for (const char* key : {"part drop ships game/test", "part drones game/test"}) {
        // Not there, as in a save from before there were any.
        story.extras() = good;
        story.extras().erase(key);
        CHECK(r.start(level, told(story)));
        r.run(1);
        const std::vector<uint8_t> whole = good.at(key);
        for (size_t i = 0; i < whole.size(); i += 3) {
            story.extras() = good;
            story.extras()[key].resize(i);
            CHECK(r.start(level, told(story)));
            r.run(0.1);
            story.extras() = good;
            story.extras()[key][i] ^= uint8_t(0x55 + i * 7);
            CHECK(r.start(level, told(story)));
            r.run(0.1);
        }
    }
    // What the world has kept of one that had no behaviour then.
    CalledLogic l;
    l.calls = 3;
    const std::vector<uint8_t> old = {1};
    StateIo io(old);
    l.state(io);
    CHECK(!io.failed() && io.left() == 1 && l.calls == 3);
}

TEST(a_drone_flies_from_one_waypoint_to_the_next) {
    DroneRig r;
    CHECK(r.start(DroneRig::level()));
    bool first = false, second = false, looked = false;
    Vec3 last = r.drone()->origin;
    for (int i = 0; i < 60 * 30; ++i) {
        r.run(1 / 60.0);
        const Vec3 at = r.drone()->origin;
        CHECK(length(at - last) < 15);
        first |= length(at - Vec3{-100, 600, 150}) < 15, second |= first && length(at - Vec3{0, 1200, 150}) < 15;
        // Along the two roads, and not straight across.
        CHECK(std::fabs(at.y - 600) < 20 || std::fabs(at.x) < 20);
        if (r.logged("looks at flower") && !r.logged("goes on")) {
            const Vec3 to = normalize(Vec3{-500, 700, 0} - Vec3{at.x, at.y, 0});
            looked |= dot(r.drone()->axis.x, to) > 0.99f;
        }
        last = at;
    }
    CHECK(first && second && looked && r.logged("looks at flower") == 1 && r.logged("scan_on") == 1 && r.logged("scan_off") == 1);
}

TEST(a_drone_stops_until_it_is_called_and_hides) {
    DroneRig r;
    CHECK(r.start(DroneRig::level("initialPath = \"road_a\"; initialWaypoint = \"stop_2\"; behaviorPoints = { num = 2; item[0] = { entityToScan = \"flower\"; maxTriggerCount = 0; distanceToScan = 0;"
                                  " slowDistance = 200; } item[1] = { entityToScan = \"nest\"; distanceToScan = 80; exitScanState = \"DS_HIDE\"; endScanTrigger = \"scan_off\"; } }") +
                  entity("nest", "idInfo", at(0, 900, 150))));
    r.run(12);
    CHECK(std::fabs(r.drone()->origin.x + 500) < 10);
    r.set("drone");
    r.run(8);
    CHECK(r.drone()->hidden && r.logged("scan_off") == 1);
}

TEST(a_drone_can_be_shot_down) {
    DroneRig r;
    CHECK(r.start(DroneRig::level("initialPath = \"road_a\"; initialWaypoint = \"nowhere\"; deathTrigger = \"drone_down\"; damageBehaviors = { num = 1; item[0] = { healthPercent = 0.6; trigger = \"scan_on\"; } }") +
                  entity("gun", "idTarget_GiveItems", "")));
    r.game->give("weapon/pistol", 1);
    r.run(0.5);
    for (int i = 0; i < 40 && !r.logged("hit drone"); ++i) r.shoot(r.drone()->origin);
    CHECK(r.logged("hit drone") == 1 && r.logged("scan_on") == 0);
    for (int i = 0; i < 40 && !r.logged("is shot down"); ++i) r.shoot(r.drone()->origin);
    CHECK(r.logged("is shot down") == 1 && r.logged("drone_down") == 1 && r.logged("scan_on") >= 1);
    r.run(3.5);
    CHECK(r.logged("is wrecked") == 1 && !r.drone());
}

TEST(a_drone_goes_on_after_loading) {
    DroneRig r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    CHECK(r.start(DroneRig::level(), told(story)));
    for (int i = 0; i < 40 && !r.logged("looks at"); ++i) r.run(0.25);
    r.run(0.8);  // it stands
    const Vec3 before = r.drone()->origin;
    keep(r, story);
    CHECK(r.start(DroneRig::level(), told(story)));
    r.log.clear();
    r.run(0.1);
    CHECK(length(r.drone()->origin - before) < 5);
    r.run(3);
    CHECK(r.logged("looks at") == 0 && r.logged("scan_off") == 1);
    r.run(10);
    CHECK(r.logged("looks at") == 0 && length(r.drone()->origin - before) > 100);
}
