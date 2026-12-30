// Tests of what weapons take from the data that was guessed before. All made up; the names are as the data write them.
#include "engine/formats/fx_decl.h"
#include "engine/game/play/impacts.h"
#include "engine/game/play/projectile.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/play/weapon_upgrades.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

constexpr float kTick = 1 / 60.0f;

int after(Gun& g, float seconds, bool trigger = false) {
    int shots = 0;
    for (int n = int(seconds * 60 + 0.5f); n > 0; --n) shots += g.step(kTick, trigger, false, false).fired;
    return shots;
}

}  // namespace

TEST(rounds_count_before_the_hands_are_back) {
    WeaponDef d;
    d.clipSize = 6, d.interval = 0.2f;
    Gun g;
    ReloadTimes t;
    t.load = 2, t.early = 0.8f;
    g.equip(d, 1, 10, t);
    after(g, 0.5f);
    g.step(kTick, false, true, false);
    CHECK(g.reloading());
    after(g, 1.1f);
    CHECK(g.clip() == 1 && g.reserve() == 10);
    after(g, 0.2f);
    CHECK(g.clip() == 6 && g.reserve() == 5);
    CHECK(g.reloading() && after(g, 0.3f, true) == 0);  // but not to be fired yet
    after(g, 0.6f);
    CHECK(!g.reloading() && g.clip() == 6 && g.reserve() == 5);  // and once only
    // Who puts it away in between has them.
    g.equip(d, 0, 10, t);
    g.step(kTick, false, true, false), after(g, 1.4f);
    g.stopReload();
    after(g, 0.05f);
    CHECK(g.clip() == 6 && g.reserve() == 4);
}

TEST(both_barrels_at_one_pull) {
    WeaponDef d;
    d.clipSize = 2, d.interval = 0.5f, d.roundsPerPull = 2, d.burstGap = 1 / 30.0f;
    Gun g;
    g.equip(d, 2, 1, {});
    CHECK(g.step(kTick, true, false, false).fired && g.firstShot());
    CHECK(after(g, 0.1f) == 1 && !g.firstShot());
    CHECK(g.clip() == 0);
    after(g, 3);
    CHECK(g.clip() == 1 && g.reserve() == 0);
    CHECK(g.step(kTick, true, false, false).fired);  // one shell, one shot
    CHECK(after(g, 1) == 0 && g.clip() == 0);
}

TEST(shots_of_a_burst_come_by_their_gap) {
    WeaponDef d;
    d.clipSize = 6, d.interval = 0.1f, d.burstShots = 6, d.burstSeconds = 1.5f, d.burstGap = 2 / 30.0f;
    Gun g;
    g.equip(d, 6, 0, {});
    CHECK(g.step(kTick, true, false, false).fired);
    CHECK(after(g, 0.4f) == 5 && g.clip() == 5);
    CHECK(after(g, 0.8f) == 0);
    CHECK(!g.step(kTick, true, false, false).fired);  // too soon
}

TEST(guns_are_as_fast_as_they_say_whatever_the_steps_are) {
    for (const float interval : {0.1f, 0.12f, 0.25f, 0.07f})
        for (const bool held : {true, false}) {
            WeaponDef d;
            d.clipSize = 1000, d.interval = interval, d.automatic = held;
            Gun g;
            g.equip(d, 1000, 0, {});
            int shots = 0;
            for (int i = 0; i < 60 * 12; ++i) shots += g.step(kTick, held || i % 2 == 0, false, false).fired;
            if (held || interval > 0.1f) CHECK_NEAR(float(shots), 12 / interval, held ? 1.5f : 3.5f);
            // A pause is no credit: two in a row are as far apart as ever.
            for (int i = 0; i < 100; ++i) g.step(kTick, false, false, false);
            CHECK(g.step(kTick, true, false, false).fired);
            int n = 1;
            while (n < 100 && !g.step(kTick, held || n % 2 == 0, false, false).fired) ++n;
            CHECK(float(n) * kTick > interval - 1e-3f);
        }
}

