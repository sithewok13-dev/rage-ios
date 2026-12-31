// Getting up again with the defibrillator, see defib_part.cpp.
#include <cmath>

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
    // Until it is over: `swipes` right ones at the most, after as many wrong ones; then a tap when the light is so far from
    // its mark (0..1), or none.
    bool follow(int swipes = 100, int wrong = 0, float off = 0, bool taps = true, bool one = false) {
        bool pressed = false;
        for (int i = 0; i < 1500 && rise().on; ++i) {
            const HudState::Rise r = rise();
            GameInput in;
            if (r.arrows && i % 6 == 0) {
                if (wrong > 0) in.riseLeft = uint8_t(r.left % 4 + 1), --wrong;
                else if (swipes > 0) (swipes % 2 ? in.riseLeft : in.riseRight) = swipes % 2 ? r.left : r.right, --swipes;
            }
            if (r.aiming) aimed += 1 / 60.0;
            const bool now = taps && r.aiming && aimed > 0.5 && !pressed && std::fabs(std::fabs(r.light - r.mark) - off) < 0.03f;
            (one ? in.riseHalf : in.riseHold) = now, pressed |= now;
            most = std::max(most, r.charge);
            game->update(1 / 60.0f, in);  // as pictures come: steps are rarer while all is slow
        }
        return game->playerAlive();
    }
    double aimed = 0;  // seconds with the light
    float most = 0;    // charge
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
    CHECK(told.textPad.find("sticks") != std::string::npos && told.textPad.find("trigger") != std::string::npos && told.textPad.find("thumb") == std::string::npos);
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

// One thumb after the other, and one for the tap.
TEST(who_has_only_one_hand_gets_up_too) {
    Defib r;
    CHECK(r.start(kFoe));
    r.run(0.2);
    r.fall();
    CHECK(r.follow(100, 0, 0, true, true));
    CHECK_NEAR(r.health(), 1, 0.05);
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

TEST(charge_and_aim_are_what_comes_back) {
    const auto share = [](int swipes, int wrong, float off, bool taps) {
        Defib r;
        CHECK(r.start(kFoe));
        r.run(0.2);
        r.fall();
        CHECK(r.follow(swipes, wrong, off, taps));  // in any case
        CHECK(r.game->hud().defibs == 0);
        CHECK(taps || (r.aimed > 1.9 && r.aimed < 4));
        return std::pair<float, float>(r.health(), r.most);
    };
    const auto full = share(100, 0, 0, true);
    CHECK_NEAR(full.first, 1, 0.03);
    // 0.2 is ten of the fifty places.
    const auto near = share(100, 0, 0.2f, true), errors = share(100, 5, 0, true), few = share(7, 0, 0, true), none = share(0, 0, 0, true), never = share(100, 0, 0, false);
    CHECK_NEAR(near.first, 0.75f, 0.03);
    CHECK(errors.second > 0.7f);                                      // he had the time to make up for them
    CHECK(few.second > 0.5f && few.second < 0.57f && few.first < 0.5f);  // and then he did nothing for long
    CHECK_NEAR(none.first, 0.1f, 0.02);
    CHECK_NEAR(never.first, 0.1f, 0.02);
}

// It must not look as if the game hung.
TEST(who_does_nothing_is_up_again_soon) {
    Defib r;
    CHECK(r.start(kFoe));
    r.run(0.2);
    r.fall();
    int pictures = 0, arrows = 0;
    for (; pictures < 2000 && r.rise().on; ++pictures) {
        CHECK(!r.game->hud().text.empty() && !r.rise().aiming);  // without a charge there is nothing to aim for
        arrows += r.rise().arrows;
        r.game->update(1 / 60.0f, {});
    }
    CHECK(r.game->playerAlive() && std::abs(arrows - 480) < 8 && std::abs(pictures - 960) < 12);  // the first time: eight seconds to read
    CHECK_NEAR(r.health(), 0.1f, 0.02);
}

TEST(a_swipe_ends_the_reading) {
    Defib r;
    CHECK(r.start(kFoe));
    r.run(0.2);
    r.fall();
    int pictures = 0;
    GameInput in;
    in.riseLeft = 1;
    for (; pictures < 2000 && r.rise().on && !r.rise().arrows; ++pictures) r.game->update(1 / 60.0f, pictures % 10 ? GameInput() : in);
    CHECK_NEAR(pictures, 32, 10);  // not at once: that would be a thumb that was still playing
}

TEST(a_wrong_way_costs_half_of_a_right_one) {
    Defib r;
    CHECK(r.start(kFoe));
    r.run(0.2);
    r.fall();
    for (int i = 0; i < 600 && !r.rise().arrows; ++i) r.run(1 / 60.0);
    const auto swipe = [&](bool right) {
        GameInput in;
        const int before = r.rise().left;
        in.riseLeft = right ? r.rise().left : uint8_t(r.rise().left % 4 + 1);
        r.run(1 / 60.0, in), r.run(0.05);  // steps are longer for him
        CHECK((r.rise().left != before) == right);  // another way only after the right one
    };
    swipe(true), swipe(true);
    CHECK_NEAR(r.rise().charge, 0.16f, 0.001);
    CHECK(!r.rise().leftWrong);
    swipe(false);
    CHECK_NEAR(r.rise().charge, 0.12f, 0.001);
    CHECK(r.rise().leftWrong && !r.rise().rightWrong);
    r.run(0.9);
    CHECK_NEAR(r.rise().charge, 0.08f, 0.001);  // two seconds without any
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
