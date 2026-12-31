// Fights between vehicles, in a level made up for it. The rules without a Game are tested in vehicle/tests.
#include "engine/game/play/car_combat.h"
#include "engine/game/play/deeds.h"
#include "engine/game/world/script_acts.h"

#include "engine/game/play/part.h"
#include "engine/game/play/projectile.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"
#include "engine/render/effects.h"
#include "engine/scene/light_field.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const char* const kMine = "inventory/keys/test";

// A vehicle without a file: four wheels, and the rest as it comes.
VehicleSpec onWheels(const std::string& def) {
    VehicleSpec s;
    s.entityDef = def;
    for (const Vec3 hub : {Vec3{40, 35, 19}, {40, -35, 19}, {-33, 35, 19}, {-33, -35, 19}}) {
        WheelSpec w;
        w.joint = "wheel", w.hub = hub, w.radius = 19, w.steering = hub.x > 0 ? 1.0f : 0.0f, w.handbrake = hub.x < 0;
        s.wheels.push_back(w);
    }
    return s;
}

std::string weapon(int slot, const std::string& ammo, const std::string& more) {
    return "{ edit = { weaponSlot = " + std::to_string(slot) + "; initialAmmoDecl = \"" + ammo + "\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"" + ammo + "\"; clipSize = 4; } } " + more + " } }";
}

struct Road : Rig {
    Road() {
        assets.solids.build(boxes({{{-20000, -20000, -50}, {20000, 20000, 0}}}));
        files["vehicleweapon/weapon/vehicle/gun"] = weapon(1, "ammo/vehicle/b", "firingInterval = 50; maxRange = 8000; minAngles = { pitch = -15; } maxAngles = { pitch = 15; }");
        files["vehicleweapon/weapon/vehicle/tube"] =
            weapon(2, "ammo/vehicle/m", "vehicleWeaponType = \"VEHICLEWEAPON_MISSILE\"; firingInterval = 500; lockTime = 0.2; minAngles = { pitch = -25; } maxAngles = { pitch = 25; }");
        files["ammo/ammo/vehicle/b"] = "{ edit = { projectileDecl = \"v\"; } }";
        files["ammo/ammo/vehicle/m"] = "{ edit = { projectileDecl = \"m\"; } }";
        files["projectile/v"] = "{ edit = { damageDecl = \"v\"; } }";
        files["projectile/m"] = "{ edit = { hitscan = false; damageDecl = \"m\"; splashDamageDecl = \"s\"; notHitscanInfo = { speed = 2200; } } }";
        files["damage/v"] = "{ edit = { maxDamage = 30; } }";
        files["damage/m"] = "{ edit = { maxDamage = 900; } }";
        files["damage/s"] = "{ edit = { maxDamage = 100; radius = 300; } }";
        files["entitydef/vehicle/class2/mine"] = "{ edit = { health = 1000; overallDamageScale = 0.5; } }";
        files["entitydef/vehicle/class2/foe"] =
            "{ edit = { health = 600; startingWeapons = { num = 1; item[0] = \"weapon/vehicle/gun\"; } } }";
        assets.car = std::make_shared<GameAssets::Car>();
        assets.car->entity = "car", assets.car->key = kMine, assets.car->spec = onWheels("vehicle/class2/mine");
        foe = std::make_shared<GameAssets::Car>();
        foe->spec = onWheels("vehicle/class2/foe");
        assets.foes["vehicle/class2/foe"] = foe;
    }
    static std::string enemy(const std::string& name, int x, int y, const std::string& more = {}, const std::string& edit = {}) {
        return entity(name, "idVehicleAI", at(x, y, 10) + "setup = { controlVehicle = { vehicleDef = \"vehicle/class2/foe\"; } decisionState = \"VEHICLE_AMBUSH\";" +
                                               " attack = { types = { num = 1; item[0] = { decl = \"range_shoot\"; } } } " + more + " } " + edit);
    }
    bool begin(const std::string& entities) {
        story = std::make_unique<Story>(*assets.decls);
        story->newGame("game/test", "start");
        return go(entities);
    }
    // On from a save of another one, with the same in it.
    bool goOn(Road& before, const std::string& entities) {
        before.game->store();
        story = std::make_unique<Story>(*assets.decls);
        std::string error;
        return story->load(before.story->save(before.game->world(), 0), error) && go(entities);
    }
    bool go(const std::string& entities) {
        GameOptions o;
        o.story = story.get(), o.deeds = &deeds;
        return start(entity("car", "idVehicle_Car", at(200, 0, 10) + "keys = \"" + std::string(kMine) + "\";") + entities, o);
    }
    CarCombat& cars() { return *CarCombat::of(*game); }
    CarCombat::Foe foeOf(const std::string& name) {
        for (const CarCombat::Foe& f : cars().foes())
            if (f.name == name) return f;
        CHECK(!"no such vehicle");
        return {};
    }
    void board() {
        files["inventoryitem/" + std::string(kMine)] = "{ edit = { } }";
        story->give(kMine, 1);
        run(0.3);
        game->placePlayer(game->car()->vehicle.position() + Vec3{0, 85, 0}, -kPi / 2);
        run(0.1);
        GameInput in;
        in.use = true;
        run(0.1, in);
        run(1.5);
        CHECK(game->driving());
    }
    void wear(const char* what) {
        const std::string upgrade = std::string("inventory/vehicleupgrades/class2/test/") + what;
        files["inventoryitem/" + upgrade] = "{ edit = { } }";
        game->give(upgrade, 1);
        run(0.4);
    }
    std::shared_ptr<GameAssets::Car> foe;
    std::unique_ptr<Story> story;
    Deeds deeds;
};

using State = CarCombat::Foe::State;

}  // namespace

// The ground that is seen but not stood on, 1 unit above the other, has to catch the shadows, too.
TEST(cars_and_people_have_shadows_in_the_sun) {
    for (const bool seenOnly : {false, true})
        for (const int sun : {0, 1, 2}) {  // none, from +x, and with a roof far above
            Road r;
            if (seenOnly) r.assets.solids.build(boxes({{{-20000, -20000, -50}, {20000, 20000, 0}, kContentsPlayerClip | kContentsVehicleClip}, {{-20000, -20000, -50}, {20000, 20000, 1}, kContentsOpaque}}));
            r.assets.car->spec.box = {{-80, -40, 5}, {80, 40, 65}};
            auto light = std::make_shared<LightField>();
            if (sun) {
                light->sun = SunMap(normalize(Vec3{1, 0, 1}), {{-5000, -5000, -50}, {5000, 5000, 3000}}, 256), light->sunColor = {1, 1, 1};
                const float roof = sun == 2 ? 2500.0f : -40.0f;
                light->sun.add({-9000, -9000, roof}, {9000, -9000, roof}, {0, 9000, roof});
            }
            r.assets.light = light;
            CHECK(r.begin(""));
            r.run(1);
            DynamicFrame frame;
            r.game->draw(frame);
            const Vec4 rect = effectRect(EffectPicture::Shade);
            size_t shades = 0;
            for (const Sprite& s : frame.sprites)
                if (s.shadow && s.rect.x == rect.x && s.rect.y == rect.y) {
                    ++shades;
                    const Vec3 car = r.game->car()->vehicle.position();
                    CHECK(s.position.x < car.x - 10 && s.position.x > car.x - 80 && std::fabs(s.position.z) < 2);  // away from the sun
                    CHECK(s.over && s.color.w > 0.3f && s.color.w <= 0.501f && s.size > 80 && s.size < 200);
                }
            CHECK(shades == (sun == 1 ? 1 : 0));
            // With the one under the car, too, half of the light is left.
            float left = 1;
            for (const Sprite& s : frame.sprites)
                if (s.shadow) left *= 1 - s.color.w;
            CHECK(left > 0.499f && left < 0.7f);
        }
}

