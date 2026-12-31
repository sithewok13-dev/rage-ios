// Those who fight beside the player, what a scene or their group tells them, and contests: bandit_foe.cpp,
// ally_part.cpp, contest_part.cpp.
#include "engine/game/play/bandit.h"
#include "engine/game/play/contest.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const std::string kSettler = "faction = { myFaction = \"faction/settlers\"; } factionType = \"FACTIONTYPE_BANDIT\";\n";

struct AllyRig : Rig {
    AllyRig() : Rig() {
        files["faction/faction/settlers"] =
            "{ edit = { relationships = { relationships = { num = 2; item[0] = { otherFaction = \"faction/bandits\"; attitude = \"ATTITUDE_HATE\"; }"
            " item[1] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_LIKE\"; } } } } }";
        files["faction/faction/bandits"] = "{ edit = { relationships = { relationships = { num = 2; item[0] = { otherFaction = \"faction/settlers\"; attitude = \"ATTITUDE_HATE\"; } item[1] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_HATE\"; } } } } }";
    }
    // With a campaign around it, which brings the people and with them the scenes.
    bool begin(const std::string& entities) {
        files["job/jobs/support/support_game_start"] = "{ edit = { } }";
        story = std::make_unique<Story>(*assets.decls);
        story->newGame("game/test", "start");
        GameOptions o;
        o.story = story.get();
        return start(entities, o);
    }
    float health(const std::string& name) { return float(game->world().find(name)->actor->health); }
    bool dead(const std::string& name) { return game->world().find(name)->actor->dead; }
    void activate(const char* name) { game->world().activateByName(name, game->world().player()); }
    std::unique_ptr<Story> story;
};

std::string order(const std::string& name, const std::string& parms) { return " { eventName = \"action_" + name + "\"; parms = { " + parms + " } }"; }
std::string scene(const std::string& name, const std::string& actor, const std::vector<std::string>& orders) {
    std::string s = target(actor) + "actionScript = { num = " + std::to_string(orders.size()) + ";";
    for (size_t i = 0; i < orders.size(); ++i) s += " item[" + std::to_string(i) + "] =" + orders[i];
    return entity(name, "idTarget_ActionScript", s + " }");
}

}  // namespace

TEST(a_settler_with_a_gun_is_no_enemy) {
    AllyRig r;
    CHECK(r.start(entity("pal", "idAI2", at(400, 0, 0) + facing(-1, 0) + kSettler + "health = 40;" + carries("weapon/rifle")) +
                  entity("guy", "idAI2", at(400, 600, 0) + facing(0, -1) + "health = 40;" + carries("weapon/rifle"))));
    CHECK(r.bandit("pal").friendly() && !r.bandit("guy").friendly());
    // The player cannot hurt him.
    r.game->world().damage(r.game->world().find("guy")->id, 1000, kNoEntity);
    r.run(4);
    const float before = r.game->world().get(r.game->world().player())->actor->health;
    for (int i = 0; i < 4; ++i) r.shoot(r.bandit("pal").feet() + Vec3{0, 0, 45});
    r.run(1);
    CHECK(r.health("pal") == 40 && r.game->world().get(r.game->world().player())->actor->health == before);
    CHECK(!r.logged("Damaged player1") && !r.logged("Damaged pal"));
    CHECK(!r.bandit("pal").threatens());
}

