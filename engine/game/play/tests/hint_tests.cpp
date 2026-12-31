// Hints for new players, set off by a level and by what happens to the player.
#include "engine/game/play/deeds.h"
#include "engine/game/play/hints.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"

using namespace rig;
using namespace rage;
using namespace rage::game;

namespace {

struct School : Rig {
    School() {
        const auto simple = [&](const std::string& name, const std::string& text, const std::string& more) {
            files["tutorialevent/" + name] = "{ edit = { bodyText = \"#str_" + text + "\"; type = \"TUTORIAL_SIMPLE\"; " + more + " } }";
        };
        simple("lesson/jump", "jump", "action = \"_jump\";");
        simple("lesson/crouch", "crouch", "action = \"_crouch\"; gameStateInt = \"gamestateint/tut/crouch\";");
        simple("lesson/car", "car", "special = \"TUTORIAL_SPECIAL_VEHICLE\"; action = \"_use\";");
        simple("lesson/short", "short", "removeAfterMS = \"3000\";");
        simple("new/fps/bandage", "none", "action = \"_quickuse\"; gameStateInt = \"gamestateint/tut/seenbandage\";");
        simple("wl1/ghost/save", "short", "");
        files["tutorialevent/lesson/page"] = "{ edit = { headingText = \"#str_head\"; bodyText = \"#str_short\"; } }";
        CHECK(assets.strings.load("{ \"#str_jump\" \"Press _jump to jump.\" \"#str_crouch\" \"_crouch hides you.\" \"#str_car\" \"Press _use to boost.\" "
                                  "\"#str_short\" \"A word.\" \"#str_head\" \"Title\" \"#str_none\" \"Press _quickuse.\" }") == 6);
    }
    static std::string lesson(const std::string& name) { return entity(name, "idTarget_TutorialGui", at(0, 0, 0) + "declTutorial = \"Lesson/" + name + "\";\n"); }
    void tell(const std::string& name) { game->world().activate(game->world().find(name)->id, game->world().player()); }
    // He knows how to walk, so nobody tells him.
    void walk() {
        GameInput in;
        in.forward = 1;
        run(1 / 60.0, in);
    }
    std::string shown() { return game->hud().hintTouch; }
};

}  // namespace

TEST(buttons_have_the_names_they_have_here) {
    CHECK(sayControls("Press _jump to jump.", false, false) == "Press the jump button (arrow up) to jump.");
    CHECK(sayControls("Press _jump to jump.", true, false) == "Press [A] to jump.");
    CHECK(sayControls("_use", false, false) == "The use button (hand)" && sayControls("Hit _USE!", true, true) == "Hit [A]!");
    CHECK(sayControls("Two\\nlines, _unknown and 5_", false, false) == "Two\nlines, _unknown and 5_");
    CHECK(sayControls("a _quickuse b", false, true) == "a the throw button (slanted arrow) b");
    CHECK(sayControls("", true, true).empty());
}

TEST(a_hint_comes_once_and_goes_when_it_was_followed) {
    School r;
    CHECK(r.start(School::lesson("jump") + School::lesson("crouch")));
    r.run(1);
    r.tell("jump"), r.tell("crouch"), r.tell("jump");
    r.run(0.2);
    CHECK(r.shown() == "Press the jump button (arrow up) to jump." && r.game->hud().hintPad == "Press [A] to jump.");
    GameInput in;
    in.jump = true;
    r.run(0.1, in);
    CHECK(!r.shown().empty());  // there is time to read it
    r.run(2.5);
    CHECK(r.shown() == "The crouch button (arrow down) hides you.");
    r.run(20);
    CHECK(r.shown().empty());
    r.tell("jump"), r.tell("crouch");
    r.run(2);
    CHECK(r.shown().empty() && r.logged("hint lesson/jump") == 1 && r.logged("hint lesson/crouch") == 1);
}

TEST(who_does_it_already_is_not_told) {
    School r;
    CHECK(r.start(School::lesson("jump") + School::lesson("crouch")));
    r.run(1);
    r.tell("jump"), r.tell("crouch");
    r.run(0.2);
    GameInput in;
    in.crouch = true;
    r.run(0.1, in);
    r.run(20);
    CHECK(r.logged("hint lesson/jump") == 1 && r.logged("hint lesson/crouch") == 0);
}