// Where a corner of a shadow is on top of a wall and the next one is before it, or past the edge of a platform, nothing hangs in the air.
TEST(shadows_leave_gaps_at_walls_and_edges) {
    for (const int beside : {0, 1, 2}) {
        Road r;
        r.assets.car->spec.box = {{-80, -40, 5}, {80, 40, 65}};
        const float end = beside == 2 ? 100.0f : -20000.0f;
        std::vector<rig::Box> level{{{end, -20000, -50}, {20000, 20000, 0}}};
        if (beside == 1) level.push_back({{-100, -2000, 0}, {100, 2000, 60}});
        r.assets.solids.build(boxes(level));
        CHECK(r.begin(""));
        r.run(0.5);
        DynamicFrame frame;
        r.game->draw(frame);
        size_t found = 0;
        for (const Sprite& s : frame.sprites) {
            if (!s.shadow || !s.over) continue;
            ++found;
            CHECK((s.gaps != 0) == (beside != 0) && s.gaps != (1u << 25) - 1);
            for (int cell = 0; cell < 25; ++cell) {
                if (s.gaps >> cell & 1) continue;
                const Vec3 a = (*s.over)[size_t(cell / 5 * 6 + cell % 5)], b = (*s.over)[size_t(cell / 5 * 6 + cell % 5 + 7)];
                CHECK(std::fabs(a.z - b.z) < 1 && (beside != 2 || std::min(a.x, b.x) >= 99));
            }
        }
        CHECK(found >= 1);
    }
}

// What burns the ground stays flat beside a step or a wall, going on inside of it: not up it like a ramp, nor ending before it.
TEST(marks_stay_flat_beside_steps_and_walls) {
    for (const float high : {0.0f, 3.0f, 20.0f, 60.0f, 4000.0f}) {  // of what stands there
        Road r;
        Scene scene;
        scene.materials.resize(2);
        scene.materials[1].albedoTexture = 0, scene.materials[1].alphaMode = AlphaMode::Blend;
        Mesh m;
        m.name = std::string(kSpriteMeshes) + "soot";
        m.submeshes.emplace_back();
        m.submeshes[0].material = 1;
        scene.meshes.push_back(m);
        r.assets.particles.addMark("soot"), r.assets.particles.bind(scene);
        std::vector<rig::Box> level{{{-20000, -20000, -50}, {4100, 20000, 0}}};  // and it ends 100 behind the mark
        if (high > 0) level.push_back({{3000, -2000, -10}, {3940, 2000, high}});
        r.assets.solids.build(boxes(level));
        CHECK(r.begin(""));
        r.run(0.1);
        r.game->leaveMark("soot", {4000, 0, 0}, 340);
        DynamicFrame frame;
        r.game->draw(frame);
        size_t found = 0;
        for (const Sprite& s : frame.sprites) {
            if (s.material != 1 || !s.over) continue;
            ++found;
            CHECK(s.gaps != 0);  // past the edge
            for (int cell = 0; cell < 25; ++cell)
                for (const int corner : {0, 1, 6, 7}) {
                    const Vec3 p = (*s.over)[size_t(cell / 5 * 6 + cell % 5 + corner)];
                    if (s.gaps >> cell & 1) continue;
                    CHECK(p.x <= 4101 && p.z > -0.1f && p.z < (high == 3 ? 3.1f : 0.1f));
                }
            for (int cell = 0; cell < 25; ++cell) {
                const Vec3 a = (*s.over)[size_t(cell / 5 * 6 + cell % 5)], b = (*s.over)[size_t(cell / 5 * 6 + cell % 5 + 7)];
                if (std::max(a.x, b.x) < 4000 && std::min(a.x, b.x) > 3880) CHECK(!(s.gaps >> cell & 1));
            }
        }
        CHECK(found == 1);
    }
}

TEST(vehicles_of_the_level_come_and_attack) {
    Road r;
    CHECK(r.begin(Road::enemy("near", 3000, 0) + Road::enemy("far", 19000, 19000) + Road::enemy("asleep", 3000, 1500, "", "startActive = false;")));
    r.run(0.5);
    CHECK(r.foeOf("near").state == State::Driving && r.foeOf("asleep").state == State::Waiting && r.foeOf("far").state == State::Waiting);
    r.run(2.5);
    CHECK(r.foeOf("near").mind == VehicleBrain::State::Attack);
    CHECK(r.logged("vehicle near attacks") == 1);
    // On foot its gun hurts him.
    CHECK(r.game->hud().health < 100);
}

TEST(vehicles_leave_somebody_on_foot_time_to_recover) {
    Road r;
    CHECK(r.begin(Road::enemy("a", 3000, 0) + Road::enemy("b", 3000, 1200) + Road::enemy("c", 3000, -1200)));
    r.run(90);
    CHECK(r.logged("vehicle a attacks") > 0 && r.logged("Died player1") == 0);
    // And they let him be for a while after a charge of his.
    Road q;
    CHECK(q.begin(Road::enemy("a", 3000, 0) + entity("charge", "idTarget_Timer", at(0, 0, 0))));
    q.run(0.2);
    q.game->world().emit(Event::Type::Signal, q.game->world().find("charge")->id, kNoEntity, kChargeLaid, {}, 5);
    q.run(20);
    CHECK(q.game->hud().health == 100);
    q.run(20);
    CHECK(q.logged("vehicle a attacks") > 0);
}

// The maps keep some inside of mountains, and they would shoot from in there.
TEST(a_vehicle_kept_inside_of_the_ground_does_not_come_from_there) {
    Road r;
    BcmModel land = boxes({{{-20000, -20000, -50}, {20000, 20000, 0}}});
    land.chunks[0].polygons.erase(land.chunks[0].polygons.begin() + 4);  // like land, a surface without an underside
    land.chunks[0].refs.pop_back(), --land.chunks[0].nodes[0].numPolygons;
    r.assets.solids.build(std::move(land));
    CHECK(r.begin(Road::enemy("below", 3000, 0, "", "spawnPosition = { x = 3000; y = 0; z = -900; }") + Road::enemy("near", 3000, 1500) + Road::enemy("sunk", 3000, -1500, "", "spawnPosition = { x = 3000; y = -1500; z = -30; }")));
    r.run(5);
    CHECK(r.foeOf("near").state == State::Driving && r.foeOf("sunk").state == State::Driving && r.foeOf("below").state == State::Waiting);
    CHECK(r.logged("vehicle below attacks") == 0);
}

