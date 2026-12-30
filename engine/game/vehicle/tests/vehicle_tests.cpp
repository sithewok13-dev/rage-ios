// Driving on made-up ground with a made-up vehicle. No game data.
#include <map>
#include <random>

#include "engine/game/vehicle/chase_camera.h"
#include "engine/game/vehicle/roads.h"
#include "engine/game/vehicle/vehicle_model.h"
#include "engine/scene/light_field.h"
#include "engine/game/vehicle/vehicle_sound.h"
#include "tests/check.h"

using namespace rage;
using namespace rage::game;

namespace {

struct Ground {
    BcmModel model;
    Ground() {
        model.chunks.emplace_back();
        model.chunkInfo.emplace_back();
    }
    // Anticlockwise from outside.
    Ground& face(std::vector<Vec3> corners, uint32_t contents = 1) {
        BcmChunk& c = model.chunks[0];
        BcmMaterial material;
        material.contents = contents, material.surfaceType = 10;
        if (c.materials.empty() || c.materials.back().contents != contents) c.materials.push_back(material);
        BcmPolygon p{};
        p.material = uint8_t(c.materials.size() - 1), p.numEdges = uint8_t(corners.size()), p.firstEdge = uint16_t(c.edgeRefs.size());
        const uint16_t first = uint16_t(c.vertices.size());
        Aabb box;
        for (size_t k = 0; k < corners.size(); ++k) {
            box.add(corners[k]), all.add(corners[k]);
            c.vertices.push_back({corners[k].x, corners[k].y, corners[k].z});
            c.edgeRefs.push_back(uint16_t(c.edges.size()));
            c.edges.push_back({{uint16_t(first + k), uint16_t(first + (k + 1) % corners.size())}});
        }
        for (int i = 0; i < 3; ++i) p.min[i] = int16_t(std::floor(box.min[i])), p.max[i] = int16_t(std::ceil(box.max[i]));
        c.polygons.push_back(p);
        return *this;
    }
    Ground& box(Vec3 a, Vec3 b, uint32_t contents = 1) {
        auto at = [&](int i) { return Vec3{i & 1 ? b.x : a.x, i & 2 ? b.y : a.y, i & 4 ? b.z : a.z}; };
        for (const auto& f : {std::array<int, 4>{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}) face({at(f[0]), at(f[1]), at(f[2]), at(f[3])}, contents);
        return *this;
    }
    Ground& floor(float half = 12000) { return box({-half, -half, -100}, {half, half, 0}); }
    const BcmModel& done() {
        BcmChunk& c = model.chunks[0];
        BcmNode leaf;
        leaf.numPolygons = uint16_t(c.polygons.size());
        c.refs.clear();
        for (size_t i = 0; i < c.polygons.size(); ++i) c.refs.push_back(uint16_t(i));
        c.nodes.assign(1, leaf);
        for (int i = 0; i < 3; ++i) c.bounds.min[i] = all.min[i], c.bounds.max[i] = all.max[i];
        model.bounds = model.chunkInfo[0].bounds = c.bounds;
        return model;
    }
    Aabb all;
};

VehicleSpec quad() {
    VehicleSpec s;
    for (const Vec3 hub : {Vec3{40, 35, 19}, {40, -35, 19}, {-33, 35, 19}, {-33, -35, 19}}) {
        WheelSpec w;
        w.joint = "wheel", w.hub = hub, w.radius = 19, w.steering = hub.x > 0 ? 1.0f : 0.0f, w.handbrake = hub.x < 0;
        s.wheels.push_back(w);
    }
    s.boostLevel = 1;
    return s;
}

struct Drive {
    VehicleSpec spec = quad();
    VehicleGround ground;
    Vehicle v;
    std::vector<VehicleEvent> events;
    explicit Drive(Ground& g, Vec3 at = {}, float yaw = 0) : ground(g.done()), v(spec, ground) { placed = v.place(at, yaw); }
    bool placed;
    void run(float seconds, DriveInput in) {
        in.engine = true;
        for (int i = 0; i < int(seconds * 60 + 0.5f); ++i) step(in);
    }
    void step(const DriveInput& in) {
        v.step(in);
        for (const VehicleEvent& e : v.takeEvents()) events.push_back(e);
        lowest = std::min(lowest, v.middle().z), leastUp = std::min(leastUp, v.up().z);
    }
    int count(VehicleEvent::Type t) const { return int(std::count_if(events.begin(), events.end(), [&](const VehicleEvent& e) { return e.type == t; })); }
    float lowest = 1e9f, leastUp = 1;
};
DriveInput go(float throttle, float steer = 0) {
    DriveInput in;
    in.throttle = throttle, in.steer = steer;
    return in;
}

}  // namespace

TEST(curves) {
    CurveTable t;
    CHECK(t.parse("{ min 10 max 30 left 0 right 100 { 0:0, 0.5:1, 1:0 } }"));
    CHECK_NEAR(t(0), 10, 1e-4);
    CHECK_NEAR(t(25), 20, 1e-4);
    CHECK_NEAR(t(50), 30, 1e-4);
    CHECK_NEAR(t(1000), 10, 1e-4);
    CHECK_NEAR(t(-5), 10, 1e-4);
    CHECK(t.parse("{ spline clamp { 1, 3, 2 } }"));
    CHECK_NEAR(t(0), 1, 1e-4);
    CHECK_NEAR(t(0.5f), 3, 1e-4);
    CHECK_NEAR(t(1), 2, 1e-4);
    for (float x = 0; x <= 1; x += 0.01f) CHECK(t(x) >= 0.999f && t(x) <= 3.001f);  // no overshoot
    CHECK(std::isfinite(t(NAN)));
    for (const char* bad : {"", "{", "{}", "{ { } }", "{ { 1:", "{ { 1:x } }", "{ min { 1 } }", "{ { 0.5:1, 0.2:1 } }", "{ { 1e999 } }"}) CHECK(!t.parse(bad));
    CHECK_NEAR(t(1), 2, 1e-4);  // still what it was
}

TEST(spec_from_decls) {
    std::map<std::string, std::string> files;
    files["entitydef/none"] = "{ edit = { } }";
    files["entitydef/car"] = "{ inherit = \"none\"; edit = { vehicleProps = \"p\"; occupantDef = \"man\"; renderModelInfo = { model = \"m.md6\"; } } }";
    files["entitydef/man"] = "{ inherit = \"none\"; edit = { renderModelInfo = { model = \"man.md6\"; } } }";
    std::string wheels = "wheels = { num = 4; ";
    for (int i = 0; i < 4; ++i)
        wheels += "item[" + std::to_string(i) + "] = { wheelJoint = \"w" + std::to_string(i) + "\"; wheelRadius = 12; suspensionUp = 9; suspensionDown = 4; steering = " + (i < 2 ? "1" : "0") +
                  "; hasDrive = " + (i < 2 ? "false" : "true") + "; friction_lateral = \"grip\"; } ";
    files["vehicle/p"] = "{ edit = { maxSpeed = 100; maxReverseSpeed = 80; sounds = { explode = \"bang\"; lockOnWarningSound = \"beep\"; landing = { easy = \"soft\"; medium = \"thud\"; } } brakeForce = 500; baseBoostUpgrade = 2; motorTorque = \"missing\"; " + wheels + "} } }";
    files["table/grip"] = "{ min 0 max 2 left 0 right 10 { 0:1, 1:0.5 } }";
    const DeclLibrary::Reader reader = [&](const std::string& type, const std::string& name, std::string& text) {
        const auto it = files.find(lowerName(type) + "/" + lowerName(name));
        return it != files.end() && (text = it->second, true);
    };
    DeclLibrary decls(reader);
    VehicleSpec s;
    std::string error;
    CHECK(readVehicleSpec(decls, reader, "car", s, error));
    CHECK(s.model == "m.md6" && s.occupantModel == "man.md6" && s.wheels.size() == 4 && s.boostLevel == 2);
    CHECK(std::fabs(s.boostSeconds - 2 * VehicleSpec().boostSeconds) < 1e-3f);
    CHECK_NEAR(s.maxSpeed, 1760, 0.1);
    CHECK_NEAR(s.reverseSpeed, 0.8f, 1e-3);
    CHECK_NEAR(s.boostSpeed, VehicleSpec().boostSpeed, 1e-3);
    CHECK(s.sounds.explode == "bang" && s.sounds.lockedOn == "beep");
    CHECK(s.sounds.landing[0] == "soft" && s.sounds.landing[1] == "thud" && s.sounds.landing[2] == "thud");
    CHECK_NEAR(s.brake, 500, 0.1);
    if (s.wheels.size() == 4) {
        CHECK(s.wheels[0].joint == "w0" && !s.wheels[0].drive && s.wheels[3].drive && s.wheels[0].steering == 1 && s.wheels[3].steering == 0);
        CHECK_NEAR(s.wheels[0].radius, 12, 1e-4);
        CHECK_NEAR(s.wheels[1].up, 9, 1e-4);
        CHECK_NEAR(s.wheels[0].lateral(0), 2, 1e-4);
        CHECK_NEAR(s.wheels[0].lateral(10), 1, 1e-4);
    }
    CHECK(!readVehicleSpec(decls, reader, "nothing", s, error) && !error.empty());
    CHECK(!readVehicleSpec(decls, reader, "man", s, error));  // not a vehicle
    CHECK(s.wheels.size() == 4);                              // left alone
    CHECK(std::string(surfaceName(10)) == "dirt" && std::string(surfaceName(4000000000u)) == "none");
}

// What its engine has to move decides how a vehicle gets away.
TEST(the_acceleration_goes_by_engine_and_weight) {
    const auto of = [](const char* most, float density, float volume) {
        VehicleSpec s;
        CHECK(s.torque.parse(std::string("{ clamp min 0 max ") + most + " { 0:0.8, 0.5:1, 1:0.7 } }"));
        s.density = density, s.weigh(volume);
        return s.acceleration;
    };
    const float usual = VehicleSpec().acceleration;
    CHECK_NEAR(of("650", 0.002f, 1822500), usual, 1);
    CHECK_NEAR(of("850", 0.002f, 1822500), usual * 850 / 650, 1);
    CHECK_NEAR(of("650", 0.0025f, 1822500), usual * 0.8f, 1);
    // A table that gives only the shape, a toy, and one of which nothing is known.
    CHECK(of("1", 0.002f, 1822500) == usual && of("600", 0.0001f, 40000) == usual && of("650", 0, 1822500) == usual && of("650", 0.002f, 0) == usual);
}

TEST(a_wide_road_is_led_round_a_rock_in_its_middle) {
    const Aabb rock{{800, -350, -100}, {1200, 250, 300}};
    const auto free = [&](Vec3 a, Vec3 b) { return !RoadNetwork::crosses(rock, a, b); };
    const auto ground = [&](Vec3& p) { return p.z = 0, p.x < 5000; };
    RoadNetwork r;
    const auto build = [&](float width) { r.build({{"wide", {{{0, 0, 40}, width}, {{2000, 0, 40}, width}, {{9000, 0, 0}, width}}}, {"path", {{{0, 0, 0}, width}, {{2000, 0, 0}, width}}, true}}); };
    build(900);
    CHECK(r.bend(free, ground) == 1);
    const std::vector<RoadPoint>& p = r.roads()[0].points;
    CHECK(p.size() > 3 && p.size() < 10 && r.roads()[1].points.size() == 2);
    for (size_t i = 1; i < p.size(); ++i) CHECK(free(p[i - 1].position, p[i].position) && std::fabs(p[i].position.y) < 900);
    CHECK(p[1].position.y > 0);  // the shorter way
    CHECK(r.bend(free, ground) == 0);
    build(200);
    CHECK(r.bend(free, ground) == 0 && r.roads()[0].points.size() == 3);  // no room
}

// Three roads meet inside of a rock: they meet beside it, and each leads there.
TEST(where_roads_meet_inside_of_a_rock_the_place_moves_out_of_it) {
    const Aabb rock{{700, -600, -100}, {1300, 250, 300}};
    const auto in = [&](Vec3 p) { return p.x > rock.min.x && p.x < rock.max.x && p.y > rock.min.y && p.y < rock.max.y; };
    const auto free = [&](Vec3 a, Vec3 b) { return !RoadNetwork::crosses(rock, a, b); };
    const auto ground = [](Vec3& p) { return p.z = 0, true; };
    RoadNetwork r;
    const RoadPoint middle{{1000, 0, 40}, 500};
    const auto build = [&] { r.build({{"west", {{{-1000, 0, 0}, 500}, middle}}, {"east", {middle, {{3000, 0, 0}, 500}}}, {"north", {middle, {{1000, 2000, 0}, 500}}}, {"path", {{{1000, 0, 40}}, {{1000, 100, 40}}}, true}}); };
    build();
    CHECK(r.unbury([](Vec3) { return false; }, free, ground) == 0);
    CHECK(r.unbury(in, free, ground) == 1);
    const Vec3 at = r.roads()[0].points[1].position;
    CHECK(!in(at) && at.y > 250 && length(at - Vec3{1000, 0, 0}) < 600);
    CHECK(length(r.roads()[1].points[0].position - at) < 1 && length(r.roads()[2].points[0].position - at) < 1);
    CHECK(r.unbury(in, free, ground) == 0);
    r.bend(free, ground);
    for (int i = 0; i < 3; ++i)
        for (size_t k = 1; k < r.roads()[size_t(i)].points.size(); ++k) CHECK(free(r.roads()[size_t(i)].points[k - 1].position, r.roads()[size_t(i)].points[k].position));
    CHECK(!r.route({-900, 0, 0}, {2900, 0, 0}).empty());
    // No place that all of them lead to: it stays.
    build();
    CHECK(r.unbury(in, [](Vec3, Vec3) { return false; }, ground) == 0 && r.roads()[0].points[1].position.x == 1000);
}

TEST(a_point_of_a_road_that_hangs_in_the_air_comes_down) {
    const auto ground = [](Vec3& p) { return p.z = p.x > 7000 ? -300.f : 0.f, true; };
    bool open = true;
    const auto free = [&](Vec3, Vec3) { return open; };
    RoadNetwork r;
    // One that hangs, one that nearly lies on the ground, and the two ends, where others may join.
    const auto build = [&](bool onFoot) { r.build({{"high", {{{0, 0, 350}}, {{1000, 0, 340}}, {{2000, 0, 60}}, {{3000, 0, 350}}}, onFoot}}); };
    build(false);
    open = false;
    CHECK(r.lower(free, ground) == 0 && r.roads()[0].points[1].position.z == 340);  // a bridge, say, that nothing under it joins
    open = true;
    CHECK(r.lower(free, ground) == 1);
    const std::vector<RoadPoint>& p = r.roads()[0].points;
    CHECK(p.size() == 4 && p[0].position.z == 350 && p[1].position.z == 0 && p[2].position.z == 60 && p[3].position.z == 350);
    CHECK(r.lower(free, ground) == 0);
    build(true);
    CHECK(r.lower(free, ground) == 0);
}

TEST(one_gets_off_where_only_people_get_through) {
    RoadNetwork r;
    r.build({{"in", {{{0, 0, 0}}, {{1000, 0, 0}}, {{3000, 0, 0}}}}});
    CHECK(r.part([](const RoadPoint& a, const RoadPoint& b, Vec3& at) { return at = {1500, 0, 0}, a.position.x < 1500 && b.position.x > 1500; }) == 1);
    CHECK(r.roads().size() == 3);
    CHECK(r.route({100, 0, 0}, {2900, 0, 0}).empty());
    const auto way = r.route({100, 0, 0}, {2900, 0, 0}, RoadNetwork::Use::DriveThenWalk);
    float off = 0;
    for (const RoadPoint& p : way)
        if (p.onFoot && off == 0) off = p.position.x;
    CHECK(way.size() > 3 && off > 1300 && off < 1501 && std::fabs(way.back().position.x - 2900) < 1);
    CHECK(r.route({100, 0, 0}, {2900, 0, 0}, RoadNetwork::Use::Walk).size() > 3);
    CHECK(!r.route({1700, 0, 0}, {2900, 0, 0}).empty());  // behind it one may drive again
    // Nor does one drive through that wall from another road that ends right before it, though the piece behind is near.
    r.build({{"in", {{{1000, 0, 0}}, {{2000, 0, 0}}, {{3000, 0, 0}}}}, {"to it", {{{1380, 3000, 0}}, {{1380, 1000, 0}}, {{1380, 0, 0}}}}});
    r.part([](const RoadPoint& a, const RoadPoint& b, Vec3& at) { return at = {1500, 0, 0}, a.position.y == 0 && b.position.y == 0 && a.position.x < 1500 && b.position.x > 1500; });
    CHECK(r.route({1380, 2900, 0}, {2900, 0, 0}).empty() && !r.route({1380, 2900, 0}, {1100, 0, 0}).empty());
    off = 0;
    for (const RoadPoint& p : r.route({1380, 2900, 0}, {2900, 0, 0}, RoadNetwork::Use::DriveThenWalk))
        if (p.onFoot && off == 0) off = p.position.x;
    CHECK(off > 1300 && off < 1501);
    // Round by another road rather than on foot for long, but not for a few steps.
    const auto whole = [&](float end) {
        r.build({{"in", {{{0, 0, 0}}, {{1000, 0, 0}}, {{end, 0, 0}}}}, {"round", {{{0, 0, 0}}, {{0, 6000, 0}}, {{end, 6000, 0}}, {{end, 0, 0}}}}});
        r.part([](const RoadPoint& a, const RoadPoint& b, Vec3& at) { return at = {1500, 0, 0}, a.position.y == 0 && b.position.y == 0 && a.position.x < 1500 && b.position.x > 1500; });
        for (const RoadPoint& p : r.route({100, 0, 0}, {end, 0, 0}, RoadNetwork::Use::DriveThenWalk))
            if (p.onFoot) return false;
        return true;
    };
    CHECK(whole(6000) && !whole(2400));
}

TEST(who_drives_keeps_to_wide_and_open_roads) {
    RoadNetwork r;
    // Straight on through a lane, or round by the main road.
    const auto build = [&](float width) { r.build({{"lane", {{{0, 0, 0}, 350}, {{0, 100, 0}, width}, {{0, 1900, 0}, width}, {{0, 2000, 0}, 350}}}, {"main", {{{0, 0, 0}, 350}, {{700, 0, 0}, 350}, {{700, 2000, 0}, 350}, {{0, 2000, 0}, 350}}}}); };
    const auto round = [&](RoadNetwork::Use use) {
        for (const RoadPoint& p : r.route({-900, 0, 0}, {-900, 2000, 0}, use))
            if (p.position.x > 600) return true;
        return false;
    };
    r.build({});
    build(300);
    CHECK(!round(RoadNetwork::Use::Drive) && !round(RoadNetwork::Use::Walk));
    r.avoid([](Vec3 a, Vec3 b) { return a.x == 0 && b.x == 0 && std::min(a.y, b.y) < 1000 && std::max(a.y, b.y) > 1000; });
    CHECK(round(RoadNetwork::Use::Drive) && round(RoadNetwork::Use::DriveThenWalk) && !round(RoadNetwork::Use::Walk));
    build(120);
    CHECK(round(RoadNetwork::Use::Drive) && !round(RoadNetwork::Use::Walk));
}

// Down in a gorge, with one road along its floor and one on the edge right above, which meet further on.
TEST(who_walks_does_not_go_straight_up_to_the_road_above) {
    RoadNetwork r;
    r.build({{"floor", {{{900, 0, 0}}, {{3000, 0, 0}}, {{5000, 0, 400}}}}, {"edge", {{{-3000, 300, 400}}, {{0, 300, 400}}, {{5000, 0, 400}}}}});
    const Vec3 from{0, 0, 0}, car{0, 320, 400};
    CHECK(r.nearest(from).road == 1 && r.nearest(from, true, {}, true).road == 0);
    const auto way = r.route(from, car, RoadNetwork::Use::Walk);
    CHECK(way.size() > 3 && way.front().position.z < 50 && length(way.back().position - car) < 50);
    CHECK(r.route(from, car, RoadNetwork::Use::Drive).front().position.z > 350);
    // Up a slope, or from above, it is the nearest as ever.
    CHECK(r.nearest({-2000, -500, 0}, true, {}, true).road == 1 && r.nearest({0, 0, 700}, true, {}, true).road == 1);
}

// Between its points the road is a straight line, and the ground may lie some metres below it: that is no cliff.
TEST(who_walks_goes_by_the_ground_below_a_road) {
    RoadNetwork roads;
    roads.build({{"r", {{{-2000, 0, 0}, 300}, {{0, 0, 0}, 300}, {{3000, 0, 0}, 300}}}});
    const Vec3 from{1500, 0, -150}, to{3000, 0, 0};
    CHECK(roads.route(from, to, RoadNetwork::Use::Walk).front().position.x < 1);  // all the way back
    const auto ground = [](Vec3& p) {
        if (p.x < -1000) return p.z = -900, true;  // over a bridge, whose own floor it does not find
        return p.z = -150 * (1 - std::fabs(p.x - 1500) / 1500), p.x >= 0;
    };
    roads.settle(ground);
    const std::vector<RoadPoint> way = roads.route(from, to, RoadNetwork::Use::Walk);
    CHECK(way.size() > 4 && std::fabs(way.front().position.x - 1500) < 1 && way.back().position.x > 2999);
    for (const RoadPoint& p : way) CHECK(std::fabs(p.position.z + 150 * (1 - std::fabs(p.position.x - 1500) / 1500)) < 15);
    for (const RoadPoint& p : roads.route({-1500, 0, 0}, {-1100, 0, 0}, RoadNetwork::Use::Walk)) CHECK(p.position.z == 0);
    for (const RoadPoint& p : roads.route(from, to)) CHECK(p.position.z == 0);  // for a vehicle it is as it was
}

// Up on the edge the road just ends. Who is in a hurry leaps down to the one below; nobody else does, and nobody leaps up.
TEST(who_is_in_a_hurry_leaps_down_from_the_end_of_a_road) {
    RoadNetwork roads;
    roads.build({{"up", {{{0, 0, 1000}, 300}, {{3000, 0, 1000}, 300}}}, {"round", {{{0, 0, 1000}, 300}, {{0, 9000, 500}, 300}, {{6000, 9000, 0}, 300}, {{6000, 0, 0}, 300}}}});
    roads.add({"leap", {{{3000, 0, 1000}}, {{4000, 0, 900}}, {{5800, 0, 0}}}, false, 0, true});
    const Vec3 above{100, 0, 1000}, below{6000, 100, 0};
    const auto far = [&](Vec3 a, Vec3 b, RoadNetwork::Use use) {
        const std::vector<RoadPoint> way = roads.route(a, b, use);
        float sum = 0;
        for (size_t i = 1; i < way.size(); ++i) sum += length(way[i].position - way[i - 1].position);
        return sum;
    };
    using Use = RoadNetwork::Use;
    CHECK(far(above, below, Use::LeapThenWalk) < 7000 && far(above, below, Use::LeapThenWalk) > 5000);
    for (const Use use : {Use::Drive, Use::Walk, Use::DriveThenWalk}) CHECK(far(above, below, use) > 20000);
    CHECK(far(below, above, Use::LeapThenWalk) > 20000);
    // On the way through the air there is no other way.
    CHECK(far({4500, 0, 700}, below, Use::LeapThenWalk) < 2500);
    CHECK(roads.nearest({4500, 0, 700}).road != 2);
}

TEST(roads) {
    RoadNetwork r;
    // A square with a shortcut that is for people only, and a road elsewhere.
    r.build({{"a", {{{0, 0, 0}}, {{1000, 0, 0}, 200}}, false},
             {"b", {{{1100, 0, 0}, 200}, {{1100, 1000, 0}, 200}, {{0, 1000, 0}, 200}}, false},
             {"c", {{{0, 0, 0}}, {{0, 1000, 0}}}, true},
             {"d", {{{9000, 0, 0}}, {{9000, 900, 0}}}, false},
             {"point", {{{5, 5, 0}}}, false}});
    CHECK(r.roads().size() == 4);
    auto far = [](const std::vector<RoadPoint>& w) {
        float d = 0;
        for (size_t i = 1; i < w.size(); ++i) d += length(w[i].position - w[i - 1].position);
        return d;
    };
    const auto drive = r.route({10, -50, 0}, {-20, 980, 0});
    CHECK(!drive.empty());
    CHECK_NEAR(far(drive), 990 + 100 + 1000 + 1100, 60);
    for (size_t i = 1; i < drive.size(); ++i) CHECK(length(drive[i].position - drive[i - 1].position) <= 201);
    CHECK(far(r.route({10, -50, 0}, {-20, 980, 0}, RoadNetwork::Use::Walk)) < 1100);
    // Who drives stays on the road as long as it leads there, and gets off where only a path goes on.
    const auto both = r.route({10, -50, 0}, {-20, 500, 0}, RoadNetwork::Use::DriveThenWalk);
    CHECK(both.size() > 3 && !both.front().onFoot && both.back().onFoot && std::fabs(both.back().position.y - 500) < 1);
    CHECK(far(r.route({10, -50, 0}, {40, 1000, 0}, RoadNetwork::Use::DriveThenWalk)) > 2500);
    CHECK(r.route({0, 0, 0}, {9000, 500, 0}).empty());
    // Something closed on the shortcut: round it, also from close by.
    const std::vector<Aabb> gate{{{-60, 480, 0}, {60, 520, 200}}};
    CHECK(far(r.route({10, -50, 0}, {-20, 980, 0}, RoadNetwork::Use::Walk, 200, gate)) > 2500);
    CHECK(far(r.route({10, -50, 0}, {-20, 300, 0}, RoadNetwork::Use::Walk, 200, gate)) < 400);
    CHECK(r.route({9000, 10, 0}, {9000, 890, 0}, RoadNetwork::Use::Walk, 200, {{{8900, 480, 0}, {9100, 520, 200}}}).empty());
    CHECK(r.nearest({20, 470, 0}, true, gate).position.y < 480);
    const auto back = r.route({900, 10, 0}, {200, -10, 0});
    CHECK(back.size() >= 2 && back.front().position.x > back.back().position.x);
    CHECK_NEAR(far(back), 700, 1);
    CHECK(!RoadNetwork().nearest({}) && RoadNetwork().route({}, {1, 1, 1}).empty());
    std::string error;
    CHECK(!RoadNetwork().load("", error));
    CHECK(!RoadNetwork().load("entity { entityDef x {", error));
}

TEST(ground_contacts) {
    Ground g;
    g.box({-100, -100, -50}, {100, 100, 0}).box({200, -100, 0}, {210, 100, 100}, 0x20);
    const VehicleGround ground(g.done());
    std::vector<SphereContact> out;
    CHECK(ground.contacts({0, 0, 6}, 10, out) == 1);
    CHECK_NEAR(out[0].depth, 4, 1e-3);
    CHECK_NEAR(out[0].normal.z, 1, 1e-4);
    CHECK(out[0].surfaceType == 10);
    out.clear();
    CHECK(ground.contacts({0, 0, -6}, 10, out) == 1);  // a little behind: still up
    CHECK_NEAR(out[0].depth, 16, 1e-3);
    CHECK_NEAR(out[0].normal.z, 1, 1e-4);
    out.clear();
    CHECK(ground.contacts({0, 0, 11}, 10, out) == 0);
    CHECK(ground.contacts({106, 0, 4}, 10, out) > 0);  // the edge
    float deepest = 0;
    for (const SphereContact& c : out) deepest = std::max(deepest, c.depth);
    CHECK_NEAR(deepest, 10 - std::sqrt(36.0f + 16.0f), 0.01);
    out.clear();
    CHECK(ground.contacts({195, 0, 50}, 10, out) == 1 && ground.contacts({195, 0, 50}, 10, out, kContentsSolid) == 0);
    CHECK(ground.contacts({NAN, 0, 0}, 10, out) == 0);
    TraceHit hit;
    CHECK(ground.trace({0, 0, 50}, {0, 0, -20}, hit) && hit.normal.z > 0.9f);
    CHECK_NEAR(hit.position.z, 0, 1e-3);
    CHECK(!ground.trace({150, 0, 50}, {250, 0, 50}, hit, kContentsSolid) && ground.trace({150, 0, 50}, {250, 0, 50}, hit));
}

TEST(rests_on_flat_ground) {
    Ground g;
    Drive d(g.floor(), {5, 5, 30}, 0.7f);
    CHECK(d.placed);
    d.run(3, go(0));
    CHECK(d.v.groundedWheels() == 4 && d.events.empty());
    CHECK_NEAR(d.v.position().z, 0, 1.5);
    CHECK_NEAR(d.v.yaw(), 0.7, 0.01);
    CHECK_NEAR(d.v.position().x, 5, 1);
    CHECK_NEAR(d.v.up().z, 1, 1e-3);
    CHECK(length(d.v.velocity()) < 1);
    DriveInput nobody;
    nobody.throttle = 1;
    for (int i = 0; i < 120; ++i) d.v.step(nobody);
    CHECK_NEAR(d.v.position().x, 5, 1);  // nobody drives
}

TEST(parks_on_a_slope) {
    Ground g;
    g.face({{-2000, -2000, -700}, {2000, -2000, 700}, {2000, 2000, 700}, {-2000, 2000, -700}});
    Drive d(g, {0, 0, 0}, 0);
    CHECK(d.placed);
    const Vec3 at = d.v.position();
    for (int i = 0; i < 600; ++i) d.v.step(DriveInput());
    CHECK(length(d.v.position() - at) < 25);
}

TEST(drives_and_brakes) {
    Ground g;
    Drive d(g.floor(), {-11000, 0, 0});
    d.run(1.5f, go(1));
    CHECK(d.v.speed() > 400);
    d.run(8, go(1));
    CHECK(d.v.speed() > 0.9f * d.spec.maxSpeed && d.v.speed() < 1.02f * d.spec.maxSpeed);
    CHECK(std::fabs(d.v.position().y) < 5 && d.leastUp > 0.97f);
    CHECK(d.v.wheels()[0].rate > 0);
    const float from = d.v.position().x, v = d.v.speed();
    int steps = 0;
    for (; d.v.speed() > 45 && steps < 600; ++steps) d.run(1.0f / 60, go(-1));
    CHECK_NEAR(d.v.position().x - from, v * v / (2 * d.spec.brake), 130);
    d.run(4, go(-1));
    CHECK(d.v.speed() < -0.8f * d.spec.reverseSpeed * d.spec.maxSpeed && d.v.speed() > -1.1f * d.spec.reverseSpeed * d.spec.maxSpeed);
    CHECK(d.count(VehicleEvent::Type::Recovered) == 0);
}

TEST(steering_never_rolls_or_spins) {
    Ground g;
    for (const float side : {1.0f, -1.0f}) {
        Drive d(g.floor());
        d.run(5, go(1));
        const float before = d.v.yaw();
        d.run(0.5f, go(1, side));
        CHECK(std::remainder(d.v.yaw() - before, 2 * kPi) * side < -0.1f);  // right is clockwise
        for (int i = 0; i < 480; ++i) {
            d.run(1.0f / 60, go(1, side));
            const Vec3 v = d.v.velocity();
            CHECK(dot(v, d.v.forward()) > 0.8f * length(v));
        }
        CHECK(d.leastUp > 0.9f && d.v.recoveries() == 0);
        // To and fro as fast as a thumb can.
        for (int i = 0; i < 30; ++i) d.run(0.2f, go(1, i & 1 ? 1.0f : -1.0f));
        CHECK(d.leastUp > 0.9f && d.v.recoveries() == 0);
    }
}

// Like a buggy: high, narrow and with the best tyres.
TEST(good_tyres_do_not_turn_it_over) {
    Ground g;
    g.floor(30000);
    for (const float fast : {900.0f, 1500.0f}) {
        VehicleSpec s = quad();
        s.centreOfMass.z = 34, s.maxSpeed = fast;
        for (WheelSpec& w : s.wheels) w.lateral = CurveTable(2.4f), w.longitudinal = CurveTable(2.4f), w.up = 8, w.radius = 22, w.hub.z = 22;
        const VehicleGround ground(g.done());
        Vehicle v(s, ground);
        CHECK(v.place({}, 0));
        DriveInput in = go(1);
        in.engine = true;
        for (int i = 0; i < 300; ++i) v.step(in);
        float least = 1;
        for (int i = 0; i < 1200; ++i) in.steer = i < 600 || i / 20 % 2 ? 1.0f : -1.0f, v.step(in), least = std::min(least, v.up().z);
        CHECK(least > 0.94f && v.recoveries() == 0);
    }
}

TEST(handbrake_turns_faster) {
    Ground g;
    float turned[2];
    for (const bool hand : {false, true}) {
        Drive d(g.floor(), {-3000, 0, 0});
        d.run(4, go(1));
        DriveInput in = go(0.5f, 1);
        in.handbrake = hand;
        const float before = d.v.yaw();
        d.run(0.7f, in);
        turned[hand] = std::fabs(std::remainder(d.v.yaw() - before, 2 * kPi));
        CHECK(d.leastUp > 0.85f);
    }
    CHECK(turned[1] > turned[0] * 1.15f);
}

TEST(stick) {
    CHECK(driveFromStick({}).throttle == 0 && driveFromStick({0.02f, 0.02f}).steer == 0);
    CHECK_NEAR(driveFromStick({0, 1}).throttle, 1, 1e-4);
    CHECK(driveFromStick({0, -1}).throttle < -0.9f);
    const DriveInput right = driveFromStick({1, 0});
    CHECK(right.steer > 0.99f && right.throttle > 0.3f && right.throttle < 0.8f);
    CHECK(driveFromStick({0.2f, 0.9f}).steer < 0.15f);
    CHECK_NEAR(driveFromStick({-0.5f, 0.5f}).steer, -driveFromStick({0.5f, 0.5f}).steer, 1e-5);
}

TEST(ramp_and_landing) {
    Ground g;
    g.floor().face({{2000, -300, 0}, {2600, -300, 180}, {2600, 300, 180}, {2000, 300, 0}}).face({{2600, -300, 0}, {2600, 300, 0}, {2600, 300, 180}, {2600, -300, 180}});
    Drive d(g);
    d.run(7, go(1));
    CHECK(d.v.position().x > 3200 && d.count(VehicleEvent::Type::Landed) >= 1 && d.v.recoveries() == 0);
    CHECK(d.lowest > 15 && d.leastUp > 0.7f);
    CHECK_NEAR(d.v.position().z, 0, 3);
}

TEST(steps_are_rolled_over) {
    Ground g;
    g.floor().box({500, -300, 0}, {900, 300, 8});
    Drive d(g);
    d.run(4, go(0.6f));
    CHECK(d.v.position().x > 1000 && d.v.recoveries() == 0 && d.leastUp > 0.9f);
}

TEST(walls_hold) {
    // One-sided faces without any thickness, as terrain has, at every angle and at full boost.
    for (const uint32_t contents : {1u, 0x20u})
        for (const float angle : {0.0f, 0.5f, 1.1f}) {
            Ground g;
            g.floor().face({{2500, -4000, 0}, {2500, -4000, 400}, {2500, 4000, 400}, {2500, 4000, 0}}, contents);
            Drive d(g, {0, -1500 * std::tan(angle * 0.6f), 0}, angle * 0.6f);
            DriveInput in = go(1);
            in.boost = true;
            for (int i = 0; i < 360; ++i) {
                d.run(1.0f / 60, in);
                CHECK(d.v.middle().x < 2500);
            }
            CHECK(d.lowest > 10);
            CHECK(d.count(VehicleEvent::Type::Crashed) >= 1);
        }
}

TEST(does_not_climb_walls) {
    Ground h;
    h.floor().face({{1000, -2000, 0}, {1300, -2000, 1200}, {1300, 2000, 1200}, {1000, 2000, 0}});
    Drive d(h);
    float top = 0;
    for (int i = 0; i < 480; ++i) d.run(1.0f / 60, go(1)), top = std::max(top, d.v.position().z);
    CHECK(top < 500 && d.v.position().z < 150);
}

TEST(boost) {
    Ground g;
    Drive d(g.floor(), {-11500, 0, 0});
    d.run(3, go(1));
    const float before = d.v.speed();
    DriveInput in = go(1);
    in.boost = true;
    d.run(1.5f, in);
    CHECK(d.v.boosting() && d.v.speed() > before * 1.15f && d.v.boostLeft() < 0.6f);
    d.run(3, in);
    CHECK(!d.v.boosting() && d.v.boostLeft() < 0.2f && d.count(VehicleEvent::Type::BoostEmpty) == 1 && d.count(VehicleEvent::Type::BoostStarted) == 1);
    d.v.place({-11000, 0, 0}, 0);
    d.run(15, go(0));
    CHECK(d.v.boostLeft() == 1 && d.count(VehicleEvent::Type::BoostFull) == 1);
    d.spec.boostLevel = 0;
    d.run(1, in);
    CHECK(!d.v.boosting());
}

TEST(recovers_from_its_back) {
    // Rolled off the edge of a table by a hard sideways slope.
    Ground g;
    g.floor().box({-400, -200, 0}, {400, 200, 90});
    Drive d(g, {0, 150, 95}, 0);
    d.run(0.5f, go(0));
    // Whatever happens at the edge, the end is on the wheels.
    d.run(2, go(1, -1));
    d.run(8, go(0));
    CHECK(d.v.up().z > 0.9f && d.v.groundedWheels() >= 3);
    // Asked for.
    const int n = d.v.recoveries();
    DriveInput in = go(0);
    in.recover = true;
    d.run(1, in);
    CHECK(d.v.recoveries() == n + 1);  // once for each press
    d.run(1, go(0));
    CHECK(d.v.up().z > 0.95f && d.v.groundedWheels() == 4);
}

TEST(goes_back_along_its_way) {
    Ground g;
    Drive d(g.floor(), {-9000, 0, 0});
    d.run(8, go(1));
    const float x = d.v.position().x;
    d.v.goBack(1500);
    CHECK(d.v.position().x < x - 1450 && d.v.position().x > x - 2600);
    CHECK(length(d.v.velocity()) < 1);
    d.v.goBack(1e6f);  // there is nothing so far away: to the start
    CHECK_NEAR(d.v.position().x, -9000, 5);
}

// In a fight one circles about for minutes. Who loses it does not begin anew where he set out, a kilometer away.
TEST(goes_back_a_short_way_after_circling_about_in_one_place) {
    Ground g;
    Drive d(g.floor(), {-10000, 0, 0});
    d.run(14, go(1));
    DriveInput round = go(0.5f);
    round.steer = 1;
    d.run(60, round);
    const Vec3 fell = d.v.position();
    CHECK(length(fell - Vec3{-10000, 0, 0}) > 6000);
    d.v.goBack(2500);
    CHECK(length(d.v.position() - fell) > 2400 && length(d.v.position() - fell) < 4500);
}

// It would die in there for ever.
TEST(does_not_go_back_into_the_pit_it_died_in) {
    Ground g;
    g.box({-20000, -20000, -50}, {-1000, 20000, 0}).box({1000, -20000, -50}, {20000, 20000, 0}).box({-1000, -20000, -650}, {1000, 20000, -600});
    g.box({-5200, -20000, 0}, {-5150, 20000, 200}).box({-4600, -20000, 0}, {-4550, 20000, 200}).box({-5200, 260, 0}, {-4550, 300, 200});  // there is little room where it began
    Drive d(g, {-4900, 0, 0}, kPi / 2);
    d.run(0.3f, go(0));
    RigidTransform pit;
    pit.translation = {0, 0, -590};
    d.v.put(pit);
    for (int i = 0; i < 4; ++i) {
        d.v.goBack(2500);
        CHECK(d.v.position().z > -50 && d.v.position().x < -4000);
        d.v.put(pit);
    }
}

// As after loading a game that was saved there: nothing else is known than the place where it is stuck.
TEST(gets_free_where_nothing_better_is_known) {
    Ground g;
    g.floor().box({-12, -12, 0}, {12, 12, 200});  // a post right through it
    Drive d(g, {0, 0, 0}, 0);
    d.run(1, go(1));
    DriveInput in = go(0);
    in.recover = true;
    d.run(0.1f, in);
    const Vec3 freed = d.v.position();
    CHECK(d.v.recoveries() == 1 && length(freed) > 80 && length(freed) < 600);
    CHECK(d.v.up().z > 0.9f);
    d.run(3, go(1));
    CHECK(d.v.recoveries() <= 2 && length(d.v.position() - freed) > 500);  // it may point at the post
}

TEST(recovers_when_wedged_or_lost) {
    // Walls all around: neither ahead nor back.
    Ground g;
    g.floor();
    for (const auto& [a, b] : {std::pair<Vec3, Vec3>{{70, -200, 0}, {90, 200, 200}}, {{-90, -200, 0}, {-70, 200, 200}}}) g.box(a, b);
    Drive d(g);
    CHECK(d.placed);
    d.run(3, go(1));
    CHECK(d.v.stuck() && d.v.recoveries() == 0);  // pushing against a wall alone is no reason
    d.run(3, go(-1));
    CHECK(d.v.recoveries() >= 1);

    // Over the edge of the world.
    Ground small;
    Drive e(small.floor(1500));
    e.run(2, go(0.5f));
    for (int i = 0; i < 900 && e.v.recoveries() == 0; ++i) e.run(1.0f / 60, go(1));
    CHECK(e.v.recoveries() == 1);
    e.run(1, go(0));
    CHECK_NEAR(e.v.position().z, 0, 2);
    CHECK(std::fabs(e.v.position().x) < 1500);
}

TEST(drives_under_rock_without_an_underside) {
    Ground g;
    g.floor().face({{400, -600, 160}, {1400, -600, 160}, {1400, 600, 160}, {400, 600, 160}});
    Drive d(g);
    for (int i = 0; i < 600 && d.v.position().x < 800; ++i) d.run(1.0f / 60, go(0.5f));
    d.run(3, go(0));  // it stops in there
    CHECK(d.v.recoveries() == 0 && d.v.position().x > 800);
    d.run(6, go(1));
    CHECK(d.v.recoveries() == 0 && d.v.position().x > 1500);
}

TEST(enemies_come_out_of_a_gate_that_nobody_gets_into) {
    Ground g;
    g.floor().face({{400, -900, 0}, {400, 900, 0}, {400, 900, 500}, {400, -900, 500}}, 0x20);  // looks to +x
    Drive shut(g), out(g), in(g);
    shut.run(2, go(0.6f));
    CHECK(shut.v.position().x < 400);
    out.ground.comesOut = true;
    out.run(4, go(0.6f));
    CHECK(out.v.position().x > 700 && out.v.recoveries() == 0 && out.leastUp > 0.9f);
    in.ground.comesOut = true;
    CHECK(in.v.place({1000, 0, 0}, kPi));
    in.run(3, go(0.6f));
    CHECK(in.v.position().x > 400);
}

// It moves, but only to and fro, and a game that goes on from there knows no better place.
TEST(gets_out_of_a_pocket) {
    Ground g;
    g.floor();
    for (const float x : {-115.0f, 115.0f}) g.box({x - 8, -300, 0}, {x + 8, 300, 200});
    Drive d(g);
    CHECK(d.placed);
    for (int i = 0; i < 14 && d.v.recoveries() == 0; ++i) d.run(1, go(i % 2 ? -1 : 1));
    CHECK(d.v.recoveries() == 1 && length(d.v.position()) > 130);
    d.run(1, go(0));
    CHECK(d.v.freeAhead());
    d.run(2, go(1));
    CHECK(d.v.recoveries() == 1 && length(d.v.position()) > 400);
}

// Each time further away, never to and fro between two bad places.
// Every place that is asked about takes long, and there are many. A car that helps itself has time.
TEST(a_car_that_helps_itself_looks_for_a_place_over_many_steps) {
    Ground g;
    g.floor();
    // Two walls close beside it, and around those posts everywhere, as far as it looks.
    for (const float x : {-115.0f, 115.0f}) g.box({x - 8, -1100, 0}, {x + 8, 1100, 200});
    for (float x = -1100; x <= 1100; x += 110)
        for (float y = -1100; y <= 1100; y += 110)
            if (std::fabs(x) > 130) g.box({x - 6, y - 6, 0}, {x + 6, y + 6, 200});
    Drive d(g);
    CHECK(d.placed);
    int most = 0, all = 0, steps = 0;
    for (int i = 0; i < 40 * 60 && d.v.recoveries() == 0; ++i) {
        const int was = d.v.placesAsked();
        DriveInput in = go(i / 60 % 2 ? -1 : 1);
        in.engine = true;
        d.step(in);
        const int now = d.v.placesAsked() - was;
        most = std::max(most, now), all += now, steps += now > 0;
    }
    CHECK(d.v.recoveries() == 1 && all > 20 && steps > 5 && most <= 3);
    CHECK(d.v.up().z > 0.9f);
}
TEST(does_not_go_back_to_where_it_got_caught) {
    Ground g;
    g.floor().box({-12, -12, 0}, {12, 12, 200});
    Drive d(g);
    std::vector<Vec3> caught;
    for (int i = 0; i < 6; ++i) {
        for (const Vec3 c : caught) CHECK(length(d.v.position() - c) > 100);
        caught.push_back(d.v.position());
        DriveInput in = go(0);
        in.recover = true;
        d.run(0.1f, in);
        d.run(0.2f, go(0));
        CHECK(d.v.recoveries() == i + 1);
    }
    CHECK(d.v.caught());
}

// After it was put on a road nothing is known of its way: free ground right here then, and not all the way back to where it
// began. But not for ever, as the ground here may be a pit.
TEST(is_not_put_back_at_once_to_a_start_that_is_far_away) {
    Ground g;
    g.floor(30000);
    Drive d(g, {-20000, 0, 0});
    d.run(1, go(0));
    CHECK(d.v.moveTo({0, 0, 0}, 0));
    DriveInput in = go(0);
    in.recover = true;
    int near = 0, begun = 0;
    for (int i = 0; i < 12; ++i) {
        d.run(0.1f, in), d.run(0.2f, go(0));
        (length(d.v.position()) < 4000 ? near : begun) += 1;
        if (i == 2) CHECK(near == 3);
    }
    CHECK(near < 9 && begun > 2);
}

TEST(stands_only_where_there_is_room) {
    Ground g;
    g.floor(3000).box({-600, 500, 0}, {600, 520, 200});
    Drive d(g);
    CHECK(d.v.freeAhead() && !d.v.makeRoom());
    {
        // Between four walls it finds the same place, looked for beforehand or not.
        Vec3 at[2];
        for (const int before : {0, 1}) {
            Ground pen;
            pen.floor(3000).box({-150, -90, 0}, {150, -80, 100}).box({-150, 80, 0}, {150, 90, 100}).box({-150, -90, 0}, {-140, 90, 100}).box({140, -90, 0}, {150, 90, 100});
            Drive e(pen);
            CHECK(e.v.wedged());
            for (int i = 0; i < 60 * before; ++i) e.v.lookAround(3);
            CHECK(e.v.makeRoom() && !e.v.wedged() && e.v.freeAhead());
            at[before] = e.v.position();
        }
        CHECK(length(at[0] - at[1]) < 0.01f && length(at[0]) > 100);
    }
    CHECK(!d.v.moveTo({0, 420, 0}, kPi / 2));  // before the wall
    CHECK(!d.v.moveTo({2950, 0, 0}, kPi));     // beside the end of the world
    CHECK(length(d.v.position()) < 5);
    CHECK(d.v.moveTo({0, 380, 0}, 0) && d.v.freeAhead());
    CHECK(d.v.face(kPi) && std::cos(d.v.yaw()) < -0.9f);
    d.v.place({0, 380, 0}, kPi / 2);
    CHECK(!d.v.freeAhead());
}

// The answer is kept while nothing moves, so whatever is put down around it, or taken away, has to be noticed.
TEST(wedged_is_asked_anew_when_things_move) {
    Ground g;
    g.floor(3000);
    Drive d(g);
    TriangleBvh crate;
    std::vector<Vec3> v;
    for (int i = 0; i < 8; ++i) v.push_back({i & 1 ? 20.f : -20.f, i & 2 ? 200.f : -200.f, i & 4 ? 150.f : 0.f});
    crate.build(v, {0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5, 0, 1, 5, 0, 5, 4, 2, 6, 7, 2, 7, 3, 4, 5, 7, 4, 7, 6});
    const auto put = [&](std::vector<Vec3> at) {
        d.ground.placed.clear();
        for (const Vec3 p : at) d.ground.placed.push_back({&crate, p, {}, {p + Vec3{-20, -200, 0}, p + Vec3{20, 200, 150}}});
    };
    CHECK(!d.v.wedged() && !d.v.wedged());
    put({{130, 0, 0}, {-130, 0, 0}});
    CHECK(d.v.wedged() && d.v.wedged());
    put({{130, 0, 0}, {-900, 0, 0}});  // one is pushed away
    CHECK(!d.v.wedged());
    put({{130, 0, 0}, {-130, 0, 0}});
    CHECK(d.v.wedged());
    CHECK(d.v.moveTo({0, 1000, 0}, 0) && !d.v.wedged());
}

TEST(no_ground) {
    Ground g;
    Drive d(g.box({0, 0, 0}, {10, 10, 10}), {500, 500, 500});
    CHECK(!d.placed);
    d.run(5, go(1));
    CHECK(isFinite(d.v.position()));
}

TEST(damaged_input) {
    Ground g;
    Drive d(g.floor());
    std::minstd_rand random(5);
    const float values[] = {NAN, INFINITY, -INFINITY, 1e30f, -1, 1, 0};
    for (int i = 0; i < 2000; ++i) {
        DriveInput in = go(values[random() % 7], values[random() % 7]);
        in.boost = random() & 64, in.handbrake = random() & 64;
        d.run(1.0f / 60, in);
        CHECK(isFinite(d.v.position()));
    }
    CHECK(d.lowest > 10);
}

TEST(random_rubble) {
    std::minstd_rand random(3);
    auto in = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random); };
    for (int world = 0; world < 6; ++world) {
        Ground g;
        g.floor(4000);
        for (int i = 0; i < 40; ++i) {
            const Vec3 a{in(-3500, 3500), in(-3500, 3500), 0};
            if (length(a) < 400) continue;
            if (i & 1) g.box(a, a + Vec3{in(20, 300), in(20, 300), in(5, 200)});
            else g.face({a, a + Vec3{in(100, 500), 0, in(-20, 200)}, a + Vec3{in(0, 100), in(100, 500), in(-20, 200)}});
        }
        Drive d(g);
        for (int i = 0; i < 40; ++i) {
            DriveInput k = go(in(-0.4f, 1), in(-1, 1));
            k.boost = in(0, 1) < 0.3f;
            d.run(1, k);
            CHECK(d.v.middle().z > 0 || std::max(std::fabs(d.v.position().x), std::fabs(d.v.position().y)) > 3900);
        }
    }
}

