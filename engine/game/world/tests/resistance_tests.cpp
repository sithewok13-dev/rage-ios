// The captain's errands: talks in turns, the drive from the Ark, and scripts of which only a part is run.
#include "engine/game/world/script_machine.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

const char* const kRescue = "jobs/wasteland1/wellspring/rescuetheresistanceleader";
const char* const kDrive = "jobs/wasteland1/wellspring/recoverlostidentificationdrive";
const char* const kTown = "game/wasteland1/wellspring";
const std::string kLevel = entity("ai_settlers_wellspring_marshall_1", "idAI2", at(0, 0, 0)) + entity("ai_settlers_wellspring_elizabeth_downstairs", "idAI2", at(100, 0, 0)) +
                           entity("volume_default_player_near_bottom_interaction", "idVolume", at(0, 300, 0) + kBox) +
                           entity("target_jobs_setstate_rescuecomplete", "idTarget_Job", std::string("jobDecl = \"") + kRescue + "\"; action = \"TARGETJOB_COMPLETED\";") +
                           entity("after", "idTarget_Count", "call = \"afterRescueMarshallTrigger\";");

// Does what whoever moves the people does; gives all that was said.
struct Host {
    Rig& r;
    std::vector<std::string> said;
    EntityId speaks = kNoEntity;
    int left = 0;

    void run(double seconds) {
        for (int n = int(seconds * kTicksPerSecond); n > 0; --n) {
            r.world.step();
            for (const Event& e : r.world.takeEvents())
                if (e.type == Type::Signal && e.text == "script action_PlayVoiceOver") {
                    CHECK(speaks == kNoEntity);  // not both at once
                    said.push_back(e.text2.substr(0, e.text2.find('|'))), speaks = e.entity, left = 120;
                    r.world.get(speaks)->actor->order = Actor::Order::Taken;
                }
            if (speaks != kNoEntity && --left == 0) r.world.get(speaks)->actor->order = Actor::Order::None, speaks = kNoEntity;
        }
    }
};

void jobs(Rig& r) {
    for (const char* job : {kRescue, kDrive}) r.files[std::string("job/") + job] = "{ edit = { } }";
}

}  // namespace

TEST(two_talk_in_turns_while_the_player_stands_by) {
    Rig r;
    jobs(r);
    CHECK(r.load(kLevel, {}, kTown));
    r.world.spawnPlayer();
    Host h{r, {}, kNoEntity, 0};
    r.world.activateByName("after", r.world.player());
    h.run(3);
    CHECK(h.said.empty());  // he is far off
    const auto waits = [&] {
        const char* const name = r.world.find("after")->script->waits();
        return name && std::string(name) == "ai_settlers_wellspring_marshall_1";
    };
    CHECK(waits());
    r.put(0, 300);
    h.run(1);
    CHECK(!waits());
    CHECK(h.said.size() == 1 && r.world.jobs().state(kRescue) != JobState::Completed);
    h.run(1.6);
    CHECK(r.world.jobs().state(kRescue) == JobState::Completed);
    r.put(3000, 0);
    h.run(5);
    CHECK(h.said.size() == 1);
    r.put(200, 0);  // near the captain is as good
    h.run(5);
    CHECK(h.said.size() == 2 && h.said[1].find("elizabeth") != std::string::npos);
    CHECK(!r.world.find("ai_settlers_wellspring_marshall_1")->actor->scripted && !r.world.find("ai_settlers_wellspring_elizabeth_downstairs")->actor->scripted);
    h.run(5);
    CHECK(h.said.size() == 2);  // until he has the next job
    r.world.jobs().setState(kDrive, JobState::Accepted, "wellspring");
    h.run(5);
    CHECK(h.said.size() == 3);
}

TEST(a_talk_goes_on_after_loading) {
    Rig r;
    jobs(r);
    CHECK(r.load(kLevel, {}, kTown));
    r.world.spawnPlayer();
    r.put(0, 300);
    r.world.activateByName("after", r.world.player());
    Host first{r, {}, kNoEntity, 0};
    first.run(1);
    CHECK(first.said.size() == 1);
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(kLevel, o, kTown) && r.world.stateProblem().empty());
    Host second{r, {}, kNoEntity, 0};
    second.run(8);
    CHECK(second.said.size() == 2 && second.said[0] == first.said[0]);
}