// A shell hurts twice, by hitting and by bursting, and several are on their way at once.
TEST(shells_of_a_vehicle_leave_somebody_on_foot_time_as_well) {
    Road r;
    r.files["entitydef/vehicle/class2/foe"] = "{ edit = { health = 600; startingWeapons = { num = 1; item[0] = \"weapon/vehicle/tube\"; } } }";
    r.files["damage/m"] = "{ edit = { maxDamage = 60; } }", r.files["damage/s"] = "{ edit = { maxDamage = 300; radius = 300; } }";
    CHECK(r.begin(Road::enemy("a", 3000, 0)));
    r.run(60);
    CHECK(r.logged("explosion of weapon/vehicle/tube") > 3 && r.logged("Damaged player1") > 0);
    CHECK(r.logged("Died player1") == 0);
}

// What spares somebody on foot from shells is not for what drives up to him to blow up.
TEST(a_rolling_bomb_hurts_as_much_as_its_charge_says) {
    for (const bool driving : {false, true}) {
        Road r;
        r.files["entitydef/vehicle/class2/foe"] = "{ edit = { health = 600; startingWeapons = { num = 1; item[0] = \"weapon/vehicle/tube\"; } } }";
        r.files["damage/s"] = "{ edit = { maxDamage = 80; radius = 300; } }";
        r.files["vehicleattack/roll"] = "{ edit = { state = \"ATTACK_RC_BOMB_OUTSIDE\"; } }";
        CHECK(r.begin(entity("bomb", "idVehicleAI", at(2500, 0, 10) + "setup = { controlVehicle = { vehicleDef = \"vehicle/class2/foe\"; } decisionState = \"VEHICLE_RC_BOMB_OUTSIDE\";" +
                                                        " attack = { types = { num = 1; item[0] = { decl = \"roll\"; } } } }")));
        if (driving) r.board();
        const auto health = [&] { return driving ? r.cars().hull().health : r.game->hud().health; };
        float before = 0;
        for (int i = 0; i < 30 * 60 && !r.logged("explosion of bomb"); ++i) before = health(), r.run(1 / 60.0);
        CHECK(r.logged("explosion of bomb") == 1);
// Nearly all of the 80, of which the vehicle takes half.
        const float lost = before - health();
        CHECK(driving ? lost > 25 && lost <= 40 : lost > 60 && lost <= 80);
    }
}

// It may circle there for good, so waiting for it to go away would mean never to save again.
TEST(a_vehicle_outside_does_not_keep_one_indoors_from_saving) {
    Road r;
    r.assets.solids.build(boxes({{{-20000, -20000, -50}, {20000, 20000, 0}}, {{-150, 2850, 0}, {150, 2870, 200}}, {{-150, 3130, 0}, {150, 3150, 200}}, {{-150, 2850, 0}, {-130, 3150, 200}}, {{130, 2850, 0}, {150, 3150, 200}}, {{-150, 2850, 200}, {150, 3150, 220}}}));
    CHECK(r.begin(Road::enemy("near", 3000, 0)));
    r.run(2);
    CHECK(r.foeOf("near").mind == VehicleBrain::State::Attack);
    CHECK(!r.game->calm() && r.game->canLeave());
    r.game->placePlayer({0, 3000, 0}, 0);
    r.run(2);
    CHECK(!r.game->calm());
    r.run(12);
    CHECK(r.foeOf("near").mind == VehicleBrain::State::Attack && r.game->calm());
}

TEST(the_vehicle_takes_the_damage_for_its_driver_and_mends) {
    Road r;
    CHECK(r.begin(""));
    r.board();
    HudState h = r.game->hud();
    CHECK(h.vehicleHealth == 1000 && h.vehicleMaxHealth == 1000 && h.vehicleWeapons == 0 && h.vehicleWeapon.empty());
    r.game->hurtPlayer(400, {3000, 0, 40}, kNoEntity);
    h = r.game->hud();
    CHECK(h.health == 100 && std::fabs(h.vehicleHealth - 800) < 1);
    // By itself, after a while.
    r.run(5);
    CHECK(r.game->hud().vehicleHealth < 801);
    r.run(8);
    CHECK(r.game->hud().vehicleHealth > 850);
    // Or at once.
    r.game->hurtPlayer(600, {3000, 0, 40}, kNoEntity);
    r.files["inventoryitem/vehicle/quickuse/health"] = "{ edit = { } }";
    r.game->give("vehicle/quickuse/health", 1);
    CHECK(r.game->hud().repairs == 1);
    GameInput in;
    in.heal = true;
    r.run(0.2, in);
    CHECK(r.game->hud().vehicleHealth == 1000 && r.game->hud().repairs == 0);
}

TEST(a_wrecked_vehicle_ends_its_driver_and_is_whole_again_afterwards) {
    Road r;
    CHECK(r.begin(""));
    r.board();
    r.game->hurtPlayer(5000, {3000, 0, 40}, kNoEntity);
    r.run(0.1);
    CHECK(!r.game->playerAlive());
    for (int i = 0; i < 60 && !r.game->playerAlive(); ++i) r.run(0.25);
    r.run(0.5);
    CHECK(r.game->playerAlive() && r.cars().hull().health == 1000);
}

TEST(upgrades_arm_the_vehicle_and_its_guns_find_their_target) {
    Road r;
    const std::string upgrade = "inventory/vehicleupgrades/class2/test/";
    for (const char* w : {"gun", "tube"}) {
        r.files["vehicleupgrade/" + upgrade + w] = std::string("{ edit = { appendDecl = { num = 1; item[0] = \"weapon/vehicle/") + w + "\"; } } }";
        CHECK(weaponsOfUpgrade(*r.assets.decls, upgrade + w).size() == 1);
    }
    CHECK(r.begin(Road::enemy("foe", 3000, 200, "", "startActive = false;")));
    r.board();
    r.wear("gun"), r.wear("tube");
    r.game->give("ammo/vehicle/b", 200), r.game->give("ammo/vehicle/m", 3);
    HudState h = r.game->hud();
    CHECK(h.vehicleWeapons == 2 && h.vehicleAmmo == 200);
    CHECK(r.cars().start(*r.game, "foe"));
    r.run(0.1);
    GameInput in;
    in.fire = true;
    r.run(0.5, in);
    CHECK(r.game->hud().vehicleAmmo < 194);
    CHECK(r.foeOf("foe").health < 600);
    // The other weapon: rockets, which make an end of it.
    in = {};
    in.nextWeapon = true;
    r.run(0.1, in);
    r.run(0.6);
    h = r.game->hud();
    CHECK(h.vehicleAmmo == 3 && h.vehicleLock == 1);
    in = {};
    in.fire = true;
    r.run(0.1, in);
    r.run(3);
    CHECK(r.game->hud().vehicleAmmo == 2);
    CHECK(r.foeOf("foe").state == State::Wreck && r.logged("is a wreck") == 1);
}

