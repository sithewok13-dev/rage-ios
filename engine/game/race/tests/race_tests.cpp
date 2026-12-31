// Races and the garage, on a track made up for it: a ring road with a short cut, two gates and three vehicles.
#include <cmath>

#include "engine/game/play/car_combat.h"
#include "engine/game/play/car_gadgets.h"
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/race/race_driver.h"
#include "engine/game/race/race_part.h"
#include "engine/game/world/entities_spawn.h"
#include "engine/game/race/race_screens.h"
#include "engine/game/story/story.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const char* const kMoney = "inventory/currency/race_certificates";
const char* const kBuggy = "inventory/keys/dunebuster";
constexpr float kRing = 2600;

VehicleSpec onWheels(const std::string& def) {
    VehicleSpec s;
    s.entityDef = def;
    for (const Vec3 hub : {Vec3{40, 35, 19}, {40, -35, 19}, {-33, 35, 19}, {-33, -35, 19}}) {
        WheelSpec w;
        w.joint = "wheel", w.hub = hub, w.radius = 19, w.steering = hub.x > 0 ? 1.0f : 0.0f, w.handbrake = hub.x < 0;
        s.wheels.push_back(w);
    }
    return s;
}

Vec3 onRing(float degrees, float radius = kRing) { return {std::cos(radians(degrees)) * radius, std::sin(radians(degrees)) * radius, 0}; }

std::string list(const std::string& name, const std::vector<std::string>& items) {
    std::string s = name + " = { num = " + std::to_string(items.size()) + "; ";
    for (size_t i = 0; i < items.size(); ++i) s += "item[" + std::to_string(i) + "] = " + items[i] + "; ";
    return s + "}\n";
}
std::string quoted(const std::string& s) { return "\"" + s + "\""; }
std::string point(Vec3 p) { return "{ x = " + std::to_string(p.x) + "; y = " + std::to_string(p.y) + "; z = " + std::to_string(p.z) + "; }"; }
std::string path(const std::string& name, float from, float to, float radius = kRing, const std::string& more = {}) {
    std::vector<std::string> points, widths;
    const int n = 12;
    for (int i = 0; i <= n; ++i) {
        const float f = float(i) / n;
        // Leaves the ring and comes back to it at its ends.
        points.push_back(point(onRing(from + (to - from) * f, kRing + (radius - kRing) * std::sin(f * kPi)))), widths.push_back("400");
    }
    return entity(name, "idAISplinePath", list("controlPoints", points) + list("pathWidth", widths) + more);
}
std::string gate(const std::string& name, float degrees) {
    const Vec3 p = onRing(degrees);
    return entity(name, "idTrigger_Race", at(int(p.x), int(p.y), 0) + "clipModelInfo = { clipModelName = \"test/gate\"; }") + entity(name + "_nav", "idInfo", at(int(p.x), int(p.y), 0));
}

// The race goes round to the left and starts at 0 degrees.
std::string track() {
    std::string s = path("a", 0, 90) + path("b", 90, 180) + path("b_short", 90, 180, 2000) + path("c", 180, 270) + path("d", 270, 360) +
                    path("traffic", 0, 180, 500, "splineFlags = { raceForward = false; }");
    s += gate("half", 180) + gate("full", 0);
    std::vector<std::string> racers;
    for (int i = 0; i < 3; ++i) {
        const Vec3 p = onRing(-6 - 3 * float(i / 2), kRing + (i % 2 ? 90.0f : -90.0f));
        s += entity("spot" + std::to_string(i), "idInfo", at(int(p.x), int(p.y), 0));
        racers.push_back("{ startInfo = \"spot" + std::to_string(i) + "\"; }");
    }
    for (const char* l : {"red", "yellow", "green"}) s += entity(l, "idDynamicEntity", at(0, 0, 0));
    s += entity("tower", "idTowerTurret", at(9000, 9000, 0) + "towerGunner = \"gunner\";") + entity("gunner", "idAFEntity_Dummy", at(9000, 9000, 90)) + entity("crate", "idProp_Boost", at(int(onRing(45).x), int(onRing(45).y), 10));
    for (const char* race : {"races/ring/trial", "races/ring/many"})
        s += entity(std::string("encounter") + (race[12] == 't' ? "1" : "2"), "idVehicleRaceEncounter",
                    list("checkpoints", {quoted("half"), quoted("full")}) + list("navpoints", {quoted("half_nav"), quoted("full_nav")}) + list("racerInfo", racers) +
                        "redLight = \"red\"; yellowLight = \"yellow\"; greenLight = \"green\"; raceDecl = \"" + race + "\";\n");
    // Three points, the last one beside the road and high above it, and ammunition on the way.
    s += entity("p1", "idSplineWaypoint", at(int(onRing(60).x), int(onRing(60).y), 0)) + entity("p2", "idSplineWaypoint", at(int(onRing(150).x), int(onRing(150).y), 0)) +
         entity("p3", "idSplineWaypoint", at(int(onRing(280, 3000).x), int(onRing(280, 3000).y), 900));
    s += entity("rounds", "idProp_VehicleAmmo", at(int(onRing(25).x), int(onRing(25).y), 10) + "inventoryDecl = \"ammo/vehicle/b\"; inventoryCount = 30; minRespawnDelay = 60; maxRespawnDelay = 90;");
    s += entity("encounter3", "idVehicleRaceEncounter", list("navpoints", {quoted("p1"), quoted("p2"), quoted("p3")}) + list("racerInfo", racers) + "raceDecl = \"races/ring/rally\";\n");
    return s;
}

