// The "Legends of the Wasteland", with a made-up one.
#include <cmath>

#include "engine/game/play/campaign.h"
#include "engine/game/play/legend.h"
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/play/tryout.h"
#include "engine/game/world/legend.h"

using namespace rage;
using namespace rage::game;
using rig::at;
using rig::entity;
using rig::target;

namespace {

Field fields(const std::string& text) {
    Decl d;
    std::string error;
    CHECK(d.parse(text, error));
    return fieldsFrom(&d.root());
}

LegendRules rules() {
    LegendRules r;
    const Field scoring = fields("edit = { events = { doubleKill = 10; tripleKill = 20; quadKill = 30; killingSpree = 40; }"
                                 " multiplier = { covertPoints = 5; brutalPoints = 7; incapacitatePoints = -150; takenNormalDamageScale = 1;"
                                 " takenDamageTable = { num = 2; item[0] = { numTimesHit = 3; multiplier = 2; } item[1] = { numTimesHit = 1; multiplier = 0; } } }"
                                 " multiplierPointsPerLevel = 100; maxMultiplierPoints = 300; }");
    const Field challenge = fields("scoreRating = { num = 2; item[0] = { points = 200; rating = \"#second\"; } item[1] = { points = 100; rating = \"#first\"; } }");
    r.read(&scoring, &challenge);
    return r;
}

// Two things to find, a clock that a step starts, and a place to get to.
struct Legend {
    rig::Rig rig;
    Story story{*rig.assets.decls};

    bool start(bool help = true, int harm = 0) {
        rig.assets.map = "game/online/made_up_coop";
        rig.files["onlinecoopscoring/made_up"] = "{ edit = { multiplierPointsPerLevel = 100; maxMultiplierPoints = 300; } }";
        CHECK(rig.assets.strings.load("{ \"#str_status\" \"%d of %d found\" \"#str_go\" \"Get there\" }") > 0);
        story.startAt(rig.assets.map, "start", {}, {});
        if (harm > 0) story.setGameState(kLegendHarm, harm);
        GameOptions o;
        o.story = &story, o.help = help;
        return rig.start(
            entity("challenge", "idGameChallenge_Coop",
                   "scoring = \"made_up\"; collectibleStatusMessage = \"#str_status\"; scoreRating = { num = 1; item[0] = { points = 0; rating = \"#first\"; } }"
                   " spawnPoints = { num = 2; item[0] = { entity = \"one\"; } item[1] = { entity = \"two\"; } }"
                   " collectibleList = { num = 2; item[0] = { collectible = \"near\"; } item[1] = { collectible = \"far\"; } }") +
                entity("one", "idPlayerStart", at(300, 0, 10)) + entity("two", "idPlayerStart", at(-300, 0, 10)) +
                entity("bag", "idCoopStartingInventory", "mirrorPlayerOne = true; playerOneItemList = { num = 2; item[0] = { item = \"weapon/pistol\"; } item[1] = { item = \"ammo/a\"; count = 10; } }") +
                entity("near", "idProp_OnlineCollectible", at(500, 0, 0) + "inventoryDecl = \"thing/near\"; clipModelInfo = { clipModelName = \"test/box\"; }") +
                entity("far", "idProp_OnlineCollectible", at(500, 900, 0) + "inventoryDecl = \"thing/far\"; clipModelInfo = { clipModelName = \"test/box\"; }") +
                entity("begins", "idTarget_Count", "targets = { num = 2; item[0] = \"clock\"; item[1] = \"says\"; }") +
                entity("clock", "idTarget_BombTimer", "timerLength = 5000; failTarget = \"lost\";") +
                entity("says", "idInfoPointOfInterest", at(900, 0, 0) + "text = \"#str_go\"; poiType = \"POI_PRIMARY_OBJECTIVE\";") +
                entity("lost", "idTarget_GameChallengeGameOver", "failure = true;") + entity("won", "idTarget_GameChallengeGameOver", "failure = false;") +
                entity("there", "idTrigger_Multiplayer", at(900, 0, 0) + target("won") + "clipModelInfo = { clipModelName = \"test/box\"; }"),
            o);
    }
    Game& game() { return *rig.game; }
    bool over() const { return story.gameState(kLegendOver) != 0; }
};

}  // namespace