TEST(kick_and_the_rest_come_from_the_decls) {
    Rig r;
    r.files["weapon/weapon/gun"] =
        "{ edit = { initialAmmoDecl = \"ammo/g\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/g\"; clipSize = 20; } } weaponFX = \"fx/Gun\";"
        " allowQuickuseDuringReload = false; barrelSpin = true; nameRotation = \"b\"; restSpin = 90; ironSightZoom = { zoomedFOV = 50; crouched_scale = 0.75; } } }";
    r.files["ammo/ammo/g"] = "{ edit = { projectileDecl = \"g\"; ammoSlot = 2; lowAmmoWarningCount = 5; lowAmmoWarningSound = \"low\"; } }";
    r.files["projectile/g"] =
        "{ edit = { damageDecl = \"a\"; aimAssistRange = 512; impactEffectTable = \"Dents\"; tracerInfo = { tracerMtr = \"t\"; tracers = 4; } weaponFeedBack = { pitchKickAmount = 3; pitchKickAmountDelta = 1; pitchKickSpeedInto = 40;"
        " pitchKickSpeedFrom = 1e9; kickRecoveryDelay = 250; yawKick = -1; controllerShakeHighMag = 5; controllerShakeHighTime = 50; controllerShakeLowMag = 0.4; doUniqueKick = true; } } }";
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/gun", w));
    CHECK_NEAR(w.kick.pitch, radians(3.0f), 1e-5f);
    CHECK_NEAR(w.kick.pitchVaries, radians(1.0f), 1e-5f);
    CHECK_NEAR(w.kick.up, radians(40.0f), 1e-5f);
    CHECK_NEAR(w.kick.back, radians(500.0f), 1e-3f);  // bounded
    CHECK_NEAR(w.kick.yaw, radians(-1.0f), 1e-5f);
    CHECK(w.rumble.fast == 1 && w.rumble.slowSeconds == 0);
    CHECK_NEAR(w.rumble.fastSeconds, 0.05f, 1e-5f);
    CHECK_NEAR(w.rumble.slow, 0.4f, 1e-5f);
    CHECK_NEAR(w.kick.hold, 0.25f, 1e-5f);
    CHECK(w.kick.oneWay && !w.throwsWhileReloading);
    CHECK(w.fx == "fx/gun" && w.ammoKind == 2 && w.impactTable == "dents");
    CHECK(w.tracerEvery == 4 && w.lowAmmo == 5 && w.lowAmmoSound == "low");
    CHECK_NEAR(w.assistRange, 512, 0.1f);
    CHECK_NEAR(w.barrelRest, radians(90.0f), 1e-5f);
    CHECK_NEAR(w.zoomCrouch, 0.75f, 1e-5f);
    CHECK(readWeapon(*r.assets.decls, "weapon/pistol", w));  // says nothing of all this
    CHECK(w.throwsWhileReloading && w.tracerEvery == 0 && w.lowAmmo == 0 && w.assistRange == 1088);
}

TEST(the_view_stays_up_as_long_as_the_round_says) {
    float after[2];
    for (const int k : {0, 1}) {
        Rig r;
        r.files["projectile/a"] = std::string("{ edit = { damageDecl = \"a\"; weaponFeedBack = { pitchKickAmount = 4; pitchKickSpeedInto = 100; pitchKickSpeedFrom = 40; ") + (k ? "kickRecoveryDelay = 250; " : "") + "} } }";
        CHECK(r.start(entity("g", "idTarget", at(0, 0, 0))));
        CHECK(r.game->give("weapon/pistol") == 1 && r.game->selectWeapon("weapon/pistol"));
        r.run(1.5);
        const float level = r.game->view().pitch;
        GameInput in;
        in.fire = true;
        r.run(kTick, in), r.run(0.2);
        after[k] = r.game->view().pitch - level;
        r.run(1);
        CHECK_NEAR(r.game->view().pitch, level, 1e-4f);
    }
    CHECK_NEAR(after[0], 0, 1e-4f);
    CHECK(after[1] > radians(1.0f));
}