struct Track : Rig {
    Track() {
        assets.solids.build(boxes({{{-9000, -9000, -50}, {9000, 9000, 0}}}));
        const auto before = assets.volumes;
        assets.volumes = [before](const std::string& name, ClipVolume& v) {
            if (name != "test/gate") return before(name, v);
            v.pieces.push_back({{{-900, -70, -50}, {900, 70, 400}}, {}});
            return true;
        };
        const std::string rewards = " raceCertificateRewards = { certificateType = \"" + std::string(kMoney) + "\"; tokenType = \"inventory/token\"; firstPlaceCount = 15; secondPlaceCount = 10; thirdPlaceCount = 5; }";
        files["race/races/ring/trial"] = "{ edit = { raceDescription = \"d/trial\"; parTimeMS = 90000;" + rewards + " } }";
        files["race/races/ring/many"] =
            "{ edit = { raceDescription = \"d/many\"; numOpponents = 2; usePlayerKey = false; raceDebugVars = { fallbackPlayerVehicle = \"vehicle/class2/lent\"; }"
            " raceContestants = { num = 2; item[0] = { racerName = \"#ann\"; contestantVehicle = \"vehicle/class2/foe\"; } item[1] = { racerName = \"#bob\"; contestantVehicle = \"vehicle/class2/foe\"; } }"
            " raceRewards = { num = 1; item[0] = { conditionType = \"REWARD_CONDITION_WIN\"; inventoryDecl = \"inventory/cup\"; } }" + rewards + " } }";
        files["race/races/ring/guns"] = "{ edit = { raceDescription = \"d/guns\"; } }";
        files["racedescription/d/trial"] =
            "{ edit = { raceType = \"RACETYPE_TIMETRIAL\"; raceTypeName = \"#trial\"; raceName = \"#ring\"; mapName = \"game/test\"; raceLayers = { num = 1; item[0] = \"lay/ring\"; } } }";
        files["racedescription/d/many"] =
            "{ edit = { raceType = \"RACETYPE_AIRACE\"; raceTypeName = \"#many\"; raceName = \"#ring\"; mapName = \"game/test\"; raceLayers = { num = 1; item[0] = \"lay/ring\"; } } }";
        files["racedescription/d/guns"] =
            "{ edit = { raceType = \"RACETYPE_AIRACE\"; weaponsRace = true; raceName = \"#ring\"; mapName = \"game/test\"; raceLayers = { num = 1; item[0] = \"lay/ring\"; } } }";
        const std::string arms = " raceWeaponInfo = { aiWeapons = { num = 1; item[0] = \"weapon/vehicle/gun\"; } aiAmmo = \"ammo/vehicle/b\"; aiAmmoCount = 50; playerWeapons = { num = 1; item[0] = \"weapon/vehicle/gun\"; }"
                                 " playerAmmo = \"ammo/vehicle/b\"; playerAmmoCount = 40; } raceItemInfo = { num = 1; item[0] = { declItem = \"vehicle/quickuse/repairbot\"; itemCount = 2; } }";
        files["race/races/ring/rally"] =
            "{ edit = { raceDescription = \"d/rally\"; rallyWinCount = 15; numOpponents = 1; usePlayerKey = false; raceDebugVars = { fallbackPlayerVehicle = \"vehicle/class2/lent\"; }"
            " raceContestants = { num = 1; item[0] = { racerName = \"#ann\"; contestantVehicle = \"vehicle/class2/foe\"; } }" + arms + rewards + " } }";
        files["racedescription/d/rally"] =
            "{ edit = { raceType = \"RACETYPE_RALLY\"; weaponsRace = true; rocketRace = true; raceTypeName = \"#rally\"; raceName = \"#ring\"; mapName = \"game/test\"; raceLayers = { num = 1; item[0] = \"lay/ring\"; } } }";
        files["racecircuit/rallies"] = "{ edit = { circuitName = \"#rallies\"; circuitRaces = { num = 1; item[0] = \"races/ring/rally\"; } } }";
        files["vehicleweapon/weapon/vehicle/gun"] =
            "{ edit = { weaponSlot = 1; initialAmmoDecl = \"ammo/vehicle/b\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/vehicle/b\"; clipSize = 4; } }"
            " firingInterval = 50; maxRange = 8000; minAngles = { pitch = -15; } maxAngles = { pitch = 15; } } }";
        files["ammo/ammo/vehicle/b"] = "{ edit = { projectileDecl = \"v\"; } }";
        files["projectile/v"] = "{ edit = { damageDecl = \"v\"; } }";
        files["damage/v"] = "{ edit = { maxDamage = 10; } }";
        files["racecircuit/one"] =
            "{ edit = { circuitName = \"#one\"; circuitRaces = { num = 3; item[0] = \"races/ring/trial\"; item[1] = \"races/ring/guns\"; item[2] = \"races/ring/many\"; } } }";
        // On a track that was also there for several players.
        files["race/races/ring/shared"] = "{ edit = { raceDescription = \"d/shared\"; usePlayerKey = false; } }";
        files["racedescription/d/shared"] = "{ edit = { raceType = \"RACETYPE_TIMETRIAL\"; mapName = \"game/online/ring\"; raceLayers = { num = 1; item[0] = \"race/ring\"; } } }";
        files["racecircuit/shared"] = "{ edit = { circuitName = \"#shared\"; circuitRaces = { num = 1; item[0] = \"races/ring/shared\"; } } }";
        files["racecircuit/two"] = "{ edit = { circuitName = \"#two\"; tokenType = \"inventory/token\"; tokensRequired = 45; circuitRaces = { num = 1; item[0] = \"races/ring/trial\"; } } }";
        files["racecircuit/job"] = "{ edit = { circuitName = \"#job\"; availableJobDecl = \"jobs/never\"; circuitRaces = { num = 1; item[0] = \"races/ring/trial\"; } } }";
        files["key/inventory/keys/dunebuster"] =
            "{ edit = { vehicleDef = \"vehicle/class2/mine\"; validUpgradeLists = {"
            " tireUpgrades = { num = 2; item[0] = \"up/tires_plain\"; item[1] = \"up/tires_better\"; }"
            " boosterUpgrades = { num = 3; item[0] = \"up/boost1\"; item[1] = \"up/boost2\"; item[2] = \"up/boost3\"; }"
            " exhaustUpgrades = { num = 1; item[0] = \"up/exhaust\"; }"
            " themeUpgrades = { num = 2; item[0] = \"up/paint_plain\"; item[1] = \"up/paint_red\"; } } } }";
        for (const char* k : {"tires_plain", "tires_better", "boost1", "boost2", "boost3", "exhaust", "paint_plain", "paint_red"}) {
            const std::string n = k;
            files["vehicleupgrade/up/" + n] = "{ edit = { displayName = \"" + n + "\"; stage = " + std::string(n.back() == '2' || n == "tires_better" ? "2" : n.back() == '3' ? "3" : "1") + "; } }";
            files["inventoryitem/up/" + n] = "{ edit = { } }";
        }
        for (const char* i : {kMoney, kBuggy, "inventory/token", "inventory/cup"}) files[std::string("inventoryitem/") + i] = "{ edit = { displayName = \"" + std::string(i) + "\"; } }";
        for (const char* v : {"mine", "foe", "lent"}) files[std::string("entitydef/vehicle/class2/") + v] = "{ edit = { health = 500; } }";
        story = std::make_unique<Story>(*assets.decls);
        story->newGame("game/home", "start");
        story->give(kBuggy, 1);
    }
    // As the campaign does it, from whatever level this is.
    bool leave() {
        if (!story->leaving()) return false;
        if (game) return story->leave(game->world()), true;
        World home(*assets.decls, story->jobs());
        if (!home.load("Version 3\n" + entity("start", "idPlayerStart", at(0, 0, 0)), "game/home", nullptr, story->worldOptions(), error) || !story->entered(home)) return false;
        return story->leave(home), true;
    }
    bool go(const std::string& name) {
        RaceDef race;
        if (!readRace(*assets.decls, name, race) || !enterRace(*assets.decls, *story, race, 5, "game/home", "gate")) return false;
        CHECK(story->leaving() && story->map() == "game/home");
        if (!leave()) return false;
        CHECK(story->map() == "game/test" && story->visiting());
        const CarWishes w = carWishes(*assets.decls, *story);
        assets.race = true;
        assets.car = std::make_shared<GameAssets::Car>();
        assets.car->spec = onWheels(w.raceVehicle);
        for (const std::string& r : w.rivals) {
            assets.foes[r] = std::make_shared<GameAssets::Car>();
            assets.foes[r]->spec = onWheels(r);
        }
        GameOptions o;
        o.story = story.get();
        if (!start(more.empty() ? track() : more, o)) return false;
        run(1 / 60.0);
        return true;
    }
    std::unique_ptr<Story> story;
    std::string more;  // another level than the track
};

constexpr const char *kShield = "vehicle/quickuse/shield", *kMine = "vehicle/quickuse/stickybomb", *kBombs = "vehicle/quickuse/roverbomb";

