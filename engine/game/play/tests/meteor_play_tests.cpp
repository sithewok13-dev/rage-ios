// Meteors to be collected, in a made-up level; see meteor_part.cpp.
#include <algorithm>

#include "engine/game/play/tests/rig.h"
#include "engine/game/play/part.h"
#include "engine/game/story/story.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const char* const kJob = "jobs/fall";

struct Sky : Rig {
    // `more` of the encounter itself; the meteors come down in a row along x, 1000 units apart.
    Sky(const char* cls, const char* list, int many, const std::string& more, const char* each = "") {
        assets.solids.build(boxes({{{-20000, -20000, -50}, {20000, 20000, 0}}}));
        files[std::string("job/") + kJob] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } readyRewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBCOMPLETION\"; jobDecl = \"" + std::string(kJob) + "\"; } } } }";
        files["entitydef/prop/vehicle/meteorite"] = "{ edit = { inventoryDecl = \"thing/crystal\"; fallingSound = \"rock/fall\"; landedSound = \"rock/hit\"; clipModelInfo = { size = { x = 240; } } } }";
        files["inventoryitem/thing/crystal"] = "{ edit = { maxInventoryCount = 99; } }";
        std::string points;
        level = entity("good", "idTarget_Job", "jobDecl = \"" + std::string(kJob) + "\"; action = \"TARGETJOB_READYTOTURNIN\";") + entity("bad", "idTarget_Job", "jobDecl = \"" + std::string(kJob) + "\"; action = \"TARGETJOB_FAILED\";");
        for (int i = 0; i < many; ++i) {
            level += entity("up" + std::to_string(i), "idInfo", at(1000 * (i + 1), 0, 6000));
            points += "item[" + std::to_string(i) + "] = { info = \"up" + std::to_string(i) + "\"; dropSpeed = 6000; " + each + " } ";
        }
        level += entity("sky", cls, "jobCompleted = \"good\"; jobFailed = \"bad\"; " + more + std::string(list) + " = { num = " + std::to_string(many) + "; " + points + "}");
        story = std::make_unique<Story>(*assets.decls);
        story->newGame("game/test", "start");
        GameOptions o;
        o.story = story.get();
        CHECK(start(level, o));
        run(0.1);
    }
    void begin() {
        game->world().applyJob(kJob, JobState::Accepted);
        game->world().activateByName("sky", game->world().player());
        run(0.1);
    }
    void stand(float x) { game->placePlayer({x, 0, 0}, 0), run(0.1); }
    int crystals() { return game->inventory().count("thing/crystal"); }
    JobState job() const { return story->jobs().state(kJob); }
    std::string level;
    std::unique_ptr<Story> story;
};

}  // namespace

TEST(meteors_in_a_row_are_collected_before_the_time_is_up) {
    Sky r("idVehicleMeteorRunEncounter", "checkpoints", 2, "totalTime = 3; ", "time = 2;");
    // Without the job nothing falls.
    r.game->world().activateByName("sky", r.game->world().player());
    r.run(0.1);
    CHECK(!r.game->part("meteors")->busy());
    r.begin();
    CHECK(r.game->part("meteors")->busy() && !r.game->calm() && r.game->canLeave());  // it starts over then
    Vec3 to;
    CHECK(r.game->part("meteors")->goal(*r.game, to) && std::fabs(to.x - 1000) < 1);
    r.stand(1000);
    CHECK(r.crystals() == 0);  // it is in the air for a second
    r.run(1.2);
    CHECK(r.crystals() == 1 && r.game->part("meteors")->goal(*r.game, to) && std::fabs(to.x - 2000) < 1);
    // Longer than the three seconds from the beginning, as each brings some.
    r.run(2);
    CHECK(r.game->part("meteors")->busy() && r.job() == JobState::Accepted);
    r.stand(2000);
    CHECK(r.crystals() == 2 && r.job() == JobState::Completed && !r.game->part("meteors")->busy());
}

TEST(meteors_that_are_left_lying_or_left_behind_lose_the_job) {
    Sky r("idVehicleMeteorRunEncounter", "checkpoints", 2, "totalTime = 2; ");
    r.begin();
    r.run(2.2);
    CHECK(r.job() == JobState::Failed && !r.game->part("meteors")->busy());
    // Once more, and away through a trigger with the same target.
    r.begin();
    CHECK(r.job() == JobState::Accepted);
    r.run(1.2);
    r.game->world().activateByName("sky", r.game->world().player());
    r.run(0.1);
    CHECK(r.job() == JobState::Failed);
}

TEST(one_of_a_shower_of_meteors_is_enough) {
    Sky r("idVehicleMeteorShowerEncounter", "meteorInfo", 3, "");
    r.begin();
    r.run(1.5);
    Vec3 to;
    CHECK(r.game->part("meteors")->goal(*r.game, to));
    r.stand(to.x);
    CHECK(r.crystals() == 1 && r.job() == JobState::Accepted);
    r.game->placePlayer({-19500, 0, 0}, 0);
    r.run(0.2);
    CHECK(r.job() == JobState::Completed);
}

TEST(a_meteor_is_no_longer_heard_falling_once_it_lies_or_all_is_over) {
    Sky r("idVehicleMeteorRunEncounter", "checkpoints", 2, "totalTime = 9; ", "dropTime = 1;");
    std::vector<uint64_t> falls;  // owners of what goes on and on
    int hits = 0;
    const auto listen = [&] {
        for (const SoundCue& c : r.game->takeSounds()) {
            if (c.sound == "rock/fall") CHECK(c.owner != 0), falls.push_back(c.owner);
            else if (c.kind != SoundCue::Kind::Play) falls.erase(std::remove(falls.begin(), falls.end(), c.owner), falls.end());
            else hits += c.sound == "rock/hit";
        }
    };
    r.begin(), r.run(1.2), listen();
    CHECK(falls.size() == 2 && hits == 0);
    r.run(1), listen();
    CHECK(falls.empty() && hits == 2);
    // Away from them while they fall.
    r.game->world().activateByName("sky", r.game->world().player());
    r.run(0.1), r.begin(), r.run(1.2), listen();
    CHECK(falls.size() == 2);
    r.game->world().activateByName("sky", r.game->world().player());
    r.run(0.1), listen();
    CHECK(r.job() == JobState::Failed && falls.empty() && hits == 2);
}