// Somebody on foot with a launcher: his missile finds a vehicle as it does a machine, and what it does to one is said apart.
TEST(missiles_of_somebody_on_foot_follow_vehicles_and_are_the_worse_for_them) {
    float left[2] = {};
    for (const bool made : {false, true}) {
        Road r;
        r.files["weapon/weapon/tube"] =
            "{ edit = { initialAmmoDecl = \"ammo/seeker\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/seeker\"; clipSize = 3; } } firingInterval = 500; lockTime = 1; lockAngle = 30; unlockYaw = 40; } }";
        r.files["ammo/ammo/seeker"] = "{ edit = { projectileDecl = \"seeker\"; lockableTypes = { num = 1; item[0] = \"ID_VEHICLE\"; } } }";
        r.files["projectile/seeker"] = "{ edit = { hitscan = false; maxRange = 9000; damageDecl = \"seeker\"; notHitscanInfo = { speed = 3000; useLocking = true; entityDef = \"seeker\"; physicsProperties = { noGravity = true; } } } }";
        r.files["entitydef/seeker"] = "{ class = \"idProjectile_Homing\"; edit = { maxTurnRadius = 185; proximityExplosion = 160; } }";
        r.files["damage/seeker"] = std::string("{ edit = { maxDamage = 20; ") + (made ? "vehicleDamageScale = 15; " : "") + "} }";
        CHECK(r.begin(Road::enemy("foe", 2500, 700)));
        r.game->placePlayer({0, 0, 0}, 0);
        r.files["weapon/weapon/fists"] = "{ edit = { } }";
        CHECK(r.game->give("weapon/fists") == 1 && r.game->give("weapon/tube") == 1 && r.game->give("ammo/seeker", 3) > 0 && r.game->selectWeapon("weapon/tube"));
        r.run(1);
        // Beside it, not at it.
        const auto look = [&](GameInput in) {
            const Vec3 d = r.foeOf("foe").at - r.game->playerFeet();
            in.yaw = std::remainder(std::atan2(d.y, d.x) + 0.3f - r.game->yaw(), 2 * kPi);
            r.run(1 / 60.0, in);
        };
        for (int i = 0; i < 300 && r.game->hud().lock < 1; ++i) look({});
        CHECK(r.game->hud().lock >= 1);
        GameInput in;
        in.fire = true;
        look(in);
        for (int i = 0; i < 240 && r.foeOf("foe").health >= 600; ++i) look({});
        left[made] = r.foeOf("foe").health;
    }
    CHECK_NEAR(left[0], 580, 1e-2);
    CHECK_NEAR(left[1], 300, 1e-2);
}

TEST(the_vehicles_that_are_after_him_have_their_number) {
    Road r;
    CHECK(r.begin(Road::enemy("foe", 3000, 200, "vehicleRating = 4;", "startActive = false;")));
    r.board();
    CHECK(r.game->hud().rivals.empty());
    CHECK(r.cars().start(*r.game, "foe"));
    bool seen = false;
    for (int i = 0; i < 600 && !seen; ++i) {
        r.run(1 / 60.0);
        const HudState h = r.game->hud();
        seen = !h.rivals.empty();
        CHECK(!seen || (h.rivals.size() == 1 && h.rivals[0].rating == 4 && std::fabs(h.rivals[0].yaw) < 1.2f));
    }
    CHECK(seen);
}

// Over the other gun and back they were loaded at once: a heavy one fired on and on.
TEST(changing_the_guns_of_a_vehicle_loads_none_of_them) {
    const auto shots = [](bool changes) {
        Road r;
        const std::string upgrade = "inventory/vehicleupgrades/class2/test/";
        for (const char* w : {"gun", "tube"}) r.files["vehicleupgrade/" + upgrade + w] = std::string("{ edit = { appendDecl = { num = 1; item[0] = \"weapon/vehicle/") + w + "\"; } } }";
        r.files["vehicleweapon/weapon/vehicle/tube"].replace(0, 10, "{ edit = { reloadInterval = 3000; ");
        CHECK(r.begin(""));
        r.board();
        r.wear("gun"), r.wear("tube");
        r.game->give("ammo/vehicle/b", 200), r.game->give("ammo/vehicle/m", 200);
        GameInput next, fire;
        next.nextWeapon = fire.fire = true;
        r.run(0.1, next), r.run(0.1);
        CHECK(r.game->hud().vehicleAmmo == 200);
        bool reloads = false;
        for (int i = 0; i < 40; ++i) {
            r.run(0.1, fire);
            reloads |= r.game->hud().vehicleReloading;
            for (int n = 0; n < 2; ++n) r.run(0.05, changes ? next : GameInput()), r.run(0.05);
        }
        CHECK(reloads);
        return 200 - r.game->inventory().count("ammo/vehicle/m");
    };
    const int patient = shots(false), changing = shots(true);
    CHECK(patient >= 8);
    CHECK(changing >= 4 && changing <= patient + 1);
}

TEST(a_job_counts_the_wrecks_of_its_vehicles) {
    Road r;
    r.files["job/jobs/road"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; count = 2; } } } }";
    // The other pays for each, also when the first is enough to go back with.
    r.files["job/jobs/bounty"] = "{ edit = { jobType = \"JOBTYPE_REPEATING\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/proof\"; } } } }";
    r.files["entitydef/vehicle/class2/foe"] = "{ edit = { health = 600; playerRewardsForKilling = { num = 1; item[0] = { reward = \"inventory/proof\"; job = \"jobs/bounty\"; } } } }";
    CHECK(r.begin(Road::enemy("a", 6000, 0) + Road::enemy("b", 6000, 3000) +
                  entity("sender", "idTarget_DynamicVehicleAiController",
                         "firstVehicles = { num = 2; item[0] = \"a\"; item[1] = \"b\"; } numNormalVehicles = 2; dynamicJob = \"jobs/road\";") +
                  entity("alarm", "idTarget_VehicleAi", target("sender") + "state = \"DYNJOB_ENEMY_RETURN\";")));
    r.run(3);
    CHECK(r.foeOf("a").state == State::Waiting && r.foeOf("b").state == State::Waiting);
    r.game->world().activate(r.game->world().find("alarm")->id, r.game->world().player());
    r.run(3);
    CHECK(r.foeOf("a").state == State::Driving && r.foeOf("b").state == State::Driving);
    r.game->world().applyJob("jobs/bounty", JobState::Accepted);
    int wrecks = 0;
    ProjectileDef bang;
    bang.name = "test", bang.blast = 5000, bang.blastRadius = 500;
    for (const char* who : {"a", "b"}) {
        CHECK(r.game->world().jobs().state("jobs/road") != JobState::Completed);
        r.game->explode(bang, r.foeOf(who).at + Vec3{0, 0, 60}, r.game->world().player());
        r.run(0.2);
        CHECK(r.foeOf(who).state == State::Wreck);
        CHECK(r.game->inventory().count("inventory/proof") == ++wrecks);
        r.game->world().applyJob("jobs/bounty", JobState::ReadyToTurnIn);
    }
    CHECK(r.game->world().jobs().state("jobs/road") == JobState::Completed);
}

TEST(vehicles_that_hit_each_other_are_the_worse_for_it) {
    Road r;
    CHECK(r.begin(Road::enemy("foe", 1500, 0, "takesDamage = true;", "startActive = false;")));
    r.board();
    r.cars().start(*r.game, "foe");
    GameInput in;
    in.forward = 1;
    r.game->car()->vehicle.put({axisAngle({0, 0, 1}, 0), {600, 0, 12}});
    for (int i = 0; i < 40 && r.logged("vehicles collide") == 0; ++i) r.run(0.1, in);
    CHECK(r.logged("vehicles collide") > 0);
    CHECK(r.foeOf("foe").health < 600);
}