// The rally, or the race without weapons, with things to use on the way.
struct Handed : Track {
    explicit Handed(const std::string& items, const char* race = "races/ring/rally") {
        std::string& f = files[std::string("race/") + race];
        const size_t old = f.find(" raceItemInfo");
        if (old != std::string::npos) f = f.substr(0, old) + " raceCertificateRewards = { certificateType = \"" + kMoney + "\"; } } }";
        f.insert(f.find("numOpponents"), "raceItemInfo = { " + items + " } ");
        files["vehiclequickuseitem/vehicle/quickuse/shield"] = "{ edit = { displayName = \"shield\"; } }";
        files["vehiclequickuseitem/vehicle/quickuse/stickybomb"] = "{ edit = { displayName = \"mine\"; weaponDecl = \"weapon/vehicle/drop\"; } }";
        files["vehiclequickuseitem/vehicle/quickuse/roverbomb"] = "{ edit = { displayName = \"bombs\"; } }";
        files["vehicleweapon/weapon/vehicle/drop"] = "{ edit = { initialAmmoDecl = \"ammo/vehicle/drop\"; } }";
        files["ammo/ammo/vehicle/drop"] = "{ edit = { projectileDecl = \"drop\"; } }";
        files["projectile/drop"] = files["projectile/projectile/vehicle/rcbomb"] = "{ edit = { hitscan = false; damageDecl = \"v\"; splashDamageDecl = \"s\"; } }";
        files["damage/s"] = "{ edit = { maxDamage = 200; radius = 400; } }";
        auto toy = std::make_shared<GameAssets::Car>();
        toy->spec = onWheels("vehicle/special/rcbombcar");
        assets.bombCars["vehicle/special/rcbombcar"] = toy;
        CHECK(go(race));
    }
    void begin() {
        for (int i = 0; i < 30 * 60 && Race::of(*game)->phase() != Race::State::Running; ++i) run(1 / 60.0);
    }
    void press(bool next = false) {
        GameInput in;
        (next ? in.nextThrowable : in.throwItem) = true;
        run(0.05, in);
        run(0.05);
    }
    int left(size_t who, const char* item) { return CarGadgets::of(*game)->left(who, item); }
    Vehicle& mine() { return game->car()->vehicle; }
    Vehicle& other() { return CarCombat::of(*game)->racers()[0].car->vehicle; }
};
std::string handed(const char* item, int count, bool playerOnly = false) {
    return std::string("{ declItem = \"") + item + "\"; itemCount = " + std::to_string(count) + ";" + (playerOnly ? " playerOnly = true;" : "") + " }";
}

RacePath ring(float from, float to, float radius = kRing) {
    RacePath p;
    for (int i = 0; i <= 12; ++i) {
        const float f = float(i) / 12;
        p.points.push_back(onRing(from + (to - from) * f, kRing + (radius - kRing) * std::sin(f * kPi))), p.widths.push_back(400);
    }
    return p;
}

}  // namespace

TEST(a_lap_is_found_through_forks) {
    std::vector<RacePath> paths{ring(0, 90), ring(90, 180), ring(90, 180, 2000), ring(180, 270), ring(270, 360)};
    const RaceLine lap = findLap(paths, {onRing(180), onRing(0)});
    CHECK(!lap.empty());
    // The short cut is taken.
    const float whole = 2 * kPi * kRing;
    CHECK(lap.length() < whole * 0.98f && lap.length() > whole * 0.85f);
    CHECK(length(lap.at(lap.project(onRing(135))).at) < 2100);
    // Somebody else goes the other way.
    bool other = false;
    for (uint32_t taste = 1; taste < 30 && !other; ++taste) other = length(findLap(paths, {onRing(180), onRing(0)}, taste).at(whole * 0.375f).at) > 2500;
    CHECK(other);
    // It goes round and round, in the direction of the paths, and bends to the left.
    const RaceLine::Place p = lap.at(-whole * 0.1f);
    CHECK(length(p.at - lap.at(lap.length() - whole * 0.1f).at) < 1 && p.ahead.x * -p.at.y + p.ahead.y * p.at.x > 2000);
    CHECK(std::fabs(p.bend * kRing - 1) < 0.2f);
    CHECK(std::fabs(lap.project(onRing(45), 0, 3000) - whole / 8) < 60);
    CHECK(lap.speedAt(0, 900, 700) < std::sqrt(900 * kRing) * 1.1f);
    // A stop in the middle of a path, and one way only.
    CHECK(!findLap(paths, {onRing(45), onRing(225)}).empty());
    paths.pop_back();
    CHECK(findLap(paths, {onRing(180), onRing(0)}).empty());
    CHECK(findLap({}, {onRing(0)}).empty() && RaceLine().empty() && RaceLine().project({}) == 0);
}

// Where the road has a gap nobody waits for the others: whoever does falls short of the far side in every lap.
TEST(nobody_dawdles_before_a_gap) {
    const RaceLine lap = findLap({ring(0, 90), ring(90, 180), ring(180, 270), ring(270, 360)}, {onRing(180), onRing(0)});
    CHECK(!lap.empty());
    if (lap.empty()) return;
    const auto bare = [&](float from, float length) {
        return findLeaps(lap, [&, from, length](Vec3 p) { return std::fmod(lap.project(p) - from + 2 * lap.length(), lap.length()) > length; });
    };
    std::vector<float> at = bare(9000, 800);
    CHECK(at.size() == 1 && std::fabs(at[0] - 9000) < 120);
    CHECK(bare(9000, 150).empty());  // a crack
    at = bare(lap.length() - 400, 900);
    CHECK(at.size() == 1 && std::fabs(at[0] - (lap.length() - 400)) < 220);
    CHECK(findLeaps(lap, [](Vec3) { return true; }).empty() && findLeaps(RaceLine(), [](Vec3) { return false; }).empty());

    const VehicleSpec spec = onWheels("vehicle/buggy");
    const BcmModel nothing;
    const VehicleGround ground(nothing);
    const auto gas = [&](float where, bool gap) {
        Vehicle v(spec, ground);
        const RaceLine::Place p = lap.at(where);
        v.put({axisAngle({0, 0, 1}, std::atan2(p.ahead.y, p.ahead.x)), p.at + Vec3{0, 0, 40}});
        v.shove(v.middle(), p.ahead * (spec.maxSpeed * 0.7f));
        RaceDriver d(lap, 0, 0.8f);
        if (gap) d.leaps({9000});
        return d.step(v, {}, 0.7f).throttle;
    };
    CHECK(gas(7000, true) > gas(7000, false) + 0.3f);
    CHECK(gas(3000, true) == gas(3000, false) && gas(9500, true) == gas(9500, false));
}

// In a rally one may drive back the way one came, and over a gap, but not down a cliff.
TEST(a_rally_needs_no_lap) {
    const std::vector<RacePath> one{ring(0, 90)};
    CHECK(findLap(one, {onRing(80), onRing(10)}).empty());
    const RaceLine there = findLap(one, {onRing(80), onRing(10)}, 0, true);
    CHECK(!there.empty());
    for (const float d : {80.0f, 10.0f}) CHECK(length(there.at(there.project(onRing(d))).at - onRing(d)) < 250);
    // Which of the two ways is told apart.
    const Vec3 on = onRing(45), left = normalize(Vec3{-on.y, on.x, 0}, {1, 0, 0});
    const float up = there.projectAlong(on, left), down = there.projectAlong(on, left * -1);
    CHECK(dot(there.at(up).ahead, left) > 0.8f && dot(there.at(down).ahead, left) < -0.8f);
    // Also from close by, wherever he was thought to be; and without a direction the nearest place will do.
    CHECK(std::fabs(there.project(on + normalize(on, {1, 0, 0}) * 60, down, 1e6f, left) - up) < 120);
    CHECK(std::fabs(there.project(on + normalize(on, {1, 0, 0}) * 60, up, 1e6f, left * -1) - down) < 120);
    const auto dash = [](Vec3 a, Vec3 b) {
        RacePath p;
        for (int i = 0; i <= 12; ++i) p.points.push_back(lerp(a, b, float(i) / 12)), p.widths.push_back(300);
        return p;
    };
    const std::vector<Vec3> stops{{500, 0, 0}, {5500, 0, 0}};
    CHECK(!findLap({dash({0, 0, 0}, {2000, 0, 0}), dash({3500, 0, 0}, {6000, 0, 0})}, stops, 0, true).empty());
    CHECK(findLap({dash({0, 0, 0}, {2000, 0, 0}), dash({3500, 0, -1500}, {6000, 0, -1500})}, stops, 0, true).empty());
    // Off the road to a point beside it.
    const RaceLine aside = findLap({dash({0, 0, 0}, {6000, 0, 0})}, {{3000, 600, 0}, {500, 0, 0}}, 0, true);
    CHECK(!aside.empty() && length(aside.at(aside.project({3000, 600, 0})).at - Vec3{3000, 600, 0}) < 150);
}