// It turns the next shot, so it must not depend on how much dust the last one has raised.
TEST(the_kick_does_not_depend_on_what_is_seen) {
    Vec3 up[2];
    for (const int k : {0, 1}) {
        Rig r;
        r.files["projectile/a"] = "{ edit = { damageDecl = \"a\"; weaponFeedBack = { pitchKickAmount = 4; pitchKickAmountDelta = 3; yawKick = 3; pitchKickSpeedInto = 100; pitchKickSpeedFrom = 40; } } }";
        CHECK(r.start(entity("g", "idTarget", at(0, 0, 0))));
        CHECK(r.game->give("weapon/pistol") == 1 && r.game->selectWeapon("weapon/pistol"));
        r.run(1.5);
        for (int i = 0; i < 5 * k; ++i) r.game->looks(0, 1);
        GameInput in;
        in.fire = true;
        r.run(kTick, in), r.run(3 * kTick);
        up[k] = {r.game->view().pitch, r.game->view().yaw, 0};
    }
    CHECK(length(up[0]) > radians(0.2f) && length(up[0] - up[1]) == 0);
}

TEST(some_aim_with_a_beam) {
    Rig r;
    r.files["weapon/weapon/ai/far"] = "{ edit = { hasLaserUpgrade = true; laserSightInfo = { laserBeamMtr = \"red\"; } } }";
    r.files["weapon/weapon/ai/none"] = "{ edit = { laserSightInfo = { laserBeamMtr = \"red\"; } } }";
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/ai/far", w) && w.laser);
    CHECK(readWeapon(*r.assets.decls, "weapon/ai/none", w) && !w.laser);
}

TEST(the_view_goes_up_and_comes_back) {
    Rig r;
    r.files["projectile/a"] = "{ edit = { damageDecl = \"a\"; weaponFeedBack = { pitchKickAmount = 4; pitchKickSpeedInto = 100; pitchKickSpeedFrom = 20; } } }";
    CHECK(r.start(entity("g", "idTarget", at(0, 0, 0))));
    CHECK(r.game->give("weapon/pistol") == 1 && r.game->selectWeapon("weapon/pistol"));
    r.run(1.5);
    const float level = r.game->view().pitch;
    GameInput in;
    in.fire = true;
    r.run(kTick, in);
    float highest = 0;
    for (int i = 0; i < 10; ++i) r.run(kTick), highest = std::max(highest, r.game->view().pitch - level);
    CHECK(highest > radians(1.0f) && highest < radians(4.5f));
    r.run(1);
    CHECK_NEAR(r.game->view().pitch, level, 1e-4f);
}

TEST(walls_sound_and_look_by_what_they_are_of) {
    Rig r;
    r.files["projectileimpacteffect/dents"] =
        "{ edit = { defaultEffect = { sndImpact = \"dull\"; } metalEffect = { sndImpact = \"clang\"; particleImpact = \"Sparks\"; decalMaterial = { num = 1; item[0] = \"hole\"; } }"
        " foilageEffect = { sndImpact = \"rustle\"; } mutantFleshEffect = { sndImpact = \"wet\"; } } }";
    const ImpactLook metal = impactLook(*r.assets.decls, "dents", 1);
    CHECK(metal.sound == "clang" && metal.particle == "sparks" && metal.mark == "hole");
    CHECK(impactLook(*r.assets.decls, "dents", 12).sound == "rustle");
    CHECK(impactLook(*r.assets.decls, "dents", 29).sound == "wet");
    CHECK(impactLook(*r.assets.decls, "dents", 0).sound == "dull");
    CHECK(impactLook(*r.assets.decls, "dents", 4).sound == "dull");         // not in the table
    CHECK(impactLook(*r.assets.decls, "dents", 0xffffffff).sound == "dull");
    CHECK(impactLook(*r.assets.decls, "none such", 1).sound.empty());
    CHECK(impactLooks(*r.assets.decls, "dents").size() > 30);
}