TEST(getting_in_and_out) {
    Ground g;
    g.floor();
    Drive d(g);
    CHECK(d.v.canEnter({0, 80, 0}) && !d.v.canEnter({0, 200, 0}) && !d.v.canEnter({0, 0, 400}));
    std::vector<Vec3> vertices;
    std::vector<uint32_t> indices;
    auto quads = [&](std::initializer_list<Vec3> q) {
        const uint32_t n = uint32_t(vertices.size());
        vertices.insert(vertices.end(), q);
        for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) indices.push_back(n + k);
    };
    quads({{-500, -500, 0}, {500, -500, 0}, {500, 500, 0}, {-500, 500, 0}});
    auto exit = [&](Drive& from, Vec3& feet) {
        TriangleBvh bvh;
        bvh.build(vertices, indices);
        const Capsule body{16, 74};
        return from.v.findExit(BvhQuery(bvh), body, feet);
    };
    Vec3 feet;
    CHECK(exit(d, feet));
    CHECK(feet.y > d.spec.box.max.y + 16 && std::fabs(feet.z) < 20);  // to the left
    // A wall there: to the right.
    g.box({-300, 60, 0}, {300, 70, 200});
    Drive e(g);
    quads({{-300, 60, 0}, {300, 60, 0}, {300, 60, 200}, {-300, 60, 200}});
    CHECK(exit(e, feet));
    CHECK(feet.y < e.spec.box.min.y - 16);
    e.run(2, go(1));
    CHECK(!e.v.canEnter(e.v.position()));  // too fast
}