TEST(what_he_said_by_himself_is_not_said_again) {
    Rig r;
    jobs(r);
    CHECK(r.load(kLevel, {}, kTown));
    r.world.jobs().setState(kRescue, JobState::Completed, "wellspring");
    r.world.spawnPlayer();
    r.put(0, 300);
    r.world.activateByName("after", r.world.player());
    Host h{r, {}, kNoEntity, 0};
    h.run(1.8f);
    CHECK(h.said.empty());  // she thinks about it first
    h.run(2.2f);
    CHECK(h.said.size() == 1 && h.said[0].find("elizabeth") != std::string::npos);
}

TEST(whoever_never_heard_of_the_next_errand_hears_of_it) {
    for (const bool heard : {false, true}) {
        Rig r;
        jobs(r);
        r.files["job/jobs/wasteland1/wellspring/hidden/canretrievedata"] = "{ edit = { } }";
        std::string level = kLevel;
        level.replace(level.find("afterRescueMarshallTrigger"), 26, "afterRecoverIdDrive");
        CHECK(r.load(level, {}, kTown));
        r.world.spawnPlayer();
        r.world.jobs().setState(kDrive, JobState::Completed, "wellspring");
        if (heard) r.world.jobs().setState("jobs/wasteland1/wellspring/hidden/canretrievedata", JobState::Accepted, "wellspring");
        const std::vector<uint8_t> state = r.world.saveState();
        WorldOptions o;
        o.state = &state, o.resume = true;
        CHECK(r.load(level, o, kTown));
        r.world.jobs().setState(kDrive, JobState::Completed, "wellspring");
        Host h{r, {}, kNoEntity, 0};
        r.put(0, 300);
        h.run(4);
        CHECK(h.said.empty() == heard);
    }
}

TEST(who_gets_to_the_captain_past_the_trigger_hears_of_the_next_errand_too) {
    Rig r;
    jobs(r);
    r.files["job/jobs/wasteland1/wellspring/hidden/canretrievedata"] = "{ edit = { } }";
    std::string level = kLevel;
    level.replace(level.find("afterRescueMarshallTrigger"), 26, "afterRecoverIdDrive");
    CHECK(r.load(level, {}, kTown));
    r.world.spawnPlayer();
    r.put(0, 300);
    Host h{r, {}, kNoEntity, 0};
    r.world.applyJob(kDrive, JobState::ReadyToTurnIn);
    h.run(3);
    CHECK(h.said.empty());
    r.world.applyJob(kDrive, JobState::Completed);
    h.run(4);
    CHECK(!h.said.empty() && h.said[0].find("research/triggered_01") != std::string::npos);
}

TEST(a_talk_without_people_or_a_place_does_no_harm) {
    Rig r;
    jobs(r);
    CHECK(r.load(entity("after", "idTarget_Count", "call = \"afterRecoverIdDrive\";"), {}, kTown));
    r.world.spawnPlayer();
    r.world.activateByName("after", r.world.player());
    r.steps(1200);
}

// Handed in without the talk, and also in a save that is past that: what the talk leads to comes all the same, once.
TEST(what_a_talk_leads_to_is_not_missed) {
    const char* const kData = "jobs/wasteland1/wellspring/retrieveresearchdata";
    const std::string level = kLevel + entity("drive", "idTarget_Count", "call = \"afterRecoverIdDrive\";") +
                              entity("target_jobs_setstate_canretrievedata", "idTarget_Job", "jobDecl = \"jobs/wasteland1/wellspring/hidden/canretrievedata\"; action = \"TARGETJOB_COMPLETED\";");
    const std::string whole = level + entity("target_jobs_setstate_recoveriddrivecomplete", "idTarget_Job", std::string("jobDecl = \"") + kDrive + "\"; action = \"TARGETJOB_COMPLETED\";");
    for (const int kind : {0, 1, 2, 3}) {
        Rig r;
        jobs(r);
        for (const char* job : {kData, "jobs/wasteland1/wellspring/hidden/canretrievedata"}) r.files[std::string("job/") + job] = "{ edit = { } }";
        if (kind) r.world.jobs().setState(kDrive, JobState::Completed, "wellspring");
        if (kind == 2) r.world.jobs().setState(kData, JobState::Accepted, "wellspring");
        CHECK(r.load(whole, {}, kTown));
        if (kind == 3) {  // a save from before anybody took care of this
            const std::vector<uint8_t> state = r.world.saveState();
            WorldOptions o;
            o.state = &state, o.resume = true;
            CHECK(r.load(whole, o, kTown) && r.world.stateProblem().empty());
        }
        r.world.spawnPlayer();
        r.put(0, 300);
        Host h{r, {}, kNoEntity, 0};
        h.run(2);
        if (!kind) CHECK(h.said.empty());
        r.world.activateByName("target_jobs_setstate_recoveriddrivecomplete", r.world.player());
        h.run(30);
        CHECK(h.said.size() == (kind == 2 ? 0u : 7u));
        CHECK((r.world.jobs().state("jobs/wasteland1/wellspring/hidden/canretrievedata") == JobState::Completed) == (kind != 2));
    }
}