TEST(somebody_at_peace_minds_being_shot_if_he_is_the_sort) {
    const std::string peace = "faction = { myFaction = \"faction/bandits/calm\"; } aiEditable = { behaviors = { decl = \"b/";
    for (const bool minds : {true, false}) {
        AllyRig r;
        r.files["faction/faction/bandits/calm"] = "{ edit = { parentFaction = \"faction/bandits\"; relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_NEUTRAL\"; } } } } }";
        r.files["faction/faction/player"] = "{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/bandits\"; attitude = \"ATTITUDE_HATE\"; } } } } }";
        r.files["aibehavior/b/minds"] = "{ edit = { neutralAttitudeAdjust = -0.5; } }";
        r.files["aibehavior/b/bears"] = "{ edit = { neutralAttitudeAdjust = 0; } }";
        const auto calm = [&](const char* name, int y) { return entity(name, "idAI2", at(400, y, 0) + facing(-1, 0) + peace + (minds ? "minds" : "bears") + "\"; } }\nhealth = 4000;" + carries("weapon/rifle")); };
        CHECK(r.start(calm("one", 0) + calm("two", 300)));
        r.run(4);
        const auto player = [&] { return r.game->world().get(r.game->world().player())->actor->health; };
        const float before = player();
        CHECK(r.bandit("one").friendly() && r.bandit("one").quarry() && player() == before);
        r.shoot(r.bandit("one").feet() + Vec3{0, 0, 45});
        r.run(5);
        CHECK(r.health("one") < 4000);
        CHECK(r.bandit("one").friendly() == !minds && r.logged("resents one") == minds);
        CHECK((player() < before) == minds);
        CHECK(r.bandit("two").friendly() && !r.logged("resents two"));
    }
}

TEST(an_enemy_in_sight_matters_more_than_the_spot_he_is_to_fire_at) {
    // Behind a wall, so that the player has no part in it. The spot is behind another.
    AllyRig r;
    r.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{1000, -5000, 0}, {1050, 5000, 500}}, {{1300, 900, 0}, {2600, 950, 500}}}));
    CHECK(r.start(entity("pal", "idAI2", at(1500, 0, 0) + facing(1, 0) + kSettler + "aiEditable = { groupName = \"pals\"; } health = 4000;" + carries("weapon/rifle")) +
                  entity("guy", "idAI2", at(2100, 0, 0) + facing(-1, 0) + "faction = { myFaction = \"faction/bandits\"; } health = 120;" + carries("weapon/rifle")) +
                  entity("orders", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"pals\"; combatStages = { num = 1; item[0] = { name = \"front\"; fakeEnemy = \"dummy\"; stayInCombat = true; } } } }") +
                  entity("dummy", "idTarget_FakeEnemy", at(1900, 1500, 60))));
    r.run(20);
    CHECK(r.dead("guy") && r.logged("Damaged guy by pal") > 0);
}

TEST(friend_and_enemy_fight_each_other) {
    // Behind a wall, so that the player has no part in it.
    AllyRig r;
    r.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{1000, -5000, 0}, {1050, 5000, 500}}}));
    CHECK(r.start(entity("pal", "idAI2", at(1500, 0, 0) + facing(1, 0) + kSettler + "health = 1000;" + carries("weapon/rifle")) +
                  entity("guy", "idAI2", at(2100, 0, 0) + facing(-1, 0) + "faction = { myFaction = \"faction/bandits\"; } health = 120;" + carries("weapon/rifle"))));
    r.run(60);
    CHECK(r.dead("guy") && !r.dead("pal") && r.health("pal") < 1000);
    CHECK(r.logged("Died guy by pal") == 1 && r.logged("Damaged pal by guy") > 0 && !r.logged("Damaged player1"));
    CHECK(r.game->hud().kills == 0);
}

TEST(a_scene_moves_an_armed_one) {
    AllyRig r;
    CHECK(r.begin(entity("pal", "idAI2", at(900, 0, 0) + facing(-1, 0) + kSettler + carries("weapon/rifle")) +
                  scene("walk", "pal", {order("SetScriptAbort", "num = 2; item[0] = { type = 1; subType = 1; } item[1] = { type = 1; subType = 1; }"),
                                        order("MoveToPoint", "num = 2; item[0] = { type = 2; subType = 18; floatVal = { x = 900; y = 700; z = 0; } } item[1] = { type = 1; subType = 2; intVal = 1; }")})));
    r.run(1);
    const Vec3 start = r.bandit("pal").feet();
    r.activate("walk");
    r.run(1);
    CHECK(length(r.bandit("pal").feet() - start) > 30);
    r.run(14);
    CHECK(length(r.bandit("pal").feet() - Vec3{900, 700, 0}) < 60);
    // Afterwards he stays there.
    r.run(10);
    CHECK(length(r.bandit("pal").feet() - Vec3{900, 700, 0}) < 60);
}