TEST(a_hint_gives_way_to_a_message) {
    School r;
    CHECK(r.start(School::lesson("short")));
    r.run(1);
    r.game->message("Title", "What there is to do", 5);
    r.tell("short");
    r.run(4);
    CHECK(r.shown().empty());
    r.run(2);
    CHECK(r.shown() == "A word.");
    r.game->message("", "Something else", 5);
    CHECK(r.shown().empty());
    r.run(4.5);
    CHECK(r.shown().empty());
    r.run(1);
    CHECK(r.shown() == "A word.");  // its time did not go by
    r.run(3);
    CHECK(r.shown().empty());
}

TEST(hints_wait_for_their_moment_and_some_are_left_out) {
    School r;
    CHECK(r.start(School::lesson("car") + School::lesson("nothing") + School::lesson("page") +
                  entity("save", "idTarget_TutorialGui", at(0, 0, 0) + "declTutorial = \"wl1/ghost/save\";\n")));
    r.run(1);
    r.tell("car"), r.tell("nothing"), r.tell("save");
    r.run(1);
    CHECK(r.shown().empty());  // he walks, and without a campaign nothing is saved
    r.tell("page");
    r.run(0.2);
    CHECK(r.shown() == "A word." && r.game->hud().hintTitle == "Title");
    r.run(60);
    CHECK(r.shown().empty() && r.logged("hint lesson/car") == 0);
}

TEST(who_plays_the_story_hears_that_it_saves_by_itself) {
    School r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(r.start(entity("save", "idTarget_TutorialGui", at(0, 0, 0) + "declTutorial = \"wl1/ghost/save\";\n"), o));
    r.walk();
    r.run(1);
    r.tell("save");
    r.run(0.2);
    CHECK(r.shown().find("saves by itself") != std::string::npos && r.game->hud().hintPad.find("pause button") == std::string::npos);
}

TEST(a_campaign_remembers_its_hints) {
    School r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(r.start(School::lesson("short") + School::lesson("crouch"), o));
    r.run(1);
    r.tell("short"), r.tell("crouch");
    r.run(0.2);
    CHECK(r.shown() == "A word.");
    r.run(15);
    CHECK(story.gameState("gamestateint/tut/crouch") == 1);
    r.log.clear();
    CHECK(r.start(School::lesson("short") + School::lesson("crouch"), o));
    r.run(1);
    r.tell("short"), r.tell("crouch");
    r.run(1);
    CHECK(r.shown().empty() && r.logged("hint lesson") == 0);
}

TEST(who_stands_still_at_the_beginning_is_told_how_to_walk_and_to_look_for_the_way_out) {
    for (int kind = 0; kind < 4; ++kind) {  // stands still; walks at once; has a gun; no campaign
        School r;
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        if (kind != 3) o.story = &story;
        r.files["weapon/regimemachinegun"] = "{ edit = { clipSize = 40; } }";
        r.files["weapon/fists"] = "{ edit = { damage = 1; } }";  // these are in every bag
        CHECK(r.start("", o));
        if (kind == 2) r.game->give("weapon/regimemachinegun", 1);
        GameInput go;
        go.forward = 1;
        if (kind == 1) r.run(0.5, go);
        r.run(4);
        CHECK(r.logged("hint own/walk") == (kind == 0 ? 1 : 0) && r.shown().empty() == (kind != 0));
        r.run(0.5, go);
        r.run(30);
        CHECK(r.logged("hint own/way_out") == 0 && r.shown().empty());
        r.run(20);
        CHECK(r.logged("hint own/way_out") == (kind < 2 ? 1 : 0));
        r.run(40);
        CHECK(r.shown().empty() && r.logged("hint own/") == (kind == 0 ? 2 : kind == 1 ? 1 : 0));  // once
    }
}

TEST(the_way_out_is_not_spoken_of_before_all_has_been_said) {
    School r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(r.start("", o));
    r.walk();
    r.run(35);
    for (int i = 0; i < 4; ++i) {  // one sentence after the other, with a moment between them
        r.game->message("", "What there is to know", 5);
        r.run(5.5);
        CHECK(r.shown().empty());
    }
    r.run(3.5);
    CHECK(r.logged("hint own/way_out") == 0);
    r.run(2);
    CHECK(r.logged("hint own/way_out") == 1 && !r.shown().empty());
}