TEST(the_man_on_the_tower_shoots_and_can_be_shot) {
    Road r;
    r.files["weapon/weapon/tower"] = "{ edit = { initialAmmoDecl = \"ammo/r\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/r\"; clipSize = 100; } } firingInterval = 75; } }";
    CHECK(r.start(entity("tower", "idTowerTurret", at(1800, 0, 0) + facing(-1, 0) + "health = 500; maxFireRange = 5000; turretFOV = 90; weapon = { decl = \"weapon/tower\"; } soundTurnstart = \"creak\"; towerGunner = \"man\";" + target("news")) +
                  entity("news", "idTarget_Relay", "") + entity("man", "idAFEntity_Dummy", at(1800, 0, 400) + "isEnemyOfPlayer = true;")));
    const auto creaks = [&] { return r.game->hums().size() == 1 && *r.game->hums()[0].sound == "creak"; };
    bool turned = false;
    for (int i = 0; i < 60; ++i) r.run(0.1), turned |= creaks();
    CHECK(turned && !creaks());  // it points at him by now
    CHECK(r.logged("tower has seen the player") == 1);
    CHECK(r.game->hud().health < 100);
    for (int i = 0; i < 16 && r.logged("the gunner of tower is dead") == 0; ++i) r.shoot({1800, 0, 440});
    CHECK(r.logged("the gunner of tower is dead") == 1);
    ProjectileDef bang;
    bang.name = "test", bang.blast = 900, bang.blastRadius = 400;
    r.game->explode(bang, {1760, 0, 60}, r.game->world().player());
    r.run(0.1);
    CHECK(r.logged("tower tower falls") == 1 && r.game->world().find("tower")->hidden);
}

TEST(what_happened_to_the_vehicles_is_kept) {
    Road r;
    CHECK(r.begin(Road::enemy("foe", 3000, 0, "death = { respawnType = \"NO_RESPAWN\"; }")));
    r.run(1);
    ProjectileDef bang;
    bang.name = "test", bang.blast = 5000, bang.blastRadius = 500;
    r.game->explode(bang, r.foeOf("foe").at + Vec3{0, 0, 60}, r.game->world().player());
    r.run(0.1);
    CHECK(r.foeOf("foe").state == State::Wreck);
    GamePart& part = *r.game->part("vehicles");
    StateIo out;
    part.state(out);
    const std::vector<uint8_t> bytes = out.bytes();
    Road again;
    CHECK(again.begin(Road::enemy("foe", 3000, 0, "death = { respawnType = \"NO_RESPAWN\"; }")));
    // Cut short, it does no harm.
    for (size_t n = 0; n < bytes.size(); n += 3) {
        StateIo in(bytes.data(), n);
        again.game->part("vehicles")->state(in);
    }
    std::unique_ptr<GamePart> fresh = makeCarCombatPart();
    StateIo in(bytes);
    fresh->state(in);
    fresh->begin(*again.game);
    CHECK(dynamic_cast<CarCombat&>(*fresh).foes()[0].state == State::Gone);
}

// One that a trigger has called comes only that once, and what he has done to the others was not for nothing.
TEST(a_fight_on_the_road_goes_on_with_a_save) {
    const std::string all = Road::enemy("near", 3000, 0) + Road::enemy("called", 3000, 2500, "", "startActive = false;") + Road::enemy("asleep", 3000, -2500, "", "startActive = false;");
    Road r;
    CHECK(r.begin(all));
    r.run(2);
    r.game->world().activateByName("called", kNoEntity);
    r.run(3);
    CHECK(r.foeOf("near").mind == VehicleBrain::State::Attack && r.foeOf("called").state == State::Driving && r.foeOf("asleep").state == State::Waiting);
    ProjectileDef bang;
    bang.name = "test", bang.blast = 300, bang.blastRadius = 500;
    r.game->explode(bang, r.foeOf("near").at + Vec3{0, 0, 60}, r.game->world().player());
    const CarCombat::Foe near = r.foeOf("near");
    CHECK(near.health > 0 && near.health < 500 && r.game->canLeave());
    Road again;
    CHECK(again.goOn(r, all));
    again.run(1 / 60.0);
    CHECK(again.foeOf("near").state == State::Driving && again.foeOf("called").state == State::Driving && again.foeOf("asleep").state == State::Waiting);
    CHECK_NEAR(again.foeOf("near").health, near.health, 0.5);
    CHECK(length(again.foeOf("near").at - near.at) < 100);
    // He may look about first.
    const float health = again.game->hud().health;
    again.run(2);
    CHECK(again.foeOf("near").mind != VehicleBrain::State::Attack && again.game->hud().health >= health);
    again.run(5);
    CHECK(again.foeOf("near").mind == VehicleBrain::State::Attack);
}

// Drives on till the foe has left its place for good, falls there and is put back.
static void fallsNear(Road& r, const std::string& foe, Vec3 home) {
    GameInput in;
    in.forward = 1;
    r.run(3, in);
    for (int i = 0; i < 80 && length(r.foeOf(foe).at - home) < 2000; ++i) r.run(0.25);
    CHECK(length(r.foeOf(foe).at - home) >= 2000);
    r.game->hurtPlayer(9000, {3000, 0, 40}, kNoEntity);
    CHECK(!r.game->playerAlive());
    for (int i = 0; i < 600 && !r.game->playerAlive(); ++i) r.run(1 / 60.0);
    CHECK(r.game->playerAlive());
    r.run(1 / 60.0);
}

TEST(vehicles_go_back_to_their_places_when_the_player_falls) {
    Road r;
    const Vec3 home{2000, 5500, 10};  // beside the road, not before him as he gets up
    CHECK(r.begin(Road::enemy("foe", 2000, 5500)));
    r.board();
    const auto peace = [&] {
        double t = 0;
        r.game->car()->vehicle.put({axisAngle({0, 0, 1}, 0), {3000, 0, 12}});
        for (; t < 20 && r.foeOf("foe").mind != VehicleBrain::State::Attack; t += 0.25) r.run(0.25);
        return t;
    };
    fallsNear(r, "foe", home);
    CHECK(length(r.foeOf("foe").at - home) < 100);
    const double first = peace();
    fallsNear(r, "foe", home);
    CHECK(length(r.foeOf("foe").at - home) < 100);
    const double again = peace();
    CHECK(first > 3 && first < 6 && again > 7 && again < 10);
}

TEST(no_vehicle_appears_where_the_player_sees_it_as_he_gets_up) {
    Road r;
    const Vec3 home{6000, 0, 10};
    CHECK(r.begin(Road::enemy("foe", 6000, 0)));
    r.board();
    fallsNear(r, "foe", home);
    CHECK(length(r.foeOf("foe").at - home) > 1000 && r.logged("is back at its place") == 0);
}

TEST(vehicles_that_a_job_counts_stay_where_they_are_when_the_player_falls) {
    Road r;
    const Vec3 home{2000, 5500, 10};
    r.files["job/jobs/road"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; count = 1; } } } }";
    CHECK(r.begin(Road::enemy("foe", 2000, 5500) +
                  entity("sender", "idTarget_DynamicVehicleAiController", "firstVehicles = { num = 1; item[0] = \"foe\"; } numNormalVehicles = 1; dynamicJob = \"jobs/road\";") +
                  entity("alarm", "idTarget_VehicleAi", target("sender") + "state = \"DYNJOB_ENEMY_RETURN\";")));
    r.board();
    r.game->world().activate(r.game->world().find("alarm")->id, r.game->world().player());
    r.run(1);
    fallsNear(r, "foe", home);
    CHECK(length(r.foeOf("foe").at - home) > 1000 && r.logged("is back at its place") == 0);
}