TEST(a_group_takes_its_posts) {
    AllyRig r;
    const auto pal = [](const char* name, int y) { return entity(name, "idAI2", at(600, y, 0) + facing(1, 0) + kSettler + "aiEditable = { groupName = \"pals\"; }" + carries("weapon/rifle")); };
    CHECK(r.start(pal("one", -300) + pal("two", 300) + entity("left", "idAICombatHint", at(1200, 400, 0)) + entity("right", "idAICombatHint", at(1200, -400, 0)) +
                  entity("places", "idAIHintGroup", "targets = { num = 2; item[0] = \"left\"; item[1] = \"right\"; }") +
                  entity("manager", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"pals\"; combatStages = { num = 1; item[0] = { name = \"first\"; hintGroup = \"places\"; } } } }") +
                  entity("go", "idTarget_SetGroupCombatStage", "groupName = \"pals\"; combatStage = \"first\";")));
    r.run(1);
    r.activate("go");
    r.run(12);
    CHECK(length(r.bandit("one").feet() - Vec3{1200, -400, 0}) < 80 && length(r.bandit("two").feet() - Vec3{1200, 400, 0}) < 80);
}

TEST(a_ladder_can_end_at_a_way_out) {
    // Nothing to stand on above: one climbs to its last rung and hangs there, and down again.
    Rig r({{{200, -100, 0}, {500, 100, 600}}, {{194, -20, 0}, {199, 20, 200}, kContentsPlayerClip, kSurfaceLadder}});
    CHECK(r.start(""));
    CHECK(r.game->assets().solids.ladders().size() == 1 && !r.game->assets().solids.ladders()[0].floorAbove);
    r.run(4, forward());
    CHECK(r.game->climbing() && r.game->playerFeet().z > 185 && r.game->playerFeet().z <= 200);
    r.run(2, forward());
    CHECK(r.game->climbing() && r.game->playerFeet().z <= 200);
    GameInput back;
    back.forward = -1;
    r.run(5, back);
    CHECK(!r.game->climbing() && r.game->playerFeet().z < 5);
}

TEST(rounds_of_a_contest_are_counted_and_paid_once) {
    Contest c;
    CHECK(!c.begun() && c.pay() == 0);
    c.scored(), c.prize(5);  // before it begins nothing counts
    c.start("one", 60, 3, 2, "door");
    c.tick(20);
    c.scored(), c.scored(), c.prize(10);
    CHECK(c.running() && c.rounds()[0].forScore() == 6 && c.rounds()[0].forTime() == 0);
    c.stop();
    c.tick(100);
    CHECK(!c.running() && c.rounds()[0].forTime() == 40 && c.rounds()[0].total() == 56 && c.pay() == 56 && c.pay() == 0);
    // A prize that was found after the round was over is handed out too, once.
    c.prize(200);
    CHECK(c.pay() == 200 && c.pay() == 0);
    c.start("two", 0, 3, 2, "");
    c.start("two", 0, 3, 5, "");  // it said two at first
    CHECK(c.planned() == 2 && c.rounds().size() == 2);
    c.tick(5);
    // The same round again: a new clock, and what was won stays.
    c.prize(7), c.start("two", 30, 3, 2, "exit");
    CHECK(c.rounds().size() == 2 && c.rounds()[1].seconds == 0 && c.rounds()[1].prizes == 7 && c.rounds()[1].onwards == "exit");
    c.tick(40), c.stop();
    CHECK(c.pay() == 7 && c.total() == 263);
    const ContestText same = [](const std::string& k) { return k; };
    const ScreenSize size{};
    ContestScreen s(roundCard(c, same));
    CHECK(s.pauses() && !s.closed() && !s.page(size).widgets.empty() && !resultCard(c, same).button.empty());
}

