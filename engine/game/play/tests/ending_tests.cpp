// How the game ends, with a level made of the two signals of the last one.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"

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
    CHECK(!r.game->hud().film && !r.game->calm() && !r.game->hud().theEnd);
    r.game->world().activateByName("menu", kNoEntity);
    // The button is still down from the film.
    r.run(3, use());
    const HudState h = r.game->hud();
    CHECK(h.theEnd && h.film && h.fade == 1 && !h.title.empty() && !h.prompt.empty() && !r.game->finished());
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

TEST(the_names_roll_by_at_the_end) {
    Rig r;
    r.files["credits/credits"] = "{ edit = { creditList = { num = 6; item[0] = { entryType = \"CREDIT_HEADING\"; localizedStr = \"#str_none\"; entry0 = \"A TEAM\"; }"
        " item[2] = { entryType = \"CREDIT_DOUBLE\"; entry0 = \"One\"; entry1 = \"Two\"; } item[4] = { entryType = \"CREDIT_IMAGE\"; } item[-3] = { entry0 = \"No\"; } } } }";
    CHECK(r.start(kEnd));
    r.game->world().activateByName("done", kNoEntity);
    r.game->world().activateByName("menu", kNoEntity);
    r.run(0.1);
    Screen* s = r.game->screen();
    CHECK(s && s->moving() && s->pauses() && r.game->music() == "music/credits");
    const auto at = [&](const char* id) {
        const Page p = r.game->screen()->page({800, 400});
        const Widget* w = p.find(id);
        return w ? w->at.y : -1000.0f;
    };
    CHECK(at("end") > 0 && at("a0") > at("end") && at("b2") == at("a2") && at("a2") > at("a0") && at("a4") == -1000);
    const float before = at("a0");
    r.run(5);
    CHECK(at("a0") < before && at("end") < at("a0"));
    // To the end it closes by itself; a press does it earlier.
    r.run(12);
    CHECK(r.game->finished() && !r.game->screen());
    CHECK(r.start(kEnd));
    r.game->world().activateByName("done", kNoEntity);
    r.game->world().activateByName("menu", kNoEntity);
    r.run(0.1);
    r.game->screen()->page({800, 400}), r.game->screen()->press("leave");
    r.run(0.1);
    CHECK(r.game->finished());
}
