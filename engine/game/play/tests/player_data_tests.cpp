// Tests of what the player's body takes from the data: steps, falls, bandages, sprinting and ziplines. All made up; the
// names are as the data write them.
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

int heard(Rig& r, const std::string& name) {
    int n = 0;
    for (const SoundCue& c : r.game->takeSounds()) n += c.sound == name;
    return n;
}

GameInput ahead(bool sprint = false, bool crouch = false) {
    GameInput in;
    in.forward = 1, in.sprint = sprint, in.crouch = crouch;
    return in;
}

}  // namespace

TEST(steps_sound_by_gait_and_ground) {
    Rig r;
    r.files["entitydef/player"] =
        "{ edit = { actorConstants = { actorSounds = { sndFootsteps = \"plain\"; } footstepEffectTable = \"run\"; footstepEffectTable_Sprint = \"sprint\"; footstepEffectTable_CrouchWalk = \"crouch\"; } } }";
    for (const char* n : {"run", "sprint", "crouch"})
        r.files[std::string("projectileimpacteffect/") + n] = std::string("{ edit = { defaultEffect = { sndImpact = \"") + n + " step\"; } } }";
    CHECK(r.start(entity("g", "idTarget", at(0, 0, 0))));
    r.run(0.5), heard(r, "");
    r.run(1, ahead());
    CHECK(heard(r, "run step") >= 1);
    r.run(1, ahead(true));
    CHECK(heard(r, "sprint step") >= 1);
    r.run(3, ahead(false, true));
    CHECK(heard(r, "crouch step") >= 1);
}

TEST(steps_do_without_tables) {
    Rig r;
    r.files["entitydef/player"] = "{ edit = { actorConstants = { actorSounds = { sndFootsteps = \"plain\"; } } } }";
    CHECK(r.start(entity("g", "idTarget", at(0, 0, 0))));
    r.run(0.5), heard(r, "");
    r.run(1, ahead());
    CHECK(heard(r, "plain") >= 1);
}

TEST(falls_hurt_in_steps) {
    // How high, and what is left of 100; the third is fatal.
    for (const auto& [high, left] : {std::pair<int, float>{300, 100}, {500, 80}, {900, 60}}) {
        Rig r({{{-5000, -5000, -high - 50.0f}, {5000, 5000, float(-high)}}});
        r.files["damage/damage/code_referenced/softfall"] = "{ edit = { maxDamage = 20; } }";
        r.files["damage/damage/code_referenced/hardfall"] = "{ edit = { maxDamage = 40; } }";
        r.files["damage/damage/code_referenced/fatalfall"] = "{ edit = { maxDamage = 300; } }";
        CHECK(r.start(entity("g", "idTarget", at(0, 0, 0))));
        r.run(0.2);
        r.game->placePlayer({0, 0, float(high)}, 0);
        float least = 100;
        for (int i = 0; i < 150; ++i) r.run(1 / 60.0), least = std::min(least, r.game->world().get(r.game->world().player())->actor->health);
        CHECK_NEAR(least, left, 1);
    }
}

TEST(bandages_have_a_time_between_them) {
    Rig r;
    r.files["health/inventory/health/bandages"] = "{ edit = { healthAmount = 100; quickUseCoolDown = 3000; } }";
    CHECK(r.start(entity("g", "idTarget", at(0, 0, 0))));
    r.game->give("inventory/health/bandages", 3);
    r.run(0.2);
    const int had = r.game->hud().bandages;
    CHECK(had >= 2);
    Actor& self = *r.game->world().get(r.game->world().player())->actor;
    GameInput heal;
    heal.heal = true;
    self.health = 40;
    r.run(1 / 60.0, heal), r.run(2);
    CHECK(self.health == self.maxHealth && r.game->hud().bandages == had - 1);
    self.health = 40;
    r.run(1 / 60.0, heal), r.run(0.1);
    CHECK(r.game->hud().bandages == had - 1);
    r.run(1.2), r.run(1 / 60.0, heal);
    CHECK(r.game->hud().bandages == had - 2);
}

TEST(who_fires_does_not_sprint) {
    Rig r;
    CHECK(r.start(entity("g", "idTarget", at(0, 0, 0))));
    const auto fast = [&](GameInput in) {
        r.run(0.6, in);
        const float x = r.game->playerFeet().x;
        r.run(0.5, in);
        return (r.game->playerFeet().x - x) / 0.5f;
    };
    CHECK(fast(ahead(true)) > 270);
    GameInput firing = ahead(true);
    firing.fire = true;
    CHECK(fast(firing) < 220);
    CHECK(fast(ahead(true)) > 270);
}

TEST(a_steep_line_is_faster) {
    float took[2] = {};
    for (const int k : {0, 1}) {
        Rig r;
        const int low = k ? -700 : 180;
        CHECK(r.start(entity("line", "idProp_Zipline", at(100, 0, 80) + "ziplinePathParams = { travelPath = \"way\"; endDist = 75; } ziplinePhysicsParams = { gravity = -750; friction = 50; brakingDecel = 1500; }") +
                      entity("way", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 130; y = 0; z = 180; } item[1] = { x = 1500; y = 0; z = " + std::to_string(low) + "; } }")));
        GameInput use;
        use.use = true;
        r.run(0.1), r.run(0.1, use);
        CHECK(r.game->riding());
        while (r.game->riding() && took[k] < 20) r.run(1 / 60.0), took[k] += 1 / 60.0f;
        CHECK(took[k] < 20);
    }
    CHECK(took[1] < 0.8f * took[0]);
}