TEST(a_legend_counts_as_its_data_says) {
    LegendScore s(rules());
    using Deed = LegendScore::Deed;
    s.killed({});
    CHECK(s.points() == 25 && s.factor() == 1 && !s.rank() && s.take().empty());
    LegendScore::Kill head;
    head.head = true;
    s.tick(2), s.killed(head);  // the second of two: 50 and 10
    CHECK(s.points() == 85 && s.heads() == 1 && s.several() == 1 && s.take() == (std::vector<Deed>{Deed::Head, Deed::Double}));
    s.tick(2), s.killed({});  // 25 and 20, and with these there are more than a hundred
    CHECK(s.points() == 130 && s.factor() == 2 && s.take() == (std::vector<Deed>{Deed::Triple, Deed::Up}));
    CHECK(s.rank() && s.rank()->name == "#first");
    s.tick(10), s.killed({});  // on its own again, twice
    CHECK(s.points() == 180 && s.several() == 1);
    // The first two hits are for nothing, the third takes twice what it does.
    s.take(), s.hurt(40), s.hurt(40);
    CHECK(s.factor() == 2);
    s.hurt(40);
    CHECK(s.factor() == 1 && s.take() == std::vector<Deed>{Deed::Down});
    for (int i = 0; i < 20; ++i) s.tick(10), s.killed(head);
    CHECK(s.factor() == 4);  // and never more
    s.fell();
    CHECK(s.factor() == 2 && s.falls() == 1 && s.rank()->name == "#second");
    s.hurt(-5), s.hurt(NAN);
    CHECK(s.factor() == 2);
    CHECK(clockText(665) == "11:05" && clockText(0.2) == "0:01" && clockText(-3) == "0:00" && !clockText(NAN).empty());
    LegendRules none;
    none.read(nullptr, nullptr);
    CHECK(none.perLevel > 0 && none.ranks.empty());
}

TEST(a_legend_is_won_by_one_alone) {
    Legend l;
    CHECK(l.start());
    l.rig.run(0.2);
    CHECK(length(l.game().playerFeet() - Vec3{300, 0, 0}) < 20);
    // What both of them start with, and one gun of each kind, in his hands.
    CHECK(l.game().inventory().count("weapon/pistol") == 1 && l.game().inventory().count("ammo/a") == 20);
    CHECK(l.game().hud().objective == "0/2 · 0 ×1");
    l.rig.run(1);
    CHECK(l.game().hud().way && l.game().hud().objective.find("Get there") == std::string::npos);
    l.game().world().activateByName("begins", kNoEntity);
    l.rig.run(0.1);
    CHECK(l.game().hud().objective.find("0:05 · 0/2 · 0 ×1 · Get there") == 0);
    l.game().placePlayer({500, 0, 1}, 0);
    l.rig.run(0.5);
    CHECK(l.game().inventory().count("thing/near") == 1 && l.game().hud().objective.find(" · 1/2 · ") != std::string::npos);
    CHECK(!l.game().screen() && !l.over());
    l.game().placePlayer({900, 0, 1}, 0);
    l.rig.run(0.5);
    CHECK(l.rig.logged("legend: won") == 1 && l.game().screen() && !l.over());
    l.game().screen()->page({800, 400});
    l.game().screen()->press("go");
    l.rig.run(0.2);
    CHECK(l.over() && !l.game().screen());
    l.rig.run(8);  // the clock stands, or is of no more use
    CHECK(l.rig.logged("legend: lost") == 0);
}

TEST(a_legend_is_lost_when_the_time_is_up) {
    Legend l;
    CHECK(l.start());
    l.game().world().activateByName("begins", kNoEntity);
    l.rig.run(4.5);
    CHECK(!l.game().screen());
    l.rig.run(1);
    CHECK(l.rig.logged("legend: lost, out of time") == 1 && l.game().screen());
}

