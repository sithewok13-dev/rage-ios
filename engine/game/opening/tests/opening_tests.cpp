// The start of the game on made-up levels: doors with a clip, vehicles that follow orders, and when all that counts.
// No game data; the field names are those that the maps use.
#include <cmath>

#include "engine/game/opening/opening_classes.h"
#include "engine/game/opening/ride.h"
#include "engine/game/story/story.h"
#include "engine/game/vehicle/vehicle.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

const std::string kIntro = "lay/job/wl1/intro";
constexpr const char* kStart = "jobs/support/support_game_start";
constexpr const char* kTalk = "jobs/wasteland1/hagar/hidden/talk_to_dan_1";

struct Opening : Rig {
    Opening() {
        registerOpeningClasses(world);
        world.registerClass("idDoor_Animated", [] { return std::make_unique<AnimatedDoorLogic>(); });  // as on the map of the opening
        files["damage/much"] = "{ edit = { minDamage = 200; maxDamage = 400; } }";
    }
    const Entity& e(const char* name) { return *world.find(name); }
    int signals(const char* text, float value) {
        int n = 0;
        for (const Event& v : seen) n += v.type == Type::Signal && v.text == text && v.value == value;
        return n;
    }
};

// Flat ground.
struct Floor {
    BcmModel model;
    Floor() {
        model.chunks.emplace_back(), model.chunkInfo.emplace_back();
        BcmChunk& c = model.chunks[0];
        BcmMaterial m;
        m.contents = 1, m.surfaceType = 10;
        c.materials.push_back(m);
        const float r = 15000;
        c.vertices = {{-r, -r, 0}, {r, -r, 0}, {r, r, 0}, {-r, r, 0}};
        BcmPolygon p{};
        p.numEdges = 4;
        for (uint16_t k = 0; k < 4; ++k) c.edgeRefs.push_back(k), c.edges.push_back({{k, uint16_t((k + 1) % 4)}});
        for (int i = 0; i < 2; ++i) p.min[i] = int16_t(-r), p.max[i] = int16_t(r);
        c.polygons.push_back(p);
        BcmNode leaf;
        leaf.numPolygons = 1;
        c.refs.push_back(0), c.nodes.push_back(leaf);
        for (int i = 0; i < 3; ++i) c.bounds.min[i] = i < 2 ? -r : -100, c.bounds.max[i] = i < 2 ? r : 1000;
        model.bounds = model.chunkInfo[0].bounds = c.bounds;
    }
};

VehicleSpec buggy() {
    VehicleSpec s;
    for (const Vec3 hub : {Vec3{40, 35, 19}, {40, -35, 19}, {-33, 35, 19}, {-33, -35, 19}}) {
        WheelSpec w;
        w.joint = "wheel", w.hub = hub, w.radius = 19, w.steering = hub.x > 0 ? 1.0f : 0.0f, w.handbrake = hub.x < 0;
        s.wheels.push_back(w);
    }
    return s;
}

std::string stop(const char* name, int x, int y, const std::string& more, std::initializer_list<const char*> next = {}) {
    return entity(name, "idSplineWaypoint", at(x, y, 0) + more + (next.size() ? targets(next) : std::string()));
}

// Waits for somebody, takes him to the last waypoint and lets him out.
const char* const kOrders = R"(
    startActive = false;
    setup = {
        controlVehicle = { vehicleEnt = "car"; useAiOriginAxis = true; }
        commands = {
            num = 9;
            item[0] = { type = "CMD_WAIT_FOR_VOICEOVER"; waitForVoiceOver = { voiceOver = "come_here"; waitOnVoiceOver = false; } }
            item[1] = { type = "CMD_WAIT_FOR_PLAYER"; waitForPlayer = { distance = 300; } }
            item[2] = { type = "CMD_OCCUPANTS"; occupants = { num = 1; item[0] = { waitForPlayer = true; voiceOver = "get_in"; delayTime = 2; repeatDelayTime = 4; } } }
            item[3] = { type = "CMD_WAIT"; wait = { time = 1; } }
            item[4] = { type = "CMD_TRAVEL"; travel = { waypoint = "way_1"; normalSpeed = 40; } }
            item[5] = { type = "CMD_TO_TRIGGER"; toTrigger = { toTriggerEntity = "bell"; } }
            item[6] = { type = "CMD_UNLOCK_OCCUPANTS"; }
            item[7] = { type = "CMD_WAIT_FOR_TRIGGER"; }
            item[8] = { type = "CMD_EXIT_VEHICLE"; exitVehicle = { triggerEntityExit = "arrived"; removeVehicleWhenEmpty = true; } }
        }
    }
)";