TEST(camera) {
    Ground g;
    // A wall close behind, a low roof further on, and terrain that rises behind.
    g.floor().box({-160, -2000, 0}, {-140, 2000, 500}).box({1500, -2000, 95}, {2500, 2000, 140}).face({{3000, -2000, 0}, {4000, -2000, 500}, {4000, 2000, 500}, {3000, 2000, 0}});
    Drive d(g);
    ChaseCamera c;
    c.reset(d.v);
    CHECK(c.view().eye.x > -140);
    TraceHit hit;
    std::vector<SphereContact> found;
    float worst = 0, turned = c.view().yaw;
    for (int i = 0; i < 900; ++i) {
        d.run(1.0f / 60, go(i < 600 ? 0.8f : -1, i > 300 && i < 500 ? 0.6f : 0));
        c.step(d.v, i > 700 && i < 760 ? Vec2{0.03f, 0.01f} : Vec2{});
        const CameraView v = c.view();
        CHECK(!d.ground.trace(d.v.middle(), v.eye, hit, kContentsSolid));
        found.clear();
        d.ground.contacts(v.eye, 5, found, kContentsSolid);
        for (const SphereContact& k : found) worst = std::max(worst, k.depth);
        CHECK(std::fabs(std::remainder(v.yaw - turned, 2 * kPi)) < 0.2f);  // no jumps
        turned = v.yaw;
        CHECK(length(v.eye - d.v.middle()) < 420);
    }
    CHECK(worst < 4.5f);
    // Looking ahead at rest in the open.
    Ground open;
    Drive e(open.floor(), {}, 1);
    c.reset(e.v);
    CHECK_NEAR(c.view().yaw, 1, 0.01);
    CHECK(length(c.view().eye - e.v.middle()) > 150 && c.view().eye.z > 60);
    c.step(e.v, {0.5f, 0});
    for (int i = 0; i < 300; ++i) c.step(e.v);
    CHECK_NEAR(c.view().yaw, 1.5, 0.02);  // stays turned while it stands
}