TEST(a_legend_is_lost_by_who_falls_with_nothing_to_bring_him_back) {
    Legend l;
    CHECK(l.start());
    l.rig.run(0.5);
    l.game().world().damage(l.game().world().player(), 1000, kNoEntity);
    l.rig.run(1);
    CHECK(!l.game().playerAlive() && !l.game().screen());
    l.rig.run(3);
    CHECK(l.rig.logged("legend: lost, fallen") == 1 && l.game().screen());
}

// The half of what two would have shared, unless he wants no help.
TEST(alone_in_a_legend_half_the_harm_is_done) {
    for (const bool help : {false, true}) {
        Legend l;
        CHECK(l.start(help));
        l.rig.run(0.2);
        CHECK(l.game().mercy() == (help ? 0.5f : 1.0f));
    }
}

TEST(a_legend_may_be_harder_than_others) {
    Legend l;
    CHECK(l.start(true, 65));
    l.rig.run(0.2);
    CHECK(std::fabs(l.game().mercy() - 0.65f) < 0.001f);
}

// To the lines of the level one after another, to what it points out before these, and to ammunition when there is none left.
TEST(in_a_legend_the_arrow_leads_on) {
    Legend l;
    rig::Rig& r = l.rig;
    r.assets.map = "game/online/made_up_coop";
    l.story.startAt(r.assets.map, "start", {}, {});
    GameOptions o;
    o.story = &l.story;
    const std::string box = "clipModelInfo = { clipModelName = \"test/box\"; }";
    CHECK(r.start(entity("challenge", "idGameChallenge_Coop", "") +
                      entity("bag", "idCoopStartingInventory", "mirrorPlayerOne = true; playerOneItemList = { num = 1; item[0] = { item = \"weapon/pistol\"; } }") +
                      entity("second", "idTrigger", at(0, 900, 0) + target("works") + box) + entity("first", "idTrigger", at(0, 400, 0) + target("works") + box) +
                      entity("idle", "idTrigger", at(0, 200, 0) + box) + entity("hurts", "idTrigger_Hurt", at(200, 0, 0) + target("works") + box) + entity("works", "idTarget_Count", "") +
                      entity("there", "idInfoPointOfInterest", at(900, 0, 0) + "text = \"#str_go\";") + entity("line", "idInfoPointOfInterest", at(-900, 0, 0) + "text = \"#str_go\"; poiType = \"INFO_POI_PRIMARY\";") +
                      entity("case", "idLoot_ItemCase", at(0, -500, 0) + box + "caseContents = { num = 1; item[0] = { itemDecl = \"ammo/a\"; count = 200; } }"),
                  o));
    const auto to = [&] {
        Vec3 at;
        return r.game->part("legend")->goal(*r.game, at) ? r.game->world().get(r.game->part("legend")->goalThing())->name : std::string("nothing");
    };
    World& w = r.game->world();
    r.run(1.5);
    CHECK(to() == "case");
    w.use(w.find("case")->id, w.player());
    r.run(1.5);
    CHECK(r.game->inventory().count("ammo/a") >= 200 && to() == "first");
    r.game->placePlayer({0, 400, 1}, 0);
    r.run(3);
    CHECK(to() == "second");
    w.activateByName("line", kNoEntity);  // that is only to be read
    r.run(3);
    CHECK(to() == "second");
    w.activateByName("there", kNoEntity);
    r.run(0.5);
    CHECK(to() == "there");
    r.game->placePlayer({900, 0, 1}, 0);
    r.run(3);
    CHECK(to() == "second");
}

TEST(a_legend_has_its_own_files) {
    CHECK(findTryOut("resupply") && findTryOut("toy"));
    CHECK(isLegendMap("game/online/made_up_coop") && !isLegendMap("game/online/made_up") && !isLegendMap("game/made_up_coop") && !isLegendMap("game/online/_coop"));
    CHECK(Campaign::levelOf("game/online/made_up_coop") == "mp:game/online/made_up_coop" && Campaign::levelOf("game/town") == "sp:game/town");
    for (const TryOut& t : tryOuts()) CHECK(t.harm > 0 && t.harm <= 100);
    for (const TryOut& t : tryOuts()) CHECK(Campaign::finished(t.map) && isLegendMap(t.map) == !t.legend.empty());
    CHECK(!Campaign::finished("game/online/made_up_coop"));
}