TEST(who_keeps_falling_in_the_prison_hears_what_stops_the_turrets) {
    for (const int has : {0, 1, 2, 3}) {
        const bool plan = has != 1, some = has == 2, elsewhere = has == 3;
        School r;
        r.files["inventoryitem/inventory/recipes/emp_grenade"] = "{ edit = { recipe = \"emp\"; } }";
        r.files["recipe/emp"] = "{ edit = { produces = \"throwable/grenade/emp\"; ingredients = { num = 1; item[0] = { inventoryDecl = \"throwable/grenade/highexplosive\"; count = 3; } } } }";
        r.files["throwable/grenade/emp"] = "{ edit = { } }";
        r.assets.map = elsewhere ? "game/wasteland1/well" : "game/wasteland1/prison";
        Story story(*r.assets.decls);
        story.newGame(r.assets.map, "start");
        GameOptions o;
        o.story = &story;
        CHECK(r.start("", o));
        r.walk();
        if (plan) r.game->give("inventory/recipes/emp_grenade", 1, true);
        if (some) r.game->give("throwable/grenade/emp", 1, true);
        CHECK((r.game->inventory().count("throwable/grenade/emp") > 0) == some);
        for (int fall = 1; fall <= 4; ++fall) {
            for (int i = 0; i < 200 && r.game->playerAlive(); ++i) r.game->hurtPlayer(1000, {600, 0, 50}, kNoEntity), r.run(0.1);
            for (int i = 0; i < 20 && !r.game->playerAlive(); ++i) r.run(0.5);
            CHECK(r.game->playerAlive());
            r.run(8);  // once the message of the fall is gone
            CHECK(r.logged("hint own/prison_emp") == (plan && !some && !elsewhere && fall >= 3 ? 1 : 0));  // once
        }
    }
}

TEST(who_goes_to_the_prison_hears_which_gun_the_rounds_there_are_for) {
    const std::string job = "jobs/wasteland1/wellspring/rescuetheresistanceleader", gun = "weapon/regimemachinegun";
    for (const int has : {0, 1, 2, 3}) {
        const bool owns = (has & 1) != 0, machine = (has & 2) != 0;
        School r;
        r.files["job/" + job] = "{ edit = { } }";
        r.files["inventoryitem/inventory/monocular"] = "{ edit = { maxCount = 1; } }";
        r.files["inventoryitem/deployable/turret"] = "{ edit = { maxCount = 9; } }";
        r.files[gun] = "{ edit = { clipSize = 40; } }";
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        CHECK(r.start("", o));
        r.walk();
        if (owns) r.game->give(gun, 1);
        r.game->give("inventory/monocular", 1);  // that is no help
        if (machine) CHECK(r.game->give("deployable/turret", 1) == 1);
        r.run(2);
        CHECK(r.shown().empty());
        r.game->world().applyJob(job, JobState::Accepted);
        r.run(1);
        CHECK((r.shown().find("Authority machine gun") != std::string::npos) == !owns);
        CHECK((r.shown().find("sentry bots") != std::string::npos) == !machine);
        r.run(20);
        CHECK(r.shown().empty() && r.logged("hint own/prison_rounds") == (owns && machine ? 0 : 1));  // once
    }
}

namespace {

// A job that is about "dig", bandages for 10 dollars and the plan for them, and a gun that 100 rounds can be had for.
struct Outfitter : School {
    Outfitter(const std::string& map, const std::string& job, Deeds* deeds = nullptr) : story(*assets.decls) {
        assets.map = map;
        files["job/" + job] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/game/land/dig.map\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        files["jobnotes/go"] = "{ edit = { jobDeclReference = \"" + job + "\"; jobNoteString = \"#str_short\"; } }";
        files["inventoryitem/inventory/health/bandages"] = "{ edit = { displayName = \"#str_b\"; price = 10; maxCount = 20; } }";
        files["inventoryitem/inventory/ingredients/rag"] = "{ edit = { displayName = \"#str_rag\"; } }";
        files["inventoryitem/inventory/ingredients/spirit"] = "{ edit = { displayName = \"#str_spirit\"; } }";
        files["inventoryitem/inventory/recipes/bandages"] = "{ edit = { displayName = \"#str_b\"; recipe = \"bandages\"; } }";
        files["recipe/bandages"] = "{ edit = { produces = \"inventory/health/bandages\"; ingredients = { num = 2; item[0] = { inventoryDecl = \"inventory/ingredients/rag\"; } item[1] = { inventoryDecl = \"inventory/ingredients/spirit\"; } } } }";
        files["ammo/ammo/a"] = "{ edit = { projectileDecl = \"a\"; maxCount = 100; price = 5; } }";
        CHECK(assets.strings.load("{ \"#str_b\" \"Bandages\" \"#str_rag\" \"Rags\" \"#str_spirit\" \"Spirit\" \"#str_short\" \"Go there.\" }") > 0);
        story.newGame(map, "start");
        GameOptions o;
        o.story = &story, o.deeds = deeds;
        CHECK(start("", o));
        walk();
        name = job;
    }
    void take() { game->world().applyJob(name, JobState::Accepted); }
    int told() { return logged("hint own/few_bandages/" + name.substr(name.rfind('/') + 1)); }
    Story story;
    std::string name;
};

}  // namespace

