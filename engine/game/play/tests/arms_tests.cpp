// Tests of the weapons with more to them than a trigger: scopes, bolts, charges, missiles, other ammunition. All made up.
#include "engine/game/play/part.h"
#include "engine/game/play/projectile.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

constexpr float kTick = 1 / 60.0f;

void arms(Rig& r) {
    r.files["weapon/weapon/sniper"] =
        "{ edit = { initialAmmoDecl = \"ammo/a\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/a\"; clipSize = 1; } } firingInterval = 1000;"
        " isBoltAction = true; hasScopeUpgrade = true; ironSightZoom = { zoomedFOV = 50; zoomTime = 200; }"
        " scopeZoom = { num = 2; item[0] = { zoomedFOV = 20; zoomTime = 100; hideHandsOnZoom = true; sensitivity_scale = 0.3; }"
        " item[1] = { zoomedFOV = 7; zoomTime = 100; hideHandsOnZoom = true; sensitivity_scale = 0.1; } } } }";
    r.files["weapon/weapon/bow"] =
        "{ edit = { initialAmmoDecl = \"ammo/steel\"; silenced = true; validAmmoClips = { num = 3; item[0] = { validAmmoDecl = \"ammo/steel\"; clipSize = 1; }"
        " item[1] = { validAmmoDecl = \"ammo/fuse\"; clipSize = 1; } item[2] = { validAmmoDecl = \"ammo/led\"; clipSize = 1; } } firingInterval = 300; } }";
    r.files["ammo/ammo/steel"] = "{ edit = { projectileDecl = \"steel\"; } }";
    r.files["ammo/ammo/fuse"] = "{ edit = { projectileDecl = \"fuse\"; } }";
    r.files["ammo/ammo/led"] = "{ edit = { projectileDecl = \"led\"; } }";
    r.files["projectile/steel"] = "{ edit = { hitscan = false; maxRange = 4000; damageDecl = \"steel\"; notHitscanInfo = { speed = 3000; entityDef = \"steel\"; physicsProperties = { noGravity = true; } } } }";
    r.files["projectile/fuse"] =
        "{ edit = { hitscan = false; maxRange = 4000; damageDecl = \"a\"; splashDamageDecl = \"bang\"; notHitscanInfo = { speed = 3000; entityDef = \"fuse\"; grenadeInfo = { maxDetonationDelay = 1500; }"
        " physicsProperties = { noGravity = true; } } } }";
    r.files["entitydef/steel"] = "{ class = \"idProjectile_Arrow\"; edit = { inventoryItem = \"ammo/steel\"; breakChance = 0; } }";
    r.files["entitydef/fuse"] = "{ class = \"idProjectile_Arrow\"; edit = { } }";
    r.files["damage/steel"] = "{ edit = { maxDamage = 40; } }";
    r.files["damage/bang"] = "{ edit = { maxDamage = 200; radius = 200; } }";

    r.files["weapon/weapon/big"] =
        "{ edit = { initialAmmoDecl = \"ammo/big\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/big\"; clipSize = 5; } } firingInterval = 500; } }";
    r.files["ammo/ammo/big"] = "{ edit = { projectileDecl = \"big\"; chargeFire = true; chargeTime = 1000; } }";
    r.files["projectile/big"] = "{ edit = { hitscan = false; damageDecl = \"a\"; splashDamageDecl = \"bang\"; fxDecl = \"weapon/plasma\"; notHitscanInfo = { speed = 1500; physicsProperties = { noGravity = true; } } } }";

    r.files["weapon/weapon/tube"] =
        "{ edit = { initialAmmoDecl = \"ammo/seeker\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/seeker\"; clipSize = 3; } } firingInterval = 500; lockTime = 1; lockAngle = 30; unlockYaw = 40; } }";
    r.files["ammo/ammo/seeker"] = "{ edit = { projectileDecl = \"seeker\"; lockableTypes = { num = 1; item[0] = \"idThing\"; } } }";
    r.files["projectile/seeker"] = "{ edit = { hitscan = false; maxRange = 6000; damageDecl = \"steel\"; notHitscanInfo = { speed = 3000; thrustDelay = 300; useLocking = true; entityDef = \"seeker\"; physicsProperties = { noGravity = true; } } } }";
    r.files["entitydef/seeker"] = "{ class = \"idProjectile_Rocket\"; edit = { maxTurnRadius = 180; } }";

    r.files["weapon/weapon/three"] =
        "{ edit = { initialAmmoDecl = \"ammo/three\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/three\"; clipSize = 4; } } firingInterval = 200; } }";
    r.files["ammo/ammo/three"] = "{ edit = { projectileDecl = \"three\"; } }";
    r.files["projectile/three"] = "{ edit = { damageDecl = \"r\"; spawnCount = 3; burstDuration = 300; } }";
    r.files["projectile/through"] = "{ edit = { damageDecl = \"r\"; hitscan_till_solid = true; } }";
    r.files["ammo/ammo/through"] = "{ edit = { projectileDecl = \"through\"; } }";
    r.files["weapon/weapon/through"] =
        "{ edit = { initialAmmoDecl = \"ammo/through\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/through\"; clipSize = 9; } } firingInterval = 200; } }";
}

