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