TEST(camera_stays_low_under_a_roof) {
    Ground g;
    Drive d(g.floor().box({-2000, -400, 230}, {900, 400, 240}));
    CHECK(d.placed);
    ChaseCamera c;
    c.reset(d.v);
    const float in = d.v.middle().x - c.view().eye.x, height = c.view().eye.z;
    CHECK(in > 60 && in < 150 && height < 170);
    float last = in;
    for (int i = 0; i < 400; ++i) {
        d.run(1.0f / 60, go(0.8f));
        c.step(d.v);
        const float now = d.v.middle().x - c.view().eye.x;
        CHECK(std::fabs(now - last) < 12);  // it moves back smoothly when it is out
        last = now;
    }
    CHECK(d.v.position().x > 1500 && last > in + 60);
}

TEST(model_follows_the_wheels) {
    // Four wheels under steering knuckles and arms, all joints with the axes of the model.
    AnimatedModel m;
    auto joint = [&](const std::string& name, int parent, Vec3 at) {
        m.skeleton.names.push_back(name), m.skeleton.parents.push_back(parent);
        JointPose p;
        p.translation = at;
        m.skeleton.bind.push_back(p);
        return int(m.skeleton.parents.size()) - 1;
    };
    VehicleSpec spec = quad();
    const int root = joint("origin", -1, {0, 0, 30});
    spec.steeringJoint = "bars";
    const int bars = joint("bars", root, {20, 0, 30});
    std::vector<int> wheels;
    for (size_t i = 0; i < 4; ++i) {
        const Vec3 hub = spec.wheels[i].hub;
        const std::string n = std::to_string(i);
        const float side = hub.y > 0 ? 1.0f : -1.0f;
        const int arm = joint("arm" + n, root, {hub.x, 10 * side, 0});
        const int end = joint("end" + n, arm, {0, hub.y - 14 * side, hub.z - 30});
        const int knuckle = joint("rotate" + n, end, {});
        wheels.push_back(joint("wheel" + n, knuckle, {0, 4 * side, 0}));
        spec.wheels[i].joint = "wheel" + n;
        spec.wheels[i].levers.push_back({"arm" + n, ""});
    }
    m.skeleton.inverseBind.resize(m.skeleton.parents.size());
    m.skeleton.nameIds.resize(m.skeleton.parents.size());
    std::vector<JointMatrix> bind;
    modelMatrices(m.skeleton, m.skeleton.bind, bind);
    for (size_t j = 0; j < bind.size(); ++j) {
        // They are not turned, only moved.
        m.skeleton.inverseBind[j] = bind[j];
        for (int k : {3, 7, 11}) m.skeleton.inverseBind[j].m[k] = -bind[j].m[k];
    }
    VehicleModel model;
    std::string error;
    m.vertices.resize(3), m.weights.resize(3);
    for (auto& w : m.weights) w.joints[0] = uint8_t(bars), w.weights[0] = 255;
    CHECK(model.use(m, spec, error));
    CHECK(model.carries(bars) && !model.carries(root) && !model.carries(-1) && !model.carries(99));
    for (size_t i = 0; i < 4; ++i) CHECK(length(spec.wheels[i].hub - quad().wheels[i].hub) < 0.01f);

    Ground g;
    g.floor().box({900, 0, 0}, {5000, 400, 7});  // only for the wheels on the left
    const VehicleGround ground(g.done());
    Vehicle v(spec, ground);
    CHECK(v.place({}, 0));
    std::vector<JointMatrix> now;
    auto at = [&](int j) { return Vec3{now[size_t(j)].m[3], now[size_t(j)].m[7], now[size_t(j)].m[11]}; };
    float most = 0;
    for (int i = 0; i < 200; ++i) {
        DriveInput in = go(0.5f, i > 150 ? -1.0f : 0.0f);
        in.engine = true;
        v.step(in);
        model.animate(v, 1, now);
        for (size_t w = 0; w < 4; ++w) {
            const float moved = at(wheels[w]).z - spec.wheels[w].hub.z;
            if (std::fabs(v.wheels()[w].travel) < 12) CHECK_NEAR(moved, v.wheels()[w].travel, 0.6);
            most = std::max(most, std::fabs(moved));
        }
    }
    CHECK(most > 1.5f);
    CHECK(v.steerAngle() > 0.1f);
    // The axle of a front wheel turned with the steering; one behind did not. Neither depends on how far it rolled.
    const JointMatrix &front = now[size_t(wheels[0])], &back = now[size_t(wheels[2])];
    CHECK_NEAR(std::atan2(-front.m[1], front.m[5]), v.steerAngle(), 0.02);
    CHECK_NEAR(std::atan2(-back.m[1], back.m[5]), 0, 0.02);
    CHECK(std::fabs(v.wheels()[0].angle) > 5);
    CHECK(std::fabs(now[size_t(bars)].m[1]) > 0.1f);

    spec.wheels[1].joint = "missing";
    CHECK(!model.use(m, spec, error) && !error.empty());
    CHECK(!model.use(AnimatedModel(), spec, error));
}