std::string guy(const std::string& name, int x, int y, const std::string& more, int fx = 1, int fy = 0) {
    return entity(name, "idAI2", at(x, y, 0) + facing(fx, fy) + more);
}
GameInput press(bool GameInput::*button) {
    GameInput in;
    in.*button = true;
    return in;
}

// A ball in the air that counts what it is hit by.
class Ball : public GamePart, public Target {
public:
    static Vec3 place;
    static float taken;
    static int hits, blasts;
    void blast(Game&, const ProjectileDef&, Vec3, EntityId) override { ++blasts; }
    const char* name() const override { return "ball"; }
    void step(Game&, const GameInput&) override {}
    void targets(Game&, std::vector<Target*>& out) override { out.push_back(this); }
    EntityId entity() const override { return EntityId(1); }
    Vec3 middle() const override { return place; }
    float radius() const override { return 30; }
    bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override {
        const Vec3 d = b - a;
        const float l = dot(d, d), t = l > 0 ? clampf(dot(place - a, d) / l, 0, 1) : 0;
        normal = {-1, 0, 0};
        fraction = t;
        return length(a + d * t - place) < 30;
    }
    using GamePart::struck;
    void struck(Game&, const Harm& h, Vec3, Vec3, EntityId) override { taken += h.damage, ++hits; }
};
Vec3 Ball::place;
float Ball::taken = 0;
int Ball::hits = 0, Ball::blasts = 0;

}  // namespace

// Whoever is in a hurry taps on; that must not keep the gun from being loaded.
TEST(tapping_an_empty_gun_does_not_put_off_the_reload) {
    WeaponDef d;
    d.clipSize = 6, d.interval = 0.3f;
    Gun g;
    g.equip(d, 0, 12, 1.0f);
    int dry = 0, started = 0;
    for (int i = 0; i < 90; ++i) {
        const Gun::Result r = g.step(1 / 60.0f, i % 6 < 3, false, false);
        dry += r.dry, started += r.reloadStarted;
        CHECK(!r.fired || i > 60);
    }
    CHECK(dry == 0 && started == 1 && g.reserve() == 6 && g.clip() < 6);
    // With nothing left it only clicks.
    g.equip(d, 0, 0, 1.0f);
    dry = 0;
    for (int i = 0; i < 60; ++i) dry += g.step(1 / 60.0f, i % 6 < 3, false, false).dry;
    CHECK(dry >= 3 && !g.reloading());
}