TEST(a_rally_is_won_by_points) {
    Track t;
    const std::vector<RaceEntry> listed = raceList(*t.assets.decls, *t.story, {"rallies"});
    CHECK(listed.size() == 1 && listed[0].race.type == RaceDef::Type::Rally && listed[0].race.points == 15 && listed[0].race.arms.rounds == 40 && listed[0].race.repairs == 2);
    CHECK(t.go("races/ring/rally"));
    Race* race = Race::of(*t.game);
    CHECK(race && race->racers().size() == 2);
    if (!race || race->racers().size() != 2) return;
    CHECK(race->course().gates.size() == 3 && race->course().gates[2].at.z < 60);
    t.run(0.1);
    HudState h = t.game->hud();
    CHECK(h.race.needed == 15 && h.race.points == 0 && h.vehicleWeapons == 1 && h.vehicleAmmo == 40 && h.repairs == 2);
    // Nobody shoots before the start.
    GameInput fire;
    fire.fire = true;
    t.run(1, fire);
    CHECK(t.game->hud().vehicleAmmo == 40);
    race->selfDriving(true, 1.5f);
    for (int i = 0; i < 60 * 60 && t.game->hud().vehicleAmmo == 40; ++i) t.run(1 / 60.0);
    CHECK(t.game->hud().vehicleAmmo == 70 && t.logged("ammunition crate") == 1);
    for (int i = 0; i < 180 * 60 && race->phase() != Race::State::Over; ++i) t.run(1 / 60.0);
    CHECK(race->phase() == Race::State::Over);
    const Race::Racer &me = race->racers()[0], &foe = race->racers()[1];
    CHECK(std::max(me.points, foe.points) >= 15 && me.place == (me.points >= foe.points ? 1 : 2));
}

// A wreck costs a moment and gives points; nobody dies of it, and nobody's own things are used up.
TEST(a_wreck_in_a_rally_drives_on) {
    Track t;
    CHECK(t.go("races/ring/rally"));
    Race* race = Race::of(*t.game);
    CarCombat* guns = CarCombat::of(*t.game);
    CHECK(race && guns);
    if (!race || !guns) return;
    for (int i = 0; i < 30 * 60 && race->phase() != Race::State::Running; ++i) t.run(1 / 60.0);
    const EntityId foe = t.game->world().find("spot1")->id, me = t.game->world().player();
    t.game->hurtPlayer(1e6f, {}, foe);
    t.run(0.1);
    CHECK(t.game->playerAlive() && guns->wrecked(0) && race->racers()[1].points > 0 && race->racers()[1].wrecks == 1 && race->racers()[0].points == 0);
    // Nor can he be hurt again meanwhile.
    t.game->hurtPlayer(1e6f, {}, foe);
    t.run(0.1);
    CHECK(race->racers()[1].wrecks == 1);
    t.run(4);
    CHECK(!guns->wrecked(0) && t.game->hud().vehicleHealth == t.game->hud().vehicleMaxHealth && t.game->playerAlive());
    CHECK(t.game->world().player() == me && t.story->count("ammo/vehicle/b") == 0);
}

// What a race hands out has nothing to do with what the player owns, and is there again when he starts again.
TEST(a_race_hands_out_what_can_be_used_in_it) {
    Handed t("num = 4; item[0] = " + handed(kMine, 2) + " item[1] = " + handed("vehicle/quickuse/repairbot", 3) + " item[2] = " + handed(kShield, 1, true) + " item[3] = " + handed("vehicle/quickuse/monsterbasher", 6));
    Race* race = Race::of(*t.game);
    CHECK(race && race->race().repairs == 3 && race->race().items.size() == 3);
    t.story->give(kMine, 7);
    CHECK(t.left(0, kMine) == 2 && t.left(0, kShield) == 1 && t.left(1, kMine) == 2 && t.left(1, kShield) == 0 && t.left(0, "vehicle/quickuse/monsterbasher") == 0 && t.left(2, kMine) == 0);
    CHECK(t.game->hud().throwableKinds == 2);
    t.press();  // not before the start
    CHECK(t.left(0, kMine) == 2 && t.left(0, kShield) == 1);
    t.begin();
    t.run(0.1);
    if (t.game->hud().throwable != "mine") t.press(true);
    CHECK(t.game->hud().throwable == "mine" && t.game->hud().throwables == 2);
    t.press();
    CHECK(t.left(0, kMine) == 1 && t.story->count(kMine) == 7);
    t.run(1);
    t.press();
    CHECK(t.left(0, kMine) == 0 && t.game->hud().throwable == "shield" && t.game->hud().throwableKinds == 1 && t.story->count(kMine) == 7);
    race->restart(*t.game);
    CHECK(t.left(0, kMine) == 2 && t.game->hud().throwableKinds == 2);
}

TEST(a_mine_in_a_race_is_for_whoever_did_not_lay_it) {
    // Without any weapons, as in the first races against others.
    Handed t("num = 1; item[0] = " + handed(kMine, 2, true), "races/ring/many");
    CarCombat* cars = CarCombat::of(*t.game);
    CHECK(cars->racers().size() == 2 && t.game->hud().vehicleWeapons == 0);
    t.begin();
    t.run(0.2);
    const float whole = cars->health(0);
    t.mine().place(onRing(90, 1500), 0);
    t.press();
    t.run(1.5);
    CHECK(t.logged("explosion of drop") == 0 && cars->health(1) == 1);
    const Vec3 at = t.mine().position() - t.mine().forward() * 85;
    CHECK(t.mine().place(onRing(200), 0));
    CHECK(t.other().place(at, 0));
    t.run(0.3);
    CHECK(t.logged("explosion of drop") == 1 && cars->health(1) < 0.8f && cars->health(0) == whole);
}

TEST(the_others_in_a_race_use_theirs) {
    Handed t("num = 2; item[0] = " + handed(kMine, 1) + " item[1] = " + handed(kShield, 1));
    CarCombat* cars = CarCombat::of(*t.game);
    t.begin();
    // Close behind him.
    for (int i = 0; i < 40 * 60 && t.left(1, kMine) == 1; ++i) {
        const Vehicle& o = t.other();
        t.mine().place(o.position() - o.forward() * 700, o.yaw());
        t.run(1 / 60.0);
    }
    CHECK(t.left(1, kMine) == 0);
    const Vec3 at = t.other().position() - t.other().forward() * 85;
    t.run(1);
    CHECK(t.logged("explosion of drop") == 0);  // not under him
    const float before = cars->health(0);
    t.mine().place(at + Vec3{220, 0, 0}, 0);
    t.run(0.1);
    t.mine().place(at + Vec3{100, 0, 0}, 0);
    t.run(0.3);
    CHECK(t.logged("explosion of drop") == 1 && cars->health(0) < before && cars->health(1) == 1);
    // Hit once, he does not let it happen again.
    const auto hit = [&](float damage) {
        ProjectileDef p;
        p.blast = damage, p.blastRadius = 300;
        t.game->explode(p, t.other().middle() + Vec3{0, 0, 20}, t.game->world().player());
        t.run(0.1);
    };
    for (int i = 0; i < 20 && t.left(1, kShield) == 1 && !cars->wrecked(1); ++i) hit(60);
    CHECK(t.left(1, kShield) == 0 && !cars->wrecked(1));
    const float then = cars->health(1);
    hit(1e5f);
    CHECK(cars->health(1) == then && !cars->wrecked(1));
    for (int i = 0; i < 22; ++i) t.other().place(onRing(250), 0), t.run(0.5);  // before he wins
    hit(1e5f);
    CHECK(cars->wrecked(1));
}

