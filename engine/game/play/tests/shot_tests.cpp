// Tests of what is read about things that fly. Everything here is made up.
#include "engine/game/play/projectile.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

TEST(a_grenade_without_a_fuse_is_a_bolt) {
    Rig r;
    const auto shot = [](const char* fuse) {
        return std::string("{ edit = { hitscan = false; damageDecl = \"bolt\"; notHitscanInfo = { speed = 1500; grenadeInfo = { ") + fuse + " } } } }";
    };
    r.files["projectile/bolt"] = shot("maxDetonationDelay = 0; maxSpeed = 0;");
    r.files["projectile/potato"] = shot("maxDetonationDelay = 2000; maxSpeed = 700;");
    r.files["projectile/plain"] = shot("");  // the usual delay
    r.files["damage/bolt"] = "{ edit = { maxDamage = 15; } }";
    CHECK(r.start(""));
    ProjectileDef d;
    CHECK(readProjectile(*r.assets.decls, "bolt", d) && d.kind == ProjectileDef::Kind::Dart && d.damage == 15 && d.speed == 1500);
    d = {};
    CHECK(readProjectile(*r.assets.decls, "potato", d) && d.kind == ProjectileDef::Kind::Grenade && d.speed == 700);
    CHECK_NEAR(d.fuse, 2, 1e-4);
    d = {};
    CHECK(readProjectile(*r.assets.decls, "plain", d) && d.kind == ProjectileDef::Kind::Grenade);
}

TEST(damage_with_a_radius_is_a_blast) {
    Rig r;
    r.files["projectile/fire"] = "{ edit = { hitscan = false; damageDecl = \"fire\"; notHitscanInfo = { speed = 900; } } }";
    r.files["projectile/both"] = "{ edit = { hitscan = false; damageDecl = \"fire\"; splashDamageDecl = \"splash\"; notHitscanInfo = { speed = 900; } } }";
    r.files["projectile/thin"] = "{ edit = { hitscan = false; damageDecl = \"thin\"; notHitscanInfo = { speed = 900; } } }";
    r.files["damage/fire"] = "{ edit = { maxDamage = 35; radius = 300; playerDamageScale = 0.5; } }";
    r.files["damage/splash"] = "{ edit = { maxDamage = 80; radius = 200; } }";
    r.files["damage/thin"] = "{ edit = { maxDamage = 9; radius = 8; } }";
    CHECK(r.start(""));
    ProjectileDef d;
    CHECK(readProjectile(*r.assets.decls, "fire", d) && d.blast == 35 && d.blastRadius == 300 && d.damage == 0);
    CHECK_NEAR(d.blastOnPlayer, 0.5, 1e-5);
    d = {};
    CHECK(readProjectile(*r.assets.decls, "both", d) && d.blast == 80 && d.blastRadius == 200 && d.damage == 35);
    d = {};
    CHECK(readProjectile(*r.assets.decls, "thin", d) && d.blast == 0 && d.damage == 9);
}

TEST(a_wingstick_is_known_by_its_body) {
    Rig r;
    r.files["projectile/stick"] = "{ edit = { hitscan = false; notHitscanInfo = { speed = 750; entityDef = \"stick\"; } } }";
    r.files["entitydef/stick"] = "{ class = \"idProjectile_Wingstick_Multitarget\"; edit = { maxNumTargets = 3; } }";
    CHECK(r.start(""));
    ProjectileDef d;
    CHECK(readProjectile(*r.assets.decls, "stick", d) && d.kind == ProjectileDef::Kind::Wingstick && d.victims == 3);
}

