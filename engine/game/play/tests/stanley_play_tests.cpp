// A delivery against the clock, in a made-up level with two mailboxes; see stanley_part.cpp.
#include "engine/game/play/tests/rig.h"
#include "engine/game/play/part.h"
#include "engine/game/story/story.h"
#include "engine/game/town/screen.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const char* const kJob = "jobs/post";
const char* const kRounds = "ammo/vehicle/m";

std::string layered(const std::string& name, const std::string& cls, const std::string& edit) {
    return "entity {\nlayers { \"lay/post\" }\n" + entity(name, cls, edit).substr(9);
}

struct Post : Rig {
    explicit Post(int runTime = 60000) {
        assets.solids.build(boxes({{{-20000, -20000, -50}, {20000, 20000, 0}}}));
        files[std::string("job/") + kJob] =
            "{ edit = { completion = { num = 2; item[0] = { completion = \"JOBCOMPLETE_GAMESTATEINT\"; gameStateIntDecl = \"state/a\"; }"
            " item[1] = { completion = \"JOBCOMPLETE_GAMESTATEINT\"; gameStateIntDecl = \"state/b\"; } }"
            " readyRewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBCOMPLETION\"; jobDecl = \"" + std::string(kJob) + "\"; } }"
            " jobAutoTransitionInfo = { acceptSpawnInfo = { spawnSpot = \"depot\"; mapName = \"game/test\"; layerList = { num = 1; item[0] = \"lay/post\"; } } } } }";
        files["entitydef/vehicle/post"] = "{ edit = { health = 1000; startingInventory = { num = 1; item[0] = { inventoryDecl = \"" + std::string(kRounds) + "\"; count = 20; } } } }";
        files[std::string("ammo/") + kRounds] = "{ edit = { maxInventoryCount = 100; } }";
        auto car = std::make_shared<GameAssets::Car>();
        car->spec.entityDef = "vehicle/post";
        for (const Vec3 hub : {Vec3{40, 35, 19}, {40, -35, 19}, {-33, 35, 19}, {-33, -35, 19}}) {
            WheelSpec w;
            w.joint = "wheel", w.hub = hub, w.radius = 19, w.steering = hub.x > 0 ? 1.0f : 0.0f;
            car->spec.wheels.push_back(w);
        }
        assets.borrowed["vehicle/post"] = car;
        const auto box = [](const char* name, int x, const char* state) {
            return layered(name, "idProp_GameStateInt", at(x, 0, 0) + "gameStateInt = \"" + state + "\"; clipModelInfo = { size = { x = 500; y = 500; z = 400; } }");
        };
        level = entity("depot", "idPlayerStart", at(-600, 0, 10)) + layered("post", "idVehicleEncounter_StanleyExpress", at(-600, 0, 0) + "stanleyExpressJob = \"" + kJob + "\"; missionVehicle = \"vehicle/post\"; runTime = " + std::to_string(runTime) + ";") +
                box("far", 3000, "state/b") + box("near", 1500, "state/a");
        story = std::make_unique<Story>(*assets.decls);
        story->newGame("game/test", "start");
        CHECK(enter());
        game->give(kRounds, 3);
        game->world().applyJob(kJob, JobState::Accepted);
        for (int i = 0; i < 300 && !story->leaving(); ++i) run(1 / 60.0);
        CHECK(story->leaving());
        move();
    }
    bool enter() {
        GameOptions o;
        o.story = story.get();
        return start(level, o);
    }
    void move() {
        game->store();
        story->leave(game->world());
        CHECK(enter());
        run(0.1);
    }
    // As after a save and a new start of the program.
    void reload() {
        game->store();
        const std::vector<uint8_t> bytes = story->save(game->world());
        story = std::make_unique<Story>(*assets.decls);
        CHECK(story->load(bytes, error));
        CHECK(enter());
        run(0.1);
    }
    void press(const char* id) {
        CHECK(game->screen());
        if (!game->screen()) return;
        game->screen()->page({874, 402});
        game->screen()->press(id);
        run(0.1);
    }
    JobState job() const { return story->jobs().state(kJob); }
    // Straight on to where the mailboxes are.
    void drive(double seconds) {
        GameInput in;
        in.forward = 1;
        run(seconds, in);
    }
    std::string level;
    std::unique_ptr<Story> story;
};

}  // namespace

