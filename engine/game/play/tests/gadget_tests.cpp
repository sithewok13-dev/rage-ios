// Gadgets and weapon upgrades: what is read of them, and how a sentry aims. Made-up decls, with the game's field names.
#include <algorithm>
#include <map>

#include "engine/game/play/gadget.h"
#include "engine/game/play/weapon_upgrades.h"
#include "tests/check.h"

using namespace rage;
using namespace rage::game;

namespace {

std::string edit(const std::string& fields) { return "{ edit = { " + fields + " } }"; }

DeclLibrary library() {
    static const std::map<std::string, std::string> decls = {
        {"inventoryitem/deployable/turret", edit("displayName = \"#str_t\"; entityDef = \"prop/turret\"; dropSound = \"drop\";")},
        {"inventoryitem/deployable/bot", edit("entityDef = \"ai/bot\";")},
        {"inventoryitem/deployable/lamp", edit("entityDef = \"prop/lamp\";")},
        {"inventoryitem/deployable/lost", edit("entityDef = \"prop/none\";")},
        {"inventoryitem/vehicle/rcbombcontroller", edit("entityDef = \"vehicle/car\";")},
        {"damageboost/damageboost/twice", edit("damageBoostMultiplier = 2; damageBoostDuration = 60; useSound = \"use\";")},
        {"damageboost/damageboost/plain", edit("useSound = \"use\";")},
        {"monocular/inventory/monocular", edit("zoom = { zoomedFOV = 25; sensitivity_scale = 0.15; zoomTime = 300; }")},
        {"entitydef/prop/turret", "{ class = \"idTurret\"; edit = { renderModelInfo = { model = \"t.md6\"; } health = 70; turnSpeed = 1; maxTurnAngle = 60; turretFOV = 45; maxFireAngle = 5; "
                                  "windupTime = 30; initTime = 2000; weapon = { decl = \"weapon/gun\"; } } }"},
        {"entitydef/prop/lamp", "{ class = \"idLight\"; edit = { } }"},
        {"entitydef/ai/bot", "{ class = \"idAI2\"; edit = { health = 300; startingInventory = { num = 2; item[0] = { inventoryDecl = \"ammo/x\"; } item[1] = { inventoryDecl = \"weapon/gun\"; } } } }"},
        {"inventoryitem/deployable/striker", edit("entityDef = \"ai/striker\";")},
        {"entitydef/ai/striker", "{ class = \"idAI2\"; edit = { aiEditable = { behaviors = { decl = \"behavior/bot\"; } } startingInventory = { num = 1; item[0] = { inventoryDecl = \"weapon/gun\"; } } } }"},
        {"aibehavior/behavior/bot", edit("closeMeleeDist = 100; closeMeleePunchDamage = \"damage/strike\"; maxLeapAttackDistance = 400; leapAttackChance = 75; minCloseMeleeInterval = 400; maxCloseMeleeInterval = 600;")},
        {"damage/damage/strike", edit("maxDamage = 40;")},
        {"entitydef/vehicle/car", "{ class = \"idVehicle_Car\"; edit = { rcBombDropItem = \"prop/scraps\"; remoteRange = 1700; remoteStaticRange = 500; startingWeapons = { num = 1; item[0] = \"weapon/vehicle/bomb\"; } } }"},
        {"vehicleweapon/weapon/vehicle/bomb", edit("initialAmmoDecl = \"ammo/vehicle/bomb\";")},
        {"ammo/ammo/vehicle/bomb", edit("projectileDecl = \"projectile/bomb\";")},
        {"weapon/weapon/gun", edit("firingInterval = 100; initialAmmoDecl = \"ammo/a\"; validAmmoClips = { num = 2; item[0] = { validAmmoDecl = \"ammo/a\"; clipSize = 1; upgradedClipSize = 5; "
                                   "ammoPerReload = 2; upgradedAmmoPerReload = 8; } item[1] = { validAmmoDecl = \"ammo/b\"; clipSize = 3; upgradedClipSize = -1; } } loopingReloadAnim = true; "
                                   "recoilAngles = { pitch = -2; } kickReductionWithStabilizerUpgrade = 0.1; spreadReductionWithConcentratorUpgrade = 0.75; pistolWhipProjectile = \"projectile/fist\"; "
                                   "magazineUpgradeMD6Info = { meshesShownWithUpgrade = { num = 1; item[0] = \"clip\"; } } "
                                   "concentratorUpgradeMD6Info = { meshesShownWithUpgrade = { num = 1; item[0] = \"new\"; } meshesHiddenWithUpgrade = { num = 1; item[0] = \"old\"; } } "
                                   "upgradeDeclList = { num = 6; item[0] = \"weaponupgrades/mag\"; item[1] = \"weaponupgrades/grip\"; item[2] = \"weaponupgrades/barrel\"; item[3] = \"weaponupgrades/dot\"; "
                                   "item[4] = \"weaponupgrades/iron\"; item[5] = \"weaponupgrades/lost\"; }")},
        {"ammo/ammo/a", edit("projectileDecl = \"projectile/a\";")},
        {"projectile/projectile/a", edit("spread = 2;")},
        {"projectile/projectile/fist", edit("damageDecl = \"damage/fist\"; maxRange = 90;")},
        {"damage/damage/fist", edit("maxDamage = 20;")},
        {"weaponupgrade/weaponupgrades/mag", edit("upgradeMagazine = true;")},
        {"weaponupgrade/weaponupgrades/grip", edit("upgradeStabilizer = true;")},
        {"weaponupgrade/weaponupgrades/barrel", edit("upgradeConcentrator = true;")},
        {"weaponupgrade/weaponupgrades/dot", edit("upgradeLaserPointer = true;")},
        {"weaponupgrade/weaponupgrades/iron", edit("upgradeMelee = true;")},
    };
    return DeclLibrary([](const std::string& type, const std::string& name, std::string& text) {
        const auto it = decls.find(type + "/" + name);
        if (it == decls.end()) return false;
        text = it->second;
        return true;
    });
}

bool hidden(const WeaponDef& w, const char* part) { return std::find(w.hiddenParts.begin(), w.hiddenParts.end(), part) != w.hiddenParts.end(); }

// Steps a sentry for so long; everything it did, added up.
Sentry::Did run(Sentry& s, float seconds, const std::vector<Sentry::Foe>& foes) {
    Sentry::Did all;
    for (int i = 0; i < int(seconds * 60 + 0.5f); ++i) {
        const Sentry::Did d = s.step(1 / 60.0f, {0, 0, 50}, 0, foes);
        all.shots += d.shots, all.found |= d.found, all.lost |= d.lost, all.woke |= d.woke;
    }
    return all;
}

}  // namespace