// The button is up again long before a slow gun is ready, and the shorter the pictures the shorter the tap.
TEST(a_tap_on_reload_right_after_a_shot_counts) {
    WeaponDef d;
    d.clipSize = 6, d.interval = 0.8f;
    for (const bool goesOn : {false, true}) {
        Gun g;
        g.equip(d, 6, 12, 1.0f);
        int started = 0, fired = 0;
        for (int i = 0; i < 60; ++i) {
            // Whoever pulls again after it would rather shoot.
            const Gun::Result r = g.step(1 / 60.0f, i == 0 || (goesOn && i == 20), i == 10, false);
            started += r.reloadStarted, fired += r.fired;
        }
        CHECK(started == (goesOn ? 0 : 1) && fired == (goesOn ? 2 : 1));
    }
    // Not when nothing is missing, nor with the next gun.
    Gun g;
    g.equip(d, 5, 12, 1.0f);
    g.step(1 / 60.0f, true, false, false), g.step(1 / 60.0f, false, true, false);
    g.busy(0.5f);
    for (int i = 0; i < 90; ++i) CHECK(!g.step(1 / 60.0f, false, false, false).reloadStarted);
}

TEST(scopes_come_closer_in_steps) {
    Rig r;
    arms(r);
    CHECK(r.start(""));
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/sniper", w));
    CHECK(w.scopes.size() == 2 && w.scoped && w.boltAction);
    CHECK_NEAR(w.scopes[1].fov, radians(7.0f), 1e-5);
    Gun g;
    g.equip(w, 1, 5, 0.5f);
    g.nextScope();
    CHECK(g.scope() == 0);  // not while it is at the hip
    for (int i = 0; i < 60; ++i) g.step(kTick, false, false, true);
    CHECK_NEAR(g.zoom(), 1, 1e-4);
    CHECK_NEAR(g.zoomFov(), radians(20.0f), 1e-3);
    g.nextScope();
    for (int i = 0; i < 60; ++i) g.step(kTick, false, false, true);
    CHECK(g.scope() == 1 && g.zoomTurn() < 0.2f);
    CHECK_NEAR(g.zoomFov(), radians(7.0f), 1e-3);
    // The bolt is worked without looking up.
    CHECK(g.step(kTick, true, false, true).fired);
    bool reloaded = false;
    for (int i = 0; i < 120; ++i) reloaded |= g.reloading(), g.step(kTick, false, false, true), CHECK(g.zoom() > 0.99f);
    CHECK(reloaded && g.clip() == 1 && g.reserve() == 4);
    // Let go of, it comes down at once and not only when the picture is wide again.
    CHECK(g.raised());
    g.step(kTick, false, false, false);
    CHECK(!g.raised() && g.zoom() > 0);
    for (int i = 0; i < 60; ++i) g.step(kTick, false, false, false);
    CHECK(g.zoom() == 0 && g.scope() == 0);
    // No scope that shows less than the sights do.
    r.files["weapon/weapon/wide"] =
        "{ edit = { hasScopeUpgrade = true; ironSightZoom = { zoomedFOV = 50; } scopeZoom = { num = 1; item[0] = { zoomedFOV = 60; hideHandsOnZoom = true; } } } }";
    CHECK(readWeapon(*r.assets.decls, "weapon/wide", w) && w.scopes.empty() && !w.scoped);
}

// Who owns a monocular has it before the eye one step after the sights; nobody else has that step.
TEST(a_monocular_is_a_scope_for_the_guns_that_take_one) {
    Rig r;
    arms(r);
    r.files["monocular/inventory/monocular"] = r.files["inventoryitem/inventory/monocular"] = "{ edit = { maxCount = 1; } }";
    r.files["weapon/weapon/small"] =
        "{ edit = { initialAmmoDecl = \"ammo/a\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/a\"; clipSize = 9; } } canUseMonocular = true;"
        " ironSightZoom = { zoomedFOV = 75; zoomTime = 100; spreadReductionWithZoom = 0.3; } scopeZoom = { num = 1; item[0] = { zoomedFOV = 25; hideHandsOnZoom = true; } } } }";
    CHECK(r.start(""));
    CHECK(r.game->give("weapon/small") == 1 && r.game->selectWeapon("weapon/small"));
    r.run(1.5);
    GameInput aim, closer;
    aim.aim = closer.aim = closer.nextScope = true;
    r.run(1, aim), r.run(0.1, closer), r.run(1, aim);
    CHECK(!r.game->hud().scope && r.game->hud().scopeLevels == 0);
    const float sights = r.game->view().fovY;
    r.run(0.5);
    CHECK(r.game->give("inventory/monocular", 1) == 1);  // with the gun in the hand
    r.run(1.5), r.run(1, aim);
    CHECK(!r.game->hud().scope && r.game->hud().scopeLevels == 2);
    CHECK_NEAR(r.game->view().fovY, sights, 1e-3);
    const float spread = r.game->hud().spread;
    r.run(0.1, closer), r.run(1, aim);
    CHECK(r.game->hud().scope && r.game->view().fovY < 0.5f * sights);
    CHECK_NEAR(r.game->hud().spread, spread, 1e-4);
    r.run(0.1, closer), r.run(1, aim);
    CHECK(!r.game->hud().scope);
    // Down and up again it begins with the sights.
    r.run(0.1, closer), r.run(1, aim), r.run(0.5), r.run(1, aim);
    CHECK(!r.game->hud().scope);
}