TEST(a_delivery_is_driven_against_the_clock) {
    Post r;
    CHECK(r.story->trip() && r.game->driving() && r.game->inventory().count(kRounds) == 20);
    // Nothing moves before he says so.
    const Vec3 from = r.game->playerFeet();
    r.drive(1);
    CHECK(length(r.game->playerFeet() - from) < 20);
    r.press("yes");
    r.run(3.2);
    CHECK(!r.game->screen() && r.logged("stanley: off") == 1);
    for (int i = 0; i < 200 && r.logged("state/a") == 0; ++i) r.drive(0.1);
    CHECK(r.logged("state/a") == 1 && r.logged("state/b") == 0 && r.job() == JobState::Accepted);
    r.reload();
    CHECK(r.game->driving() && !r.game->screen() && r.story->gameState("state/a") == 1 && r.game->playerFeet().x > 1000);
    for (int i = 0; i < 200 && r.logged("state/b") == 0; ++i) r.drive(0.1);
    r.run(0.5);
    CHECK(r.job() == JobState::Completed && r.logged("stanley: done") == 1 && !r.story->leaving());
    r.run(4.5);
    CHECK(r.story->leaving());
    // The rounds stay in the vehicle.
    CHECK(r.game->inventory().count(kRounds) == 3);
}

// Saved while he is still asked, or while it counts down, it begins where it should.
TEST(a_delivery_saved_before_it_begins_begins_again) {
    for (const bool counts : {false, true}) {
        Post r;
        const Vec3 from = r.game->playerFeet();
        if (counts) r.press("yes"), r.run(1);
        r.reload();
        CHECK(r.game->driving() && length(r.game->playerFeet() - from) < 20 && r.game->inventory().count(kRounds) == 20);
        r.press("yes");
        r.run(3.2);
        CHECK(!r.game->screen());
        for (int i = 0; i < 200 && r.job() != JobState::Completed; ++i) r.drive(0.1);
        r.run(5);
        CHECK(r.job() == JobState::Completed && r.story->leaving() && r.game->inventory().count(kRounds) == 3);
    }
}

// Up on the road over an edge the other mailbox is near, but only for whoever leaps.
TEST(a_delivery_over_a_jump_says_so) {
    const auto text = [](Post& r) {
        std::string out;
        if (r.game->screen())
            for (const Widget& w : r.game->screen()->page({874, 402}).widgets)
                if (w.id == "text") out = w.text;
        return out;
    };
    Post r;
    CHECK(text(r).find("jump") == std::string::npos);
    r.assets.roads.build({{"up", {{{0, 0, 0}, 300}, {{1500, 0, 0}, 300}}}, {"round", {{{0, 0, 0}, 300}, {{0, 9000, 0}, 300}, {{3000, 9000, 0}, 300}, {{3000, 0, 0}, 300}}}});
    r.reload();
    CHECK(text(r).find("jump") == std::string::npos);
    r.assets.roads.add({"leap", {{{1500, 0, 0}}, {{2000, 0, 0}}, {{3000, 0, 0}}}, false, 0, true});
    r.reload();
    CHECK(text(r).find("The arrow leads over a jump. Drive fast there.") != std::string::npos);
}

TEST(a_delivery_that_is_late_can_be_tried_again_or_left) {
    Post r(2000);
    r.press("yes");
    r.run(5.5);
    CHECK(r.game->screen() && r.logged("stanley: lost") == 1 && r.job() == JobState::Accepted);
    r.reload();
    CHECK(r.game->screen());
    r.press("yes");
    r.run(3.2);
    CHECK(!r.game->screen() && r.logged("stanley: off") == 2);
    r.run(2.5);
    r.press("no");
    r.run(0.5);
    CHECK(r.job() == JobState::Failed && r.story->leaving() && r.game->inventory().count(kRounds) == 3);
}
