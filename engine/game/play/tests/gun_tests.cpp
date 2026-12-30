// Mounted guns and turrets.
#include <cmath>

#include "engine/game/play/enemy_turret.h"
#include "engine/game/play/weapon_mounted.h"
#include "engine/game/story/story.h"
#include "rig.h"

using namespace rig;

namespace {

GameInput holding(bool GameInput::*button) {
    GameInput in;
    in.*button = true;
    return in;
}
void press(Rig& r, bool GameInput::*button) { r.run(1 / 60.0, holding(button)), r.run(0.1); }

void addGuns(Rig& r) {
    r.files["weapon/weapon/heavy"] = "{ edit = { initialAmmoDecl = \"ammo/h\"; firingInterval = 50; maxRange = 5000; } }";
    r.files["ammo/ammo/h"] = "{ edit = { projectileDecl = \"h\"; } }";
    r.files["projectile/h"] = "{ edit = { damageDecl = \"h\"; } }";
    r.files["damage/h"] = "{ edit = { maxDamage = 5; damageTypes = \"DAMAGETYPE_HEALTH\"; } }";
    r.files["entitydef/plate"] = "{ class = \"idDamageableEntity\"; edit = { renderModelInfo = { model = \"test/plate.lwo\"; } health = 20; } }";
}
std::string gun(const std::string& more = "", int x = 60) {
    return entity("gun", "idProp_WeaponStatic",
                  at(x, 0, 0) + "weapon = { decl = \"weapon/heavy\"; } maxYaw = 50; maxPitch = 30; maxAIYaw = 40; minRange = 100; maxRange = 3000; reserveRadiusFeet = 40;"
                                " sndFireLoop = \"roar\"; sndFireStop = \"hush\"; heatPerSecFiring = 50; heatCooledPerSec = 100; maxHeat = 100; coolHeat = 20;"
                                " aiHeatPerSecFiring = 50; aiHeatCooledPerSec = 50; aiMaxHeat = 100; " + more);
}
// It faces the player's start.
std::string turret(const std::string& more = "", int x = 600) {
    return entity("tower", "idTurret", at(x, 0, 0) + facing(-1, 0) + "weapon = { decl = \"weapon/heavy\"; } faction = { myFaction = \"\"; } health = 50; maxRange = 1000; maxFireRange = 800; turretFOV = 60;"
                                                                     " turnSpeed = 3; searchTime = 2; suppresingFireTime = 0.5; soundTargetAquired = \"ping\"; soundDying = \"crash\"; " + more);
}
std::string man(int x, int y, const std::string& more = "") {
    return entity("man", "idAI2", at(x, y, 0) + facing(-1, 0) + "health = 60; " + carries("weapon/rifle") + more);
}
EntityId idOf(Rig& r, const char* name) { return r.game->world().find(name)->id; }
bool heard(const std::vector<SoundCue>& cues, const std::string& name) {
    for (const SoundCue& c : cues)
        if (c.sound == name) return true;
    return false;
}

}  // namespace

TEST(the_player_takes_a_mounted_gun_and_lets_go) {
    Rig r;
    addGuns(r);
    CHECK(r.start(gun()));
    r.run(0.5);
    CHECK(r.game->hud().prompt == "Use the gun" && !r.game->seated());
    press(r, &GameInput::use);
    CHECK(r.game->seated() && r.game->hud().prompt == "Leave the gun" && r.game->hud().throwables == 0);
    // He stands behind it, and walking does not take him away.
    r.run(0.5, forward());
    CHECK(r.game->playerFeet().x < 40 && r.game->playerFeet().x > -20 && r.game->playerGrounded());
    CHECK(length(r.game->view().eye - Vec3{60, 0, 60}) < 80);
    press(r, &GameInput::use);
    r.run(0.1);
    CHECK(!r.game->seated() && r.game->hud().prompt == "Use the gun");
    // The button that lets go does not take it again while it is held.
    press(r, &GameInput::use);
    r.run(0.5, holding(&GameInput::use));
    CHECK(!r.game->seated());
}

TEST(a_mounted_gun_turns_only_so_far) {
    Rig r;
    addGuns(r);
    CHECK(r.start(gun()));
    r.run(0.3);
    press(r, &GameInput::use);
    GameInput in;
    for (int i = 0; i < 30; ++i) in.yaw = 0.1f, in.pitch = 0.05f, r.run(1 / 60.0, in);
    CHECK(std::fabs(r.game->view().yaw - radians(50)) < 0.02f && std::fabs(r.game->view().pitch - radians(30)) < 0.03f);
    // Back at once: what went too far is not kept.
    in.yaw = -0.2f, in.pitch = 0;
    r.run(1 / 60.0, in);
    CHECK(r.game->view().yaw < radians(50) - 0.15f);
}