struct Trip : Opening {
    Floor floor;
    VehicleGround ground{floor.model};
    VehicleSpec spec = buggy();
    Vehicle car{spec, ground};
    RoadNetwork roads;
    RideOrders orders;
    std::vector<std::string> said, fired;
    float distance = 1000;
    int left = 0;
    RideHooks hooks;
    std::unique_ptr<Ride> ride;

    Trip() {
        CHECK(load(stop("way_1", 1500, 0, "voiceOver = \"look\"; action = { trigger = { targetList = { num = 1; item[0] = \"bandits\"; } } }", {"road", "way_2"}) + entity("road", "idInfo", "") +
                   stop("way_2", 2600, 900, "delay = 1; control = { speedLimit = 20; }", {"way_3"}) + stop("way_3", 2600, 2600, "")));
        CHECK(readRideOrders(parseFields(kOrders), orders));
        CHECK(car.place({0, 0, 5}, 0));
        ride = std::make_unique<Ride>(orders, world, roads);
        hooks.say = [this](const std::string& l) { return said.push_back(l), 1.0f; };
        hooks.fire = [this](const std::string& f) { fired.push_back(f); };
        hooks.playerDistance = [this] { return distance; };
        hooks.left = [this](bool removed) { left += removed ? 10 : 1; };
    }
    void run(float seconds, bool fast = false) {
        for (int n = int(seconds * 60); n > 0; --n) ride->step(car, hooks, fast);
    }
};
using Names = std::vector<std::string>;

}  // namespace

TEST(orders_as_the_maps_write_them) {
    RideOrders o;
    CHECK(readRideOrders(parseFields(kOrders), o));
    CHECK(o.vehicle == "car" && o.fromHere && !o.startActive && o.orders.size() == 9);
    using Kind = RideOrder::Kind;
    const Kind kinds[] = {Kind::Say, Kind::WaitForPlayer, Kind::TakeAlong, Kind::Wait, Kind::Drive, Kind::Fire, Kind::LetOut, Kind::WaitForTrigger, Kind::Leave};
    for (size_t i = 0; i < o.orders.size() && i < 9; ++i) CHECK(o.orders[i].kind == kinds[i]);
    CHECK(o.orders[0].name == "come_here" && !o.orders[0].waits && o.orders[1].distance == 300);
    CHECK(o.orders[2].name == "get_in" && o.orders[2].seconds == 2 && o.orders[2].again == 4);
    CHECK(std::fabs(o.orders[4].speed - 40 * kMilesPerHour) < 0.1f && o.orders[8].removes);
    // One that patrols has none, and orders without a vehicle are of no use.
    CHECK(!readRideOrders(parseFields("setup = { controlVehicle = { vehicleEnt = \"car\"; } }"), o));
    CHECK(!readRideOrders(parseFields("setup = { commands = { num = 1; item[0] = { type = \"CMD_WAIT\"; } } }"), o));
    CHECK(!readRideOrders(parseFields("setup = { controlVehicle = { vehicleEnt = \"car\"; } commands = { num = 1; item[0] = { type = \"CMD_DANCE\"; } } }"), o));
}

TEST(waypoints_lead_to_each_other) {
    Trip t;
    const std::vector<RideStop> s = rideStops(t.world, "WAY_1");
    CHECK(s.size() == 3);
    if (s.size() != 3) return;
    CHECK(s[0].line == "look" && s[0].fires == Names{"bandits"} && s[1].name == "way_2" && s[1].wait == 1);
    CHECK(std::fabs(s[1].limit - 20 * kMilesPerHour) < 0.1f && s[2].at.y == 2600);
    CHECK(rideStops(t.world, "nowhere").empty() && rideStops(t.world, "road").empty());
    const RideWay way({0, 0, 0}, s, t.roads);
    CHECK(std::fabs(way.stopAt(0) - 1500) < 1 && std::fabs(way.length() - way.stopAt(2)) < 1);
    CHECK(std::fabs(way.point(700).x - 700) < 1 && std::fabs(way.nearest({700, 90, 0}, 500, 400) - 700) < 13);

    // Straight on unless a road goes the same way, but round by the one that he is to keep to.
    RoadNetwork::Road round;
    round.name = "round";
    for (const Vec3 p : {Vec3{-300, 0, 0}, Vec3{0, 60, 0}, Vec3{0, 1500, 0}, Vec3{1500, 1500, 0}, Vec3{1500, 60, 0}, Vec3{1900, 0, 0}}) round.points.push_back({p, 200});
    RoadNetwork roads;
    roads.build({round});
    const std::vector<RideStop> there(1, {"there", "", {1500, 0, 0}, 0, 0, {}});
    CHECK(std::fabs(RideWay({0, 0, 0}, there, roads).length() - 1500) < 1 && std::fabs(RideWay({0, 0, 0}, there, roads, "other").length() - 1500) < 1);
    const RideWay by({0, 0, 0}, there, roads, "Round");
    CHECK(std::fabs(by.length() - 4500) < 1 && std::fabs(by.stopAt(0) - 4500) < 1 && by.point(2250).y > 1499);
    // Not back along it.
    CHECK(std::fabs(RideWay({1500, 0, 0}, {{"back", "", {0, 0, 0}, 0, 0, {}}}, roads, "round").length() - 1500) < 1);

    // In a circle it ends.
    Rig r;
    CHECK(r.load(stop("a", 0, 0, "", {"b"}) + stop("b", 900, 0, "", {"a"})));
    CHECK(rideStops(r.world, "a").size() == 2);
}

