// How the game ends, with a level made of the two signals of the last one.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/town/credits.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const std::string kEnd = entity("done", "idTarget_CompleteGame", "") + entity("menu", "idTarget_Disconnect", "");

GameInput use() {
    GameInput in;
    in.use = true;
    return in;
}

}  // namespace

TEST(the_game_ends_and_goes_back_to_the_menu) {
    Rig r;
    CHECK(r.start(kEnd));
    r.run(0.5);
    // Nothing without the first of the two.
    r.game->world().activateByName("menu", kNoEntity);
    r.run(0.5);
    CHECK(!r.game->hud().film && r.game->calm());
    r.game->world().activateByName("done", kNoEntity);
    r.run(1);
    CHECK(!r.game->hud().film && !r.game->calm());
    r.game->world().activateByName("menu", kNoEntity);
    // The button is still down from the film.
    r.run(3, use());
    const HudState h = r.game->hud();
    CHECK(h.film && h.fade == 1 && !h.title.empty() && !h.prompt.empty() && !r.game->finished());
    r.run(0.1);
    r.run(0.1, use());
    CHECK(r.game->finished());
    std::string error;
    CHECK(r.game->start({}, error) && !r.game->finished() && r.game->hud().title.empty());
}

TEST(the_end_comes_without_its_films_too) {
    Rig r;
    CHECK(r.start(kEnd));
    r.game->world().activateByName("done", kNoEntity);
    r.run(50);
    CHECK(!r.game->hud().film);
    r.run(15);
    CHECK(r.game->hud().fade == 1 && !r.game->finished());
}

TEST(the_credits_roll_by_after_the_end) {
    Rig r;
    r.files["credits/credits"] = "{ edit = { creditList = { num = 9; item[0] = { entryType = \"CREDIT_HEADING\"; localizedStr = \"#str_team\"; entry0 = \"TEAM\"; } "
                                 "item[2] = { entryType = \"CREDIT_SUBHEADING\"; entry0 = \"Work\"; } item[3] = { entryType = \"CREDIT_SINGLE\"; entry0 = \"Somebody\"; } "
                                 "item[4] = { entryType = \"CREDIT_DOUBLE\"; entry0 = \"One\"; entry1 = \"Two\"; } item[6] = { entryType = \"CREDIT_IMAGE\"; } item[8] = { entryType = \"CREDIT_SINGLE\"; entry0 = \"Last\"; } } } }";
    CHECK(r.assets.strings.load("{ \"#str_team\" \"The Team\" }") == 1);
    CHECK(r.start(kEnd));
    const std::vector<CreditLine> lines = readCredits(*r.assets.decls, r.assets.strings);
    CHECK(lines.size() == 5 && lines[0].text == "The Team" && lines[0].kind == CreditLine::Kind::Heading && lines[1].before == 1 && lines[2].before == 0);
    CHECK(lines[3].kind == CreditLine::Kind::Pair && lines[3].second == "Two" && lines[4].before == 3);
    r.game->world().activateByName("done", kNoEntity);
    r.game->world().activateByName("menu", kNoEntity);
    r.run(3);
    CHECK(!r.game->screen() && !r.game->hud().title.empty());
    r.run(5);  // by itself
    Screen* s = r.game->screen();
    CHECK(s && !r.game->finished() && r.game->hud().fade == 1 && r.game->hud().title.empty());
    if (!s) return;
    const ScreenSize size{800, 400};
    float before = 1e9f;
    for (int i = 0; i < 8; ++i) {
        const Page p = s->page(size);
        const Widget* first = p.find("line0");
        if (first) CHECK(first->at.y < before && first->at.y >= 0 && first->at.bottom() <= 400), before = first->at.y;
        CHECK(p.find("close") && p.find("close")->at.x > 700);
        r.run(0.5);
    }
    CHECK(before < 1e9f);
    r.run(30);
    CHECK(!r.game->screen() && r.game->finished());
    // Or at once.
    std::string error;
    CHECK(r.game->start({}, error));
    r.game->world().activateByName("done", kNoEntity);
    r.game->world().activateByName("menu", kNoEntity);
    r.run(8);
    CHECK(r.game->screen() != nullptr);
    if (Screen* again = r.game->screen()) again->page(size), again->key(PadKey::B);
    r.run(0.1);
    CHECK(r.game->finished());
}