TEST(a_mounted_gun_hits_and_overheats) {
    Rig r;
    addGuns(r);
    CHECK(r.start(gun() + man(900, 0, "health = 40;")));
    r.run(0.3);
    press(r, &GameInput::use);
    r.game->takeSounds();
    const Vec3 to = r.bandit("man").chest() - r.game->view().eye;
    GameInput in;
    in.yaw = std::remainder(std::atan2(to.y, to.x) - r.game->view().yaw, 2 * kPi), in.pitch = std::atan2(to.z, to.x) - r.game->view().pitch;
    r.run(1 / 60.0, in);
    r.run(0.5, holding(&GameInput::fire));
    CHECK(r.logged("hit man") > 0);
    CHECK(heard(r.game->takeSounds(), "roar"));
    r.run(0.2);
    CHECK(heard(r.game->takeSounds(), "hush"));
    CHECK(r.game->hud().heat > 0);
    r.run(2.1, holding(&GameInput::fire));
    CHECK(r.logged("too hot") == 1 && r.game->hud().weapon == "Overheated" && heard(r.game->takeSounds(), "hush"));
    r.run(1.2);
    CHECK(r.game->hud().weapon != "Overheated" && r.game->hud().heat < 0.2f);
}

TEST(heat) {
    GunHeat h;
    CHECK(!h.step(1, true) && h.share() == 0);  // no values: never
    h.perSecond = 50, h.cooling = 25, h.most = 100, h.ready = 50;
    CHECK(!h.step(1, true) && h.step(1.5f, true) && h.over);
    CHECK(!h.step(1, false) && h.over && !h.step(1.1f, false) && !h.over);
}

TEST(a_gun_not_for_the_player_or_broken) {
    Rig r;
    addGuns(r);
    CHECK(r.start(gun("isUsable = false;")));
    r.run(0.3);
    CHECK(r.game->hud().prompt.empty());
    Rig s;
    addGuns(s);
    CHECK(s.start(gun("health = 30;", 200)));
    s.run(0.2);
    s.shoot({200, 0, 40}), s.shoot({200, 0, 40});
    CHECK(s.logged("destroyed gun") == 1);
    s.game->placePlayer({140, 0, 1}, 0);
    s.run(0.2);
    CHECK(s.game->hud().prompt.empty());
}

TEST(somebody_goes_to_a_free_gun_and_fires_it) {
    Rig r;
    addGuns(r);
    CHECK(r.start(entity("gun", "idProp_WeaponStatic", at(1200, 0, 0) + facing(-1, 0) +
                         "weapon = { decl = \"weapon/heavy\"; } maxYaw = 50; maxPitch = 30; maxAIYaw = 40; maxRange = 3000; reserveRadiusFeet = 60;" + target("told")) +
                  entity("told", "idTarget_Relay", at(0, 900, 0)) + man(1300, 300)));
    r.run(6);
    CHECK(r.logged("at the gun gun: man") == 1);
    Bandit& who = r.bandit("man");
    CHECK(who.sitting() && who.weapon().name == "weapon/heavy" && std::fabs(who.feet().x - 1240) < 12 && r.game->hud().health < 100);
    // Out of its arc for a while: he takes his own weapon again.
    r.game->placePlayer({1300, 450, 1}, 0);
    r.run(3);
    CHECK(!who.sitting() && who.weapon().name == "weapon/rifle" && r.logged("left gun") == 1);
}

TEST(the_player_can_have_the_gun_of_a_dead_man) {
    Rig r;
    addGuns(r);
    GameOptions o;
    o.damageToPlayer = 0;
    CHECK(r.start(entity("gun", "idProp_WeaponStatic", at(700, 0, 0) + facing(-1, 0) + "weapon = { decl = \"weapon/heavy\"; } maxYaw = 50; maxPitch = 30; maxAIYaw = 40; maxRange = 3000; reserveRadiusFeet = 60;") + man(760, 150), o));
    r.run(5);
    CHECK(r.bandit("man").sitting());
    r.game->world().damage(idOf(r, "man"), 100, r.game->world().player());
    r.run(0.5);
    CHECK(r.bandit("man").dead() && !r.bandit("man").sitting());
    r.game->placePlayer({770, 0, 1}, kPi);
    r.run(0.2);
    press(r, &GameInput::use);
    CHECK(r.game->seated());
}