TEST(a_ride_from_the_first_order_to_the_last) {
    Trip t;
    t.run(1);
    CHECK(t.said.empty() && !t.ride->active());  // nobody has set it off
    t.ride->trigger();
    t.run(3);
    CHECK(t.said == Names{"come_here"} && !t.ride->takesAlong());
    t.distance = 200;
    t.run(1);
    CHECK(t.ride->takesAlong() && t.said.size() == 1);
    t.run(6);
    CHECK((t.said == Names{"come_here", "get_in", "get_in"}));
    CHECK(length(t.car.position()) < 30);

    t.ride->board();
    float fastest = 0, slow = 0;
    int stood = 0;
    for (int n = 0; n < 60 * 40 && !t.ride->letsOut(); ++n) {
        t.ride->step(t.car, t.hooks, false);
        const float v = t.car.speed();
        fastest = std::max(fastest, v);
        const Vec3 p = t.car.position();
        if (p.x > 1900 && p.x < 2500 && p.y < 800) slow = std::max(slow, v);
        stood += length(p - Vec3{2600, 900, 0}) < 160 && v < 10;
    }
    CHECK(t.ride->letsOut() && t.ride->rescues() == 0);
    CHECK(fastest > 25 * kMilesPerHour && fastest < 48 * kMilesPerHour);
    CHECK(slow > 100 && slow < 26 * kMilesPerHour);
    CHECK(stood >= 30);
    CHECK(length(t.car.position() - Vec3{2600, 2600, 0}) < 170);
    CHECK((t.fired == Names{"bandits", "bell"}) && t.said.back() == "look");
    // He waits to be told.
    t.run(3);
    CHECK(t.left == 0 && t.ride->active());
    t.ride->trigger();
    t.run(0.1f);
    CHECK(t.left == 10 && t.ride->over() && t.fired.back() == "arrived");
}

TEST(a_ride_that_is_skipped_sets_off_the_same_things) {
    Trip t;
    t.ride->trigger();
    t.ride->board();
    t.run(2, true);
    CHECK(t.ride->letsOut() && t.said.empty());
    CHECK((t.fired == Names{"bandits", "bell"}));
    CHECK(length(t.car.position() - Vec3{2600, 2600, 0}) < 170);
}

TEST(a_driver_who_is_lost_is_put_back) {
    Trip t;
    t.ride->trigger();
    t.ride->board();
    t.run(6);
    CHECK(t.ride->toGo() > 0);
    t.car.place({500, -3000, 5}, 1);
    t.run(0.2f);
    CHECK(t.ride->rescues() == 1 && t.car.position().y > -200);
    for (int n = 0; n < 60 * 40 && !t.ride->letsOut(); ++n) t.ride->step(t.car, t.hooks, false);
    CHECK(t.ride->letsOut() && t.ride->rescues() == 1);
    // Without waypoints there is nowhere to go, and it goes on.
    Trip lost;
    CHECK(lost.load(""));
    lost.ride->trigger(), lost.ride->board();
    lost.distance = 0;
    lost.run(4);
    CHECK(lost.ride->letsOut());
}

// The first game of cards in Subway Town waits for the end of one without a kind.
TEST(what_waits_for_a_screen_without_a_kind_goes_on) {
    for (const bool kind : {false, true}) {
        Opening r;
        CHECK(r.load(entity("gui", "idTarget_ShowGui", (kind ? "specialCase = \"SHOWGUI_TEST\"; " : "") + targets({"next"})) + entity("next", "idTarget_ShowGui", "specialCase = \"NEXT\";")));
        r.steps(2), r.take();
        r.world.activateByName("gui", r.world.player());
        r.steps(3), r.take();
        CHECK(r.count(Type::Signal, "show gui") == (kind ? 1 : 2));
    }
}