TEST(a_gun_names_the_angle_the_hands_are_seen_under) {
    Rig r;
    arms(r);
    r.files["weapon/weapon/near"] = "{ edit = { handsFovScale = 0.5; } }";
    r.files["weapon/weapon/bad"] = "{ edit = { handsFovScale = -3; } }";
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/near", w) && w.handsFov == 0.5f);
    CHECK(readWeapon(*r.assets.decls, "weapon/bad", w) && w.handsFov == 0.3f);
    CHECK(readWeapon(*r.assets.decls, "weapon/sniper", w) && w.handsFov == 0.75f);
    CHECK(r.start("") && r.game->give("weapon/near") == 1 && r.game->selectWeapon("weapon/near"));
    r.run(2);
    DynamicFrame frame;
    r.game->draw(frame);
    // 40 degrees across a 16:9 picture.
    CHECK_NEAR(std::tan(frame.viewModelFovY / 2), std::tan(radians(20.0f)) * 9 / 16, 1e-4);
}

TEST(a_blow_is_seen_under_a_narrow_angle_whatever_the_gun) {
    Rig r;
    arms(r);
    r.files["weapon/weapon/crossbow"] = "{ edit = { pistolWhipProjectile = \"steel\"; } }";
    CHECK(r.start("") && r.game->give("weapon/crossbow") == 1 && r.game->selectWeapon("weapon/crossbow"));
    r.run(2);
    const auto across = [&] {
        DynamicFrame frame;
        r.game->draw(frame);
        return 2 * std::atan(std::tan(frame.viewModelFovY / 2) * 16 / 9) / radians(Game::kHipFov);
    };
    CHECK_NEAR(across(), 1, 1e-4);
    r.run(0.1, press(&GameInput::melee));
    CHECK_NEAR(across(), Game::kBlowFov, 1e-4);
    r.run(3);
    CHECK_NEAR(across(), 1, 1e-4);
}

TEST(the_game_shows_a_scope) {
    Rig r;
    arms(r);
    CHECK(r.start(""));
    CHECK(r.game->give("weapon/sniper") == 1 && r.game->selectWeapon("weapon/sniper"));
    r.run(2);
    CHECK(!r.game->hud().scope);
    GameInput aim = press(&GameInput::aim);
    r.run(1, aim);
    CHECK(r.game->hud().scope && r.game->hud().scopeLevels == 2 && r.game->hud().scopeLevel == 0);
    aim.nextScope = true;
    r.run(kTick, aim);
    aim.nextScope = false;
    r.run(1, aim);
    CHECK(r.game->hud().scopeLevel == 1);
    r.run(1);
    CHECK(!r.game->hud().scope);
}