TEST(vehicles_of_the_last_drive_stay_where_they_are_when_the_player_falls) {
    Road r;
    const Vec3 home{2000, 5500, 10};
    CHECK(r.begin(Road::enemy("foe", 2000, 5500, "death = { triggerAfterWave = \"next\"; }") + Road::enemy("next", 9000, 9000, "startActive = false;")));
    r.board();
    fallsNear(r, "foe", home);
    CHECK(length(r.foeOf("foe").at - home) > 1000 && r.logged("is back at its place") == 0);
}

TEST(vehicles_on_an_errand_stay_where_they_are_when_the_player_falls) {
    Road r;
    const Vec3 home{2000, 5500, 10};
    std::string foe = Road::enemy("foe", 2000, 5500);
    const std::string waits = "VEHICLE_AMBUSH";
    foe.replace(foe.find(waits), waits.size(), "VEHICLE_METEOR_SHOWER");
    CHECK(r.begin(foe));
    r.board();
    fallsNear(r, "foe", home);
    CHECK(length(r.foeOf("foe").at - home) > 1000 && r.logged("is back at its place") == 0);
}

TEST(a_wreck_counts_once_although_the_vehicle_went_back_to_its_place) {
    Road r;
    const Vec3 home{2000, 5500, 10};
    CHECK(r.begin(Road::enemy("foe", 2000, 5500)));
    r.board();
    const auto kills = [&] { return r.deeds.count("RAGE_STAT_VEHICLE_KILLS"); };
    const auto before = kills();
    ProjectileDef bang;
    bang.name = "test", bang.blast = 5000, bang.blastRadius = 500;
    fallsNear(r, "foe", home);
    CHECK(r.logged("is back at its place") == 1 && kills() == before);
    r.game->explode(bang, r.foeOf("foe").at + Vec3{0, 0, 60}, r.game->world().player());
    r.run(0.2);
    CHECK(r.foeOf("foe").state == State::Wreck && kills() == before + 1);
    // And one that is a wreck neither goes back nor counts again when he falls once more.
    r.game->hurtPlayer(9000, {3000, 0, 40}, kNoEntity);
    for (int i = 0; i < 600 && !r.game->playerAlive(); ++i) r.run(1 / 60.0);
    r.run(1);
    CHECK(r.game->playerAlive() && r.logged("is back at its place") == 1 && kills() == before + 1);
}

TEST(the_vehicle_has_music_that_grows_wild_in_a_fight) {
    Road r;
    r.assets.car->spec.sounds.music = "calm", r.assets.car->spec.sounds.fightMusic = "wild";
    CHECK(r.begin(Road::enemy("near", 9000, 0)));
    r.run(1);
    CHECK(r.game->music().empty());
    r.board();
    r.run(1);
    CHECK(r.game->music() == "calm");
    // A piece from elsewhere is not cut off, and it goes on after that.
    r.game->music("fanfare", false);
    r.run(20);
    CHECK(r.game->music().empty());
    r.game->music("", true);
    r.run(2);
    CHECK(r.game->music() == "calm");
    // What another part lets play on and on stays.
    r.game->music("drums", true);
    r.run(3);
    CHECK(r.game->music() == "drums");
    r.game->music("", true);
    r.run(3);
    CHECK(r.game->music() == "calm");
    r.game->car()->vehicle.place(r.game->world().find("near")->origin + Vec3{-2500, 0, 0}, 0);
    for (int i = 0; i < 20 && r.game->music() != "wild"; ++i) r.run(1);
    CHECK(r.game->music() == "wild");
    // On foot it is quiet.
    GameInput out;
    out.use = true;
    r.game->car()->vehicle.place(r.game->car()->vehicle.position(), 0);
    r.run(0.1, out);
    r.run(2);
    CHECK(!r.game->driving() && r.game->music().empty());
}

namespace {

// With one of everything that one can use on the way.
struct Loaded : Road {
    Loaded() {
        const auto item = [&](const char* name, const std::string& more) {
            files[std::string("vehiclequickuseitem/vehicle/quickuse/") + name] = std::string("{ edit = { displayName = \"") + name + "\"; useSound = \"use_" + name + "\"; " + more + " } }";
        };
        item("shield", "thirdPersonMD6 = \"dome.md6\";");
        item("stickybomb", "weaponDecl = \"weapon/vehicle/drop\";");
        item("roverbomb", "entityDef = \"ai/rover\";");
        item("hoverturret", "entityDef = \"prop/hover\";");
        item("aftershocker", "damageDecl = \"ring\";");
        files["vehicleweapon/weapon/vehicle/drop"] = weapon(10, "ammo/vehicle/drop", "");
        files["ammo/ammo/vehicle/drop"] = "{ edit = { projectileDecl = \"drop\"; } }";
        files["projectile/drop"] = "{ edit = { hitscan = false; damageDecl = \"m\"; splashDamageDecl = \"s\"; } }";
        files["projectile/projectile/vehicle/rcbomb"] = files["projectile/drop"];
        files["entitydef/prop/hover"] = "{ edit = { declWeapon = \"weapon/vehicle/gun\"; sound_death = \"gun_ends\"; } }";
        files["damage/ring"] = "{ edit = { radius = 1000; } }";
        auto toy = std::make_shared<GameAssets::Car>();
        toy->spec = onWheels("vehicle/special/rcbombcar");
        assets.bombCars["vehicle/special/rcbombcar"] = toy;
    }
    void go(const std::string& enemies, const char* item, int count = 1) {
        CHECK(begin(enemies));
        board();
        story->give(std::string("vehicle/quickuse/") + item, count);
        run(0.2);
    }
    void use() {
        GameInput in;
        in.throwItem = true;
        run(0.05, in);
        run(0.05);
    }
};

}  // namespace

TEST(a_shield_keeps_everything_off_the_vehicle_for_a_while) {
    Loaded r;
    r.go("", "shield", 2);
    CHECK(r.game->hud().throwable == "shield" && r.game->hud().throwables == 2 && r.game->hud().throwableKinds == 1);
    const float whole = r.cars().hull().health;
    r.use();
    CHECK(r.game->hud().throwables == 1 && r.logged("used vehicle/quickuse/shield") == 1);
    r.run(1);
    r.use();  // it is still up: another would be for nothing
    CHECK(r.game->hud().throwables == 1 && r.logged("used vehicle/quickuse/shield") == 1 && !r.game->hud().text.empty());
    r.game->hurtPlayer(300, {500, 0, 50}, kNoEntity);
    CHECK(r.cars().hull().health == whole && r.game->hud().health == 100);
    r.run(11);
    CHECK(r.logged("the shield is gone") == 1);
    r.game->hurtPlayer(300, {500, 0, 50}, kNoEntity);
    CHECK(r.cars().hull().health < whole);
}