TEST(a_round_of_a_contest_pays_for_hitting) {
    Contest c;
    c.aimed(5, 5);  // before it begins nothing counts
    c.start("one", 0, 3, 2, "");
    c.stop();
    CHECK(c.rounds()[0].forAccuracy() == 0);  // who never shot has not hit either
    c.start("two", 0, 3, 2, "");
    c.aimed(1, 1);
    CHECK(c.rounds()[1].accuracy() == 100 && c.rounds()[1].forAccuracy() == 0);  // it may still get worse
    c.stop(), c.aimed(9, 0);
    CHECK(c.rounds()[1].forAccuracy() == 100 && c.pay() == 100);
    c.start("three", 0, 3, 2, "");
    c.aimed(3, 1), c.stop();
    CHECK(c.pay() == 33);
}

// With every line that it can have, also on a small phone lying down.
TEST(the_card_after_a_round_has_room_for_all_of_it) {
    Contest c;
    for (const char* name : {"one", "two"}) {
        c.start(name, 105, 3, 5, "");
        for (int i = 0; i < 14; ++i) c.scored();
        c.aimed(40, 31), c.prize(200), c.tick(62), c.stop();
    }
    CHECK(c.rounds()[1].total() == 42 + 43 + 77 + 200);
    const ContestCard card = roundCard(c, [](const std::string& k) { return k; });
    CHECK(card.facts.size() == 7);
    for (const ScreenSize size : {ScreenSize{667, 375}, ScreenSize{844, 390, 47, 0, 47, 21}, ScreenSize{1180, 820, 0, 24, 0, 20}}) {
        ContestScreen s(card);
        const Page p = s.page(size);
        float above = 0;
        for (size_t i = 0; i < card.facts.size(); ++i) {
            const Widget* w = p.find("fact " + std::to_string(i) + " value");
            CHECK(w && w->at.y >= above && w->at.h >= w->size * 1.2f);
            if (w) above = w->at.bottom();
        }
        const Widget* go = p.find("go");
        CHECK(go && go->at.y >= above && go->at.bottom() <= size.height - size.bottom);
    }
}

TEST(the_way_through_a_contest_goes_on_after_each_round) {
    ContestWay w;
    CHECK(!w.next({}, 9) && w.done());
    w.set({{{80, 0, 50}, 0, {}}, {{500, 0, 50}, 0, {}}, {{900, 0, 50}, 1, {}}});
    const Vec3* to = w.next({}, 0);
    CHECK(to && to->x == 500);                          // he stood close enough to the first
    CHECK(!w.next({500, 0, 0}, 0) && !w.done());        // then nothing, until the round is over
    to = w.next({500, 0, 0}, 1);
    CHECK(to && to->x == 900);
    to = w.next({900, 0, 400}, 1);
    CHECK(to);                                          // one floor above it is not there
    CHECK(!w.next({880, 0, 0}, 1) && w.done());
    // A trigger like a curtain: near it is not through it, but whoever ran through between two questions has passed.
    for (const bool runs : {false, true}) {
        w.set({{{0, 0, 40}, 0, {{-100, -4, 0}, {100, 4, 90}}}});
        CHECK(w.next({0, -60, 0}, 0) && !w.done());
        w.next(runs ? Vec3{0, 60, 0} : Vec3{0, -40, 0}, 0);
        CHECK(w.done() == runs);
    }
    // What only starts for who sets foot in it.
    w.set({{{80, 0, 50}, 0, {{30, -50, 0}, {130, 50, 90}}}});
    CHECK(w.next({10, 0, 0}, 0) && !w.done());
    CHECK(!w.next({40, 0, 0}, 0) && w.done());
}