TEST(who_has_few_bandages_before_a_long_fight_hears_of_the_shop) {
    const std::string job = "jobs/wasteland2/subwaytown/raidthegearheadvault";
    for (const int kind : {0, 1, 2, 3, 4}) {  // few; enough; he can also make them; only that; neither money nor parts
        Outfitter r("game/wasteland2/subway_town", job);
        r.game->give("inventory/health/bandages", kind == 1 ? 3 : 1);
        if (kind < 3) r.game->give("inventory/currency/currency_unit", 50);
        if (kind == 2 || kind == 3) r.game->give("inventory/recipes/bandages", 1, true), r.game->give("inventory/ingredients/rag", 1, true), r.game->give("inventory/ingredients/spirit", 1, true);
        r.run(2);
        CHECK(r.shown().empty());
        r.take();
        r.run(1);
        const char* const text[] = {"You have only 1 bandage. A shop here sells more.", "", "You have only 1 bandage. A shop here sells more, or you can make bandages from Rags and Spirit.", "You have only 1 bandage. You can make bandages from Rags and Spirit.", ""};
        CHECK(r.shown() == text[kind]);
        r.run(20);
        CHECK(r.shown().empty() && r.told() == (*text[kind] ? 1 : 0));  // once
    }
}

TEST(who_sets_out_with_few_supplies_hears_of_it_once) {
    for (const int kind : {0, 1, 2, 3}) {  // in the open; at the place; in another level; long after he came
        const char* const maps[] = {"game/land/land", "game/land/dig", "game/land/other", "game/land/land"};
        Outfitter r(maps[kind], "jobs/dig");
        r.game->give("inventory/currency/currency_unit", 50), r.game->give("inventory/health/bandages", 2);
        if (kind == 3) r.run(60);
        r.take();
        r.run(4);
        CHECK(r.shown() == (kind < 2 ? "You have only 2 bandages. Shops in town sell more." : ""));
        r.run(20);
        CHECK(r.told() == (kind < 2 ? 1 : 0));
    }
}

TEST(little_ammo_for_all_guns_counts_as_few_supplies) {
    for (const int kind : {0, 1, 2}) {  // little; enough; little, but plenty for another gun
        Outfitter r("game/land/dig", "jobs/dig");
        r.files["ammo/ammo/r"] = "{ edit = { projectileDecl = \"r\"; maxCount = 900; } }";
        r.game->give("inventory/currency/currency_unit", 50), r.game->give("inventory/health/bandages", 5);
        r.game->give("weapon/pistol"), r.game->give("ammo/a", kind == 1 ? 40 : 10);
        if (kind == 2) r.game->give("weapon/rifle"), r.game->give("ammo/r", 600);
        r.take();
        r.run(5);
        CHECK(r.shown() == (kind == 0 ? "You have little ammo. Shops in town sell more." : ""));
    }
}

TEST(who_can_have_sentry_bots_hears_of_them_before_the_fight_in_the_vault) {
    for (const int kind : {0, 1, 2, 3}) {  // no plan; the plan; a bot; a bot, but one was out just now
        Outfitter r("game/wasteland2/subway_town", "jobs/wasteland2/subwaytown/raidthegearheadvault");
        r.files["inventoryitem/deployable/sentrybot"] = "{ edit = { displayName = \"#str_b\"; maxCount = 9; entityDef = \"ai/bot\"; } }";
        r.files["entitydef/ai/bot"] = "{ class = \"idAI2\"; edit = { health = 300; startingInventory = { num = 1; item[0] = { inventoryDecl = \"weapon/w\"; } } } }";
        r.files["inventoryitem/inventory/recipes/sentrybot"] = "{ edit = { displayName = \"#str_b\"; recipe = \"sentrybot\"; } }";
        r.files["recipe/sentrybot"] = "{ edit = { produces = \"deployable/sentrybot\"; ingredients = { num = 1; item[0] = { inventoryDecl = \"inventory/ingredients/rag\"; } } } }";
        r.files["weapon/weapon/w"] = "{ edit = { initialAmmoDecl = \"ammo/a\"; } }";
        r.files["projectile/a"] = "{ edit = { hitscan = true; } }";
        r.game->give("inventory/health/bandages", 5);
        if (kind == 1) r.game->give("inventory/recipes/sentrybot", 1, true);
        if (kind >= 2) CHECK(r.game->give("deployable/sentrybot", kind) == kind);
        if (kind == 3) CHECK(r.game->useItem("deployable/sentrybot"));
        r.run(2);
        CHECK(r.shown().empty());
        r.take();
        r.run(1);
        const char* const text[] = {"", "The next fight is hard. Bring sentry bots: you have the schematic for them.", "The next fight is hard. Put out a sentry bot there: you have one.", ""};
        CHECK(r.shown() == text[kind]);
        r.run(20);
        CHECK(r.shown().empty() && r.logged("hint own/plaza_bots") == (*text[kind] ? 1 : 0));  // once
    }
}