TEST(an_fx_can_be_for_one_kind_of_round) {
    FxDef fx;
    std::string error;
    CHECK(parseFx("{\n FXVersion 1\n {\n startCondition FX_WEAPON_START_FIRE\n extraCondition FX_EXTRA_COND_WEAP_AMMOTYPE_3 FX_EXTRA_COND_WEAP_ATTACK_DEFAULT\n particle \"p\"\n }\n"
                  " {\n extraCondition FX_EXTRA_COND_WEAP_AMMOTYPE_\n particle \"p\"\n }\n}", fx, error));
    CHECK(fx.parts.size() == 2);
    CHECK(fx.parts[0].extra && fx.parts[0].ammo == 3 && fx.parts[1].ammo == -1);
}

TEST(parts_of_a_grenade_differ) {
    Rig r;
    r.files["projectile/part"] =
        "{ edit = { hitscan = false; splashDamageDecl = \"a\"; notHitscanInfo = { grenadeInfo = { minDetonationDelay = 250; maxDetonationDelay = 1000; minSpeed = 200; maxSpeed = 750; } } } }";
    ProjectileDef d;
    CHECK(readProjectile(*r.assets.decls, "part", d));
    CHECK_NEAR(d.fuseLeast, 0.25f, 1e-4f);
    CHECK_NEAR(d.fuse, 1, 1e-4f);
    CHECK_NEAR(d.speedLeast, 200, 0.1f);
    CHECK_NEAR(d.speed, 750, 0.1f);
}

TEST(a_bolt_does_to_each_kind_what_its_behaviour_says) {
    Rig r;
    r.files["aibehavior/wild"] = "{ edit = { mindControlType = \"AIMINDCONTROL_BERZERK\"; } }";
    r.files["aibehavior/stubborn"] = "{ edit = { mindControlType = \"AIMINDCONTROL_NONE\"; } }";
    r.files["faction/faction/berzerker"] =
        "{ edit = { relationships = { relationships = { num = 2; item[0] = { otherFaction = \"faction/bandits\"; attitude = \"ATTITUDE_HATE\"; } item[1] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_HATE\"; } } } } }";
    const auto one = [](const char* name, int y, const std::string& how) {
        return entity(name, "idAI2", at(600, y, 0) + facing(-1, 0) + "faction = { myFaction = \"faction/bandits\"; }\n" + how);
    };
    CHECK(r.start(one("wild", 0, "aiEditable = { behaviors = { decl = \"wild\"; } }\n") + one("stubborn", 300, "aiEditable = { behaviors = { decl = \"stubborn\"; } }\n") + one("friend", -300, "")));
    r.run(0.1);
    Bandit &wild = r.bandit("wild"), &stubborn = r.bandit("stubborn"), &other = r.bandit("friend");
    CHECK(other.mindControl(*r.game) == MindControl::Led);
    CHECK(!r.game->hostile(wild.entity(), other.entity()));
    CHECK(!r.game->control(stubborn));
    CHECK(r.game->control(wild));
    CHECK(!wild.controlled());
    CHECK(r.game->hostile(wild.entity(), other.entity()) && r.game->hostile(wild.entity(), r.game->world().player()));
    CHECK(!r.game->control(wild));  // no more than once
}

TEST(knuckles_hit_as_much_harder_as_they_say) {
    Rig r;
    r.files["weapon/weapon/fists"] =
        "{ edit = { initialAmmoDecl = \"ammo/c\"; pistolWhipProjectile = \"c\"; meleeDamageScale = 2; upgradeDeclList = { num = 1; item[0] = \"weaponupgrades/k\"; } } }";
    r.files["weaponupgrade/weaponupgrades/k"] = "{ edit = { upgradeMelee = true; } }";
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/fists", w));
    const float bare = w.blow.damage;
    applyUpgrades(*r.assets.decls, w, [](const std::string&) { return true; });
    CHECK(bare > 0);
    CHECK_NEAR(w.blow.damage, 2 * bare, 0.01f);
}