TEST(some_do_not_use_guns) {
    Rig r;
    addGuns(r);
    r.files["aibehavior/shy"] = "{ edit = { usesTurrets = false; } }";
    CHECK(r.start(entity("gun", "idProp_WeaponStatic", at(1200, 0, 0) + facing(-1, 0) + "weapon = { decl = \"weapon/heavy\"; } maxYaw = 50; maxPitch = 30; maxAIYaw = 40; maxRange = 3000; reserveRadiusFeet = 60;") +
                  man(1300, 300, "aiEditable = { behaviors = { decl = \"shy\"; } }")));
    r.run(4);
    CHECK(r.logged("goes to gun") == 0);
}

TEST(a_turret_sees_and_fires_and_is_destroyed) {
    Rig r;
    addGuns(r);
    GameOptions o;
    o.damageToPlayer = 0.2f;
    CHECK(r.start(turret(target("end")) + entity("end", "idTurret", at(0, 4000, 0) + "startOff = true; weapon = { decl = \"weapon/heavy\"; }"), o));
    r.run(0.1);
    CHECK(turretWorks(r.game->world(), idOf(r, "tower")));
    r.run(1.5);
    CHECK(r.logged("turret attack tower") == 1 && heard(r.game->takeSounds(), "ping"));
    r.run(2);
    CHECK(r.game->hud().health < 100);
    r.game->placePlayer({300, 0, 1}, 0);
    for (int i = 0; i < 3; ++i) r.shoot({600, 0, 40});
    CHECK(r.logged("destroyed tower") == 1 && r.logged("Died tower") == 1 && turretDestroyed(r.game->world(), idOf(r, "tower")));
    CHECK(heard(r.game->takeSounds(), "crash") && turretWorks(r.game->world(), idOf(r, "end")));
    r.game->respawn();
    const float health = r.game->hud().health;
    r.run(2);
    CHECK(r.game->hud().health >= health);
}

TEST(nobody_wakes_up_before_a_gun) {
    for (const bool gun : {true, false}) {
        Rig r;
        addGuns(r);
        GameOptions o;
        o.damageToPlayer = 0;
        CHECK(r.start(gun ? turret("maxRange = 300;", 1500) : "", o));  // it does not notice him from there
        r.run(1);
        r.game->placePlayer({700, 0, 1}, 0);
        r.run(8);
        r.game->respawn();
        CHECK(std::fabs(r.game->playerFeet().x - (gun ? 0 : 700)) < 60);
    }
}

TEST(nobody_wakes_up_before_a_gun_that_only_got_its_power_later) {
    Rig r;
    addGuns(r);
    CHECK(r.start(turret("startOff = true;")));
    const auto die = [&] {
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(0.5);
        r.game->respawn();
        r.run(0.1);
    };
    r.game->placePlayer({-900, 0, 1}, 0);
    r.run(5);
    r.game->placePlayer({0, 0, 1}, 0);
    r.run(5);
    // As long as it does nothing the place is as good as any.
    die();
    CHECK(std::fabs(r.game->playerFeet().x) < 20);
    r.game->world().activateByName("tower", r.game->world().player());
    r.run(0.2);
    CHECK(turretWorks(r.game->world(), idOf(r, "tower")));
    die();
    CHECK(std::fabs(r.game->playerFeet().x + 900) < 20 && r.logged("not before the gun again") == 1);

    // Where there is no other place it stays.
    Rig only;
    addGuns(only);
    CHECK(only.start(turret()));
    only.run(0.2);
    only.game->world().damage(only.game->world().player(), 1000, kNoEntity);
    only.run(0.5);
    only.game->respawn();
    CHECK(std::fabs(only.game->playerFeet().x) < 20);
}

TEST(a_turret_minds_walls_range_and_its_view) {
    Rig r({{{250, -200, 0}, {270, 200, 300}}});
    addGuns(r);
    CHECK(r.start(turret()));
    r.run(3);
    CHECK(r.logged("turret attack") == 0);
    Rig far;
    addGuns(far);
    CHECK(far.start(turret("", 1500)));
    far.run(3);
    CHECK(far.logged("turret attack") == 0);
    // It turns only a little and stands with its back to him.
    Rig back;
    addGuns(back);
    CHECK(back.start(entity("tower", "idTurret", at(600, 0, 0) + "weapon = { decl = \"weapon/heavy\"; } health = 50; maxRange = 1000; turretFOV = 30; maxTurnAngle = 60;")));
    back.run(5);
    CHECK(back.logged("turret attack") == 0);
}