TEST(a_door_with_a_clip_opens_once) {
    Opening r;
    const std::string pane = "renderModelInfo = { model = \"models/sprites/portalPoly_white.lwo\"; }";
    CHECK(r.load(entity("door", "idDoor_Animated", at(0, 0, 0) + "triggerTargetsOnOpen = true; " + targets({"film"})) + entity("film", "idTarget_ShowGui", "specialCase = \"SHOWGUI_TEST\";") +
                 entity("lock", "idTarget_LockDoor", "lock = true; " + targets({"door"})) + entity("glare", "idDynamicEntity", at(10, 0, 0) + pane) + entity("far", "idDynamicEntity", at(900, 0, 0) + pane)));
    const EntityId id = r.e("door").id;
    AnimatedDoorLogic* const door = animatedDoorOf(r.world.get(id));
    CHECK(door && !animatedDoorOf(r.world.find("film")) && !animatedDoorOf(nullptr));
    if (!door) return;
    CHECK(r.e("glare").hidden && !r.e("far").hidden);
    r.steps(2);
    door->lock(r.world, *r.world.get(id), true);
    CHECK(std::string(door->prompt(r.world, r.e("door"))) == "Locked");
    door->use(r.world, *r.world.get(id), r.world.player());
    CHECK(!door->opened());
    door->lock(r.world, *r.world.get(id), false);
    CHECK(std::string(door->prompt(r.world, r.e("door"))) == "Open");
    r.take();
    door->use(r.world, *r.world.get(id), r.world.player());
    r.steps(60);
    r.take();
    CHECK(door->opened() && !door->passable() && !door->prompt(r.world, r.e("door")) && !r.e("glare").hidden);
    CHECK(r.count(Type::Signal, "show gui") == 1);

    // Saved half open.
    Opening s;
    WorldOptions o;
    const std::vector<uint8_t> bytes = r.world.saveState();
    o.state = &bytes, o.resume = true;
    CHECK(s.load(entity("door", "idDoor_Animated", at(0, 0, 0) + "triggerTargetsOnOpen = true; " + targets({"film"})) + entity("film", "idTarget_ShowGui", "specialCase = \"SHOWGUI_TEST\";") +
                     entity("lock", "idTarget_LockDoor", "lock = true; " + targets({"door"})) + entity("glare", "idDynamicEntity", at(10, 0, 0) + pane) + entity("far", "idDynamicEntity", at(900, 0, 0) + pane),
                 o));
    for (Opening* w : {&r, &s}) {
        w->steps(110);
        w->take();
        const AnimatedDoorLogic* d = animatedDoorOf(w->world.find("door"));
        CHECK(d && d->opened() && d->passable() && std::fabs(d->seconds(w->world) - 170 / 60.0f) < 0.05f);
        CHECK(w->count(Type::Signal, "show gui") == 0 && !w->e("glare").hidden);
    }
}

TEST(a_film_can_stand_still_at_its_first_picture) {
    Opening r;
    CHECK(r.load(entity("camera", "idAnimCamera", "shouldPauseOnStart = true; animationName = \"wake\"; " + targets({"hide"})) + entity("hide", "idTarget_HideShowHands", "hideHands = true;") +
                 entity("show", "idTarget_HideShowHands", "hideHands = false;")));
    const auto go = [&](const char* name) { r.world.activateByName(name, r.world.player()), r.steps(3), r.take(); };
    go("camera");
    CHECK(r.count(Type::CinematicStarted) == 1 && r.count(Type::Signal, "film on") == 0);
    go("camera");
    CHECK(r.count(Type::CinematicStarted) == 0 && r.count(Type::Signal, "film on") == 1);
    go("camera");
    CHECK(r.count(Type::Signal) == 0);
    r.world.finishCinematic(r.e("camera").id);
    r.steps(3), r.take();
    CHECK(r.signals("hands", 0) == 1);
    go("show");
    CHECK(r.signals("hands", 1) == 1);
}

