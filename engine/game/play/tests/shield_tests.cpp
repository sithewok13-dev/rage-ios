// Who carries a shield on his arm: where it covers him, what a blast does to him, and what the player is told of it.
#include "engine/game/play/hints.h"
#include "engine/game/play/tests/clips.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

struct Bearer : Rig {
    std::map<std::string, std::shared_ptr<const AnimClip>> clips;
    HitBox chest;
    std::string more;  // of his fields

    Bearer() {
        const auto m = std::make_shared<CharacterModel>();
        m->def = "test/bearer.md6", m->meshName = m->def, m->mesh = 7;
        Skeleton& s = m->model.skeleton;
        s.names = {"origin", "body"}, s.parents = {-1, 0};
        s.bind.resize(2), s.inverseBind.resize(2);
        assets.models[m->def] = m;
        for (const char* k : {"combat/idle", "combat/walkforward", "combat/activateshield", "combat/sheildgoesaway", "pain/explosion/front_a", "pain/explosion/back_a"}) clips[std::string("shield/") + k] = makeClip("clip", 30, {}, {});
        assets.anims = [this](const Md6Def&, const std::string& alias, size_t) {
            const auto it = clips.find(alias);
            return it == clips.end() ? nullptr : it->second;
        };
        chest.damageGroup = "torso_high";
    }
    // He stands at x = 600 and looks at the player's place.
    bool meet(GameOptions o = {}) {
        if (!start(entity("bearer", "idAI2", at(600, 0, 0) + facing(-1, 0) + "maxHealth = 100; health = 100; shieldPoints = 200; maxShieldPoints = 200; renderModelInfo = { model = \"test/bearer.md6\"; }\n"
                                             "aiEditable = { attachment = { name = \"shield.lwo\"; damageScale = 0.25; } }\n" + more + carries("weapon/club")), o)) return false;
        run(0.2);
        bandit("bearer").turnOn(*game, game->world().player());
        run(0.5);
        return true;
    }
    float health() { return game->world().find("bearer")->actor->health; }
    void shoot(float damage) {
        Bandit& b = bandit("bearer");
        game->strikeBody(b, &chest, damage, b.chest(), normalize(b.chest() - game->playerEye()), game->world().player(), kHarmHealth);
    }
    // From so far round him, in radians.
    void go(float round) {
        const Bandit& b = bandit("bearer");
        const float a = b.yaw() + round;
        game->placePlayer(b.feet() + Vec3{std::cos(a), std::sin(a), 0} * 300, a + kPi);
    }
};

}  // namespace

TEST(a_shield_covers_whom_it_hides) {
    Bearer r;
    CHECK(r.meet());
    CHECK(r.bandit("bearer").bearsShield() && r.bandit("bearer").behindShield());
    for (const float round : {0.0f, 0.4f, -0.4f}) {
        r.go(round), r.shoot(10);
        CHECK(r.health() == 100 && r.bandit("bearer").heldOff());
    }
    r.go(0.7f), r.shoot(10);
    CHECK(r.health() == 90 && !r.bandit("bearer").heldOff());
    r.go(-0.7f), r.shoot(10);
    CHECK(r.health() == 80);
}

TEST(a_blast_throws_who_has_a_shield) {
    // In front of the shield it does him no harm but knocks him down; behind him it does both. The player stands before him.
    for (const bool behind : {false, true}) {
        Bearer r;
        CHECK(r.meet());
        r.go(0);
        Bandit& b = r.bandit("bearer");
        const Vec3 ahead{std::cos(b.yaw()), std::sin(b.yaw()), 0};
        r.game->strikeBody(b, nullptr, 60, b.chest(), behind ? ahead : ahead * -1, r.game->world().player(), kHarmHealth | kHarmExplosion);
        CHECK((r.health() < 100) == behind);
        r.run(0.3);
        CHECK(!b.behindShield() && r.logged("does shield/pain/explosion/") == 1);
    }
}

// He would seem to stand behind it, while every shot went through, and never have it back.
TEST(a_broken_shield_is_broken_after_loading_and_comes_back) {
    Bearer r, s;
    CHECK(r.meet() && s.meet());
    r.go(0), r.shoot(1000);
    CHECK(!r.bandit("bearer").behindShield() && s.bandit("bearer").behindShield());
    s.bandit("bearer").recall(*s.game, r.bandit("bearer").memory(), true);
    CHECK(!s.bandit("bearer").behindShield());
    s.run(5);
    CHECK(!s.bandit("bearer").behindShield());
    for (int i = 0; i < 40; ++i) s.go(0), s.run(0.25);  // out of reach of his club
    CHECK(s.bandit("bearer").behindShield());
}

TEST(who_guards_a_place_still_does_after_loading) {
    Bearer r;
    CHECK(r.meet());
    BanditMemory m = r.bandit("bearer").memory();
    CHECK(!m.guards);
    m.guards = true;
    StateIo out;
    m.io(out, 4);
    StateIo in(out.bytes());
    BanditMemory read;
    read.io(in, 4);
    CHECK(!in.failed() && !in.left() && read.guards);
    r.bandit("bearer").recall(*r.game, read, true);
    CHECK(r.bandit("bearer").memory().guards);
}

TEST(a_pulse_hurts_only_whose_fields_leave_nothing_out) {
    // It takes the shield from everybody. Who wears powered armour, as machines, is hurt as well.
    ProjectileDef pulse;
    pulse.blast = 60, pulse.blastRadius = 400, pulse.blastHarm = kHarmEmp | kHarmStuns;
    const std::pair<const char*, bool> all[] = {{"", false}, {"aiEditable = { death = { ignoreDamageType = \"DAMAGETYPE_EMP\"; } }\n", false}, {"aiEditable = { death = { ignoreDamageType = \"\"; } }\n", true}};
    for (const auto& [fields, hurts] : all) {
        Bearer r;
        r.more = fields;
        CHECK(r.meet());
        r.go(0);
        const Bandit& b = r.bandit("bearer");
        r.game->explode(pulse, b.feet() + Vec3{0, 0, 40}, r.game->world().player());
        CHECK((r.health() < 100) == hurts && b.electric() == hurts);
        CHECK(!b.behindShield());
    }
}

TEST(who_shoots_at_a_shield_hears_what_to_do) {
    Bearer r;
    CHECK(r.meet());
    r.go(0);
    for (int i = 0; i < 19; ++i) r.shoot(1);
    r.run(0.5);
    CHECK(r.game->hud().hintTouch.empty());
    r.go(0), r.shoot(1);
    r.run(0.5);
    CHECK(r.game->hud().hintTouch.find("shield") != std::string::npos);
    r.go(0);
    for (int i = 0; i < 40; ++i) r.shoot(1);
    r.run(12);
    CHECK(r.game->hud().hintTouch.empty() && r.logged("hint own/shield") == 1);
}

TEST(who_falls_twice_to_a_shield_bearer_hears_what_to_do) {
    Bearer r;
    CHECK(r.meet());
    for (int fall = 1; fall <= 3; ++fall) {
        const EntityId by = r.bandit("bearer").entity();
        // Who has just got up is left alone for a while.
        for (int i = 0; i < 200 && r.game->playerAlive(); ++i) r.game->hurtPlayer(1000, {600, 0, 50}, by), r.run(0.1);
        CHECK(!r.game->playerAlive() && r.game->felledBy() == by);
        for (int i = 0; i < 20 && !r.game->playerAlive(); ++i) r.run(0.5);
        CHECK(r.game->playerAlive());
        r.run(2);
        CHECK(r.logged("hint own/shield_again") == (fall < 2 ? 0 : 1));
    }
}