TEST(bombs_in_a_race_go_after_the_others) {
    Handed t("num = 1; item[0] = " + handed(kBombs, 1, true));
    CarCombat* cars = CarCombat::of(*t.game);
    t.begin();
    t.run(0.2);
    CHECK(t.game->hud().throwable == "bombs");
    t.press();
    for (int i = 0; i < 40 && t.logged("explosion of projectile/vehicle/rcbomb") == 0; ++i) t.run(0.5);
    CHECK(t.logged("explosion of projectile/vehicle/rcbomb") > 0 && (cars->health(1) < 1 || t.logged("is a wreck") > 0) && t.game->playerAlive());
}

TEST(races_are_listed_as_the_player_gets_to_them) {
    Track t;
    std::vector<RaceEntry> all = raceList(*t.assets.decls, *t.story, {"one", "two", "job", "none"});
    // The one with weapons is left out, as are circuits nobody has told of.
    CHECK(all.size() == 3 && all[0].race.name == "races/ring/trial" && all[1].race.name == "races/ring/many");
    CHECK(all[0].why.empty() && all[1].why.empty() && !all[2].why.empty());
    CHECK(all[0].race.par == 90 && all[1].race.opponents == 2 && !all[1].race.ownVehicle);
    t.story->give("inventory/token", 45), t.story->receive(kBuggy, -1);
    all = raceList(*t.assets.decls, *t.story, {"one", "two"});
    CHECK(all.size() == 3);
    CHECK(raceList(*t.assets.decls, *t.story, {"shared"}).size() == 1);
}

TEST(a_race_promises_only_what_it_pays) {
    Track t;
    RaceDef race;
    CHECK(readRace(*t.assets.decls, "races/ring/trial", race) && race.certificates[0] == 15 && race.certificates[2] == 5);
    // A number, but not of what.
    Track no;
    std::string& f = no.files["race/races/ring/trial"];
    const std::string of = "certificateType = \"" + std::string(kMoney) + "\"; tokenType = \"inventory/token\"; ";
    CHECK(f.find(of) != std::string::npos);
    f.erase(f.find(of), of.size());
    CHECK(readRace(*no.assets.decls, "races/ring/trial", race) && race.certificates[0] == 0 && race.certificates[2] == 0);
}

TEST(a_time_trial_from_the_lights_to_the_prize) {
    Track t;
    CHECK(t.go("races/ring/trial"));
    Race* race = Race::of(*t.game);
    CHECK(race && race->racers().size() == 1 && t.game->driving());
    if (!race) return;
    // Nobody gets away before the light is green.
    GameInput go;
    go.forward = 1;
    const Vec3 from = t.game->playerFeet();
    t.run(4.5, go);
    CHECK(race->phase() == Race::State::Countdown && length(t.game->playerFeet() - from) < 15);
    CHECK(t.game->hud().race.on && t.game->hud().race.countdown > 0 && t.game->hud().title == std::to_string(t.game->hud().race.countdown));
    GameInput off;
    off.use = true;
    t.run(1.5, off);
    CHECK(race->phase() == Race::State::Running && t.game->driving());
    CHECK(t.logged("the race has begun") == 1 && t.game->hud().title == "Go!" && t.game->hud().objective.find("Lap 1 of 3") == 0);
    race->selfDriving(true);
    t.run(12);
    CHECK(t.logged("gate 1") == 1 && t.logged("boost crate") == 1 && t.game->hud().race.lap == 1);
    CHECK(!t.game->world().find("tower") && !t.game->world().find("gunner"));  // no war where one races
    // Off the road and put back.
    race->selfDriving(false);
    GameInput back;
    back.recover = true;
    t.run(0.05, back);
    CHECK(t.logged("put back") == 1);
    race->selfDriving(true);
    t.run(80);
    CHECK(race->phase() == Race::State::Over && t.logged("the race is over: place 1") == 1);
    CHECK(t.story->count(kMoney) == 15 && t.story->count("inventory/token") == 15);
    Screen* s = t.game->screen();
    CHECK(s);
    if (!s) return;
    const Page p = s->page({874, 402});
    CHECK(p.find("title") && p.find("title")->text == "You won" && p.find("go") && p.find("again"));
    // Once more, from the start.
    s->press("again");
    t.run(0.1);
    CHECK(race->phase() == Race::State::Waiting && race->racers()[0].passed == 0 && !t.game->screen() && length(t.game->playerFeet() - from) < 20);
    race->leave(*t.game);
    t.run(0.1);
    race->restart(*t.game);  // too late
    CHECK(race->phase() == Race::State::Left);
    CHECK(t.story->leaving() && t.leave() && t.story->map() == "game/home" && !t.story->visiting());
    CHECK(t.story->spot() == "gate" && t.story->count(kMoney) == 15);
}

// How long that takes says the level for each, and where it says nothing it is always the same.
TEST(fuel_for_the_boost_comes_back_in_its_time) {
    struct {
        const char* fields;
        float least, most;
    } const all[] = {{"", 17, 19}, {"minRespawnDelay = 6; maxRespawnDelay = 9;", 5.5f, 9.5f}, {"minRespawnDelay = 25; maxRespawnDelay = 25;", 24, 26}, {"minRespawnDelay = 30;", 29, 31}};
    for (const auto& one : all) {
        Track t;
        t.more = track() + entity("can", "idProp_Boost", at(int(onRing(120).x), int(onRing(120).y), 10) + one.fields);
        CHECK(t.go("races/ring/trial"));
        t.run(6);
        t.game->car()->vehicle.place(onRing(120), 0);
        t.run(0.5);
        CHECK(t.logged("boost crate") == 1);
        t.run(double(one.least) - 0.5);
        CHECK(t.logged("boost crate") == 1);
        t.run(double(one.most - one.least) + 0.2);
        CHECK(t.logged("boost crate") == 2);
    }
}