TEST(gadgets_are_read) {
    using Kind = GadgetDef::Kind;
    DeclLibrary lib = library();
    GadgetDef g;
    CHECK(readGadget(lib, "Deployable/Turret", g) && g.kind == Kind::Turret && g.model == "t.md6" && g.health == 70 && g.name == "#str_t" && g.useSound == "drop");
    CHECK_NEAR(g.weapon.interval, 0.1f, 1e-4);
    const SentryTuning t = sentryTuning(lib, g);
    CHECK_NEAR(t.turnRate, radians(60), 1e-4);
    CHECK_NEAR(t.maxTurn, radians(60), 1e-4);
    CHECK_NEAR(t.ready, 2, 1e-4);
    CHECK_NEAR(t.windup, 0.5f, 1e-4);
    CHECK(readGadget(lib, "deployable/bot", g) && g.kind == Kind::Bot && g.health == 300 && g.weapon.name == "weapon/gun");
    CHECK(readGadget(lib, "vehicle/rcbombcontroller", g) && g.kind == Kind::BombCar && g.range == 1700 && g.noise == 500 && g.bomb == "projectile/bomb");
    CHECK(readGadget(lib, "damageboost/twice", g) && g.kind == Kind::DamageBoost && g.factor == 2 && g.seconds == 60);
    CHECK(readGadget(lib, "damageboost/plain", g) && g.factor == 4 && g.seconds == 30);
    CHECK(readGadget(lib, "inventory/monocular", g) && g.kind == Kind::Monocular);
    CHECK_NEAR(g.zoomFov, radians(25), 1e-4);
    // Things without what they need, and things that are no gadgets.
    for (const char* no : {"deployable/lost", "deployable/lamp", "deployable/none", "inventory/bandage", ""}) CHECK(!readGadget(lib, no, g) && g.kind == Kind::None);
}

