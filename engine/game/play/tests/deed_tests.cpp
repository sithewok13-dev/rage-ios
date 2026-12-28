// Counting for the achievements, with made-up ones.
#include "engine/game/play/deeds.h"
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"

using namespace rig;
using namespace rage;
using namespace rage::game;

namespace {

struct Hall : Rig {
    std::unique_ptr<Story> story;
    Deeds deeds;
    int n = 0;

    void one(const std::string& more) {
        ++n;
        const std::string id = std::string(n < 10 ? "0" : "") + std::to_string(n);
        files["achievement/achievement_" + id] = "{ edit = { achievementName = \"#str_a" + id + "\"; description = \"text\"; id = \"ACHIEVEMENT_" + id + "\"; " + more + " } }";
    }
    static std::string stat(const std::string& name, int count) { return "events = { num = 1; item[0] = { stat = \"" + name + "\"; count = " + std::to_string(count) + "; } }"; }
    bool begin(const std::string& entities, int skill = 1) {
        if (!story) story = std::make_unique<Story>(*assets.decls), story->newGame("game/test", "start");
        GameOptions o;
        o.story = story.get(), o.deeds = &deeds, o.skill = skill;
        return start(entities, o);
    }
    const Achievement& at(int which) {
        all = readAchievements(*assets.decls);
        Deeds copy = deeds;
        judge(all, copy, *game);
        return all.at(size_t(which));
    }
    std::vector<Achievement> all;
};

std::string guy(const std::string& name, int x, int y) { return entity(name, "idAI2", at(x, y, 0) + facing(1, 0)); }

}  // namespace

TEST(deeds_are_counted_and_kept_as_text) {
    Deeds d;
    CHECK(!d.takeChanged() && d.count("a") == 0);
    d.add("RAGE_X"), d.add("rage_x", 2), d.most("best", 5), d.most("best", 3), d.add("none", 0), d.add("bad name"), d.add("");
    CHECK(d.count("rage_X") == 3 && d.count("best") == 5 && d.takeChanged() && !d.takeChanged());
    Deeds e = Deeds::parse(d.text());
    CHECK(e.count("rage_x") == 3 && e.count("best") == 5 && e.text() == d.text() && !e.takeChanged());
    const Deeds odd = Deeds::parse("one\ntwo x\nthree -4\nfour 99999999999999\n\n five 5\nsix 6 7");
    CHECK(odd.count("one") == 0 && odd.count("two") == 0 && odd.count("three") == 0 && odd.count("four") == 0 && odd.count("six") == 6);
    d.add("much", 1000000000), d.add("much", 1000000000);
    CHECK(d.count("much") == 1000000000);
}

TEST(achievements_know_how_far_one_is) {
    Hall r;
    r.one(Hall::stat("RAGE_STAT_ITEMS_ENGINEERED", 10));
    r.one("item = { num = 1; item[0] = { itemDecl = \"inventory/thing\"; count = 3; } }");
    r.one("races = { num = 2; item[0] = { raceName = \"races/a\"; } item[1] = { raceName = \"races/b\"; } } allRacesRequired = false;");
    r.one("races = { num = 2; item[0] = { raceName = \"races/a\"; } item[1] = { raceName = \"races/b\"; } }");
    r.one("achievements = { num = 2; item[0] = \"ACHIEVEMENT_01\"; item[1] = \"ACHIEVEMENT_02\"; }");
    r.one(Hall::stat("RAGE_STAT_CHALLENGE_COMPLETE_DAM", 1));  // for several players
    r.one("");
    r.files["inventoryitem/inventory/thing"] = "{ edit = { maxCount = 9; stackable = true; } }";
    CHECK(r.assets.strings.load("{ \"#str_a03\" \"The Racer\" }") == 1);
    CHECK(r.begin(""));
    CHECK(r.at(0).need == 10 && r.at(0).have == 0 && !r.at(0).done && r.all.size() == 5);
    r.game->deed("RAGE_STAT_ITEMS_ENGINEERED", 4);
    CHECK(r.at(0).have == 4 && r.at(1).have == 0 && r.at(1).need == 3);
    r.story->give("inventory/thing", 2);
    CHECK(r.at(1).have == 2);
    r.game->deed("won/races/B");
    CHECK(r.at(2).done && r.at(2).need == 1 && !r.at(3).done && r.at(3).have == 1 && r.at(3).need == 2);
    r.run(1.5);
    CHECK(r.game->hud().title == "Achievement" && r.game->hud().text == "The Racer" && r.logged("achievement achievement_03") == 1);
    // Reached once, reached for good, and nothing is said again.
    r.story->give("inventory/thing", 1);
    r.run(1.5);
    r.story->give("inventory/thing", -3);
    r.run(3);
    CHECK(r.at(1).done && r.at(1).have == 3 && r.logged("achievement achievement_02") == 1);
    r.game->deed("RAGE_STAT_ITEMS_ENGINEERED", 6);
    r.run(2.5);
    CHECK(r.at(4).done && r.logged("achievement achievement_05") == 1);
}