TEST(a_target_that_hurts) {
    Opening r;
    CHECK(r.load(entity("hurt", "idTarget_Damage", "damageDecl = \"much\"; " + targets({"one", "gone"})) + entity("mine", "idTarget_Damage", "damageActivator = true; damageDecl = \"much\";") +
                 entity("nothing", "idTarget_Damage", "damageActivator = true; damageDecl = \"unknown\"; " + targets({"one"})) + entity("one", "idAI2", "health = 300;") + entity("two", "idAI2", "health = 500;")));
    const EntityId two = r.e("two").id;
    r.world.activateByName("nothing", two);
    r.steps(2), r.take();
    CHECK(r.count(Type::Damaged) == 0);
    r.world.activateByName("hurt", two);
    r.steps(2), r.take();
    CHECK(r.count(Type::Damaged) == 1 && r.count(Type::Died) == 1 && r.e("one").actor->dead);
    r.world.activateByName("mine", two);
    r.steps(2), r.take();
    CHECK(r.count(Type::Damaged) == 1 && r.e("two").actor->health == 100);
}

TEST(the_opening_lasts_until_the_first_talk) {
    Rig r;
    const std::string first = Story::kFirstMap;
    CHECK(!openingUnderWay(r.jobs, first));
    r.jobs.setState(kStart, JobState::Completed, first);
    CHECK(openingUnderWay(r.jobs, first) && !openingUnderWay(r.jobs, "game/elsewhere"));
    r.jobs.setState(kTalk, JobState::Accepted, first);
    CHECK(!openingUnderWay(r.jobs, first));
    CHECK(onlyInOpening({kIntro}) && !onlyInOpening({}) && !onlyInOpening({kIntro, "lay/other"}) && !onlyInOpening({"lay/other"}));
}

TEST(vehicles_of_the_opening_only_during_it) {
    const std::string own = "seatInfo = { num = 2; item[0] = { } item[1] = { enterAnim = { num = 1; item[0] = \"camera\"; } } }";
    const std::string cars = entity("own", "idVehicle_Car", at(0, 0, 0) + own, kIntro) + entity("other", "idVehicle_Car", at(500, 0, 0), kIntro) + entity("parked", "idVehicle_Car", at(900, 0, 0) + own);
    for (const bool opening : {false, true}) {
        Opening r;
        WorldOptions o;
        o.layers = {kIntro};
        if (opening) r.jobs.setState(kStart, JobState::Completed, Story::kFirstMap);
        CHECK(r.world.load("Version 3\n" + entity("start", "idPlayerStart", at(5000, 0, 0)) + cars, Story::kFirstMap, {}, o, r.error));
        CHECK(r.e("own").actor.has_value() == opening && r.e("other").actor.has_value() == opening && !r.e("parked").actor);
        if (opening) CHECK(r.e("own").actor->kind == ActorKind::PlayerVehicle && r.e("other").actor->kind == ActorKind::OtherVehicle);
    }
}

TEST(a_ride_that_stops_and_goes_on_whenever_it_is_set_off) {
    Trip t;
    RideOrders o;
    CHECK(readRideOrders(parseFields("startActive = true; setup = { controlVehicle = { vehicleEnt = \"car\"; } commands = { num = 2; item[0] = { type = \"CMD_TRIGGER_ACTION\"; triggerAction = \"TA_TOGGLE_ACTIVE_STATE\"; }"
                                     " item[1] = { type = \"CMD_TRAVEL\"; travel = { waypoint = \"way_1\"; normalSpeed = 40; iterations = 2; } } } }"), o));
    CHECK(o.orders.size() == 3 && o.orders[0].kind == RideOrder::Kind::Toggle && o.orders[2].name == "way_1");
    t.ride = std::make_unique<Ride>(o, t.world, t.roads);
    t.run(3);
    CHECK(t.car.speed() > 200 && !t.ride->paused());
    t.ride->trigger();
    t.run(6);
    CHECK(t.ride->paused() && std::fabs(t.car.speed()) < 20);

    // Saved like that, and taken up by another.
    StateIo out;
    t.ride->state(out);
    const std::vector<uint8_t> bytes = out.bytes();
    Ride again(o, t.world, t.roads);
    StateIo in(bytes);
    again.state(in);
    CHECK(!in.failed() && again.paused() && again.order() == t.ride->order() && std::fabs(again.toGo() - t.ride->toGo()) < 1);
    again.trigger();
    const Vec3 from = t.car.position();
    for (int n = 0; n < 180; ++n) again.step(t.car, t.hooks, false);
    CHECK(length(t.car.position() - from) > 300);
    for (size_t cut = 0; cut < bytes.size(); cut += 3) {
        const std::vector<uint8_t> some(bytes.begin(), bytes.begin() + std::ptrdiff_t(cut));
        StateIo part(some);
        Ride broken(o, t.world, t.roads);
        broken.state(part);
        CHECK(part.failed());
        broken.step(t.car, t.hooks, false);
    }
}