TEST(who_loses_a_contest_again_and_again_is_hurt_less) {
    for (const bool help : {true, false})
        for (const int before : {1, 2, 4, 50}) {
            AllyRig r;
            r.files["job/jobs/test/show"] = "{ edit = { } }";
            CHECK(r.begin(entity("show", "idBashTVEncounter", "bashTvJob = \"jobs/test/show\";") + entity("first", "idTarget_JobTimerStart", "phaseName = \"One\"; parTime = 1; numPhases = 2;")));
            r.story->setGameState(Game::kLostShows, before);
            r.game->tune(1, 0, 1, help);
            CHECK_NEAR(double(r.game->mercy()), !help || before < 3 ? 1 : before == 4 ? 0.64 : 0.5, 0.001);
            r.activate("first"), r.run(0.2);
            CHECK((r.game->hud().text.find("less hard") != std::string::npos) == (help && before >= 3));
            // Won: the next one is as hard as ever.
            r.game->world().applyJob("jobs/test/show", JobState::Accepted), r.game->world().applyJob("jobs/test/show", JobState::ReadyToTurnIn);
            r.run(0.2);
            CHECK(r.story->gameState(Game::kLostShows) == 0 && r.game->mercy() == 1);
        }
}

TEST(a_contest_that_is_won_is_not_lost_on_the_way_out) {
    for (const bool won : {false, true}) {
        AllyRig r;
        r.files["job/jobs/test/show"] = "{ edit = { jobAutoTransitionInfo = { acceptSpawnInfo = { spawnSpot = \"start\"; mapName = \"game/test\"; layerList = { num = 1; item[0] = \"lay/show\"; } } failSpawnInfo = { spawnSpot = \"start\"; mapName = \"game/town\"; } } } }";
        const std::string level = entity("show", "idBashTVEncounter", "bashTvJob = \"jobs/test/show\";") + entity("first", "idTarget_JobTimerStart", "phaseName = \"One\"; numPhases = 2;");
        CHECK(r.begin(level));
        // The job takes him there.
        r.game->world().applyJob("jobs/test/show", JobState::Accepted);
        for (int i = 0; i < 300 && !r.story->leaving(); ++i) r.run(1 / 60.0);
        CHECK(r.story->leaving());
        r.game->store();
        r.story->leave(r.game->world());
        GameOptions o;
        o.story = r.story.get();
        CHECK(r.start(level, o) && r.story->trip());
        r.activate("first");
        r.run(1);
        if (won) r.game->world().applyJob("jobs/test/show", JobState::ReadyToTurnIn), r.run(0.2);
        // He gets up a few times, and then no more.
        for (int i = 0; i < 4 && r.game->world().jobs().state("jobs/test/show") == (won ? JobState::ReadyToTurnIn : JobState::Accepted); ++i) {
            r.game->world().damage(r.game->world().player(), 100000, kNoEntity);
            r.run(0.1);
            CHECK(!r.game->playerAlive());
            for (int k = 0; k < 240 && !r.game->playerAlive(); ++k) r.run(0.25);
            CHECK(r.game->playerAlive());
        }
        CHECK(r.game->world().jobs().state("jobs/test/show") == (won ? JobState::ReadyToTurnIn : JobState::Failed));
        CHECK(r.story->gameState(Game::kLostShows) == (won ? 0 : 1));
    }
}

TEST(the_arrow_leads_to_who_is_left_when_a_round_has_gone_quiet) {
    AllyRig r;
    r.files["job/jobs/test/show"] = "{ edit = { } }";
    CHECK(r.begin(entity("show", "idBashTVEncounter", "bashTvJob = \"jobs/test/show\";") + entity("first", "idTarget_JobTimerStart", "phaseName = \"One\"; parTime = 1; numPhases = 2;") +
                  entity("over", "idTarget_JobTimerStop", "") + entity("foe", "idAI2", at(2500, 0, 0) + facing(1, 0) + "health = 40;" + carries("weapon/rifle"))));  // behind the wall
    r.run(35);
    CHECK(!r.game->hud().way);  // no round yet
    r.activate("first");
    r.run(25);
    CHECK(!r.game->hud().way);
    r.run(10);
    CHECK(r.game->hud().way && r.game->hud().wayName == "Enemy");
    r.game->world().damage(r.game->world().find("foe")->id, 1, r.game->world().player());
    r.run(1);
    CHECK(r.game->hud().wayName.empty());  // it goes on
    r.run(35);
    CHECK(r.game->hud().wayName == "Enemy");
    r.activate("over"), r.run(1);
    CHECK(r.game->hud().wayName.empty());
}