TEST(a_plan_that_a_better_one_replaced_still_counts) {
    Hall r;
    r.one("item = { num = 2; item[0] = { itemDecl = \"inventory/recipes/thing\"; count = 1; } item[1] = { itemDecl = \"inventory/recipes/thing_two\"; count = 1; } }");
    r.files["inventoryitem/inventory/recipes/thing"] = "{ edit = { recipe = \"thing\"; } }";
    r.files["inventoryitem/inventory/recipes/thing_two"] = "{ edit = { recipe = \"thing_two\"; } }";
    r.files["recipe/thing"] = "{ edit = { } }";
    r.files["recipe/thing_two"] = "{ edit = { recipeToReplace = \"inventory/recipes/thing\"; } }";
    CHECK(r.begin(""));
    CHECK(r.at(0).have == 0 && r.at(0).need == 2);
    r.story->give("inventory/recipes/thing", 1);
    CHECK(r.at(0).have == 1 && !r.at(0).done);
    r.story->give("inventory/recipes/thing", -1), r.story->give("inventory/recipes/thing_two", 1);
    CHECK(r.at(0).done);
}

TEST(places_count_once_and_the_end_by_its_difficulty) {
    Hall r;
    r.one("trigger = { num = 1; item[0] = \"TAID_ROOM\"; }");
    r.one("item = { num = 1; item[0] = { itemDecl = \"inventory/goal\"; count = 2; } }");
    r.one(Hall::stat("RAGE_STAT_GAME_COMPLETED_DIFFICULTY_1", 1));
    r.one(Hall::stat("RAGE_STAT_GAME_COMPLETED_DIFFICULTY_3", 1));
    const std::string level = entity("room", "idTarget_Achievement", at(0, 0, 0) + "triggerAchievementId = \"TAID_ROOM\";") + entity("one", "idTarget_Achievement", at(0, 0, 0) + "achievementInventory = \"inventory/goal\";") +
                              entity("two", "idTarget_Achievement", at(0, 0, 0) + "achievementInventory = \"inventory/goal\";") + entity("done", "idTarget_CompleteGame", "");
    CHECK(r.begin(level, 3));
    const auto hit = [&](const char* name) { r.game->world().activateByName(name, r.game->world().player()), r.run(0.1); };
    hit("one"), hit("one");
    CHECK(r.at(1).have == 1 && !r.at(0).done);
    hit("two"), hit("room");
    CHECK(r.at(1).done && r.at(0).done);
    // Easier for a while: that is what counts.
    r.run(1.5);
    r.game->tune(1, 0, 1, true);
    r.run(1.5);
    r.game->tune(1, 0, 3, true);
    r.run(1.5);
    hit("done");
    CHECK(r.at(2).done && !r.at(3).done && r.deeds.count("RAGE_STAT_GAME_COMPLETED") == 1);
}

TEST(kills_count_by_what_did_it) {
    Hall r;
    CHECK(r.begin(guy("a", 300, 0) + guy("b", 300, 200) + guy("c", 300, -200) + guy("d", 300, 400)));
    r.run(0.2);
    const EntityId me = r.game->world().player();
    const HitBox head = [] { HitBox b; b.damageGroup = "head"; return b; }();
    const auto kill = [&](const char* who, const char* with, EntityId by, const HitBox* box = nullptr) {
        const Means means(*r.game, with);
        r.game->strikeBody(r.bandit(who), box, 1000, {300, 0, 40}, {1, 0, 0}, by);
        r.game->strikeBody(r.bandit(who), box, 1000, {300, 0, 40}, {1, 0, 0}, by);  // who is dead does not die again
        r.run(0.05);
    };
    kill("a", "turret 7", kNoEntity), kill("b", "turret 7", kNoEntity);
    CHECK(r.bandit("a").dead() && r.deeds.count("RAGE_STAT_TURRET_SINGLE_MAX_KILLS") == 2 && r.deeds.count("RAGE_STAT_KILLS_WITH_ENGINEERED_ITEM") == 2);
    kill("c", "projectile/wingstick", me, &head);
    CHECK(r.deeds.count("RAGE_STAT_HEADSHOT_KILLS_WINGSTICK") == 1);
    CHECK(r.deeds.count("met/wingstick") == 1 && r.deeds.count("met/gun") == 0 && r.deeds.count("met/blast") == 0);
    kill("d", "", me);
    CHECK(r.bandit("d").dead() && r.deeds.count("RAGE_STAT_HEADSHOT_KILLS_WINGSTICK") == 1 && r.deeds.count("RAGE_STAT_VEHICLE_ROAD_KILLS") == 0);
}

TEST(what_the_player_has_met_is_remembered) {
    Hall r;
    std::string many;
    for (int i = 0; i < 5; ++i) many += entity("b" + std::to_string(i), "idAI2", at(500, 60 * i - 120, 0) + facing(-1, 0) + carries("weapon/pistol"));
    CHECK(r.begin(many));
    for (const char* n : {"met/walk", "met/healed", "met/down", "met/crowd", "met/gun", "met/giant"}) CHECK(r.deeds.count(n) == 0);
    for (int i = 0; i < 20 && r.deeds.count("met/crowd") == 0; ++i) r.run(0.5);
    CHECK(r.deeds.count("met/crowd") == 1);
    for (int i = 0; i < 400 && r.deeds.count("met/down") == 0; ++i) r.run(0.5);
    CHECK(r.deeds.count("met/down") == 1 && r.deeds.count("met/healed") == 0);
    CHECK(r.deeds.any("met/") && !r.deeds.any("won/"));

    Hall calm;
    CHECK(calm.begin(""));
    calm.game->hurtPlayer(70, calm.game->playerEye() + Vec3{50, 0, 0}, kNoEntity);
    calm.run(2);
    CHECK(calm.deeds.count("met/healed") == 0);
    calm.run(60);
    CHECK(calm.deeds.count("met/healed") == 1 && calm.deeds.count("met/down") == 0);
}