// A job begins a race that no list has, up a road to a flag and back again, once.
TEST(a_job_sends_the_player_to_a_race_there_and_back) {
    const auto prepare = [](Track& t, bool asks = true, const char* par = "600000") {
        t.files["job/jobs/dare"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } } }";
        t.files["race/races/ring/dare"] =
            "{ edit = { raceDescription = \"d/dare\"; parTimeMS = " + std::string(par) + "; numLaps = 1; specificKey = \"inventory/keys/dunebuster\";"
            + std::string(asks ? " raceRequirements = { num = 1; item[0] = { requirementType = \"REQ_TYPE_JOB_ACCEPTED_ONLY\"; jobDecl = \"jobs/dare\"; } }" : "") +
            " raceRewards = { num = 2; item[0] = { conditionType = \"REWARD_CONDITION_WIN\"; prizeType = \"RACE_PRIZE_READYTOTURNIN_JOB\"; jobDecl = \"jobs/dare\"; }"
            " item[1] = { conditionType = \"REWARD_CONDITION_FAILED\"; prizeType = \"RACE_PRIZE_FAIL_JOB\"; jobDecl = \"jobs/dare\"; } } } }";
        t.files["racedescription/d/dare"] =
            "{ edit = { raceType = \"RACETYPE_DURAR_TIMETRIAL\"; raceName = \"#ring\"; mapName = \"game/test\"; returnMapName = \"game/home\"; returnSpawnSpot = \"gate\"; raceLayers = { num = 1; item[0] = \"lay/ring\"; } } }";
        t.files["racecircuit/dares"] = "{ edit = { circuitName = \"#dares\"; circuitRaces = { num = 1; item[0] = \"races/ring/dare\"; } } }";
    };
    {
        Track t;
        prepare(t);
        CHECK(raceList(*t.assets.decls, *t.story, {"dares"}).empty());
        GameOptions o;
        o.story = t.story.get();
        std::string shut = "Not here yet";
        o.noWayTo = [&](const std::string&) { return shut; };
        t.assets.map = "game/home";
        t.story->give(kBuggy, -1);
        CHECK(t.start(entity("dare", "idTarget_StartRace", at(0, 500, 0) + "raceDecl = \"races/ring/dare\";"), o));
        if (!t.game) return;
        const auto dare = [&] {
            t.game->world().applyJob("jobs/dare", JobState::Accepted);
            t.game->world().activate(t.game->world().find("dare")->id, t.game->world().player());
            t.run(0.1);
        };
        // What cannot be run is not left hanging.
        dare();
        CHECK(!t.story->leaving() && t.story->jobs().state("jobs/dare") == JobState::Failed && t.game->hud().text.find("Not here yet") != std::string::npos);
        shut.clear();
        dare();
        CHECK(!t.story->leaving() && t.story->jobs().state("jobs/dare") == JobState::Failed);
        t.story->give(kBuggy, 1);
        // Taken again, but what set it off is spent.
        t.game->world().applyJob("jobs/dare", JobState::Accepted);
        t.run(1);
        CHECK(!t.story->leaving());
        t.run(1);
        CHECK(t.story->leaving() && t.story->jobs().state("jobs/dare") == JobState::Accepted);
    }
    // Who comes back with it under way has left the race, whatever became of it.
    for (const JobState was : {JobState::Accepted, JobState::ReadyToTurnIn}) {
        Track t;
        prepare(t, false);
        GameOptions o;
        o.story = t.story.get();
        t.assets.map = "game/home";
        t.story->jobs().setState("jobs/dare", was, "game/home");
        CHECK(t.start(entity("dare", "idTarget_StartRace", at(0, 500, 0) + "raceDecl = \"races/ring/dare\";"), o));
        if (!t.game) return;
        t.run(0.1);
        CHECK(t.story->jobs().state("jobs/dare") == (was == JobState::Accepted ? JobState::Failed : was));
    }
    // Not every race says that it is only for who has the job.
    for (const bool asks : {true, false}) for (const int how : {0, 1, 2}) {  // wins; gives up; is too slow, and tries again
        const bool giveUp = how == 1;
        Track t;
        prepare(t, asks, how == 2 ? "1" : "600000");
        t.more = path("a", 0, 90) + gate("flag", 80) + gate("home", 5) +
                 entity("place", "idInfo", at(int(onRing(4).x), int(onRing(4).y), 0) + "spawnOrientation = { mat = { mat[0] = { x = 0; y = 1; z = 0; } mat[1] = { x = -1; y = 0; z = 0; } mat[2] = { x = 0; y = 0; z = 1; } } }\n") +
                 entity("encounter", "idVehicleRaceEncounter",
                        list("checkpoints", {quoted("flag"), quoted("home")}) + list("navpoints", {quoted("flag_nav"), quoted("home_nav")}) + list("racerInfo", {"{ startInfo = \"place\"; }"}) + "raceDecl = \"races/ring/dare\";\n");
        t.story->jobs().setState("jobs/dare", JobState::Accepted, "game/home");
        CHECK(t.go("races/ring/dare"));
        Race* race = Race::of(*t.game);
        CHECK(race && race->course().twice && race->course().gates.size() == 2);
        if (!race) return;
        race->selfDriving(true);
        t.run(7);
        CHECK(race->phase() == Race::State::Running);
        if (giveUp) {
            race->leave(*t.game);
            t.run(0.1);
            CHECK(t.story->jobs().state("jobs/dare") == JobState::Failed && t.story->leaving());
            continue;
        }
        for (int i = 0; i < 90 * 60 && race->phase() == Race::State::Running; ++i) t.run(1 / 60.0);
        CHECK(race->phase() == Race::State::Over && race->racers()[0].passed == 2 && t.story->jobs().state("jobs/dare") == (how == 2 ? JobState::Failed : JobState::ReadyToTurnIn));
        if (how == 2) {
            race->restart(*t.game);
            CHECK(t.story->jobs().state("jobs/dare") == JobState::Accepted);  // or it could not be won any more
            t.run(7);
            CHECK(race->phase() == Race::State::Running && !t.story->leaving());
            race->leave(*t.game);
            t.run(0.1);
            CHECK(t.story->jobs().state("jobs/dare") == JobState::Failed && t.story->leaving());
            continue;
        }
        // Once won it stays so, whatever is run again.
        t.story->raceOver("races/ring/dare", kNoPlace, &t.game->world());
        CHECK(t.story->jobs().state("jobs/dare") == JobState::ReadyToTurnIn);
    }
}

TEST(a_race_against_others) {
    Track t;
    CHECK(t.go("races/ring/many"));
    Race* race = Race::of(*t.game);
    CHECK(race && race->racers().size() == 3);
    if (!race) return;
    // The app draws before the first step, while nobody is on the line yet.
    DynamicFrame first;
    t.game->draw(first), t.game->hud();
    t.run(24);
    // The player just stands there.
    CHECK(race->racers()[0].place == 3 && race->racers()[1].passed + race->racers()[2].passed > 0);
    t.run(100);
    CHECK(race->phase() == Race::State::Running && race->racers()[1].finished > 0 && race->racers()[2].finished > 0);
    CHECK(race->racers()[1].place + race->racers()[2].place == 3);
    // The other way round: that is no gate, and he is told.
    race->restart(*t.game);
    t.game->car()->vehicle.place(onRing(-20), -radians(110));
    GameInput in;
    in.forward = 1;
    t.run(9, in);
    CHECK(t.game->hud().title == "Wrong way" && t.game->hud().race.wrongWay && race->racers()[0].passed == 0);
    race->restart(*t.game);
    race->selfDriving(true, 1.5f);
    t.run(100);
    CHECK(race->phase() == Race::State::Over && race->racers()[0].finished > 0);
    const int place = race->racers()[0].place, won[] = {15, 10, 5};
    CHECK(place >= 1 && place <= 3 && t.story->count(kMoney) == won[place - 1] && t.story->count("inventory/cup") == (place == 1 ? 1 : 0));
}

// The rivals are not the same each time that he runs it again: else whoever has met fast ones would never get past them.
TEST(a_race_run_again_is_another_race) {
    Track t;
    CHECK(t.go("races/ring/many"));
    Race* race = Race::of(*t.game);
    CHECK(race && race->racers().size() == 3);
    if (!race) return;
    float least = 1e9f, most = 0;
    for (int i = 0; i < 4; ++i) {
        if (i > 0) race->restart(*t.game);
        t.run(124);
        CHECK(race->racers()[1].finished > 0);
        least = std::min(least, race->racers()[1].finished), most = std::max(most, race->racers()[1].finished);
    }
    CHECK(most - least > 0.5f);
}