TEST(a_charge_that_is_let_go_is_no_longer_heard) {
    Rig r;
    arms(r);
    CHECK(r.start("") && r.game->give("weapon/big") == 1);
    r.game->give("ammo/big", 5);
    CHECK(r.game->selectWeapon("weapon/big"));
    r.run(3), r.game->takeSounds();
    const auto count = [&](SoundCue::Kind kind) {
        int n = 0;
        for (const SoundCue& c : r.game->takeSounds()) n += c.kind == kind && c.channel == "charge" && c.owner == uint64_t(r.game->world().player());
        return n;
    };
    r.run(0.3, press(&GameInput::fire));
    CHECK(count(SoundCue::Kind::Play) == 1);
    r.run(0.1);
    CHECK(count(SoundCue::Kind::Stop) == 1);
    r.run(0.3, press(&GameInput::fire)), r.game->takeSounds();
    CHECK(r.game->selectWeapon("weapon/pistol"));
    r.run(1);
    CHECK(count(SoundCue::Kind::Stop) == 1);
}

TEST(a_charge_needs_the_trigger_held) {
    Rig r;
    arms(r);
    CHECK(r.start(""));
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/big", w));
    CHECK_NEAR(w.chargeSeconds, 1, 1e-4);
    CHECK(!w.hitscan && w.shine == WeaponDef::Shine::Plasma);
    Gun g;
    g.equip(w, 5, 0, 1);
    int fired = 0, started = 0, stopped = 0;
    const auto hold = [&](int n, bool down) {
        for (int i = 0; i < n; ++i) {
            const Gun::Result a = g.step(kTick, down, false, false);
            fired += a.fired, started += a.chargeStarted, stopped += a.chargeStopped;
        }
    };
    hold(30, true);
    CHECK(started == 1 && g.charge() > 0.4f && g.charge() < 0.6f);
    hold(10, false);
    CHECK(fired == 0 && stopped == 1 && g.charge() == 0 && g.clip() == 5);
    hold(70, true);
    CHECK(fired == 1 && g.clip() == 4);
    hold(60, true);
    CHECK(fired == 1);  // one pull, one shot
}

TEST(a_burst_goes_on_by_itself) {
    Rig r;
    arms(r);
    CHECK(r.start(""));
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/three", w));
    CHECK(w.burstShots == 3 && w.pellets == 1);
    Gun g;
    g.equip(w, 4, 0, 1);
    int fired = 0;
    for (int i = 0; i < 60; ++i) fired += g.step(kTick, i == 0, false, false).fired;
    CHECK(fired == 3 && g.clip() == 3 && !g.bursting());
}

TEST(some_rounds_go_through_people) {
    for (const char* weapon : {"weapon/through", "weapon/rifle"}) {
        Rig r;
        arms(r);
        CHECK(r.start(guy("one", 300, 0, "health = 90;") + guy("two", 420, 0, "health = 90;")));
        CHECK(r.game->give(weapon) == 1 && r.game->selectWeapon(weapon));
        r.run(1.5);
        r.shoot(r.bandit("one").chest());
        CHECK(r.logged("hit one") >= 1);
        CHECK((r.logged("hit two") >= 1) == (std::string(weapon) == "weapon/through"));
    }
}

TEST(bolts_stay_and_come_back) {
    Rig r;
    arms(r);
    CHECK(r.start(""));
    ProjectileDef d;
    CHECK(readProjectile(*r.assets.decls, "steel", d));
    CHECK(d.sticks && d.straight && !d.delayed && d.breaks == 0 && d.item == "ammo/steel");
    // Where the data does not say how many break, about five of six can be had again.
    r.files["projectile/plain"] = "{ edit = { hitscan = false; maxRange = 9000; damageDecl = \"steel\"; notHitscanInfo = { speed = 4000; entityDef = \"plain\"; } } }";
    r.files["entitydef/plain"] = "{ class = \"idProjectile_Arrow\"; edit = { inventoryItem = \"ammo/steel\"; } }";
    CHECK(readProjectile(*r.assets.decls, "plain", d) && d.sticks);
    CHECK_NEAR(d.breaks, 1 / 6.0f, 0.01);
    CHECK(r.game->give("weapon/bow") == 1 && r.game->give("ammo/steel", 3) == 3 && r.game->selectWeapon("weapon/bow"));
    r.run(1.5);
    r.game->placePlayer({1700, 0, 0}, 0);
    r.shoot({2000, 0, 60});
    r.run(1.5);
    CHECK(r.game->flying().size() == 1 && r.game->flying()[0].stuck());
    CHECK_NEAR(r.game->flying()[0].position().x, 2000, 12);
    CHECK(r.game->calm());  // that is no reason not to save
    const auto rounds = [&] { return r.game->inventory().count("ammo/steel") + r.game->gun().clip(); };
    const int before = rounds();
    r.game->placePlayer({1960, 0, 0}, 0);
    r.run(1);
    CHECK(r.game->flying().empty() && rounds() == before + 1);
}