TEST(a_shock_throws_those_who_are_near) {
    Loaded r;
    r.go(Road::enemy("near", 700, 0, "", "startActive = false;") + Road::enemy("far", 6000, 0, "", "startActive = false;"), "aftershocker");
    CHECK(r.cars().start(*r.game, "near") && r.cars().start(*r.game, "far"));
    r.run(0.2);
    const float far = r.foeOf("far").health, near = r.foeOf("near").health, up = r.foeOf("near").at.z;
    r.use();
    r.run(0.2);
    CHECK(r.foeOf("near").health < near - 150 && r.foeOf("near").at.z > up + 25 && r.foeOf("far").health == far);
    CHECK(r.game->hud().throwable.empty() && r.game->hud().throwables == 0);
}

TEST(a_mine_waits_for_the_next_who_comes) {
    Loaded r;
    r.go(Road::enemy("near", -900, 0, "", "startActive = false;"), "stickybomb");
    r.use();
    r.run(3);
    CHECK(r.logged("explosion of drop") == 0);  // he himself is right there
    // Between him and the one who comes after him.
    r.game->car()->vehicle.place(r.game->car()->vehicle.position() + Vec3{2500, 0, 0}, 0);
    const float whole = r.cars().hull().health;
    CHECK(r.cars().start(*r.game, "near"));
    const float before = r.foeOf("near").health;
    for (int i = 0; i < 16 && r.logged("explosion of drop") == 0; ++i) r.run(0.25);
    CHECK(r.logged("explosion of drop") == 1);
    CHECK(r.foeOf("near").health < before - 20);
    CHECK(r.cars().hull().health > whole * 0.7f);  // but for what the other shoots
}

TEST(a_bomb_rolls_to_the_nearest_enemy) {
    Loaded r;
    r.go(Road::enemy("near", 2600, 1500, "", "startActive = false;"), "roverbomb");
    CHECK(r.cars().start(*r.game, "near"));
    r.use();
    for (int i = 0; i < 24 && r.logged("explosion of projectile/vehicle/rcbomb") == 0; ++i) r.run(0.5);
    CHECK(r.logged("explosion of projectile/vehicle/rcbomb") >= 1);
    CHECK(r.foeOf("near").health <= 0 && r.game->hud().health == 100);
}

TEST(a_bomb_leaves_alone_who_is_too_far_away) {
    for (const bool far : {true, false}) {
        Loaded r;
        r.files["entitydef/ai/rover"] = std::string("{ edit = { setup = { engage = { guard = { num = 1; item[0] = { engageDist = ") + (far ? "100; disengageDist = 100" : "12000; disengageDist = 14000") + "; } } } } } }";
        r.go(Road::enemy("near", 2600, 1500, "", "startActive = false;"), "roverbomb");
        CHECK(r.cars().start(*r.game, "near"));
        r.use();
        for (int i = 0; i < 24 && r.logged("explosion of projectile/vehicle/rcbomb") == 0; ++i) r.run(0.5);
        CHECK((r.logged("explosion of projectile/vehicle/rcbomb") > 0) == !far);
    }
}

TEST(a_gun_flies_along_and_shoots) {
    Loaded r;
    r.go(Road::enemy("near", 1800, 0, "", "startActive = false;"), "hoverturret");
    CHECK(r.cars().start(*r.game, "near"));
    const float before = r.foeOf("near").health;
    r.use();
    r.run(4);
    CHECK(r.foeOf("near").health < before - 60);
    r.story->give("vehicle/quickuse/hoverturret", 1);
    r.run(0.1);
    r.use();
    CHECK(r.logged("used vehicle/quickuse/hoverturret") == 1);  // it would take the place of the one that is there
    r.run(26);
    r.use();
    CHECK(r.logged("used vehicle/quickuse/hoverturret") == 2);
}

TEST(what_a_vehicle_carries_can_be_chosen) {
    Loaded r;
    r.go("", "shield");
    r.story->give("vehicle/quickuse/stickybomb", 3);
    r.story->give("vehicle/quickuse/monsterbasher", 1);  // which nobody can use
    r.run(0.1);
    CHECK(r.game->hud().throwable == "shield" && r.game->hud().throwableKinds == 2);
    GameInput next;
    next.nextThrowable = true;
    r.run(0.05, next);
    r.run(0.05);
    CHECK(r.game->hud().throwable == "stickybomb" && r.game->hud().throwables == 3);
    r.run(0.05, next);
    r.run(0.05);
    CHECK(r.game->hud().throwable == "shield");
}

TEST(driving_into_a_drone_pays_once_and_slows_time) {
    Road r;
    r.files["specialevent/jumps/one"] = "{ edit = { eventHudText = \"#str_one\"; rewards = { num = 2; item[0] = { inventoryDecl = \"inventory/wire\"; } item[1] = { inventoryDecl = \"vehicle/vehiclejump\"; } } "
                                        "cameras = { num = 1; item[0] = \"slow\"; } cameraIndex = 0; } }";
    r.files["cameratrigger/slow"] = "{ edit = { triggers = { num = 3; item[0] = { movement = { entityOffset = { x = -400; z = 200; } timing = { duration = 1; } frameLerp = { duration = 0.5; } } timeScale = { scale = 0.5; } } "
                                    "item[1] = { movement = { timing = { duration = 1; } frameLerp = { duration = 0.5; } } } item[2] = { timeScale = { timing = { duration = 1; } } } } } }";
    for (const char* item : {"inventory/wire", "vehicle/vehiclejump"}) r.files[std::string("inventoryitem/") + item] = "{ edit = { maxCount = 18; stackable = true; } }";
    CHECK(r.assets.strings.load("{ \"#str_one\" \"The First\" }") == 1);
    const std::string drone = entity("drone", "idProp_VehicleJump", at(900, 0, 90) + "specialEvent = \"jumps/one\"; clipModelInfo = { size = { x = 100; y = 100; z = 150; } } yScale = 20; zScale = 39; zLength = 8;\n");
    CHECK(r.begin(drone));
    r.board();
    Vehicle& car = r.game->car()->vehicle;
    CHECK(car.place({500, 0, 0}, 0));
    CHECK(r.game->inventory().count("inventory/wire") == 0);
    GameInput in;
    in.forward = 1;
    for (int i = 0; i < 300 && r.game->world().find("drone")->present(); ++i) r.run(1 / 60.0, in);
    CHECK(!r.game->world().find("drone")->present());
    CHECK(r.game->inventory().count("inventory/wire") == 1 && r.game->inventory().count("vehicle/vehiclejump") == 1);
    CHECK(r.game->hud().title == "The First");
    // Half as fast for two seconds, then slowly as usual again.
    const auto steps = [&](float seconds) {
        const auto before = r.game->world().tick();
        for (int i = 0; i < int(seconds * 60 + 0.5f); ++i) r.game->update(1 / 60.0f, {});
        return int(r.game->world().tick() - before);
    };
    CHECK(std::abs(steps(1) - 30) <= 2);
    const Vec3 away = r.game->view().eye - car.position();
    CHECK(std::fabs(away.z - 200) < 60 && length(Vec3{away.x, away.y, 0}) > 300);
    CHECK(std::abs(steps(1) - 30) <= 2);
    steps(1.2f);
    CHECK(std::abs(steps(1) - 60) <= 2);
}