TEST(an_advanced_wingstick_goes_on_to_other_enemies_only) {
    Rig r;
    r.files["projectile/stick"] = "{ edit = { hitscan = false; damageDecl = \"cut\"; notHitscanInfo = { speed = 750; entityDef = \"stick\"; } } }";
    r.files["entitydef/stick"] = "{ class = \"idProjectile_Wingstick_Multitarget\"; edit = { maxNumTargets = 3; } }";
    r.files["damage/cut"] = "{ edit = { maxDamage = 10; } }";
    r.files["faction/faction/settlers"] =
        "{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_LIKE\"; } } } } }";
    const auto man = [](const char* name, int x, int y, const std::string& more = "") { return entity(name, "idAI2", at(x, y, 0) + "health = 1000;\n" + more); };
    CHECK(r.start(man("first", 500, 0) + man("second", 700, 120) + man("friend", 560, 60, std::string("faction = { myFaction = \"faction/settlers\"; } factionType = \"FACTIONTYPE_BANDIT\";\n") + carries("weapon/club"))));
    CHECK(r.bandit("friend").friendly());
    ProjectileDef d;
    CHECK(readProjectile(*r.assets.decls, "stick", d));
    r.game->launch(d, r.game->world().player(), {100, 0, 50}, {750, 0, 0}, r.bandit("first").entity());
    r.run(5);
    CHECK(r.logged("hit first") == 1 && r.logged("hit second") == 1 && r.logged("hit friend") == 0);  // and never back to the first
}

TEST(an_engineer_throws_the_better_one) {
    Rig r;
    r.files["throwable/plain"] = "{ edit = { projectileDecl = \"stick\"; } }";
    r.files["throwable/better"] = "{ edit = { projectileDecl = \"stick\"; boostProjectileDecl = \"sharp\"; } }";
    r.files["throwable/lost"] = "{ edit = { projectileDecl = \"stick\"; boostProjectileDecl = \"nowhere\"; } }";
    r.files["projectile/stick"] = r.files["projectile/sharp"] = "{ edit = { hitscan = false; } }";
    CHECK(r.start(""));
    DeclLibrary& decls = *r.assets.decls;
    CHECK(projectileOf(decls, "plain", true) == "stick" && projectileOf(decls, "lost", true) == "stick");
    CHECK(projectileOf(decls, "better") == "stick" && projectileOf(decls, "better", true) == "sharp");
}

TEST(one_rocket_does_not_kill_a_healthy_player_on_foot) {
    Rig r;
    CHECK(r.start(entity("foe", "idAI2", at(1500, 0, 0) + "team = 1; health = 100;\n")));
    ProjectileDef rocket;
    rocket.name = "rocket", rocket.kind = ProjectileDef::Kind::Dart, rocket.speed = 2500;
    rocket.damage = 100, rocket.blast = 150, rocket.blastOnPlayer = 0.25f, rocket.blastRadius = 250;
    const auto hit = [&] {
        const Vec3 to = r.game->playerFeet() + Vec3{0, 0, 50}, from = to + Vec3{600, 0, 0};
        r.game->launch(rocket, r.bandit("foe").entity(), from, normalize(to - from) * rocket.speed);
        r.run(0.4);
    };
    hit();
    const float left = r.game->hud().health;
    CHECK(r.game->playerAlive() && left < 50 && left > 20);
    hit();
    CHECK(!r.game->playerAlive());
}

TEST(a_giant_can_be_hit_all_the_way_up) {
    Rig r;
    CHECK(r.start(entity("giant", "idAI2", at(600, 0, 0) + "team = 1; health = 1000; clipModelInfo = { size = { x = 96; y = 96; z = 230; } } actorConstants = { perception = { eyeOffset = { z = 220; } } }\n") +
                  entity("man", "idAI2", at(600, 600, 0) + "team = 1; health = 100;\n")));
    BodyHit hit;
    CHECK(r.bandit("giant").hitBy({0, 0, 190}, {900, 0, 190}, hit) && r.bandit("giant").hitBy({0, 0, 20}, {900, 0, 20}, hit));
    CHECK(!r.bandit("giant").hitBy({0, 0, 260}, {900, 0, 260}, hit));
    CHECK(r.bandit("man").hitBy({0, 600, 80}, {900, 600, 80}, hit) && !r.bandit("man").hitBy({0, 600, 190}, {900, 600, 190}, hit));
}