// Those of the war stay away from a race, but not those whom the track sends across the road.
TEST(who_belongs_to_the_track_runs_across_it) {
    Track t;
    t.files["maps/test/runner"] = "{ class = \"idAI2\"; expandInheritance = false; edit = { health = 50; factionType = \"FACTIONTYPE_MUTANT\"; } }";
    const auto hole = [](const char* name, const char* layer) {
        std::string e = entity(name, "idTarget_Spawn", at(9000, 9000, 0) + "spawnEditable = { maxCount = 0; } entityDefs = { num = 1; item[0] = { name = \"runner\"; text = \"generated/maps/test/runner.decl\"; } }");
        return e.insert(e.find('{') + 1, std::string(" layers { \"") + layer + "\" } ");
    };
    t.more = track() + hole("of_track", "lay/ring\" \"layer/race/ring") + hole("of_war", "lay/ring") + entity("gone", "idTarget_Count", "call = \"removeMutant\"; repeat = true;");
    CHECK(t.go("races/ring/many"));
    World& w = t.game->world();
    const auto there = [&](EntityId id) { return w.get(id) && w.get(id)->active; };
    w.activateByName("of_war", w.player());
    t.run(0.2);
    CHECK(lastSpawned(w, w.find("of_war")->id) == kNoEntity);
    w.activateByName("of_track", w.player());
    t.run(0.2);
    const EntityId runner = lastSpawned(w, w.find("of_track")->id);
    CHECK(runner != kNoEntity && there(runner));
    // At the other side he goes away; nobody else does.
    w.activateByName("gone", w.player());
    t.run(0.2);
    CHECK(there(runner) && there(w.player()));
    w.activateByName("gone", runner);
    t.run(0.2);
    CHECK(!there(runner));
    // Run over he lies there for a moment.
    w.activateByName("of_track", w.player());
    t.run(0.2);
    const EntityId second = lastSpawned(w, w.find("of_track")->id);
    CHECK(second != kNoEntity && second != runner);
    w.damage(second, 1000, w.player());
    w.activateByName("gone", second);
    t.run(3);
    CHECK(there(second));
    t.run(5);
    CHECK(!there(second));
}

TEST(a_level_without_its_race_sends_the_player_home) {
    Track t;
    RaceDef race;
    CHECK(readRace(*t.assets.decls, "races/ring/trial", race) && enterRace(*t.assets.decls, *t.story, race, 1, "game/home", "gate") && t.leave());
    t.assets.race = true;
    GameOptions o;
    o.story = t.story.get();
    CHECK(t.start("", o));
    CHECK(!t.game->screen());
    t.run(0.2);
    CHECK(t.logged("no race") == 1 && t.story->leaving() && t.leave() && t.story->map() == "game/home");
}

// The ticket of the last race stays in the save. A visit to somewhere else is none of its business.
TEST(a_visit_after_a_race_is_not_taken_for_one) {
    Track t;
    CHECK(t.go("races/ring/trial"));
    CHECK(raceTicket(*t.assets.decls, *t.story).has_value());
    Race::of(*t.game)->leave(*t.game);
    CHECK(t.leave() && t.story->map() == "game/home" && !raceTicket(*t.assets.decls, *t.story));
    t.story->visit("game/show", "", {}, "game/home", "gate");
    CHECK(t.leave() && t.story->map() == "game/show" && t.story->visiting());
    CHECK(!raceTicket(*t.assets.decls, *t.story) && carWishes(*t.assets.decls, *t.story).rivals.empty());
    t.assets.map = "game/show";
    GameOptions o;
    o.story = t.story.get();
    CHECK(t.start("", o));
    t.run(0.5);
    CHECK(t.logged("no race") == 0 && !t.story->leaving());
}

TEST(parts_are_fitted_and_kept) {
    Track t;
    DeclLibrary& d = *t.assets.decls;
    const std::vector<CarPart> all = carParts(d, kBuggy);
    CHECK(all.size() == 7);  // nothing to choose for the exhaust
    using Kind = CarPart::Kind;
    {
        const Garage g(*t.story);
        CHECK(g.fitted(all, kBuggy, Kind::Tires, *t.story)->item == "up/tires_plain" && !g.fitted(all, kBuggy, Kind::Suspension, *t.story));
        CHECK(carFit(d, *t.story, kBuggy).boost == 1);
    }
    for (const char* i : {"up/tires_better", "up/boost2", "up/boost3", "up/paint_red"}) t.story->give(i, 1);
    // The best goes on by itself, but nobody paints it for him.
    CHECK(carFit(d, *t.story, kBuggy).boost == 3 && Garage(*t.story).fitted(all, kBuggy, Kind::Paint, *t.story)->item == "up/paint_plain");
    CHECK(carWishes(d, *t.story) == carWishes(d, *t.story) && !(carWishes(d, *t.story) == CarWishes()));
    bool left = false;
    std::unique_ptr<Screen> s = makeGarageScreen(d, *t.story, [](const std::string& k) { return k; }, [&] { left = true; });
    const ScreenSize size{874, 402};
    CHECK(outOfReach(*s, size).empty());
    CHECK(s->page(size).find("up/boost2") && s->page(size).find("up/paint_red") && s->page(size).find("up/tires_plain"));
    for (const char* i : {"up/boost2", "up/paint_red"}) s->page(size), s->press(i), s->page(size), s->press("do fit");
    CHECK(carFit(d, *t.story, kBuggy).boost == 2 && Garage(*t.story).fitted(all, kBuggy, Kind::Paint, *t.story)->item == "up/paint_red");
    s->page(size), s->press("do leave");
    CHECK(left && s->closed());
    // The quad has nothing to fit, and drives out all the same. Whoever has not chosen gets the better one.
    t.story->give("inventory/keys/jetter", 1);
    s = makeGarageScreen(d, *t.story, [](const std::string& k) { return k; }, [&] { left = true; });
    CHECK(s->page(size).find("up/boost2") && s->page(size).find("inventory/keys/jetter"));
    s->press("inventory/keys/jetter");
    CHECK(s->page(size).find("do leave") && !s->page(size).find("up/boost2") && outOfReach(*s, size).empty());
    left = false, s->press("do leave");
    CHECK(left && Garage(*t.story).car() == "inventory/keys/jetter");
    VehicleSpec spec = onWheels("x");
    const float tank = spec.boostSeconds;
    applyFit(d, nullptr, carFit(d, *t.story, kBuggy), spec);
    CHECK(spec.boostLevel == 2 && std::fabs(spec.boostSeconds - 2 * tank) < 1e-3f);
    // They count from what it came with, and that one alone is no better.
    for (const int bought : {1, 2}) {
        VehicleSpec good = onWheels("x");
        good.setBoost(2);
        CarFit f;
        f.boost = bought, applyFit(d, nullptr, f, good);
        CHECK(good.boostLevel == bought + 1 && std::fabs(good.boostSeconds - (bought == 1 ? 2 : 4) * tank) < 1e-3f);
    }
    // Rubbish in a save is no reason to stop.
    t.story->extras()["garage"] = {1, 2, 3}, t.story->extras()["race"] = {9};
    CHECK(carFit(d, *t.story, kBuggy).boost == 3 && !raceTicket(d, *t.story));
}