TEST(of_an_electric_bolt_the_steel_is_left) {
    Rig r;
    arms(r);
    r.files["ammo/ammo/spark"] = "{ edit = { projectileDecl = \"spark\"; } }";
    r.files["projectile/spark"] =
        "{ edit = { hitscan = false; maxRange = 4000; damageDecl = \"steel\"; splashDamageDecl = \"stun\"; notHitscanInfo = { speed = 3000; entityDef = \"spark\"; physicsProperties = { noGravity = true; } } } }";
    r.files["entitydef/spark"] = "{ class = \"idProjectile_Arrow\"; edit = { inventoryItem = \"ammo/steel\"; breakChance = 0; } }";
    r.files["damage/stun"] = "{ edit = { damageTypes = \"DAMAGETYPE_HEALTH DAMAGETYPE_ELECTRIC\"; maxDamage = 0; radius = 180; stuns = true; } }";
    CHECK(r.start(""));
    ProjectileDef d;
    CHECK(readProjectile(*r.assets.decls, "spark", d) && d.sticks && d.item == "ammo/steel");
    r.game->placePlayer({1960, 0, 0}, 0);
    r.game->launch(d, r.game->world().player(), {1700, 0, 60}, {3000, 0, 0});
    r.run(0.3f);
    CHECK(r.logged("explosion of spark") == 1 && r.game->flying().size() == 1 && r.game->flying()[0].stuck());
    r.run(1);
    CHECK(r.game->flying().empty() && r.game->inventory().count("ammo/steel") == 1);
}

TEST(a_fuse_burns_in_whom_it_hit) {
    Rig r;
    arms(r);
    CHECK(r.start(guy("one", 700, 0, "health = 150;") + guy("two", 790, 0, "health = 150;")));
    CHECK(r.game->give("weapon/bow") == 1 && r.game->give("ammo/fuse", 3) == 3 && r.game->selectWeapon("weapon/bow"));
    r.run(1.5);
    CHECK(r.game->selectAmmo("ammo/fuse") && !r.game->selectAmmo("ammo/led") && !r.game->selectAmmo("ammo/nothing"));
    r.run(2.5);
    r.shoot(r.bandit("one").chest());
    r.run(0.4);
    CHECK(r.logged("hit one") == 1 && !r.bandit("one").dead() && r.logged("explosion") == 0);
    CHECK(r.game->flying().size() == 1 && r.game->flying()[0].stuck() && !r.game->calm() && r.game->canLeave());
    r.run(1.5);
    CHECK(r.logged("explosion") == 1 && r.bandit("one").dead() && r.bandit("two").dead() && r.game->flying().empty());
}

