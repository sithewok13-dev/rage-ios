// What only the levels for two have in them.
#include "engine/game/world/legend.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

TEST(a_clock_is_started_stopped_and_runs_out) {
    const std::string level = entity("world", "idWorldspawn", "") + entity("clock", "idTarget_BombTimer", "timerLength = 2000; failTarget = \"lost\";") + entity("lost", "idTarget_GameChallengeGameOver", "failure = true;") +
                              entity("none", "idTarget_BombTimer", "timerLength = -5;");
    Rig r;
    CHECK(r.load(level));
    const auto left = [](Rig& w) { return legendClock(w.world, *w.world.find("clock")); };
    r.steps(200), r.take();
    CHECK(left(r) == 0 && r.count(Type::Signal, "legend over") == 0);
    r.world.activateByName("clock", kNoEntity), r.world.activateByName("none", kNoEntity);
    r.steps(60);
    CHECK(left(r) > 0.9 && left(r) < 1.1 && legendClock(r.world, *r.world.find("none")) == 0);
    r.world.activateByName("clock", kNoEntity);
    r.steps(200), r.take();
    CHECK(left(r) == 0 && r.count(Type::Signal, "legend over") == 0);
    r.world.activateByName("clock", kNoEntity);
    r.steps(60);
    // It goes on where it was.
    const std::vector<uint8_t> bytes = r.world.saveState();
    Rig s;
    WorldOptions o;
    o.state = &bytes, o.resume = true;
    CHECK(s.load(level, o));
    CHECK(std::abs(left(s) - left(r)) < 0.1);
    s.steps(90), s.take();
    CHECK(s.count(Type::Signal, "legend over") == 1);
    s.steps(200), s.take();
    CHECK(s.count(Type::Signal, "legend over") == 0);
}

TEST(a_place_of_interest_is_switched_over_each_time) {
    Rig r;
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("place", "idInfoPointOfInterest", at(0, 0, 0))));
    r.steps(2);
    CHECK(!legendPlaceOn(*r.world.find("place")) && !legendPlaceOn(*r.world.find("world")));
    for (const bool on : {true, false, true}) {
        r.world.activateByName("place", kNoEntity);
        r.steps(2);
        CHECK(legendPlaceOn(*r.world.find("place")) == on);
    }
}

TEST(a_box_of_ammunition_gives_what_is_in_it_once) {
    Rig r;
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("box", "idLoot_ItemCase", at(0, 0, 0) + kBox + "caseContents = { num = 2; item[0] = { itemDecl = \"ammo/a\"; count = 7; } item[1] = { itemDecl = \"ammo/b\"; } }")));
    r.steps(2);
    Entity& box = *r.world.find("box");
    CHECK(r.world.promptOf(box));
    for (int i = 0; i < 2; ++i) r.world.use(box.id, r.world.player()), r.steps(2);
    r.take();
    CHECK(r.count(Type::ItemGiven) == 2 && !r.world.promptOf(box));
}