// Armour, a grill and spikes: on the vehicle, and of the body only the joints of what is on it are to be seen.
TEST(what_is_bolted_on_goes_by_the_garage) {
    Track t;
    const auto piece = [&](const std::string& n, const std::string& more = "thirdPersonStatic = \"a.lwo\";") {
        t.files["vehiclearmor/inventory/vehiclearmor/" + n] = "{ edit = { vehicleJointName = \"j_" + n + "\"; " + more + " } }";
    };
    for (const char* n : {"door", "plate", "bumper", "ram", "skull", "spike"}) piece(n);
    piece("ram", "thirdPersonStatic = \"a.lwo\"; childItem = { num = 1; item[0] = \"inventory/vehiclearmor/skull\"; }");
    piece("tyre", ""), piece("tyre_upgrade", "");
    const auto item = [](int i, const std::string& key, const std::string& n) { return "item[" + std::to_string(i) + "] = { " + key + " = \"inventory/vehiclearmor/" + n + "\"; } "; };
    t.files["vehiclearmorkit/inventory/vehiclearmor/kit"] = "{ edit = { armorItemDecls = { num = 2; item[0] = \"inventory/vehiclearmor/plate\"; item[1] = \"inventory/vehiclearmor/bumper\"; } } }";
    std::string all = "detachableItemsBaseList = { num = 8; ";
    int k = 0;
    for (const char* n : {"door", "kit", "bumper", "ram", "skull", "spike", "tyre", "tyre_upgrade"}) all += item(k++, "decl", n);
    t.files["entitydef/vehicle/class2/plated"] = "{ edit = { health = 500; overallDamageScale = 0.7; " + all + "} startingInventory = { num = 2; " + item(0, "inventoryDecl", "door") + item(1, "inventoryDecl", "tyre") + "} } }";
    t.files["entitydef/vehicle/class2/thick"] = "{ edit = { health = 600; startingInventory = { num = 1; " + item(0, "inventoryDecl", "kit") + "} } }";
    t.files["entitydef/vehicle/class2/thicker"] = "{ edit = { health = 1000; startingInventory = { num = 1; " + item(0, "inventoryDecl", "kit") + "} } }";
    const auto list = [](const std::string& n, std::vector<std::string> v) {
        std::string s = n + " = { num = " + std::to_string(v.size()) + "; ";
        for (size_t i = 0; i < v.size(); ++i) s += "item[" + std::to_string(i) + "] = \"" + v[i] + "\"; ";
        return s + "} ";
    };
    const std::string at = "inventory/vehiclearmor/";
    t.files["key/inventory/keys/plated"] = "{ edit = { vehicleDef = \"vehicle/class2/plated\"; validUpgradeLists = { " + list("armorUpgrades", {"up/plain", "up/thick", "up/thicker"}) +
                                           list("frontGrillUpgrades", {"up/none", "up/hammer", "up/magnum"}) + list("tireUpgrades", {"up/tyres", "up/spiked"}) + "} } }";
    for (const char* n : {"plain", "none", "tyres"}) t.files[std::string("vehicleupgrade/up/") + n] = "{ edit = { } }";
    t.files["vehicleupgrade/up/thick"] = "{ edit = { stage = 1; upgradedDef = \"vehicle/class2/thick\"; } }";
    t.files["vehicleupgrade/up/thicker"] = "{ edit = { stage = 2; upgradedDef = \"vehicle/class2/thicker\"; } }";
    t.files["vehicleupgrade/up/hammer"] = "{ edit = { stage = 1; " + list("appendDecl", {at + "bumper"}) + "} }";
    t.files["vehicleupgrade/up/magnum"] = "{ edit = { stage = 1; " + list("appendDecl", {at + "ram"}) + "} }";
    t.files["vehicleupgrade/up/spiked"] = "{ edit = { stage = 1; " + list("appendDecl", {at + "tyre_upgrade", at + "spike"}) + "} }";  // forgets to take off the old one
    DeclLibrary& d = *t.assets.decls;
    const auto fitted = [&] {
        VehicleSpec s = onWheels("vehicle/class2/plated");
        s.worn = wornBy(d, s.entityDef), dress(d, s);
        applyFit(d, nullptr, carFit(d, *t.story, "inventory/keys/plated"), s);
        for (std::string& n : s.worn) n = n.substr(at.size());
        std::sort(s.worn.begin(), s.worn.end()), std::sort(s.bare.begin(), s.bare.end());
        return s;
    };
    using Names = std::vector<std::string>;
    CHECK(fitted().worn == (Names{"door", "tyre"}) && fitted().hullDef.empty() && fitted().grill.empty());
    CHECK(fitted().bare == (Names{"j_bumper", "j_plate", "j_ram", "j_skull", "j_spike", "j_tyre_upgrade"}));
    for (const char* n : {"up/thick", "up/hammer", "up/spiked"}) t.files[std::string("inventoryitem/") + n] = "{ edit = { } }", t.story->give(n, 1);
    // The kit comes on top of the door, no matter that its vehicle would stand less than this one does.
    CHECK(fitted().worn == (Names{"bumper", "door", "plate", "spike", "tyre_upgrade"}) && fitted().hullDef.empty() && fitted().grill == at + "bumper");
    CHECK(fitted().bare == (Names{"j_ram", "j_skull", "j_tyre"}));
    for (const char* n : {"up/thicker", "up/magnum"}) t.files[std::string("inventoryitem/") + n] = "{ edit = { } }", t.story->give(n, 1);
    CHECK(fitted().worn == (Names{"bumper", "door", "plate", "ram", "skull", "spike", "tyre_upgrade"}) && fitted().hullDef == "vehicle/class2/thicker" && fitted().grill == at + "ram");
}

TEST(the_result_fits_the_smallest_phone) {
    RaceResult r;
    r.track = "track", r.kind = "kind", r.place = 1, r.seconds = 100, r.bestLap = 30, r.certificates = 5, r.prizes = {"a cup"};
    for (int i = 0; i < 8; ++i) r.field.push_back({"somebody", i < 3 ? 100.0f + float(i) : 0, i == 0});
    const Page p = ResultScreen(r).page({568, 320});
    const Widget *card = p.find("card"), *go = p.find("go"), *last = p.find("fact 10");
    CHECK(card && go && last && card->at.y >= 0 && card->at.y + card->at.h <= 320 && go->at.y >= last->at.y + last->at.h && last->at.h >= 11);
}

TEST(a_controller_reaches_all_of_the_board_and_the_result) {
    std::vector<RaceEntry> races(4);
    for (size_t i = 0; i < races.size(); ++i) races[i].race.name = "race" + std::to_string(i);
    const auto board = makeRaceBoard(races, 3, [](const std::string& k) { return k; }, "Somebody", [](const RaceEntry&) { return std::string(); });
    RaceResult r;
    r.track = "track", r.place = 2, r.seconds = 100;
    ResultScreen result(r);
    for (const ScreenSize& size : {ScreenSize{667, 375, 0, 0, 0, 0}, ScreenSize{932, 430, 59, 0, 59, 21}, ScreenSize{1180, 820, 0, 24, 0, 20}})
        CHECK(outOfReach(*board, size).empty() && outOfReach(result, size).empty());
}

TEST(times_and_places_read_well) {
    CHECK(raceTime(125) == "2:05.0" && raceTime(0) == "0:00.0" && raceTime(59.96f) == "0:59.9" && raceTime(-3) == "0:00.0");
    CHECK(ordinal(1) == "1st" && ordinal(2) == "2nd" && ordinal(3) == "3rd" && ordinal(4) == "4th" && ordinal(12) == "12th" && ordinal(21) == "21st");
}
