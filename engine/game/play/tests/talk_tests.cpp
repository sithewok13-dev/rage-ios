#include "engine/game/play/tests/floor.h"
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

TEST(a_bandit_finds_a_dead_comrade_and_searches) {
    for (const bool minds : {true, false}) {
        Rig r;
        r.files["aibehaviorvo/gang"] = "{ edit = { misc = { findDeadBody = { shader = \"dead\"; } investigateBody = { shader = \"who was it\"; } } searching = { giveupSearch = { shader = \"nothing\"; } } } }";
        r.files["aibehavior/gang"] = std::string("{ edit = { searchTimeoutInterval = 30000; investigatesBody = ") + (minds ? "true" : "false") + "; } }";
        const std::string more = "health = 100; aiEditable = { behaviors = { decl = \"gang\"; declBehaviorVo = \"gang\"; } }";
        GameOptions o;
        o.damageToPlayer = 0;
        // Behind a wall from the player, one with his back to the other.
        Rig* rig = &r;
        rig->assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{300, -3000, 0}, {320, 3000, 400}}}));
        CHECK(r.start(entity("a", "idAI2", at(1000, 0, 0) + facing(1, 0) + more) + entity("b", "idAI2", at(1400, 0, 0) + facing(1, 0) + more), o));
        r.run(0.5);
        const EntityId b = r.bandit("b").entity();
        r.bandit("b").die(*r.game, {});
        r.run(1);
        CHECK((r.logged("finds ") == 1) == minds);
        CHECK((r.logged("misc.findDeadBody") == 1) == minds);
        float least = 1e9f;
        for (int i = 0; i < 80; ++i) r.run(0.1), least = std::min(least, length(r.bandit("a").feet() - r.game->banditAt(b)->feet()));
        CHECK((least < 120) == minds);
        CHECK((r.logged("misc.investigateBody") == 1) == minds);
        CHECK(!r.bandit("a").fighting());
        r.run(60);
        CHECK(r.logged("finds ") == (minds ? 1 : 0));
        CHECK((r.logged("searching.giveupSearch") == 1) == minds);
    }
}

// Two comrades dead before his eyes and he hides for a while, but not for good. One of whom the data says how sure of
// himself he stays never does.
TEST(a_bandit_loses_heart_and_finds_it_again) {
    for (const bool sure : {false, true}) {
        Rig r;
        r.files["aibehavior/gang"] = std::string("{ edit = { rolePreferenceOrder = { num = 1; item[0] = \"ROLE_NONE\"; } ") + (sure ? "intimidation = { minConfidenceLevel = \"CONFIDENCE_FEARLESS\"; } " : "") + "} }";
        const std::string more = carries("weapon/pistol") + "health = 100; aiEditable = { behaviors = { decl = \"gang\"; } }";
        GameOptions o;
        o.damageToPlayer = 0;
        CHECK(r.start(guy("a", 900, 0, more) + guy("b", 700, 200, more) + guy("c", 700, -200, more), o));
        r.run(14);
        CHECK(r.bandit("a").fighting() && r.logged("loses heart") == 0);
        for (const char* n : {"b", "c"}) r.game->world().damage(r.game->world().find(n)->id, 1000, r.game->world().player());
        r.run(1);
        CHECK(r.logged("loses heart") == (sure ? 0 : 1));
        r.run(8);
        CHECK(r.logged("loses heart") == (sure ? 0 : 1) && !r.bandit("a").afraid());
    }
}

// One of three goes to the player's side. Two alone do not split up, nor those whose data do not have it.
TEST(one_of_several_comes_round_the_side) {
    for (const int many : {3, 2, 0}) {
        Rig r;
        r.assets.nav = floorTo(1900, 1000);
        r.files["aibehavior/gang"] = std::string("{ edit = { rolePreferenceOrder = { num = 1; item[0] = \"") + (many ? "ROLE_FLANK" : "ROLE_NONE") + "\"; } } }";
        const std::string more = carries("weapon/pistol") + "health = 100; aiEditable = { behaviors = { decl = \"gang\"; } }";
        GameOptions o;
        o.damageToPlayer = 0;
        CHECK(r.start(guy("a", 1300, 0, more) + guy("b", 1300, 300, more) + (many == 2 ? "" : guy("c", 1300, -300, more)), o));
        for (const char* n : {"a", "b", "c"}) if (n[0] != 'c' || many != 2) r.bandit(n).turnOn(*r.game, r.game->world().player());
        int most = 0;
        for (int i = 0; i < 200; ++i) {
            r.run(0.1);
            int now = 0;
            for (const auto& b : r.game->bandits()) now += b->comingRound();
            most = std::max(most, now);
        }
        CHECK(most == (many == 3 ? 1 : 0));
        CHECK((r.logged("comes round") >= 1) == (many == 3));
    }
}

// The words for a place come in the place of the general ones, from its group only.
TEST(bandits_call_out_the_place_where_the_player_is) {
    for (const std::string group : {"near", "far"}) {
        // The player goes into a room without a door and comes out again.
        Rig r({{{-160, 240, 0}, {160, 250, 300}}, {{-160, 550, 0}, {160, 560, 300}}, {{-160, 240, 0}, {-150, 560, 300}}, {{150, 240, 0}, {160, 560, 300}}});
        r.files["aibehaviorvo/gang"] = "{ edit = { squadEnemyTracking = { enemyInCover = { shader = \"hides\"; interval = 2000; } } } }";
        GameOptions o;
        o.damageToPlayer = 0;
        const auto one = [&](const char* name, int x, int y) { return guy(name, x, y, carries("weapon/pistol") + "health = 100; aiEditable = { groupName = \"near\"; behaviors = { declBehaviorVo = \"gang\"; } }"); };
        CHECK(r.start(one("a", 600, 0) + one("b", 700, 100) + entity("crate", "idVolume_LocationCalling", at(0, 400, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } locationSs = \"by the crate\"; groupName = \"" + group + "\";"), o));
        int place = 0, general = 0;
        for (int n = 0; n < 120 * 60; ++n) {
            if (n % 360 == 0) r.game->placePlayer({0, n % 720 ? 400.f : 0.f, 4}, 0);
            r.run(1 / 60.0);
            for (const SoundCue& c : r.game->takeSounds()) place += c.sound == "by the crate", general += c.sound == "hides";
        }
        CHECK(general > 0 || place > 0);
        CHECK((place > 0) == (group == "near") && place <= 6 && place == r.logged(" by crate"));
    }
}
