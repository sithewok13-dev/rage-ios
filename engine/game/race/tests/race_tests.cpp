// Races and the garage, on a track made up for it: a ring road with a short cut, two gates and three vehicles.
#include <cmath>

#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/race/race_driver.h"
#include "engine/game/race/race_part.h"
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
        files["racecircuit/one"] =
            "{ edit = { circuitName = \"#one\"; circuitRaces = { num = 3; item[0] = \"races/ring/trial\"; item[1] = \"races/ring/guns\"; item[2] = \"races/ring/many\"; } } }";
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
        if (!start(track(), o)) return false;
        run(1 / 60.0);
        return true;
    }
    std::unique_ptr<Story> story;
};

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

TEST(a_race_against_others) {
    Track t;
    CHECK(t.go("races/ring/many"));
    Race* race = Race::of(*t.game);
    CHECK(race && race->racers().size() == 3);
    if (!race) return;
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
    CHECK(s->page(size).find("up/boost2") && s->page(size).find("up/paint_red") && s->page(size).find("up/tires_plain"));
    for (const char* i : {"up/boost2", "up/paint_red"}) s->page(size), s->press(i), s->page(size), s->press("do fit");
    CHECK(carFit(d, *t.story, kBuggy).boost == 2 && Garage(*t.story).fitted(all, kBuggy, Kind::Paint, *t.story)->item == "up/paint_red");
    s->page(size), s->press("do leave");
    CHECK(left && s->closed());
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
        CHECK(good.boostLevel == bought + 1 && std::fabs(good.boostSeconds - float(bought + 1) * tank) < 1e-3f);
    }
    // Rubbish in a save is no reason to stop.
    t.story->extras()["garage"] = {1, 2, 3}, t.story->extras()["race"] = {9};
    CHECK(carFit(d, *t.story, kBuggy).boost == 3 && !raceTicket(d, *t.story));
}

TEST(the_result_fits_the_smallest_phone) {
    RaceResult r;
    r.track = "track", r.kind = "kind", r.place = 1, r.seconds = 100, r.bestLap = 30, r.certificates = 5, r.prizes = {"a cup"};
    for (int i = 0; i < 8; ++i) r.field.push_back({"somebody", i < 3 ? 100.0f + float(i) : 0, i == 0});
    const Page p = ResultScreen(r).page({568, 320});
    const Widget *card = p.find("card"), *go = p.find("go"), *last = p.find("fact 10");
    CHECK(card && go && last && card->at.y >= 0 && card->at.y + card->at.h <= 320 && go->at.y >= last->at.y + last->at.h && last->at.h >= 11);
}

TEST(times_and_places_read_well) {
    CHECK(raceTime(125) == "2:05.0" && raceTime(0) == "0:00.0" && raceTime(59.96f) == "0:59.9" && raceTime(-3) == "0:00.0");
    CHECK(ordinal(1) == "1st" && ordinal(2) == "2nd" && ordinal(3) == "3rd" && ordinal(4) == "4th" && ordinal(12) == "12th" && ordinal(21) == "21st");
}
