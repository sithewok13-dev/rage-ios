// Getting up again with the defibrillator, see defib_part.cpp.
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

struct Defib : Rig {
    explicit Defib(bool has = true) {
        if (has) files["entitydef/player"] = "{ edit = { defibValues = { rechargeTime = 10; dmgDefib = \"zap\"; } } }";
        files["damage/zap"] = "{ edit = { maxDamage = 300; radius = 256; } }";
        files["damage/spikes"] = "{ edit = { maxDamage = 1000; ignoreDefib = true; } }";
        files["defibupgrade/defibupgrade/doublecharge"] = files["defibupgrade/doublecharge"] = "{ edit = { maxCharge = 200; } }";
    }
    HudState::Rise rise() const { return game->hud().rise; }
    void fall(const char* by = "foe") {
        game->world().damage(game->world().player(), 1000, game->world().find(by)->id);
        run(0.1);
    }
    // Until it is over; `wrong` swipes first. False: it was a death.
    bool follow(int wrong = 0, bool hold = true, bool one = false) {
        for (int i = 0; i < 1500 && rise().on; ++i) {
            const HudState::Rise r = rise();
            GameInput in;
            if (r.arrows && i % 2) {
                in.riseLeft = wrong > 0 ? uint8_t(r.left % 4 + 1) : r.left;
                if (wrong-- <= 0) in.riseRight = r.right;
            }
            (one ? in.riseHalf : in.riseHold) = hold && r.holding;
            run(1 / 60.0, in);
        }
        return game->playerAlive();
    }
    float health() const { return game->hud().health / game->hud().maxHealth; }
};
const std::string kFoe = entity("foe", "idAI2", at(100, 0, 10));

}  // namespace

TEST(who_falls_can_get_up_again_where_he_lies) {
    Defib r;
    CHECK(r.start(kFoe));
    r.run(0.2);
    CHECK(r.game->hud().defibs == 1 && !r.rise().on);
    r.fall();
    CHECK(!r.game->playerAlive() && r.rise().on && r.game->rising());
    // Whoever has a controller is not told of thumbs.
    const HudState told = r.game->hud();
    CHECK(told.text.find("thumbs") != std::string::npos && told.text.find("stick") == std::string::npos);
    CHECK(told.textPad.find("sticks") != std::string::npos && told.textPad.find("triggers") != std::string::npos && told.textPad.find("thumb") == std::string::npos);
    CHECK(r.follow());
    CHECK(!r.game->rising() && !r.rise().on && r.game->phase() == Game::Phase::Playing);
    uint64_t beats = 0, begun = 0, stopped = 0;
    for (const SoundCue& c : r.game->takeSounds()) {
        if (c.kind == SoundCue::Kind::Play && c.sound == "items/defib/heartbeep") beats = c.owner, ++begun;
        if (c.kind == SoundCue::Kind::StopLoops && beats && c.owner == beats) ++stopped;
    }
    CHECK(beats && begun == 1 && stopped == 1);  // its recording goes on by itself
    CHECK_NEAR(r.health(), 1, 0.05);
    CHECK(r.game->hud().defibs == 0);
    r.run(2);
    r.fall();  // it is empty now
    CHECK(!r.rise().on && !r.game->playerAlive());
    r.run(5);
    CHECK(r.game->playerAlive());
}

// With one hand the arrows go one after the other anyway.
TEST(who_has_only_one_hand_gets_up_too) {
    double took[2];
    for (const bool one : {false, true}) {
        Defib r;
        CHECK(r.start(kFoe));
        r.run(0.2);
        r.fall();
        const double begun = r.game->seconds();
        CHECK(r.follow(0, true, one));
        took[one] = r.game->seconds() - begun;
    }
    CHECK(took[1] > took[0]);
}

TEST(the_shock_is_for_enemies_only) {
    Defib r;
    r.files["faction/faction/settlers"] = "{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_LIKE\"; } } } } }";
    CHECK(r.start(entity("foe", "idAI2", at(100, 0, 10)) + entity("far", "idAI2", at(900, 0, 10)) + entity("friend", "idAI2", at(0, 100, 10) + "faction = { myFaction = \"faction/settlers\"; } factionType = \"FACTIONTYPE_BANDIT\";\n")));
    r.run(0.2);
    const EntityId foe = r.game->world().find("foe")->id, far = r.game->world().find("far")->id, pal = r.game->world().find("friend")->id;
    CHECK(r.game->hostile(foe, r.game->world().player()) && !r.game->hostile(pal, r.game->world().player()));
    r.fall();
    CHECK(r.follow());
    r.run(0.1);
    const auto dead = [&](EntityId id) { const Entity* e = r.game->world().get(id); return !e || !e->actor || e->actor->dead; };
    CHECK(dead(foe) && !dead(far) && !dead(pal));
}

TEST(errors_cost_health_and_time_runs_out) {
    Defib r;
    CHECK(r.start(kFoe));
    r.run(0.2);
    r.fall();
    CHECK(r.follow(3));
    CHECK(r.health() < 0.8f && r.health() > 0.2f);
    Defib late;
    CHECK(late.start(kFoe));
    late.run(0.2);
    late.fall();
    CHECK(!late.follow(0, false));  // never holds on
    late.run(5);
    CHECK(late.game->playerAlive() && late.game->hud().defibs == 1);  // back at the start, and nothing was used
}

TEST(no_defibrillator_without_one_nor_against_what_forbids_it) {
    Defib without(false);
    CHECK(without.start(kFoe));
    without.run(0.2);
    CHECK(without.game->hud().defib < 0);
    without.fall();
    CHECK(!without.rise().on);
    Defib r;
    CHECK(r.start(entity("foe", "idTrigger_Hurt", at(3000, 0, 10) + "damageDecl = \"spikes\";\n")));
    r.run(0.2);
    r.fall();
    CHECK(!r.rise().on && !r.game->playerAlive());
    // Nor in the middle of what would only take him again; beside it there is.
    for (const bool within : {true, false}) {
        Defib fire;
        CHECK(fire.start(entity("foe", "idTrigger_Hurt", at(within ? 0 : 400, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } damageDecl = \"faint\"; triggerOnce = false; wait = 1;\n")));
        fire.run(0.2);
        fire.fall();
        CHECK(fire.rise().on == !within && !fire.game->playerAlive());
    }
}

TEST(the_defibrillator_charges_and_the_campaign_remembers) {
    Defib r;
    r.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(r.start(kFoe, o));
    r.run(0.2);
    CHECK(r.game->hud().defibs == 1);  // as in a save from before there was one
    r.fall();
    CHECK(r.follow());
    CHECK(story.gameState("engine/defib_used") == 100);
    r.run(5);
    CHECK(story.gameState("engine/defib_used") > 40 && story.gameState("engine/defib_used") < 60);
    Defib next;
    o.story = &story;
    CHECK(next.start(kFoe, o));
    next.run(0.1);
    CHECK_NEAR(next.game->hud().defib, 0.5, 0.1);
    next.run(6);
    CHECK(next.game->hud().defibs == 1);
}