TEST(who_carries_many_rounds_for_a_gun_he_has_not_hears_where_it_is_sold) {
    for (const int kind : {0, 1, 2, 3, 4}) {  // no money, and then he has it; too few; he owns it; not in a town; no money, but junk
        Outfitter r(kind == 3 ? "game/land/land" : "game/wasteland1/wellspring", "jobs/dig");
        const std::string gun = "weapon/regimemachinegun";
        r.files["weapon/" + gun] = "{ edit = { price = 500; initialAmmoDecl = \"ammo/r\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/r\"; clipSize = 40; } } } }";
        r.files["ammo/ammo/r"] = "{ edit = { projectileDecl = \"r\"; maxCount = 900; } }";
        if (kind == 2) r.game->give(gun, 1);
        r.game->give("ammo/r", kind == 1 ? 90 : 120, true);
        r.files["inventoryitem/inventory/sellable/cup"] = "{ edit = { sellPrice = 4; maxCount = 99; } }";
        if (kind == 4) r.game->give("inventory/sellable/cup", 2, true);
        const bool told = kind == 0 || kind == 4;
        r.run(1);
        CHECK(r.shown() == (!told ? "" : kind == 4 ? "You carry 120 rounds for the Authority machine gun. A shop here sells one for 500 dollars, and buys the junk you carry." : "You carry 120 rounds for the Authority machine gun. A shop here sells one for 500 dollars."));
        r.run(20);
        CHECK(r.shown().empty());
        r.game->give("inventory/currency/currency_unit", 500, true);
        r.run(1);
        CHECK(r.shown() == (told ? "You carry 120 rounds for the Authority machine gun. A shop here sells one for 500 dollars." : ""));
        r.run(20);
        CHECK(r.logged("hint own/idle_rounds") == (told ? 2 : 0));  // once each
    }
}

TEST(health_comes_back_sooner_below_hard) {
    for (const int skill : {0, 1, 2, 3}) {
        School r;
        GameOptions o;
        o.skill = skill;
        CHECK(r.start("", o));
        r.run(1);
        r.game->hurtPlayer(60, {100, 0, 40}, kNoEntity);
        const float low = r.game->hud().health;
        CHECK(low < 60);
        r.run(3.8);
        CHECK(r.game->hud().health == low);
        r.run(1.2);  // five seconds
        CHECK((r.game->hud().health > low + 8) == (skill < 2) && (skill < 2 || r.game->hud().health == low));
        r.run(2);  // seven
        CHECK(skill < 2 ? r.game->hud().health > low + 27 : std::fabs(r.game->hud().health - low - 6) < 1);
    }
}

TEST(who_lost_the_show_and_has_few_rounds_hears_where_to_get_some) {
    const std::string job = "jobs/wasteland1/wellspring/mutantcontest1";
    for (const int kind : {0, 1, 2}) {  // lost; with plenty of rounds; not lost
        School r;
        r.assets.map = "game/wasteland1/bash_tv_entrance";
        r.files["job/" + job] = "{ edit = { } }";
        r.files["ammo/ammo/a"] = "{ edit = { projectileDecl = \"a\"; maxInventoryCount = 200; } }";
        Story story(*r.assets.decls);
        story.newGame("game/wasteland1/bash_tv_entrance", "start");
        GameOptions o;
        o.story = &story;
        CHECK(r.start("", o));
        r.game->give("weapon/pistol");
        if (kind == 1) r.game->give("ammo/a", 150);
        r.game->world().applyJob(job, JobState::Accepted);
        if (kind != 2) r.game->world().applyJob(job, JobState::Failed);
        r.run(2);
        CHECK((r.shown().find("Low on ammo") != std::string::npos) == (kind == 0));
    }
}