TEST(another_vehicle_comes_as_soon_as_the_map_says) {
    for (const bool often : {true, false}) {
        Road r;
        CHECK(r.begin(Road::enemy("foe", 5000, 0, std::string("death = { respawnType = \"RESPAWN_AT_SPAWN_POINT\"; minRespawnTime = 2; maxRespawnTime = 4; ") + (often ? "" : "numRespawns = 1; ") + "}")));
        r.game->placePlayer({-3000, 0, 0}, kPi);  // he does not look there
        ProjectileDef bang;
        bang.name = "test", bang.blast = 5000, bang.blastRadius = 500, bang.breakSound = "none";
        for (int i = 0; i < 3; ++i) {
            r.run(1);
            r.game->placePlayer({-3000, 0, 0}, kPi);
            if (r.foeOf("foe").state != State::Driving) break;
            r.game->explode(bang, r.foeOf("foe").at + Vec3{0, 0, 60}, r.game->world().player());
            r.run(0.1);
            CHECK(r.foeOf("foe").state == State::Wreck);
            r.run(33);
        }
        CHECK(r.logged("vehicle foe is a wreck") == (often ? 3 : 2));
    }
}

TEST(the_next_one_comes_only_after_the_last_wave) {
    Road r;
    CHECK(r.begin(Road::enemy("foe", 5000, 0, "death = { respawnType = \"RESPAWN_AT_SPAWN_POINT\"; minRespawnTime = 1; maxRespawnTime = 2; numRespawns = 1; triggerAfterWave = \"second\"; triggerAfterWaveMilliSec = 20000; }") +
                  Road::enemy("second", 5000, 900)));
    r.game->placePlayer({-3000, 0, 0}, kPi);
    ProjectileDef bang;
    bang.name = "test", bang.blast = 5000, bang.blastRadius = 500, bang.breakSound = "none";
    for (int i = 0; i < 2; ++i) {
        for (int n = 0; n < 60 && r.foeOf("foe").state != State::Driving; ++n) r.run(1);
        CHECK(r.foeOf("foe").state == State::Driving && r.foeOf("second").state == State::Waiting);
        r.game->placePlayer({-3000, 0, 0}, kPi);
        r.game->explode(bang, r.foeOf("foe").at + Vec3{0, 0, 60}, r.game->world().player());
        r.run(0.1);
        CHECK(r.foeOf("foe").state == State::Wreck);
    }
    for (int n = 0; n < 60 && r.foeOf("foe").state != State::Gone; ++n) r.run(1);
    r.run(15);
    CHECK(r.foeOf("second").state == State::Waiting);
    r.run(8);
    CHECK(r.foeOf("second").state == State::Driving);
}

TEST(who_falls_again_and_again_in_the_last_drive_is_helped) {
    const std::string gate = "death = { respawnType = \"RESPAWN_AT_SPAWN_POINT\"; minRespawnTime = 1; maxRespawnTime = 2; numRespawns = 1; triggerAfterWave = \"after\"; }";
    for (const int skill : {0, 1, 2, 3})
        for (const bool help : {true, false}) {
            Road r;
            CHECK(r.begin(Road::enemy("foe", 3000, 0, gate) + Road::enemy("other", 3000, 900) + Road::enemy("after", 5000, 900)));
            r.game->tune(1, 0, skill, help);
            for (int i = 0; i < 3; ++i) {
                CHECK(r.story->gameState("own/lost_drives") == i && r.logged("help: the vehicles hit less hard, one after the other") == 0);
                r.game->world().damage(r.game->world().player(), 1000, r.game->world().find("foe")->id);
                r.run(8);
            }
            CHECK(r.story->gameState("own/lost_drives") >= 3);
            CHECK(r.logged("help: the vehicles hit less hard, one after the other") == (help && skill < 2 ? 1 : 0));
            // Once one of them is down, it does not come back as long as the other one is about.
            ProjectileDef bang;
            bang.name = "test", bang.blast = 5000, bang.blastRadius = 300, bang.breakSound = "none";
            r.game->world().get(r.game->world().player())->actor->maxHealth = r.game->world().get(r.game->world().player())->actor->health = 1e6f;
            r.game->explode(bang, r.foeOf("foe").at + Vec3{0, 0, 60}, r.game->world().player());
            r.run(0.1);
            CHECK(r.foeOf("foe").state == State::Wreck);
            // Out of sight of where it comes from.
            const auto wait = [&] { r.game->placePlayer({-3000, 0, 0}, kPi), r.run(1); };
            for (int n = 0; n < 60 && r.foeOf("foe").state != State::Gone; ++n) wait();
            for (int n = 0; n < 6; ++n) wait();
            CHECK(r.foeOf("other").state == State::Driving);
            CHECK((r.foeOf("foe").state == State::Waiting) == (help && skill < 2));
        }
}

TEST(a_rocket_that_follows_is_heard) {
    Road r;
    r.files["entitydef/vehicle/class2/foe"] = "{ edit = { health = 600; startingWeapons = { num = 1; item[0] = \"weapon/vehicle/tube\"; } } }";
    r.assets.car->spec.sounds.lockedOn = "beep";
    CHECK(r.begin(Road::enemy("a", 4500, 0)));
    r.board();
    int began = 0, ended = 0;
    uint64_t owner = 0;
    for (int i = 0; i < 1800; ++i) {
        r.run(1 / 60.0);
        for (const SoundCue& c : r.game->takeSounds()) {
            if (c.sound == "beep") ++began, owner = c.owner;
            if (c.kind == SoundCue::Kind::StopLoops && owner && c.owner == owner) ++ended;
        }
    }
    CHECK(began > 0 && (ended == began || ended == began - 1));
}

// The data have loops for these, and nothing that ends them.
TEST(the_hum_of_a_shield_ends_with_it) {
    Loaded r;
    r.go("", "shield");
    Sounding s;
    r.use(), s.hear(*r.game);
    CHECK(s.of("use_shield") == 1);
    r.run(11), s.hear(*r.game);
    CHECK(r.logged("the shield is gone") == 1 && s.of("use_shield") == 0);
}

TEST(the_tone_of_a_target_ends_when_it_is_lost) {
    Road r;
    r.files["vehicleupgrade/inventory/vehicleupgrades/class2/test/tube"] = "{ edit = { appendDecl = { num = 1; item[0] = \"weapon/vehicle/tube\"; } } }";
    std::string& tube = r.files["vehicleweapon/weapon/vehicle/tube"];
    tube.replace(0, 10, "{ edit = { lockedSound = \"locked\"; dryFireSound = \"empty\"; ");
    CHECK(r.begin(Road::enemy("foe", 3000, 200, "", "startActive = false;")));
    r.board(), r.wear("tube");
    r.game->give("ammo/vehicle/m", 1);
    Sounding s;
    CHECK(r.cars().start(*r.game, "foe"));
    r.run(1), s.hear(*r.game);
    CHECK(r.game->hud().vehicleLock == 1 && s.of("locked") == 1);
    GameInput in;
    in.fire = true;
    r.run(0.1, in), r.run(3), s.hear(*r.game);
    CHECK(r.foeOf("foe").state == State::Wreck && s.of("locked") == 0);
    // Without a round left it clicks, and that is not for ever either.
    r.run(0.5, in);
    int clicks = 0;
    for (const SoundCue& c : r.game->takeSounds()) clicks += c.sound == "empty" && c.owner == 0;
    CHECK(clicks > 0);
}