TEST(there_is_a_choice_of_weapons_and_rounds) {
    Rig r;
    arms(r);
    CHECK(r.start(""));
    CHECK(r.game->give("weapon/bow") == 1 && r.game->give("ammo/fuse", 2) == 2 && r.game->give("ammo/steel", 4) == 4 && r.game->selectWeapon("weapon/bow"));
    r.run(1.5);
    const auto bow = [&] {
        for (Game::Choice& c : r.game->choices())
            if (c.weapon == "weapon/bow") return c;
        return Game::Choice();
    };
    const auto total = [&](const char* ammo) {
        for (const Game::Choice::Rounds& k : bow().rounds)
            if (k.ammo == ammo) return k.count;
        return -1;
    };
    CHECK(bow().held && bow().rounds.size() == 2 && bow().rounds[0].loaded && !bow().rounds[1].loaded);
    const int steel = total("ammo/steel");
    CHECK(total("ammo/fuse") == 2 && steel >= 4 && total("ammo/led") == -1);
    CHECK(r.game->selectAmmo("ammo/fuse"));
    r.run(2.5);
    CHECK(total("ammo/fuse") == 2 && total("ammo/steel") == steel);  // nothing is lost by it
    CHECK(!bow().rounds[0].loaded && bow().rounds[1].loaded && r.game->gun().clip() == 1);
    // Another weapon, and back to this one with other rounds.
    CHECK(r.game->choose("weapon/pistol", "") || r.game->give("weapon/pistol") == 1);
    CHECK(r.game->choose("weapon/pistol", ""));
    r.run(2.5);
    CHECK(!bow().held && !r.game->choose("weapon/bow", "ammo/led") && !r.game->choose("weapon/none", ""));
    CHECK(r.game->choose("weapon/bow", "ammo/steel"));
    r.run(3);
    CHECK(bow().held && bow().rounds[0].loaded && total("ammo/steel") == steel && total("ammo/fuse") == 2);
}

TEST(missiles_follow_what_they_locked_on) {
    Ball::place = {1500, 500, 300}, Ball::taken = 0, Ball::hits = 0;
    Rig r;
    arms(r);
    GameOptions o;
    o.part = [] { return std::unique_ptr<GamePart>(std::make_unique<Ball>()); };
    CHECK(r.start("", o));
    CHECK(r.game->give("weapon/tube") == 1 && r.game->selectWeapon("weapon/tube"));
    r.run(1.5);
    CHECK(r.game->hud().lock >= 1);
    CHECK(r.game->hud().lockYaw > 0.2f && r.game->hud().lockPitch > 0);
    // Straight ahead, not at it.
    r.shoot({2000, 0, 60});
    r.run(3);
    CHECK(Ball::hits == 1);
    CHECK_NEAR(Ball::taken, 40, 1e-3);
    // Close by, too.
    Ball::place = {260, 60, 60};
    r.run(2);
    CHECK(r.game->hud().lock >= 1);
    r.shoot({2000, 0, 60});
    r.run(3);
    CHECK(Ball::hits == 2);
    // Looking away loses it.
    r.game->placePlayer({0, 0, 0}, kPi);
    r.run(1);
    CHECK(r.game->hud().lock == 0);
}

TEST(current_makes_people_cramp) {
    Rig r;
    arms(r);
    CHECK(r.start(guy("guy", 400, 0, carries("weapon/pistol") + "health = 200;", -1)));
    r.bandit("guy").shock(*r.game, 1);
    r.log.clear();
    r.run(0.8);
    CHECK(r.bandit("guy").shocked() && r.logged("Damaged player1") == 0);
    r.run(0.5);
    CHECK(!r.bandit("guy").shocked());
    // Without a model there is nobody to lead, and nothing happens.
    CHECK(!r.bandit("guy").canBeControlled(*r.game) && !r.game->control(r.bandit("guy")));
}