TEST(who_loses_show_after_show_hears_that_it_can_be_easier) {
    for (const int lost : {2, 3}) {
        School r;
        r.assets.map = "game/wasteland1/bash_tv_entrance";
        Story story(*r.assets.decls);
        story.newGame("game/wasteland1/bash_tv_entrance", "start");
        story.setGameState(Game::kLostShows, lost);
        GameOptions o;
        o.story = &story;
        CHECK(r.start("", o));
        r.run(2);
        CHECK((r.shown().find("difficulty") != std::string::npos) == (lost == 3));
        r.run(20);
        CHECK(r.shown().empty() && r.logged("hint own/easier") == (lost == 3 ? 1 : 0));  // once
    }
}

TEST(who_falls_ten_times_in_one_place_hears_that_it_can_be_easier) {
    for (const int skill : {1, 2}) {
        School r;
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story, o.skill = skill;
        CHECK(r.start("", o));
        for (int fall = 1; fall <= 11; ++fall) {
            // Who has just got up is left alone for a while.
            for (int i = 0; i < 200 && r.game->playerAlive(); ++i) r.game->hurtPlayer(10000, {100, 0, 40}, kNoEntity), r.run(0.1);
            for (int i = 0; i < 200 && !r.game->playerAlive(); ++i) r.run(0.1);
            r.run(2);
            CHECK(r.game->fallsHere() == fall);
            CHECK(r.logged("hint own/easier") == (skill == 2 && fall >= 10 ? 1 : 0));
        }
    }
}

TEST(somebody_hurt_hears_of_bandages) {
    School r;
    CHECK(r.start(""));
    r.run(1);
    r.game->hurtPlayer(60, {100, 0, 40}, kNoEntity);
    r.run(1);
    CHECK(r.shown().empty());  // he has none
    CHECK(r.game->give("inventory/bandage", 1) == 1);
    r.run(1);
    CHECK(r.shown() == "Press the bandage button (first-aid kit) to use a bandage.");
}

// The data sends him to a menu that has another name here.
TEST(who_faces_a_lock_hears_how_to_make_what_it_takes) {
    for (const int bag : {0, 1, 2}) {  // no plan; a part is missing; all there
        School r;
        r.files["tutorialevent/lock_grinder"] = "{ edit = { bodyText = \"#str_short\"; } }";
        r.files["inventoryitem/inventory/recipes/lockgrinder"] = "{ edit = { recipe = \"lockgrinder\"; } }";
        r.files["inventoryitem/inventory/ingredients/gear"] = "{ edit = { displayName = \"#str_head\"; } }";
        r.files["recipe/lockgrinder"] = "{ edit = { produces = \"inventory/lockgrinder\"; ingredients = { num = 1; item[0] = { inventoryDecl = \"inventory/ingredients/gear\"; } } } }";
        CHECK(r.start(entity("lock", "idTarget_TutorialGui", at(0, 0, 0) + "declTutorial = \"lock_grinder\";\n")));
        if (bag > 0) r.game->give("inventory/recipes/lockgrinder", 1, true);
        if (bag > 1) r.game->give("inventory/ingredients/gear", 1, true);
        r.run(1);
        r.tell("lock");
        r.run(0.2);
        CHECK((r.shown().find("With its schematic and the parts") != std::string::npos) == (bag == 0));
        CHECK((r.shown().find("You still need Title.") != std::string::npos) == (bag == 1));
        CHECK((r.shown().find("open the inventory (bag)") != std::string::npos) == (bag != 1));
        CHECK((r.game->hud().hintPad.find("[Options]") != std::string::npos) == (bag != 1));
    }
}