TEST(dust_is_as_bright_as_its_place) {
    VehicleModel model;
    CHECK(model.brightness({}).x == 1);  // nothing known
    Scene scene;
    auto light = std::make_shared<LightField>();
    LightField::Lamp lamp;
    lamp.center = lamp.source = {0, 0, 50}, lamp.radius = {200, 200, 200}, lamp.color = {1, 0.5f, 0.25f};
    light->lamps.push_back(lamp);
    scene.light = light;
    model.bind(scene);
    const Vec3 near = model.brightness({20, 0, 20}), far = model.brightness({3000, 0, 0});
    CHECK(near.x > near.y && near.y > near.z && near.z > 0 && near.x <= 1);
    CHECK(far.x < near.x * 0.1f && far.x >= 0);
}

// A switch behind a wall is not lit by the lamp on the other side, only by one that is meant for it.
TEST(a_thing_with_lamps_of_its_own) {
    LightField field;
    LightField::Lamp lamp;
    lamp.center = lamp.source = {0, 0, 50}, lamp.radius = {200, 200, 200}, lamp.color = {1, 1, 1};
    field.lamps.push_back(lamp);
    const Environment env;
    const auto up = [&](bool own) { return lightOnMoving(&field, env, {0, 0, 0}, false, 1e9f, false, 0, own).cube[4].x; };
    CHECK(up(false) > 0.5f && up(true) == 0);
    lamp.color = {0.2f, 0.2f, 0.2f};
    field.portrait.push_back(lamp);
    CHECK(up(true) > 0.05f && up(true) < up(false));
}