// Some of them stand where he does not get to, and the round lasts until they have fallen.
TEST(whoever_has_nothing_left_to_shoot_in_a_round_finds_a_magazine) {
    AllyRig r;
    r.files["job/jobs/test/show"] = "{ edit = { } }";
    CHECK(r.begin(entity("nothing", "idTarget_JobTimerIncrementScore", "") + entity("show", "idBashTVEncounter", "bashTvJob = \"jobs/test/show\";") + entity("first", "idTarget_JobTimerStart", "phaseName = \"One\"; parTime = 1; numPhases = 2;") +
                  entity("over", "idTarget_JobTimerStop", "") + entity("foe", "idAI2", at(2500, 0, 0) + facing(1, 0) + "health = 40;" + carries("weapon/rifle"))));
    r.game->give("weapon/pistol", 1), r.game->give("ammo/a", 6);
    const auto left = [&] {
        int n = r.game->inventory().count("ammo/a");
        for (const Inventory::Weapon& g : r.game->inventory().weapons()) n += g.clip;
        return n;
    };
    r.activate("first");
    r.run(40);
    const int had = left();
    CHECK(had > 0 && r.logged("a last magazine") == 0);
    r.game->spend("ammo/a", had);
    CHECK(left() == 0);
    r.run(20);
    r.game->world().damage(r.game->world().find("foe")->id, 1, r.game->world().player());
    r.run(20);
    CHECK(left() == 0);  // he gets on with his fists
    // That they hit him meanwhile, and all else that goes on, puts nothing off.
    for (int i = 0; i < 20; ++i) r.game->world().damage(r.game->world().player(), 1, r.game->world().find("foe")->id), r.activate("nothing"), r.run(1);
    CHECK(left() > 0 && r.logged("a last magazine") == 1);
    r.game->spend("ammo/a", left());
    r.activate("over");
    r.run(70);
    CHECK(left() == 0 && r.logged("a last magazine") == 1);
}

TEST(what_hurts_nobody_there_is_nothing_left_to_throw) {
    // A pulse does nothing to people, but to machines and powered armour it does.
    const std::string armour = "aiEditable = { death = { ignoreDamageType = \"\"; } }\n", drone = entity("eye", "idDrone", at(600, 0, 200));
    const auto finds = [&](const std::string& thing, const std::string& foe, const std::string& more) {
        AllyRig r;
        r.files["throwable/throwable/grenade/pulse"] = "{ edit = { projectileDecl = \"thrown/pulse\"; } }";
        r.files["throwable/throwable/grenade/bang"] = "{ edit = { projectileDecl = \"thrown/bang\"; } }";
        r.files["throwable/throwable/unknown"] = "{ edit = { } }";
        r.files["projectile/thrown/pulse"] = "{ edit = { hitscan = false; splashDamageDecl = \"pulse\"; } }";
        r.files["projectile/thrown/bang"] = "{ edit = { hitscan = false; splashDamageDecl = \"bang\"; } }";
        r.files["damage/pulse"] = "{ edit = { damageTypes = \"DAMAGETYPE_EMP\"; minDamage = 200; maxDamage = 200; radius = 400; } }";
        r.files["damage/bang"] = "{ edit = { minDamage = 200; maxDamage = 200; radius = 400; } }";
        CHECK(r.begin(entity("foe", "idAI2", at(1200, 0, 0) + facing(1, 0) + "health = 40;" + carries("weapon/rifle") + foe) + more));
        r.game->give("weapon/pistol", 1);
        if (!thing.empty()) r.game->give(thing, 2), CHECK(r.game->inventory().count(thing) == 2);
        r.run(0.2);
        return r.game->lastMagazine();
    };
    CHECK(finds("", "", ""));
    CHECK(finds("throwable/grenade/pulse", "", ""));
    CHECK(!finds("throwable/grenade/pulse", armour, ""));
    CHECK(!finds("throwable/grenade/pulse", "", drone));
    CHECK(!finds("throwable/grenade/bang", "", ""));
    CHECK(!finds("throwable/unknown", "", ""));
}

