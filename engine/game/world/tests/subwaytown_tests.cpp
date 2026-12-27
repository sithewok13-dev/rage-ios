// The lift, the doors and the guards of Subway Town.
#include "engine/game/world/entities.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

const char* const kMap = "game/wasteland2/subway_town";
const char* const kJob = "jobs/wasteland2/subwaytown/hidden/elevator";

std::string lever(const char* name, const char* more = "") {
    return entity(name, "idMover", std::string("scriptObject = { type = \"garage_switch\"; liftUpperClip = \"clip\"; liftUpperTrig = \"lift_trigger_upper\"; daLift = \"lift\"; myUpDownState = \"0\"; } ") + more);
}
std::string garage() {
    return entity("platform", "idMover", at(0, 0, -200)) + entity("plate1", "idMover", at(50, 0, 0)) + entity("plate2", "idMover", at(-50, 0, 0)) + entity("clip", "idDynamicEntity", "hide = true;") +
           entity("lift", "idInfo", "scriptObject = { type = \"garage_lift\"; updownState = \"-1\"; floorPlate_1 = \"plate1\"; floorPlate_2 = \"plate2\"; elevator = \"platform\"; pClip = \"clip\"; pTrigger = \"lift_trigger_upper\"; }") +
           entity("on_lift_trigger", "idTrigger", "triggerOnce = false; call = \"onLiftTrigger\";") + entity("lift_trigger_lower", "idTrigger", "triggerOnce = false; call = \"liftTrigger_lower\";") +
           entity("lift_trigger_upper", "idTrigger", "triggerOnce = false; call = \"liftTrigger_upper\";") + lever("garage_switch_main", "spawnPosition = { x = 60; z = -160; }") + lever("garage_switch_up", "spawnPosition = { x = 10; z = 60; }");
}

struct TownRig : Rig {
    float z(const char* name) { return world.find(name)->origin.z; }
    float x(const char* name) { return world.find(name)->origin.x; }
    const char* prompt(const char* name) { return world.promptOf(*world.find(name)); }
    bool near(float a, float b) { return std::fabs(a - b) < 0.1f; }
    void set(const char* name) { world.activateByName(name, world.player()); }
};

}  // namespace

TEST(the_lift_comes_and_goes) {
    TownRig r;
    CHECK(r.load(garage(), {}, kMap));
    r.world.spawnPlayer();
    r.put(0, 200);
    CHECK(!r.prompt("garage_switch_up"));  // not for strangers
    CHECK(r.world.passages().size() == 2 && r.world.passages()[0].a.z == -200 && r.world.passages()[0].b.z == 12);  // one for each switch
    CHECK(r.world.passages()[0].floor == r.world.find("platform")->id && r.world.passages()[0].lever == r.world.find("garage_switch_main")->id && r.world.passages()[1].lever == r.world.find("garage_switch_up")->id);
    r.world.applyJob(kJob, JobState::Accepted), r.world.applyJob(kJob, JobState::Completed);
    CHECK(r.prompt("garage_switch_up"));
    r.world.use(r.world.find("garage_switch_up")->id, r.world.player());
    r.steps(30);
    CHECK(!r.prompt("garage_switch_up") && !r.prompt("garage_switch_main") && !r.world.find("clip")->hidden);
    r.steps(60);
    CHECK(r.near(r.x("plate1"), 146) && r.near(r.x("plate2"), -146) && r.near(r.z("plate1"), -4) && r.z("platform") < -190);
    r.steps(360);
    CHECK(r.near(r.z("platform"), 12) && r.world.find("clip")->hidden && r.prompt("garage_switch_main"));
    // On it, and off above: it goes down by itself.
    r.set("on_lift_trigger");
    r.steps(2);
    CHECK(!r.world.find("on_lift_trigger")->activatable && r.world.find("lift_trigger_upper")->activatable);
    r.set("lift_trigger_upper");
    r.steps(60 * 7);
    CHECK(r.near(r.z("platform"), -200) && r.near(r.x("plate1"), 50) && r.near(r.x("plate2"), -50) && r.near(r.z("plate2"), 0));
    CHECK(r.prompt("garage_switch_up"));
}

// The cage has a roof, and the hall a ceiling.
TEST(the_lift_does_not_come_up_under_the_player) {
    TownRig r;
    CHECK(r.load(garage(), {}, kMap));
    r.world.spawnPlayer();
    r.world.applyJob(kJob, JobState::Accepted), r.world.applyJob(kJob, JobState::Completed);
    r.put(0, 200);
    CHECK(r.prompt("garage_switch_up"));
    r.world.use(r.world.find("garage_switch_up")->id, r.world.player());
    r.steps(30);
    r.put(60, 0);  // back again
    r.take();
    r.steps(600);
    r.take();
    CHECK(r.near(r.z("platform"), -200) && r.count(Type::Signal, "shove towards") > 2 && r.world.find("clip")->hidden);
    r.put(0, 200);
    r.steps(330);
    CHECK(r.near(r.z("platform"), 12) && r.world.find("clip")->hidden);
}