namespace {
struct Silence : SoundSource {
    bool readDecl(std::string_view, std::string_view, std::string&) const override { return false; }
    bool hasSample(std::string_view) const override { return false; }
    bool readSample(std::string_view, AudioClip&, std::string&) const override { return false; }
};
}  // namespace

TEST(sounds_need_nothing) {
    SoundLibrary library(std::make_unique<Silence>());
    Mixer mixer(48000);
    SoundSystem sounds(library, mixer);
    Ground g;
    Drive d(g.floor());
    d.spec.sounds.gears.push_back({500, "a", "b", -3, 3, -10, 0});
    d.spec.sounds.idle = "c";
    VehicleSound sound(sounds, d.spec, 7);
    sound.enter(d.v);
    for (int i = 0; i < 100; ++i) d.run(1.0f / 60, go(1)), sound.update(d.v, d.events, 1.0f / 60), sounds.update(1.0f / 60);
    sound.leave(d.v);
    sound.update(d.v, {}, 1.0f / 60);
    CHECK(true);
}

namespace {
struct OneLoop : SoundSource {
    bool readDecl(std::string_view, std::string_view, std::string& text) const override {
        return text = "{ edit = { parms = { minDistance = 1000; maxDistance = 5000; soundShaderFlags = \"SSF_LOOPING\"; } soundFiles = { num = 1; item[0] = \"a.wav\"; } } }", true;
    }
    bool hasSample(std::string_view) const override { return true; }
    bool readSample(std::string_view, AudioClip& c, std::string&) const override {
        c.channels = 1, c.sampleRate = 44100, c.frames = c.loopEnd = 128 * 400;
        return c.data.assign(400 * AudioClip::kBytesPerChannelBlock, 0), true;
    }
};
}  // namespace

