#include "engine/game/play/tests/rig.h"
#include "engine/game/play/talk.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

TEST(a_clan_speaks_one_at_a_time) {
    Talk t;
    CHECK(t.free("gang", "a", 0, 1));
    t.said("gang", "a", 0, 2, 5, 1);
    CHECK(!t.free("gang", "b", 1, 1));  // somebody speaks
    CHECK(t.free("gang", "b", 1, 2));   // this matters more
    CHECK(t.free("others", "b", 1, 1));
    CHECK(t.free("gang", "b", 2.1, 1));
    CHECK(!t.free("gang", "a", 4, 3));  // that again already
    CHECK(t.free("gang", "a", 5, 1));
    t.ask(EntityId(7), "yes", 3);
    CHECK(!t.answer(EntityId(7), "gang", 2) && !t.answer(EntityId(8), "gang", 3));
    CHECK(std::string(t.answer(EntityId(7), "gang", 3.1)) == "yes");
    CHECK(!t.answer(EntityId(7), "gang", 3.2));
    t.ask(EntityId(7), "yes", 3), t.said("gang", "c", 3, 2, 0, 1);
    CHECK(!t.answer(EntityId(7), "gang", 4) && t.answer(EntityId(7), "gang", 5.1));  // when it is quiet
    t.ask(EntityId(7), "yes", 3);
    CHECK(!t.answer(EntityId(7), "gang", 60));  // too late
}

namespace {
const char* kVoices =
    "{ edit = { squadEnemyTracking = { enemyOnLeft = { shader = \"left\"; interval = 5000; } enemyOnRight = { shader = \"right\"; interval = 5000; }"
    " enemyBehind = { shader = \"behind\"; interval = 5000; } enemyOverHere = { shader = \"here\"; interval = 5000; } }"
    " squadOrders = { orderCoveringFire = { shader = \"cover me\"; interval = 30000; } } squadResponses = { respondCovering = { shader = \"covering\"; } }"
    " individualActions = { reloading = { shader = \"alone\"; } } misc = { memberKilled = { shader = \"he is dead\"; dontPlayIfGroupDead = false; } }"
    " painAndDeath = { pain = { shader = \"ow\"; controller = \"VC_SELF\"; interval = 250; intervalMax = 1000; } } } }";

std::string guy(const std::string& name, int x, int y, const std::string& more) { return entity(name, "idAI2", at(x, y, 0) + facing(-1, 0) + more); }
std::string voiced(const std::string& name, int x, int y) { return guy(name, x, y, carries("weapon/pistol") + "health = 100; aiEditable = { behaviors = { declBehaviorVo = \"gang\"; } }"); }
}  // namespace

TEST(bandits_call_out_and_answer) {
    for (const bool two : {false, true}) {
        Rig r;
        r.files["aibehaviorvo/gang"] = kVoices;
        GameOptions o;
        o.damageToPlayer = 0;
        CHECK(r.start(voiced("a", 600, 0) + (two ? voiced("b", 700, 200) : ""), o));
        const BanditTraits& t = r.bandit("a").traits();
        CHECK(t.clan == "gang" && t.lines.at("painAndDeath.pain").own && !t.lines.at("individualActions.reloading").own);
        CHECK(t.lines.at("misc.memberKilled").alone && !t.lines.at("individualActions.reloading").alone);
        CHECK_NEAR(t.lines.at("painAndDeath.pain").waitMost, 1, 1e-4);
        r.run(25);
        CHECK((r.logged("squadOrders.orderCoveringFire") >= 1) == two);
        CHECK((r.logged("squadResponses.respondCovering") >= 1) == two);
        // Nobody tells himself.
        if (!two) CHECK(r.logged("individualActions.reloading") == 0);
    }
}