TEST(a_turret_loses_who_hides) {
    Rig r({{{250, 400, 0}, {270, 900, 300}}});
    addGuns(r);
    CHECK(r.start(turret()));
    r.run(1.5);
    CHECK(r.logged("turret attack") == 1);
    r.game->placePlayer({0, 900, 1}, 0);
    r.run(1.5);
    CHECK(r.logged("turret search") == 1);
    r.run(3);
    CHECK(r.logged("turret calm") == 1);
}

TEST(power_and_orders_of_a_turret) {
    Rig r;
    addGuns(r);
    CHECK(r.start(turret("startOff = true;")));
    World& w = r.game->world();
    const EntityId id = idOf(r, "tower");
    r.run(2);
    CHECK(!turretWorks(w, id) && r.logged("turret attack") == 0);
    w.activateByName("tower", w.player());
    r.run(1.5);
    CHECK(turretWorks(w, id) && r.logged("turret attack") == 1);
    w.activateByName("tower", w.player());  // its trigger again: it stays on
    r.run(0.1);
    CHECK(turretWorks(w, id));
    CHECK(setTurretPower(w, id, false) && !turretHasPower(w, id));
    r.run(0.1);
    CHECK(!turretWorks(w, id) && r.logged("off tower") == 1);
    const float health = r.game->hud().health;
    r.run(2);
    CHECK(r.game->hud().health >= health);
    setTurretPower(w, id, true);
    r.run(1.5);
    CHECK(turretWorks(w, id) && r.logged("turret attack") == 2);
    CHECK(!setTurretPower(w, w.player(), false) && !setTurretPower(w, kNoEntity, false) && !setTurretPower(w, 100000, true));
}

TEST(a_shock_stops_a_turret_but_does_not_break_it) {
    Rig r;
    addGuns(r);
    CHECK(r.start(turret()));
    r.run(1.5);
    CHECK(r.game->targets().size() == 1);
    r.game->strikeTarget(*r.game->targets()[0], {200, kHarmEmp | kHarmStuns}, {600, 0, 40}, {1, 0, 0}, r.game->world().player());
    r.run(0.1);
    const float health = r.game->hud().health;
    r.run(4);
    CHECK(r.logged("stunned tower") == 1 && r.logged("destroyed") == 0 && r.game->hud().health >= health);
    r.run(4);
    CHECK(r.logged("turret attack") == 2);
}

TEST(a_turret_of_the_players_side) {
    Rig r;
    addGuns(r);
    r.files["faction/faction/friends"] = "{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_LIKE\"; } } } } }";
    CHECK(r.start(entity("tower", "idTurret", at(300, 200, 0) + "weapon = { decl = \"weapon/heavy\"; } faction = { myFaction = \"faction/friends\"; } health = 50; maxRange = 2000;") + man(900, 200)));
    r.run(6);
    CHECK(r.logged("Damaged man by tower") > 0 && r.logged("Damaged player1 by tower") == 0);
    for (const Target* t : r.game->targets()) CHECK(!t->hostile());
}

TEST(guns_and_turrets_are_saved) {
    Rig r;
    addGuns(r);
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    const std::string level = gun() + turret("startOff = true;", 900) + entity("other", "idTurret", at(0, 3000, 0) + "weapon = { decl = \"weapon/heavy\"; } health = 50;");
    CHECK(r.start(level, o));
    r.run(0.3);
    press(r, &GameInput::use);
    GameInput in;
    in.yaw = 0.5f;
    r.run(1 / 60.0, in);
    r.run(0.5, holding(&GameInput::fire));
    setTurretPower(r.game->world(), idOf(r, "other"), false);
    r.game->world().activateByName("tower", r.game->world().player());
    r.run(0.05);
    const float heat = r.game->hud().heat;
    r.game->store();
    auto& extras = story.extras();
    const auto kept = extras;
    CHECK(extras.count("part mounted guns game/test") == 1 && extras.count("part enemy turrets game/test") == 1);
    CHECK(r.start(level, o));
    r.run(0.05);
    CHECK(turretWorks(r.game->world(), idOf(r, "tower")) && !turretHasPower(r.game->world(), idOf(r, "other")));
    CHECK(r.game->seated() && std::fabs(r.game->hud().heat - heat) < 0.1f);

    // Without it, cut off, or with rubbish: as at the start, and nothing breaks.
    for (const char* part : {"part mounted guns game/test", "part enemy turrets game/test"}) {
        for (size_t n = 0; n < kept.at(part).size(); n += 3) {
            extras = kept;
            extras[part].resize(n);
            CHECK(r.start(level, o));
            r.run(0.05);
        }
        for (size_t n = 0; n < kept.at(part).size(); ++n) {
            extras = kept;
            extras[part][n] ^= 0xff;
            CHECK(r.start(level, o));
            r.run(0.05);
            CHECK(std::isfinite(r.game->view().yaw) && std::isfinite(r.game->view().eye.x));
        }
        extras = kept;
        extras.erase(part);
        CHECK(r.start(level, o));
    }
}