TEST(a_contest_shows_its_clock_and_a_card_after_each_round) {
    AllyRig r;
    r.files["job/jobs/test/show"] = "{ edit = { completion = { num = 1; item[0] = { triggerMessage = \"Win\"; } } } }";
    CHECK(r.begin(entity("show", "idBashTVEncounter", "bashTvJob = \"jobs/test/show\";") +
                  entity("first", "idTarget_JobTimerStart", "phaseName = \"One\"; cashPerScore = 3; parTime = 1; continueTarget = \"next\"; numPhases = 2;") + entity("one_more", "idTarget_JobTimerIncrementScore", "") +
                  entity("prize", "idTarget_JobTimerGiveMoney", "cashAmount = 25;") + entity("over", "idTarget_JobTimerStop", "") + entity("card", "idTarget_ShowGui", "specialCase = \"SHOWGUI_BASHTV_INPROGRESS\";") +
                  entity("next", "idTarget_Hide", target("lamp")) + entity("lamp", "idStaticEntity", "")));
    r.run(1);
    CHECK(r.game->hud().objective == "Win");
    r.activate("first");
    r.run(5);
    CHECK(r.game->hud().objective != "Win" && !r.game->hud().objective.empty());
    r.activate("one_more"), r.activate("one_more"), r.activate("prize"), r.activate("over"), r.activate("card");
    r.run(0.5);
    CHECK(r.game->screen() && r.game->screen()->pauses());
    if (!r.game->screen()) return;
    const Page page = r.game->screen()->page({800, 400});
    std::string button;
    for (const Widget& w : page.widgets)
        if (w.kind == Widget::Kind::Button) button = w.id;
    r.game->screen()->press(button);
    r.run(0.5);
    CHECK(!r.game->screen() && r.game->world().find("lamp")->hidden);
    const int won = r.game->inventory().count("inventory/currency/currency_unit");
    CHECK(won >= 31 + 54 && won <= 31 + 56);  // two hits, the prize, and what was left of a minute
    r.activate("card");  // it is paid
    r.run(0.5);
    CHECK(!r.game->screen());
}

// The last one of a round may die while the player lies there and has yet to get up again.
TEST(the_card_after_a_round_waits_for_who_is_down) {
    AllyRig r;
    r.files["job/jobs/test/show"] = "{ edit = { } }";
    CHECK(r.begin(entity("show", "idBashTVEncounter", "bashTvJob = \"jobs/test/show\";") +
                  entity("first", "idTarget_JobTimerStart", "phaseName = \"One\"; continueTarget = \"next\"; numPhases = 2;") + entity("over", "idTarget_JobTimerStop", "") +
                  entity("card", "idTarget_ShowGui", "specialCase = \"SHOWGUI_BASHTV_INPROGRESS\";") + entity("next", "idTarget_Hide", target("lamp")) + entity("lamp", "idStaticEntity", "")));
    r.activate("first");
    r.run(1);
    r.game->world().damage(r.game->world().player(), 100000, kNoEntity);
    r.run(0.1);
    CHECK(!r.game->playerAlive());
    r.activate("over"), r.activate("card");
    r.run(0.1);
    CHECK(!r.game->screen() && !r.game->playerAlive());
    for (int i = 0; i < 100 && !r.game->playerAlive(); ++i) {
        GameInput up;
        up.fire = i % 2 == 0;
        r.run(0.1, up);
    }
    r.run(0.1);
    CHECK(r.game->playerAlive() && r.game->screen());
    if (!r.game->screen()) return;
    const Page page = r.game->screen()->page({800, 400});
    for (const Widget& w : page.widgets)
        if (w.kind == Widget::Kind::Button) r.game->screen()->press(w.id);
    r.run(0.5);
    CHECK(!r.game->screen() && r.game->world().find("lamp")->hidden);
    r.run(1);
    CHECK(!r.game->screen());
}