TEST(upgrades_change_their_weapon_only_when_owned) {
    DeclLibrary lib = library();
    CHECK(upgradesOf(lib, "weapon/gun").size() == 5 && upgradesOf(lib, "weapon/none").empty());
    CHECK(isWeaponUpgrade("WeaponUpgrades/mag") && !isWeaponUpgrade("weapon/gun"));
    WeaponDef bare;
    CHECK(readWeapon(lib, "weapon/gun", bare) && hidden(bare, "clip") && hidden(bare, "new") && !hidden(bare, "old"));
    WeaponDef w = bare;
    const Upgraded none = applyUpgrades(lib, w, [](const std::string&) { return false; });
    CHECK(none.kick == 1 && !none.laser && w.clipSize == bare.clipSize && w.spread == bare.spread && w.hiddenParts == bare.hiddenParts);

    applyUpgrades(lib, w, [](const std::string& i) { return i == "weaponupgrades/mag"; });
    CHECK(w.clipSize == 5 && w.shellsPerReload == 8 && w.loads[0].clipSize == 5 && w.loads[1].clipSize == 3 && !hidden(w, "clip") && hidden(w, "new"));
    CHECK(w.spread == bare.spread && w.blow.damage == bare.blow.damage);
    CHECK(readWeapon(lib, "weapon/gun", w, "ammo/b"));
    applyUpgrades(lib, w, [](const std::string& i) { return i == "weaponupgrades/mag"; });
    CHECK(w.clipSize == 3);  // this kind gets nothing from it

    CHECK(readWeapon(lib, "weapon/gun", w));
    const Upgraded all = applyUpgrades(lib, w, [](const std::string&) { return true; });
    CHECK(all.laser && w.blow.damage > bare.blow.damage && !hidden(w, "new") && hidden(w, "old"));
    CHECK_NEAR(all.kick, 0.1f, 1e-5);
    CHECK_NEAR(w.recoilPitch, bare.recoilPitch * 0.1f, 1e-6);
    CHECK_NEAR(w.spread, bare.spread * 0.75f, 1e-6);
}

TEST(a_sentry_wakes_turns_and_fires) {
    DeclLibrary lib = library();
    GadgetDef g;
    CHECK(readGadget(lib, "deployable/turret", g));
    const SentryTuning t = sentryTuning(lib, g);
    Sentry s(t);
    const Sentry::Foe ahead{7, {500, 0, 50}}, aside{8, {500, 500, 50}}, behind{9, {-300, 0, 50}}, far{10, {9000, 0, 50}}, hiding{11, {200, 0, 50}, false};
    CHECK(run(s, 1.9f, {ahead}).shots == 0 && !s.awake());
    const Sentry::Did first = run(s, 0.55f, {ahead, behind, far, hiding});
    CHECK(first.woke && first.found && first.shots == 0 && s.target() == 7);
    const int shots = run(s, 1, {ahead}).shots;
    CHECK(shots >= 9 && shots <= 11);
    // It stays with the one it has, and goes on to the other when that one is gone.
    CHECK(run(s, 0.5f, {{8, {200, 100, 50}}, ahead}).lost == false && s.target() == 7);
    CHECK(run(s, 0.2f, {aside}).shots == 0 && s.target() == 8);
    CHECK(run(s, 2, {aside}).shots > 5);
    CHECK_NEAR(s.yaw(), radians(45), radians(5));
    // Nobody: it forgets, looks around and holds its fire.
    const Sentry::Did quiet = run(s, 10, {behind, far, hiding});
    CHECK(quiet.lost && quiet.shots == 0 && s.target() == kNoEntity && std::fabs(s.yaw()) < 0.5f);
    // Beyond its turn, it does not even try.
    CHECK(run(s, 3, {{12, {100, 400, 50}}}).shots == 0);
}