TEST(who_carries_the_letter_hears_once_what_it_ends) {
    const std::string radio = "jobs/wasteland1/outrigger/repair_radio_tower", signal = "jobs/wasteland1/outrigger/signaling_the_guard_tower";
    const std::string gun = "There is still a shotgun to earn: repair the radio tower for A man in the Outrigger settlement. That job is gone once the Mayor has the message.";
    const std::string fetch = "Get your shotgun from A man in the Outrigger settlement before the Mayor has the message. After that it is lost.";
    const std::string plan = "There is still a recipe to earn: signal the guard tower for the Outrigger settlement. That job is gone once the Mayor has the message.";
    for (const int kind : {0, 1, 2, 3, 4, 5}) {  // not begun; not handed in; the second; both done; he has the gun; no letter
        Outfitter r("game/wasteland1/wasteland1", "jobs/wasteland1/hagar/dans_message");
        r.game->give("inventory/health/bandages", 9);
        r.files["job/" + radio] = "{ edit = { completeNPCName = \"#str_man\"; } }", r.files["job/" + signal] = "{ edit = { } }";
        CHECK(r.assets.strings.load("{ \"#str_man\" \"A man Outrigger\" }") > 0);
        if (kind == 1) r.game->world().applyJob(radio, JobState::ReadyToTurnIn);
        if (kind == 2 || kind == 3) r.game->world().applyJob(radio, JobState::Completed);
        if (kind == 3) r.game->world().applyJob(signal, JobState::Completed);
        if (kind == 4) r.game->give("weapon/regimeshotgun");
        if (kind != 5) r.take();
        r.run(8);
        CHECK(r.shown() == (kind == 0 ? gun : kind == 1 ? fetch : kind == 2 ? plan : ""));
        r.run(20);
        CHECK(r.shown().empty() && r.logged("hint own/last_call/") == (kind < 3 ? 1 : 0));
    }
}

TEST(who_moves_on_hears_once_of_the_race_he_leaves_behind) {
    const std::string rival = "jobs/wasteland1/wellspring/starkys_challenge", before = "jobs/wasteland1/wellspring/cuprinoneeded";
    for (const int kind : {0, 1, 2, 3, 4}) {  // open; won but not fetched; done; it was never offered; he has left
        Outfitter r("game/wasteland1/wellspring", "jobs/wasteland1/wellspring/retrieveresearchdata");
        const std::string flight = "jobs/wasteland1/wellspring/traveltosubwaytown";
        r.game->give("inventory/health/bandages", 9);
        r.files["job/" + rival] = r.files["job/" + before] = r.files["job/" + flight] = "{ edit = { } }";
        if (kind != 3) r.game->world().applyJob(before, JobState::Completed);
        if (kind == 1) r.game->world().applyJob(rival, JobState::ReadyToTurnIn);
        if (kind == 2) r.game->world().applyJob(rival, JobState::Completed);
        r.take();
        r.run(8);
        CHECK(r.shown().empty());  // he has not got it yet
        r.game->world().applyJob(r.name, kind == 0 ? JobState::ReadyToTurnIn : JobState::Completed);
        if (kind == 4) r.game->world().applyJob(flight, JobState::Accepted);
        r.run(8);
        CHECK((r.shown().find("still wants to race you") != std::string::npos) == (kind == 0) && (r.shown().find("Get your prize") == 0) == (kind == 1));
        r.run(20);
        CHECK(r.shown().empty() && r.logged("hint own/last_call/starky") == (kind < 2 ? 1 : 0));
    }
}

TEST(who_goes_to_the_blockade_hears_once_what_it_closes) {
    for (const int kind : {0, 1, 2, 3, 4}) {  // the song is open; also that is done; there is nothing to go to; only the card is left; both are
        const bool song = kind == 0 || kind == 4, card = kind > 2;
        Deeds deeds;
        Outfitter r("game/wasteland2/subway_town", "jobs/wasteland2/subwaytown/assault_the_bridge", &deeds);
        r.game->give("inventory/health/bandages", 9);
        if (!card) r.game->give("inventory/collectorcard/regime_mutant");
        if (!song) deeds.add("RAGE_STAT_MINIGAME_TWITCH_HARDEST_SONG_COMPLETE");
        if (kind != 2) r.take();
        r.run(8);
        CHECK((r.shown().find("Strum, the banjo game, in Subway Town will be closed") == 0) == song && (r.shown().find("collector card") != std::string::npos) == card);
        r.run(20);
        CHECK(r.shown().empty() && r.logged("hint own/last_call/blockade") == (song || card ? 1 : 0));
    }
}