TEST(water_carries_the_current) {
    Rig r;
    arms(r);
    r.files["ammo/ammo/shock"] = "{ edit = { projectileDecl = \"shock\"; } }";
    r.files["weapon/weapon/shock"] = "{ edit = { initialAmmoDecl = \"ammo/shock\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/shock\"; clipSize = 1; } } } }";
    r.files["projectile/shock"] =
        "{ edit = { hitscan = false; maxRange = 4000; damageDecl = \"steel\"; electricDamageDecl = \"shock\"; notHitscanInfo = { speed = 3000; entityDef = \"fuse\"; physicsProperties = { noGravity = true; } } } }";
    r.files["damage/shock"] = "{ edit = { maxDamage = 500; damageTypes = \"DAMAGETYPE_ELECTRIC\"; } }";
    const std::string water = entity("pool", "idStaticWaterEntity", at(400, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\n");
    CHECK(r.start(water + guy("wet", 430, 30, "health = 100;") + guy("dry", 600, 0, "health = 100;")));
    CHECK(r.game->give("weapon/shock") == 1 && r.game->selectWeapon("weapon/shock"));
    r.run(1.5);
    r.shoot({380, -30, 0});
    r.run(0.5);
    CHECK(r.bandit("wet").dead() && !r.bandit("dry").dead() && r.game->playerAlive());
}

TEST(upgrades_are_on_the_gun_at_once) {
    Rig r;
    arms(r);
    r.files["weapon/weapon/pistol"] =
        "{ edit = { initialAmmoDecl = \"ammo/a\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/a\"; clipSize = 6; upgradedClipSize = 9; } } firingInterval = 200;"
        " spreadReductionWithConcentratorUpgrade = 0.5; upgradeDeclList = { num = 2; item[0] = \"weaponupgrades/long\"; item[1] = \"weaponupgrades/dot\"; } } }";
    r.files["weaponupgrade/weaponupgrades/long"] = "{ edit = { upgradeMagazine = true; } }";
    r.files["weaponupgrade/weaponupgrades/dot"] = "{ edit = { upgradeLaserPointer = true; } }";
    CHECK(r.start(""));
    CHECK(r.game->give("weapon/pistol") == 1 || r.game->inventory().count("weapon/pistol") == 1);
    CHECK(r.game->selectWeapon("weapon/pistol"));
    r.game->give("ammo/a", 30);
    r.run(1.5);
    CHECK(r.game->gun().def().clipSize == 6);
    const int all = r.game->gun().clip() + r.game->gun().reserve();
    CHECK(r.game->give("weaponupgrades/long") == 1);
    CHECK(r.game->gun().def().clipSize == 9 && r.game->gun().clip() + r.game->gun().reserve() == all);
    r.run(0.5);  // it is raised again first
    GameInput in;
    in.reload = true;
    r.run(kTick, in);
    r.run(2.5);
    CHECK(r.game->gun().clip() == 9 && r.game->gun().clip() + r.game->gun().reserve() == all);
}

TEST(a_trigger_kept_down_reloads_and_goes_on) {
    WeaponDef w;
    w.automatic = true, w.clipSize = 5, w.interval = 0.1f;
    Gun g;
    g.equip(w, 5, 20, 0.5f);
    int fired = 0;
    for (int i = 0; i < 120; ++i) fired += g.step(kTick, true, false, false).fired;
    CHECK(fired > 7 && g.reserve() < 20);
}

// Vehicles and towers take their damage from this.
TEST(the_parts_hear_of_a_blast_once) {
    Rig r;
    arms(r);
    GameOptions o;
    o.part = [] { return std::unique_ptr<GamePart>(std::make_unique<Ball>()); };
    CHECK(r.start("", o));
    Ball::place = {2000, 0, 60}, Ball::blasts = 0;
    ProjectileDef bang;
    bang.blast = 50, bang.blastRadius = 200, bang.blastHarm = kHarmHealth;
    r.game->explode(bang, {500, 0, 60}, r.game->world().player());
    CHECK(Ball::blasts == 1);
}

// How much there is to see depends on what could be loaded for pictures. The game must go on the same without any.
TEST(what_is_only_seen_leaves_the_dice_alone) {
    Rig r;
    arms(r);
    CHECK(r.start(""));
    const std::mt19937 before = r.game->rng();
    TraceHit wall;
    wall.position = {300, 0, 40}, wall.normal = {-1, 0, 0};
    for (const bool quiet : {false, true}) r.game->impact(wall, quiet);
    r.game->blood({300, 0, 40}, {1, 0, 0});
    ProjectileDef bang;
    bang.blast = 50, bang.blastRadius = 200, bang.blastHarm = kHarmHealth;
    r.game->explode(bang, {500, 0, 60}, kNoEntity);
    bang.blastHarm = kHarmElectric;
    r.game->explode(bang, {500, 0, 60}, kNoEntity);
    CHECK(r.game->rng() == before);
    r.game->random(0, 1);
    CHECK(r.game->rng() != before);
}