TEST(a_bot_turns_the_short_way_around) {
    SentryTuning t;
    t.turnRate = radians(360), t.view = kPi, t.windup = 0, t.interval = 0.05f;
    Sentry s(t);
    run(s, 1, {{1, {-500, 60, 50}}});
    CHECK_NEAR(s.yaw(), std::atan2(60.0f, -500.0f), 0.02f);
    // Across the back: a few degrees, not all the way.
    CHECK(run(s, 0.1f, {{1, {-500, -60, 50}}}).shots > 0);
    CHECK_NEAR(s.yaw(), std::atan2(-60.0f, -500.0f), 0.09f);
}

TEST(a_sentry_rests_between_its_bursts) {
    SentryTuning t;
    t.view = kPi, t.windup = 0, t.interval = 0.1f, t.burstLeast = t.burstMost = 1, t.restLeast = t.restMost = 2;
    Sentry s(t);
    const std::vector<Sentry::Foe> ahead = {{1, {500, 0, 50}}};
    const int burst = run(s, 1, ahead).shots;
    CHECK(burst >= 9 && burst <= 11);
    CHECK(run(s, 1.8f, ahead).shots == 0 && s.target() == 1);
    CHECK(run(s, 0.6f, ahead).shots > 2);
}

TEST(a_sentry_fires_where_somebody_hides_but_not_at_the_dead) {
    SentryTuning t;
    t.view = kPi, t.windup = 0, t.interval = 0.1f, t.forget = 1.5f, t.suppress = 6;
    const Sentry::Foe seen{1, {500, 0, 50}}, hides{1, {500, 0, 50}, false};
    Sentry s(t);
    run(s, 0.5f, {seen});
    CHECK(run(s, 5.5f, {hides}).shots > 50);
    const Sentry::Did after = run(s, 3, {hides});
    CHECK(after.lost && after.shots < 10 && s.target() == kNoEntity);
    Sentry other(t);
    run(other, 0.5f, {seen});
    const Sentry::Did dead = run(other, 3, {});
    CHECK(dead.shots == 0 && dead.lost);
}

TEST(what_a_bot_hits_with_is_read) {
    DeclLibrary lib = library();
    GadgetDef g;
    CHECK(readGadget(lib, "deployable/striker", g) && g.blows.size() == 7);
    if (g.blows.size() != 7) return;
    CHECK(g.blows[0].most == 100 && g.blows[0].damage == 40 && !g.blows[0].leaps);
    CHECK(g.blows[6].leaps && g.blows[6].most == 400 && g.blows[6].damage == 150);
    // One whose behavior is not there still shoots.
    CHECK(readGadget(lib, "deployable/bot", g) && g.blows.empty());
    CHECK(readGadget(lib, "vehicle/rcbombcontroller", g) && g.scraps == "prop/scraps");
    CHECK(readGadget(lib, "deployable/striker", g) && g.blowWaitLeast == 0.4f && g.blowWaitMost == 0.6f && g.blows.back().leaps && g.blows.back().chance == 0.75f);
    CHECK(sentryTuning(lib, g).range == g.weapon.range);
}
