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

// Only the second kind of round is there: the gun comes up loaded with it.
TEST(a_gun_takes_what_rounds_there_are) {
    Rig r;
    r.files["weapon/weapon/pump"] =
        "{ edit = { initialAmmoDecl = \"ammo/first_kind_of_shell\"; validAmmoClips = { num = 2; item[0] = { validAmmoDecl = \"ammo/first_kind_of_shell\"; clipSize = 4; }"
        " item[1] = { validAmmoDecl = \"ammo/second_kind_of_shell\"; clipSize = 2; } } } }";
    r.files["ammo/ammo/first_kind_of_shell"] = r.files["ammo/ammo/second_kind_of_shell"] = "{ edit = { projectileDecl = \"a\"; maxCount = 20; } }";
    GameOptions o;
    Inventory::State carried;
    carried.weapons = {{"weapon/pump", "ammo/first_kind_of_shell", 0}};
    carried.items["ammo/second_kind_of_shell"] = 6;
    carried.held = "weapon/pump";
    o.inventory = carried;
    CHECK(r.start("", o));
    CHECK(r.game->inventory().weapons().size() >= 1);
    for (const Inventory::Weapon& w : r.game->inventory().weapons())
        if (w.name == "weapon/pump") CHECK(w.ammo == "ammo/second_kind_of_shell");
    CHECK(r.game->inventory().heldName() == "weapon/pump");
}