// Whoever waits down in the shaft, on the platform, is in nobody's way.
TEST(the_lift_takes_who_waits_on_it) {
    TownRig r;
    CHECK(r.load(garage(), {}, kMap));
    r.world.spawnPlayer();
    r.world.applyJob(kJob, JobState::Accepted), r.world.applyJob(kJob, JobState::Completed);
    r.put(-20, 40, -198);
    r.world.use(r.world.find("garage_switch_up")->id, r.world.player());
    r.take();
    r.steps(420);
    r.take();
    CHECK(r.near(r.z("platform"), 12) && r.count(Type::Signal, "shove towards") == 0 && r.count(Type::Teleported) == 0);
}

// Saved by an earlier version, on the ceiling of the hall.
TEST(who_was_carried_onto_the_ceiling_comes_back) {
    for (const float z : {166.0f, 0.0f}) {
        TownRig r;
        const std::string level = garage() + entity("arrivals", "idPlayerStart", at(200, 0, 10));
        CHECK(r.load(level, {}, kMap));
        r.world.spawnPlayer();
        r.put(-300, 300, z);
        r.steps(2);
        const std::vector<uint8_t> state = r.world.saveState();
        WorldOptions o;
        o.state = &state, o.resume = true;
        CHECK(r.load(level, o, kMap) && r.world.stateProblem().empty());
        r.steps(5);
        CHECK(r.near(r.world.get(r.world.player())->origin.x, z > 0 ? 200 : -300));
    }
}

TEST(the_lift_does_not_come_up_under_anybody) {
    for (const bool below : {false, true}) {
        TownRig r;
        CHECK(r.load(garage(), {}, kMap));
        const EntityId me = r.world.spawnPlayer();
        r.world.setTransform(r.world.find("lift_trigger_upper")->id, {110, 0, 80}, Axis());
        r.world.applyJob(kJob, JobState::Accepted), r.world.applyJob(kJob, JobState::Completed);
        r.world.setTransform(me, {-20, 40, below ? -198.f : 0.f}, Axis());
        r.take();
        r.world.use(r.world.find("garage_switch_up")->id, me);
        r.steps(30);
        const Vec3 at = r.world.get(me)->origin;
        CHECK(below ? r.near(at.x, -20) : r.near(at.x, 130) && r.near(at.y, 0) && r.near(at.z, 0));
        r.take();
        CHECK(r.count(Type::Teleported) == (below ? 0 : 1));
    }
}

TEST(the_lift_waits_for_who_arrives) {
    TownRig r;
    CHECK(r.load(garage(), {}, kMap));
    r.world.spawnPlayer();
    r.set("lift");
    r.steps(90);
    CHECK(r.near(r.z("platform"), 12) && r.near(r.x("plate1"), 146));
}

TEST(a_door_shuts_and_another_flies_open) {
    TownRig r;
    CHECK(r.load(entity("whisper_door_anchor", "idMover", "") + entity("whisper_door", "idMover", "bindInfo = { bindParent = \"whisper_door_anchor\"; } scriptObject = { type = \"whisperDoor\"; hasClosed = \"0\"; }") +
                 entity("whisper_door_kick_anchor", "idMover", "") + entity("kick", "idTarget_Count", "call = \"whisperDoor_kick\";"), {}, kMap));
    r.world.spawnPlayer();
    CHECK(r.prompt("whisper_door"));
    r.world.use(r.world.find("whisper_door")->id, r.world.player());
    r.set("kick");
    r.steps(30);
    CHECK(!r.prompt("whisper_door"));
    CHECK(r.near(r.world.find("whisper_door_anchor")->axis.x.y, -0.5f));
    CHECK(r.near(r.world.find("whisper_door_kick_anchor")->axis.x.y, -0.985f));
}

TEST(a_guard_warns_and_forgets) {
    TownRig r;
    CHECK(r.load(entity("guard", "idAI2", at(1000, 0, 0) + "health = 50; scriptObject = { type = \"enforcerObject\"; }"), {}, kMap));
    const EntityId me = r.world.spawnPlayer();
    const auto go = [&](float x, int steps) { return r.world.setTransform(me, {x, 0, 0}, Axis()), r.steps(steps), r.take(), r.count(Type::Signal, "voice"); };
    CHECK(go(0, 30) == 0);
    CHECK(go(600, 30) == 0);
    CHECK(go(800, 30) == 1);
    CHECK(go(970, 30) == 1);
    CHECK(go(800, 300) == 0);
    CHECK(go(0, 30) == 0);
    CHECK(go(800, 30) == 1);
}