TEST(a_man_at_a_gun_is_saved_there) {
    Rig r;
    addGuns(r);
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story, o.damageToPlayer = 0;
    const std::string level = entity("gun", "idProp_WeaponStatic", at(1200, 0, 0) + facing(-1, 0) + "weapon = { decl = \"weapon/heavy\"; } maxYaw = 50; maxPitch = 30; maxAIYaw = 40; maxRange = 3000; reserveRadiusFeet = 60;") + man(1300, 200);
    CHECK(r.start(level, o));
    r.run(5);
    CHECK(r.bandit("man").sitting());
    r.game->store();
    CHECK(r.start(level, o));
    CHECK(r.bandit("man").sitting() && r.bandit("man").feet().x < 1260);
    r.run(1);
    CHECK(r.bandit("man").sitting());
}

TEST(rubbish_in_guns_and_turrets) {
    Rig r;
    addGuns(r);
    CHECK(r.start(entity("g1", "idProp_WeaponStatic", at(50, 0, 0) + "maxYaw = -7; maxPitch = 1e30; heatPerSecFiring = nan; maxHeat = -1; health = -5; weapon = { decl = \"nothing\"; } attachmentDefs = { num = 2; item[0] = \"nothing\"; item[1] = \"plate\"; }") +
                  entity("t1", "idTurret", at(300, 0, 0) + "health = -1; maxRange = nan; turnSpeed = -4; maxTurnAngle = 1e20; weapon = { decl = \"nothing\"; } renderModelInfo = { model = \"nothing\"; }") +
                  entity("t2", "idTurret", at(300, 100, 0))));
    r.run(2);
    press(r, &GameInput::use);
    CHECK(!r.game->seated() && r.logged("no model nothing for t1") == 1 && r.logged("no weapon nothing for t1") == 1);
    const MountedGunSpec g = readMountedWeapon(*r.assets.decls, r.game->world().find("g1")->fields);
    CHECK(g.yaw == 0 && g.pitch < 1.3f && g.heat.most == 0 && g.health == 0 && g.shields.size() == 1 && g.shields[0].health == 20);
    const TurretSpec t = readTurret(*r.assets.decls, r.game->world().find("t1")->fields);
    CHECK(t.health == 1 && t.range == 2048 && t.turnSpeed > 0 && t.arc <= kPi);
}

TEST(a_shock_throws_a_man_off_the_gun) {
    Rig r;
    addGuns(r);
    GameOptions o;
    o.damageToPlayer = 0;
    CHECK(r.start(entity("gun", "idProp_WeaponStatic", at(1200, 0, 0) + facing(-1, 0) + "weapon = { decl = \"weapon/heavy\"; } maxYaw = 50; maxPitch = 30; maxAIYaw = 40; maxRange = 3000; reserveRadiusFeet = 60;") + man(1300, 200), o));
    r.run(5);
    Bandit& who = r.bandit("man");
    CHECK(who.sitting());
    who.shock(*r.game, 2);
    CHECK(!who.sitting() && who.weapon().name == "weapon/rifle");
    r.run(1);
    CHECK(who.shocked() && !who.sitting() && r.logged("left gun") == 1);
}

TEST(a_net_of_panels_feeds_a_turret) {
    Rig r;
    CHECK(r.start(turret() + entity("core", "idRegimeTile", at(0, 3000, 0) + "powerDownTime = -1; propogationDelay = 10;\n" + target("tower"))));
    World& w = r.game->world();
    const EntityId tower = w.find("tower")->id;
    r.run(0.3);
    CHECK(turretWorks(w, tower));
    w.activateByName("core", kNoEntity);
    r.run(0.5);
    CHECK(!turretHasPower(w, tower) && !turretWorks(w, tower));
}

TEST(what_has_no_power_does_not_hum) {
    Rig r;
    CHECK(r.start(entity("core", "idRegimeTile", at(0, 3000, 0) + "startOff = true; powerDownTime = -1; sndReactivate = \"hum\"; sndPowerDown = \"off\";")));
    Sounding s;
    World& w = r.game->world();
    // On, off and on again.
    std::vector<int> hums;
    for (int i = 0; i < 4; ++i) w.activateByName("core", kNoEntity), r.run(0.1), s.hear(*r.game), hums.push_back(s.of("hum"));
    CHECK(hums[0] + hums[1] == 1 && hums[1] + hums[2] == 1 && hums[2] + hums[3] == 1);
}