TEST(the_button_in_the_ark_gives_the_drive_once) {
    Rig r;
    CHECK(r.load(entity("func_mover_iddrive_button", "idMover", "scriptObject = { type = \"id_drive_eject\"; }") + entity("func_mover_id_drive", "idMover", at(-23131, 13749, -271)) +
                     entity("cinem_target_relay_drone", "idTarget_Count", "call = \"drones\";"),
                 {}, "game/wasteland1/wasteland1"));
    r.world.spawnPlayer();
    const EntityId button = r.world.find("func_mover_iddrive_button")->id;
    CHECK(r.world.promptOf(*r.world.get(button)));
    r.world.use(button, r.world.player()), r.world.use(button, r.world.player());
    CHECK(!r.world.promptOf(*r.world.get(button)));
    r.steps(180);
    r.take();
    CHECK(r.count(Type::ItemGiven, "inventory/jobitems/id_drive") == 1 && r.count(Type::ScriptCall, "drones") == 1);
    CHECK(r.world.find("func_mover_id_drive")->hidden);
}

TEST(only_the_named_part_of_a_script_is_run) {
    Rig r;
    const std::string script = "float ran; object box { void init(); }; void box::init() { ran = ran + 1; } void go( entity a, entity b ) { ran = ran + 10; } void other( entity a, entity b ) { ran = ran + 100; }\n"
                               "void main() { ran = ran + 1000; }";
    CHECK(useLevelScript(r.world, script, {"GO"}) != nullptr);
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("crate", "idDynamicEntity", "scriptObject = { type = \"box\"; }") + entity("one", "idTarget_Count", "call = \"go\";") + entity("two", "idTarget_Count", "call = \"other\";")));
    r.world.spawnPlayer();
    r.world.activateByName("one", r.world.player()), r.world.activateByName("two", r.world.player());
    r.steps(5);
    CHECK(scriptGlobal(r.world, "ran").number == 10);
    const std::vector<std::string> spring = levelScriptParts("game/wasteland1/wellspring");
    CHECK(spring.size() > 1 && spring[0] == "resistanceOpen");
    CHECK(runsLevelScript("game/wasteland2/wasteland2") && levelScriptParts("game/wasteland2/wasteland2").empty());
    CHECK(!runsLevelScript("game/wasteland1/deadcity2") && levelScriptParts("game/wasteland1/deadcity2").size() > levelScriptParts("game/wasteland1/deadcity1").size() && !levelScriptParts("game/wasteland1/deadcity1").empty());
}

TEST(a_camera_on_board_is_turned_on_and_off_and_kept) {
    const std::string level = entity("camera", "idRotatableCamera", at(0, 0, 50));
    Rig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    const auto told = [&] {
        r.take();
        for (size_t i = r.seen.size(); i-- > 0;)
            if (r.seen[i].text == "ride camera") return int(r.seen[i].value);
        return -1;
    };
    r.world.activateByName("camera", r.world.player());
    r.steps(1);
    CHECK(told() == 1);
    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(r.load(level, o));
    r.steps(1);
    CHECK(told() == 1);
    r.world.activateByName("camera", r.world.player());
    r.steps(1);
    CHECK(told() == 0);
    // The ride may end with leaving the level. Whoever comes back later is not on board.
    o.resume = false;
    CHECK(r.load(level, o));
    r.world.spawnPlayer();
    r.steps(1);
    CHECK(told() != 1);
}