TEST(who_leaves_the_things_on_the_table_hears_of_them) {
    for (const int kind : {0, 1, 2}) {  // walks off; stays there; has taken all
        Outfitter r("game/wasteland1/wasteland1", "jobs/wasteland1/hagar/quell_bandit_threat");
        r.game.reset();
        GameOptions o;
        o.story = &r.story;
        CHECK(r.start(kind == 2 ? "" : entity("dan_sixpack_1", "idProp_Moveable", at(kind == 1 ? 100 : 600, 0, 40) + "inventoryDecl = \"ammo/a\";"), o));
        r.walk();
        r.game->give("weapon/pistol"), r.game->give("inventory/currency/currency_unit", 50);
        r.take();
        r.run(8);
        CHECK((r.shown().find("on the table") != std::string::npos) == (kind == 0));
        r.run(20);
        CHECK(r.shown().empty() && r.told() == 0);  // and nothing of shops
    }
}

TEST(a_hint_that_nobody_could_read_comes_again) {
    School r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    const std::string level = School::lesson("item") + School::lesson("jump");
    r.files["tutorialevent/lesson/item"] = "{ edit = { bodyText = \"#str_short\"; requiredInventoryItem = \"inventory/thing\"; } }";
    const auto begin = [&] {
        CHECK(r.start(level, o));
        r.walk();
        r.run(1);
    };
    begin();
    r.tell("jump");
    r.run(1);
    CHECK(r.shown().find("jump button") != std::string::npos);
    // He is in the next level before he has read it: there it comes by itself. A save knows of it as well.
    for (int level2 = 2; level2 <= 3; ++level2) {
        std::string error;
        CHECK(story.load(story.save(), error));
        begin();
        CHECK(r.shown().find("jump button") != std::string::npos);
    }
    // Three times are enough.
    begin();
    CHECK(r.shown().empty() && r.logged("hint lesson/jump") == 3);
}

TEST(a_hint_that_was_read_or_followed_does_not_come_again) {
    for (const bool follows : {false, true}) {
        School r;
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        CHECK(r.start(School::lesson("jump"), o));
        r.walk();
        r.run(1);
        r.tell("jump");
        r.run(0.5);
        GameInput in;
        in.jump = follows;
        r.run(follows ? 0.1 : 3.2, in);
        CHECK(story.gameState("hint/lesson/jump") == 1);
        CHECK(r.start(School::lesson("jump"), o));
        r.walk();
        r.run(2);
        CHECK(r.shown().empty() && r.logged("hint lesson/jump") == 1);
    }
}

TEST(who_tries_the_lock_is_told_by_it_and_not_twice) {
    School r;
    r.files["tutorialevent/lock_grinder"] = "{ edit = { bodyText = \"#str_short\"; } }";
    CHECK(r.start(entity("lock", "idTarget_TutorialGui", at(0, 0, 0) + "declTutorial = \"lock_grinder\";\n")));
    r.walk();
    r.run(3);
    r.tell("lock");
    r.run(0.2);
    CHECK(r.shown().find("lock grinder") != std::string::npos);
    r.game->world().emit(Event::Type::Signal, r.game->world().find("lock")->id, r.game->world().player(), "grind");
    r.run(1);
    CHECK(r.shown().empty());
    r.tell("lock");
    r.run(10);
    CHECK(r.shown().empty());
}

// That the game saves by itself is nothing for the middle of a fight. It waits, for however long that takes.
TEST(what_does_not_help_in_a_fight_waits_for_its_end) {
    School r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(r.start(entity("guy", "idAI2", at(900, 0, 0) + facing(1, 0) + carries("weapon/pistol") + "health = 60;") + School::lesson("jump") +
                      entity("save", "idTarget_TutorialGui", at(0, 0, 0) + "declTutorial = \"wl1/ghost/save\";\n"), o));
    r.walk();
    r.run(1);
    r.game->placePlayer(r.bandit("guy").feet() + Vec3{300, 0, 0}, kPi);
    for (int i = 0; i < 600 && !r.bandit("guy").threatens(); ++i) r.run(1 / 60.0);
    CHECK(r.bandit("guy").threatens());
    r.tell("save"), r.tell("jump");
    r.run(0.3);
    CHECK(r.shown().find("jump button") != std::string::npos);  // that one may
    for (int i = 0; i < 50; ++i) {
        Actor& me = *r.game->world().get(r.game->world().player())->actor;
        me.health = me.maxHealth;
        r.run(1);
        if (r.bandit("guy").threatens()) CHECK(r.shown().find("saves by itself") == std::string::npos);
    }
    r.game->world().damage(r.game->world().find("guy")->id, 10000, r.game->world().player());
    r.run(1);
    CHECK(r.bandit("guy").dead() && r.shown().empty());
    r.run(3);
    CHECK(r.shown().find("saves by itself") != std::string::npos);
}