TEST(what_slips_in_fits_and_starts_is_one_sound) {
    std::vector<SoundSystem::Life> lives;
    SoundLibrary library(std::make_unique<OneLoop>());
    Mixer mixer(48000);
    SoundSystem sounds(library, mixer);
    sounds.setWitness([&](const SoundSystem::Life& l) { lives.push_back(l); });
    Ground g;
    Drive d(g.floor(), {-3000, 0, 0});
    for (auto& s : d.spec.sounds.surfaces) s.skid = "skid";
    CHECK(d.spec.sounds.skidVolume.parse("{ min -10 max 0 left 0 right 1 { 0:0, 1:1 } }"));
    VehicleSound sound(sounds, d.spec, 7);
    sound.enter(d.v);
    int begun = 0;
    bool slipped = false;
    const auto step = [&](DriveInput in) {
        in.engine = true;
        d.step(in);
        float slip = 0;
        for (const Vehicle::Wheel& w : d.v.wheels())
            if (w.grounded) slip = std::max(slip, w.slip);
        const bool slips = slip > 60;
        begun += slips && !slipped, slipped = slips;
        sounds.setListener(d.v.middle(), 0, 0);
        sound.update(d.v, d.events, 1.0f / 60), sounds.update(1.0f / 60);
        d.events.clear();
    };
    for (int i = 0; i < 240; ++i) step(go(1));
    lives.clear(), begun = 0;
    for (int i = 0; i < 240; ++i) {
        DriveInput in = go(1);
        in.handbrake = i % 16 < 6;
        step(in);
    }
    for (int i = 0; i < 240; ++i) step(go(0));
    CHECK(begun > 3);
    CHECK(!lives.empty() && int(lives.size()) * 2 <= begun);
}

int main() { return check::runAll(); }
