// Vehicles that fight, on made-up ground and with made-up decls. No game data.
#include <map>

#include "engine/anim/character.h"
#include "engine/game/vehicle/vehicle_ai.h"
#include "engine/game/vehicle/vehicle_combat.h"
#include "engine/game/world/entities.h"
#include "tests/check.h"

using namespace rage;
using namespace rage::game;

namespace {

// A floor, with walls where wanted.
struct Yard {
    BcmModel model;
    explicit Yard(const std::vector<Aabb>& walls = {}) {
        model.chunks.emplace_back(), model.chunkInfo.emplace_back();
        BcmChunk& c = model.chunks[0];
        BcmMaterial m;
        m.contents = 1, m.surfaceType = 10;
        c.materials.push_back(m);
        box({{-15000, -15000, -100}, {15000, 15000, 0}});
        for (const Aabb& w : walls) box(w);
        BcmNode leaf;
        leaf.numPolygons = uint16_t(c.polygons.size());
        for (size_t i = 0; i < c.polygons.size(); ++i) c.refs.push_back(uint16_t(i));
        c.nodes.push_back(leaf);
        for (int i = 0; i < 3; ++i) c.bounds.min[i] = i < 2 ? -15000.0f : -100.0f, c.bounds.max[i] = i < 2 ? 15000.0f : 1000.0f;
        model.bounds = model.chunkInfo[0].bounds = c.bounds;
    }
    void box(const Aabb& b) {
        BcmChunk& c = model.chunks[0];
        const uint16_t first = uint16_t(c.vertices.size());
        for (int i = 0; i < 8; ++i) c.vertices.push_back({i & 1 ? b.max.x : b.min.x, i & 2 ? b.max.y : b.min.y, i & 4 ? b.max.z : b.min.z});
        static const int faces[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
        for (const auto& f : faces) {
            BcmPolygon p{};
            p.numEdges = 4, p.firstEdge = uint16_t(c.edgeRefs.size());
            for (int k = 0; k < 4; ++k) c.edgeRefs.push_back(uint16_t(c.edges.size())), c.edges.push_back({{uint16_t(first + f[k]), uint16_t(first + f[(k + 1) % 4])}});
            for (int i = 0; i < 3; ++i) p.min[i] = int16_t(b.min[i]), p.max[i] = int16_t(b.max[i]);
            c.polygons.push_back(p);
        }
    }
};

VehicleSpec buggy() {
    VehicleSpec s;
    for (const Vec3 hub : {Vec3{40, 35, 19}, {40, -35, 19}, {-33, 35, 19}, {-33, -35, 19}}) {
        WheelSpec w;
        w.joint = "wheel", w.hub = hub, w.radius = 19, w.steering = hub.x > 0 ? 1.0f : 0.0f, w.handbrake = hub.x < 0;
        s.wheels.push_back(w);
    }
    s.boostLevel = 1;
    return s;
}

struct Decls {
    std::map<std::string, std::string> files;
    DeclLibrary library{[this](const std::string& type, const std::string& name, std::string& text) {
        const auto it = files.find(type + "/" + name);
        if (it == files.end()) return false;
        text = it->second;
        return true;
    }};
    Decls() {
        files["vehicleweapon/weapon/vehicle/gun"] =
            "{ edit = { handsModelMD6 = \"gun.md6\"; initialAmmoDecl = \"ammo/vehicle/b\"; weaponSlot = 1; firingInterval = 50; addedFiringInterval = 10; yawJointName = \"pitch\";"
            " aiMaxAngles = { yaw = 75; } minAngles = { pitch = -15; } maxAngles = { pitch = 15; } beginFireSound = \"loop\"; endFireSound = \"end\"; vehicleWeaponType = \"VEHICLEWEAPON_MG\"; } }";
        files["vehicleweapon/weapon/vehicle/tube"] =
            "{ edit = { thirdPersonStatic = \"tube.lwo\"; initialAmmoDecl = \"ammo/vehicle/r\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/vehicle/r\"; clipSize = 2; } }"
            " weaponSlot = 2; firingInterval = 500; reloadInterval = 2000; lockTime = 0.25; unlockYaw = 45; vehicleWeaponType = \"VEHICLEWEAPON_MISSILE\"; } }";
        files["ammo/ammo/vehicle/b"] = "{ edit = { projectileDecl = \"b\"; displayName = \"#str_b\"; } }";
        files["ammo/ammo/vehicle/r"] = "{ edit = { projectileDecl = \"r\"; } }";
        files["projectile/b"] = "{ edit = { damageDecl = \"b\"; spread = 3; } }";
        files["projectile/r"] =
            "{ edit = { hitscan = false; damageDecl = \"r\"; splashDamageDecl = \"s\"; clientModelName = \"shell.lwo\"; notHitscanInfo = { speed = 2200; explodeSound = \"boom\"; } } }";
        files["damage/b"] = "{ edit = { minDamage = 20; maxDamage = 30; } }";
        files["damage/r"] = "{ edit = { maxDamage = 900; } }";
        files["damage/s"] = "{ edit = { maxDamage = 105; radius = 300; } }";
        files["entitydef/vehicle/foe"] =
            "{ class = \"idVehicle_Car\"; edit = { health = 2000; startingWeapons = { num = 1; item[0] = \"weapon/vehicle/gun\"; }"
            " startingInventory = { num = 2; item[0] = { inventoryDecl = \"inventory/vehiclearmor/kit\"; } item[1] = { inventoryDecl = \"ammo/vehicle/b\"; count = 800; } }"
            " playerRewardsForKilling = { num = 1; item[0] = { reward = \"inventory/jobitems/proof\"; job = \"jobs/hunt\"; } } } }";
        files["vehiclearmorkit/inventory/vehiclearmor/kit"] = "{ edit = { armorItemDecls = { num = 2; item[0] = \"inventory/vehiclearmor/ram\"; item[1] = \"inventory/vehiclearmor/lost\"; } } }";
        files["vehiclearmor/inventory/vehiclearmor/ram"] = "{ edit = { thirdPersonStatic = \"ram.lwo\"; count = 250; damageScale = 5; } }";
        files["vehiclearmor/inventory/vehiclearmor/lost"] = "{ edit = { thirdPersonStatic = \"nowhere.lwo\"; count = 250; } }";
        files["vehicleupgrade/inventory/vehicleupgrades/class2/dune/weapons_guns"] = "{ edit = { appendDecl = { num = 2; item[0] = \"weapon/vehicle/gun\"; item[1] = \"inventory/other\"; } } }";
        const auto attack = [&](const std::string& n, const std::string& state, int range, int time, int attempts, int least, int most) {
            files["vehicleattack/" + n] = "{ edit = { state = \"" + state + "\"; params = { range = " + std::to_string(range) + "; time = " + std::to_string(time) + "; attempts = " +
                                          std::to_string(attempts) + "; minSpeed = " + std::to_string(least) + "; maxSpeed = " + std::to_string(most) + "; } } }";
        };
        attack("range_shoot", "ATTACK_RANGE_SHOOT", 3200, 10, 2, 0, 20), attack("ram_enemy", "ATTACK_RAM_ENEMY", 7000, 20, 1, 0, 20);
        attack("chase_side_shoot", "ATTACK_CHASE_SIDE_SHOOT", 3000, 30, 25, 45, 500), attack("chase_side_bump", "ATTACK_CHASE_SIDE_BUMP", 500, 30, 2, 45, 500);
        attack("rc_bomb_outside", "ATTACK_RC_BOMB_OUTSIDE", 0, 0, 0, 0, 500);
    }
};

struct Car {
    VehicleSpec spec = buggy();
    VehicleGround ground;
    Vehicle v;
    Car(const Yard& y, Vec3 at, float yaw, const Aabb* box = nullptr) : ground(y.model), v(box ? (spec.box = *box, spec) : spec, ground) { CHECK(v.place(at, yaw)); }
};

VehicleAttack attackOf(VehicleAttack::Kind k, float least = -20, float most = 500) {
    VehicleAttack a;
    a.kind = k, a.minSpeed = least, a.maxSpeed = most, a.range = 7000, a.seconds = 30, a.attempts = 0;
    return a;
}

// One goes after the other, which drives on straight ahead with this throttle.
struct Chase {
    Yard yard;
    Car hunter, prey;
    RoadNetwork roads;
    VehicleBrain brain;
    int hits = 0;
    float hardest = 0, nearest = 1e9f, fired = 0;
    Chase(VehicleAttack a, Vec3 from, float yaw, const std::vector<Aabb>& walls = {}) : yard(walls), hunter(yard, from, yaw), prey(yard, {0, 0, 5}, 0), brain(orders(a), roads, {}, 3) {}
    static VehicleOrders orders(const VehicleAttack& a) {
        VehicleOrders o;
        o.attacks = {a};
        return o;
    }
    void run(float seconds, float throttle) {
        for (int i = 0; i < int(seconds * 60); ++i) {
            VehicleBrain::Sees s;
            s.self = &hunter.v, s.prey = true, s.at = prey.v.position(), s.velocity = prey.v.velocity();
            TraceHit hit;
            s.clear = !hunter.ground.trace(hunter.v.middle(), prey.v.middle(), hit);
            VehicleBrain::Wish w;
            brain.step(s, w);
            fired += w.fire ? 1 / 60.0f : 0;
            hunter.v.step(w.drive);
            DriveInput d;
            d.engine = true, d.throttle = throttle;
            prey.v.step(d);
            Collision c;
            if (collide(hunter.v, prey.v, 1, 1, c)) ++hits, hardest = std::max(hardest, c.speed), brain.touched();
            nearest = std::min(nearest, length(hunter.v.position() - prey.v.position()));
            CHECK(isFinite(hunter.v.position()) && isFinite(prey.v.position()));
        }
    }
};

}  // namespace

TEST(vehicle_weapons_from_decls) {
    Decls d;
    VehicleWeaponDef gun, tube;
    CHECK(readVehicleWeapon(d.library, "weapon/vehicle/Gun", gun));
    CHECK(!gun.missile && gun.slot == 1 && gun.clipSize == 0);
    CHECK_NEAR(gun.interval, 0.06f, 1e-5);
    CHECK_NEAR(gun.damage, 30, 1e-5);
    CHECK_NEAR(gun.swing, radians(75), 1e-5);
    CHECK_NEAR(gun.spread, radians(3), 1e-5);
    CHECK(gun.fireLoop == "loop" && gun.fireEnd == "end" && gun.pitchJoint == "pitch" && gun.displayName == "#str_b" && gun.ammo == "ammo/vehicle/b");
    CHECK(readVehicleWeapon(d.library, "weapon/vehicle/tube", tube));
    CHECK(gun.damage == 30 && gun.damageLeast == 20 && tube.damageLeast == tube.damage);
    CHECK(tube.missile && tube.slot == 2 && tube.clipSize == 2 && tube.missileModel == "shell.lwo" && tube.explodeSound == "boom");
    CHECK_NEAR(tube.blast, 105, 1e-5);
    CHECK_NEAR(tube.blastRadius, 300, 1e-5);
    CHECK_NEAR(tube.reload, 2, 1e-5);
    CHECK(!readVehicleWeapon(d.library, "weapon/vehicle/none", gun));
    CHECK(startingWeapons(d.library, "vehicle/foe") == std::vector<std::string>{"weapon/vehicle/gun"});
    CHECK(weaponsOfUpgrade(d.library, "inventory/vehicleupgrades/class2/dune/weapons_guns") == std::vector<std::string>{"weapon/vehicle/gun"});
    CHECK(isUpgradeFor("inventory/vehicleupgrades/class2/dune/weapons_guns", "inventory/keys/dune"));
    CHECK(!isUpgradeFor("inventory/vehicleupgrades/class2/dune/weapons_guns", "inventory/keys/un"));
    CHECK(!isUpgradeFor("inventory/keys/dune", "inventory/keys/dune"));
}

TEST(a_pair_of_guns_takes_turns_and_rockets_reload) {
    Decls d;
    VehicleWeaponDef gun, tube;
    readVehicleWeapon(d.library, "weapon/vehicle/gun", gun), readVehicleWeapon(d.library, "weapon/vehicle/tube", tube);
    VehicleTrigger t;
    t.reset({&gun, &gun});
    int shots[2] = {}, began = 0, ended = 0;
    for (int i = 0; i < 120; ++i) {
        const auto r = t.step(1 / 60.0f, i < 60, -1);
        if (r.weapon >= 0) ++shots[r.weapon];
        began += r.began, ended += r.ended;
    }
    // Every 60 ms.
    CHECK(std::abs(shots[0] - shots[1]) <= 1 && shots[0] + shots[1] >= 15 && shots[0] + shots[1] <= 17);
    CHECK(began == 1 && ended == 1);
    // As many as that makes in the long run, at whatever rate the steps come.
    for (const float interval : {0.053f, 0.1f, 0.15f, 2.0f}) {
        VehicleWeaponDef quick = gun;
        quick.interval = interval;
        t.reset({&quick, &quick});
        int all = 0;
        for (int i = 0; i < 60 * 30; ++i) all += t.step(1 / 60.0f, true, -1).weapon >= 0;
        CHECK_NEAR(double(all), 30 / double(interval), 1.01);
    }
    // Put away, it loads as fast as in use, and not faster.
    t.reset({&tube});
    while (t.reloadLeft() <= 0) t.step(1 / 60.0f, true, -1);
    const float left = t.reloadLeft();
    t.rest(0);
    CHECK(t.reloadLeft() == left && !t.firing());
    t.rest(left / 2);
    CHECK_NEAR(double(t.reloadLeft()), double(left) / 2, 1e-4);
    t.rest(left);
    CHECK(t.reloadLeft() == 0 && t.step(1 / 60.0f, true, -1).weapon == 0);

    t.reset({&tube});
    int fired = 0, reloads = 0;
    for (int i = 0; i < 190; ++i) {
        const auto r = t.step(1 / 60.0f, true, -1);
        fired += r.weapon >= 0, reloads += r.reloading;
    }
    CHECK(fired == 4 && reloads == 2);  // 0, 0.5, then 2.5 and 3 s
    t.reset({&gun});
    const auto r = t.step(1 / 60.0f, true, 0);
    CHECK(r.weapon < 0 && r.dry && !t.firing());
    CHECK(!t.step(1 / 60.0f, true, 0).dry);  // clicks once for every pull
    t.reset({});
    CHECK(t.step(1, true, -1).weapon < 0);
}

TEST(armour_takes_what_hits_it) {
    Decls d;
    AnimatedModel m;
    m.skeleton.names.push_back("origin"), m.skeleton.parents.push_back(-1);
    m.skeleton.bind.resize(1), m.skeleton.inverseBind.resize(1);
    VehicleSpec foe;
    foe.entityDef = "vehicle/foe";
    m.def.tags.push_back({"ram.lwo", "detachable", "origin", {{}, {90, 0, 20}}});
    CHECK(armourModels(d.library, foe) == (std::vector<std::string>{"ram.lwo", "nowhere.lwo"}));
    VehicleHull h = readHull(d.library, foe, m.def, m.skeleton);
    CHECK_NEAR(h.health, 2000, 1e-5);
    CHECK(h.pieces.size() == 1);  // the other has no place on this model
    CHECK_NEAR(h.pieces[0].at.x, 90, 1e-4);
    CHECK_NEAR(h.pieces[0].scale, 5, 1e-4);
    std::vector<VehicleHull::Piece> lost;
    h.hit({95, 5, 20}, 200, &lost);
    CHECK_NEAR(h.health, 2000, 1e-5);
    h.hit({-90, 0, 20}, 100, &lost);
    CHECK_NEAR(h.health, 1900, 1e-5);
    h.hit({90, 0, 20}, 150, &lost);  // 50 left in it
    CHECK_NEAR(h.health, 1800, 1e-5);
    CHECK(lost.size() == 1 && h.pieces.empty() && lost[0].model == "ram.lwo");
    h.blast(5000);
    CHECK(h.wrecked() && h.health == 0);
    h.repair();
    CHECK(!h.wrecked());
    const std::vector<KillReward> r = killRewards(d.library, "vehicle/foe");
    CHECK(r.size() == 1 && r[0].item == "inventory/jobitems/proof" && r[0].job == "jobs/hunt" && r[0].count == 1);
    CHECK(killRewards(d.library, "vehicle/none").empty());
}

TEST(the_ram_comes_off_last_and_a_repair_brings_everything_back) {
    Decls d;
    AnimatedModel m;
    for (const char* n : {"origin", "left_spike", "right_spike"}) {
        m.skeleton.names.push_back(n), m.skeleton.parents.push_back(m.skeleton.parents.empty() ? -1 : 0);
        JointPose p;
        if (m.skeleton.parents.size() > 1) p.translation = {0, m.skeleton.parents.size() == 2 ? 40.0f : -40.0f, 10};
        m.skeleton.bind.push_back(p);
    }
    m.skeleton.inverseBind.resize(3);
    m.def.tags.push_back({"ram.lwo", "detachable", "origin", {{}, {90, 0, 20}}}), m.def.tags.push_back({"plate.lwo", "detachable", "origin", {{}, {70, 0, 20}}});
    m.def.tags.push_back({"hub.lwo", "one", "left_spike", {}}), m.def.tags.push_back({"hub.lwo", "two", "right_spike", {}});
    const std::string at = "inventory/vehiclearmor/";
    d.files["vehiclearmor/" + at + "ram"] = "{ edit = { thirdPersonStatic = \"ram.lwo\"; count = 250; damageItemLast = true; } }";
    d.files["vehiclearmor/" + at + "plate"] = "{ edit = { thirdPersonStatic = \"plate.lwo\"; count = 100; } }";
    d.files["vehiclearmor/" + at + "left"] = "{ edit = { thirdPersonStatic = \"hub.lwo\"; count = 250; damageItemLast = true; isSpike = true; vehicleJointName = \"left_spike\"; } }";
    d.files["vehiclearmor/" + at + "right"] = "{ edit = { thirdPersonStatic = \"hub.lwo\"; count = 250; damageItemLast = true; isSpike = true; vehicleJointName = \"right_spike\"; } }";
    VehicleSpec s;
    s.entityDef = "vehicle/foe", s.grill = at + "ram", s.worn = {at + "ram", at + "plate", at + "left", at + "right"};
    VehicleHull h = readHull(d.library, s, m.def, m.skeleton);
    CHECK(h.pieces.size() == 4 && h.pieces[0].scale == 2 && !h.damaged());
    CHECK_NEAR(h.pieces[2].at.y, 40, 1e-4);
    CHECK_NEAR(h.pieces[3].at.y, -40, 1e-4);
    CHECK(h.pieces[3].spike && h.pieces[3].part == 2 && h.pieces[0].part == -1);
    h.hit({90, 0, 20}, 60);  // nearer to the ram, but the plate is within reach
    CHECK(h.pieces[0].left == 250 && h.pieces[1].left == 40 && h.damaged());
    h.hit({90, 0, 20}, 60);
    CHECK(h.pieces.size() == 3 && h.health == 1980);
    h.hit({90, 0, 20}, 60);
    CHECK(h.pieces[0].left == 190 && h.gone.empty());
    h.hit({0, -40, 10}, 250);
    CHECK(h.gone == std::vector<int>{2} && h.armour() == 440 && h.fullArmour() == 850);
    h.repair();
    CHECK(!h.damaged() && h.gone.empty() && h.pieces.size() == 4);
    std::vector<VehicleHull::Piece> lost;
    h.strip(&lost);
    CHECK(lost.size() == 4 && h.pieces.empty() && h.gone.size() == 2);
}

TEST(shots_meet_a_vehicle_where_it_stands) {
    Yard y;
    Car c(y, {1000, 500, 5}, kPi / 2);
    float along = 0;
    // From its left, which is -x now that it looks along y.
    CHECK(segmentHits(c.v, {0, 500, 40}, {2000, 500, 40}, along));
    CHECK_NEAR(along * 2000, 957, 6);
    CHECK(!segmentHits(c.v, {0, 500, 140}, {2000, 500, 140}, along));
    CHECK(!segmentHits(c.v, {0, 500, 40}, {900, 500, 40}, along));
    CHECK(segmentHits(c.v, {1000, 500, 40}, {1000, 500, 40}, along));
    CHECK_NEAR(distanceTo(c.v, {1000, 760, 40}), 200, 4);
    CHECK_NEAR(toLocal(c.v, {1000, 600, c.v.position().z}).x, 100, 0.5f);
}

TEST(two_vehicles_run_into_each_other) {
    Yard y;
    Car a(y, {0, 0, 5}, 0), b(y, {900, 0, 5}, 0);
    DriveInput full;
    full.engine = true, full.throttle = 1;
    float hardest = 0, nearest = 1e9f;
    int touches = 0;
    for (int i = 0; i < 240; ++i) {
        a.v.step(full), b.v.step({});
        Collision c;
        if (collide(a.v, b.v, 1, 1, c)) ++touches, hardest = std::max(hardest, c.speed);
        // Never through each other.
        const float apart = length(b.v.middle() - a.v.middle());
        nearest = std::min(nearest, apart);
    }
    CHECK(touches > 0);
    CHECK(nearest > 80);  // they are 112 long and 86 wide
    CHECK(hardest > 400);
    CHECK(b.v.position().x > 1000);
    // A light one does not stop a heavy one.
    Car heavy(y, {0, 3000, 5}, 0), light(y, {900, 3000, 5}, 0);
    for (int i = 0; i < 150; ++i) {
        heavy.v.step(full), light.v.step({});
        Collision c;
        collide(heavy.v, light.v, 1, 0.05f, c);
    }
    CHECK(heavy.v.velocity().x > 500);
    Collision c;
    CHECK(!collide(a.v, heavy.v, 1, 1, c));
}

TEST(orders_from_the_map) {
    Decls d;
    DeclLibrary none;
    JobLog jobs(none);
    World w(none, jobs);
    std::string error;
    const std::string text =
        "Version 3\n"
        "entity { entityDef foe { class = \"idVehicleAI\"; expandInheritance = false; edit = { startActive = true; minStartDelay = 5; maxStartDelay = 20; setup = {"
        " controlVehicle = { vehicleDef = \"vehicle/foe\"; } decisionState = \"VEHICLE_PATROL\"; patrol = { waypoint = \"w1\"; pathType = \"PATROL_CYCLICAL\"; } initialPath = \"path\";"
        " dormancy = { distance = 14000; group = { num = 1; item[0] = \"other\"; } } control = { speedLimit = 20; } vehicleRating = 3; difficultyLevel = { damageScale = 0.15; damageTakenScale = 2.5; }"
        " engage = { guard = { num = 2; item[0] = { entity = \"w1\"; engageDist = 9300; disengageDist = 10000; } item[1] = { entity = \"w2\"; } } }"
        " attack = { types = { num = 2; item[0] = { decl = \"range_shoot\"; params = { range = -1; time = -1; attempts = -1; minSpeed = -1; maxSpeed = 30; } } item[1] = { decl = \"unknown\"; } } }"
        " death = { respawnType = \"RESPAWN_AT_SPAWN_POINT\"; minRespawnTime = 30; maxRespawnTime = 60; numRespawns = 1; } } } } }\n"
        "entity { entityDef w1 { class = \"idSplineWaypoint\"; edit = { spawnPosition = { x = 100; } targets = { num = 1; item[0] = \"w2\"; } } } }\n"
        "entity { entityDef w2 { class = \"idSplineWaypoint\"; edit = { spawnPosition = { x = 200; } targets = { num = 1; item[0] = \"path\"; } } } }\n"
        "entity { entityDef path { class = \"idAISplinePath\"; edit = { controlPoints = { num = 2; item[0] = { x = 250; } item[1] = { x = 300; y = 5; } } pathWidth = { num = 1; item[0] = 420; }"
        " targets = { num = 1; item[0] = \"w2\"; } } } }\n"
        "entity { entityDef scene { class = \"idVehicleAI\"; edit = { setup = { controlVehicle = { vehicleDef = \"vehicle/foe\"; } commands = { num = 1; item[0] = { type = \"CMD_WAIT\"; } } } } } }\n";
    CHECK(w.load(text, "game/test", nullptr, {}, error));
    VehicleOrders o;
    CHECK(readVehicleOrders(d.library, w.find("foe")->fields, o));
    CHECK(o.mode == VehicleOrders::Mode::Patrol && o.vehicleDef == "vehicle/foe" && !o.random && o.respawns == 1 && o.startActive);
    CHECK(o.guards.size() == 2 && o.guards[0].engage == 9300 && o.guards[1].engage > 1000);
    CHECK(o.attacks.size() == 1 && o.attacks[0].kind == VehicleAttack::Kind::RangeShoot);
    CHECK_NEAR(o.attacks[0].range, 3200, 1e-4);
    CHECK_NEAR(o.attacks[0].maxSpeed, 30, 1e-4);
    CHECK_NEAR(o.damageTakenScale, 2.5f, 1e-5);
    CHECK(o.rating == 3);
    CHECK_NEAR(o.speedLimit, 20 * kMilesPerHour, 1e-3);
    CHECK_NEAR(o.startMax, 20, 1e-5);
    CHECK(o.group == std::vector<std::string>{"other"});
    CHECK(!readVehicleOrders(d.library, w.find("scene")->fields, o));
    const VehicleRound r = roundFrom(w, "w1");
    CHECK(r.points.size() == 3 && r.back == 1);
    CHECK_NEAR(r.points[2].x, 300, 1e-4);
    CHECK(roundFrom(w, "nowhere").points.empty());
    const auto paths = pathsForVehicles(w);
    CHECK(paths.size() == 1 && paths[0].points.size() == 2 && paths[0].points[0].width == 420);
}

TEST(it_rams_and_bumps) {
    Chase ram(attackOf(VehicleAttack::Kind::Ram), {-4000, 700, 5}, 2);
    ram.run(14, 0);
    CHECK(ram.hits > 0);
    CHECK(ram.hardest > 500);
    // A moving one is caught from behind and from the side.
    Chase rear(attackOf(VehicleAttack::Kind::RearBump), {-900, 200, 5}, 0);
    rear.run(14, 0.6f);
    CHECK(rear.hits > 0);
    Chase side(attackOf(VehicleAttack::Kind::SideBump), {-900, 200, 5}, 0);
    side.run(14, 0.6f);
    CHECK(side.hits > 0);
}

TEST(it_shoots_from_near_and_far) {
    Chase far(attackOf(VehicleAttack::Kind::RangeShoot), {-5000, 300, 5}, kPi);
    far.run(20, 0);
    CHECK(far.fired > 3);
    CHECK(far.nearest > 250 && far.nearest < 1600);
    CHECK(std::fabs(std::remainder(std::atan2(-far.hunter.v.position().y, -far.hunter.v.position().x) - far.hunter.v.yaw(), 2 * kPi)) < 0.9f);
    Chase beside(attackOf(VehicleAttack::Kind::ChaseShoot), {-1500, 200, 5}, 0);
    beside.run(14, 0.6f);
    CHECK(beside.fired > 5);
    CHECK(length(beside.hunter.v.position() - beside.prey.v.position()) < 1500);
}

TEST(a_wall_does_not_hold_it_for_long) {
    // A long wall across the straight way; it has to find round it by itself.
    Chase c(attackOf(VehicleAttack::Kind::Ram), {-2500, 0, 5}, 0, {{{-1300, -500, 0}, {-1200, 500, 300}}});
    c.run(40, 0);
    CHECK(c.hits > 0);
}

TEST(it_only_goes_after_what_it_guards_and_forgets) {
    Yard y;
    Car car(y, {0, 0, 5}, 0);
    VehicleOrders o;
    o.mode = VehicleOrders::Mode::Patrol;
    o.guards.push_back({"x", 100, 200});
    o.attacks = {attackOf(VehicleAttack::Kind::Ram)};
    RoadNetwork roads;
    VehicleBrain b(o, roads, {{{3000, 0, 0}, {3000, 3000, 0}, {0, 0, 0}}, 0}, 1);
    VehicleBrain::Sees s;
    VehicleBrain::Wish w;
    float farthest = 0;
    int corner = 0;
    for (int i = 0; i < 60 * 40; ++i) {
        s.self = &car.v, s.prey = true, s.at = {9000, 9000, 0}, s.clear = true;
        b.step(s, w);
        car.v.step(w.drive);
        farthest = std::max(farthest, car.v.position().x), corner |= car.v.position().y > 2500;
        CHECK(b.state() == VehicleBrain::State::Round && !w.fire);
    }
    CHECK(farthest > 2700 && corner);
    s.guarded = true;
    b.step(s, w);
    CHECK(b.state() == VehicleBrain::State::Attack);
    s.guarded = false, s.lost = true;
    b.step(s, w);
    CHECK(b.state() != VehicleBrain::State::Attack);
    b.provoke();
    b.step(s, w);
    CHECK(b.state() == VehicleBrain::State::Attack);
    s.prey = false;
    b.step(s, w);
    CHECK(b.state() != VehicleBrain::State::Attack);
}

TEST(a_vehicle_the_size_of_a_toy_drives_and_turns) {
    Yard yard({});
    VehicleSpec toy;
    toy.box = {{-24, -24, -8}, {21, 24, 19}};
    for (const Vec3 hub : {Vec3{13, 19, -10}, {13, -19, -10}, {-16, 19, -10}, {-16, -19, -10}}) {
        WheelSpec w;
        w.joint = "wheel", w.hub = hub, w.radius = 8, w.up = 5, w.down = 1, w.steering = hub.x > 0 ? 1.0f : 0.0f, w.lateral = CurveTable(0.2f);
        toy.wheels.push_back(w);
    }
    toy.maxSpeed = 700;
    VehicleSpec big = buggy();
    steadyToy(big);
    CHECK(big.centreOfMass.z == buggy().centreOfMass.z);
    steadyToy(toy);
    VehicleGround ground(yard.model);
    Vehicle v(toy, ground);
    CHECK(v.place({0, 0, 20}, 0));
    DriveInput in;
    in.engine = true, in.throttle = 1;
    for (int i = 0; i < 180; ++i) v.step(in);
    CHECK(v.speed() > 500 && v.up().z > 0.95f);
    in.steer = -1;
    for (int i = 0; i < 90; ++i) v.step(in);
    CHECK(v.up().z > 0.8f && std::fabs(v.yaw()) > 0.6f);
}

TEST(a_bomb_goes_off_beside_its_target) {
    Chase c(attackOf(VehicleAttack::Kind::Bomb), {-1500, 100, 5}, 0);
    VehicleBrain::Wish w;
    bool blew = false;
    for (int i = 0; i < 60 * 15 && !blew; ++i) {
        VehicleBrain::Sees s;
        s.self = &c.hunter.v, s.prey = true, s.clear = true, s.at = c.prey.v.position();
        c.brain.step(s, w);
        c.hunter.v.step(w.drive);
        blew = w.blow;
        CHECK(!w.fire);
    }
    CHECK(blew);
}

TEST(how_often_and_when_a_vehicle_comes_back) {
    Decls d;
    const auto orders = [&](const std::string& death) {
        DeclLibrary none;
        JobLog jobs(none);
        World w(none, jobs);
        std::string error;
        CHECK(w.load("Version 3\nentity { entityDef foe { class = \"idVehicleAI\"; edit = { setup = { controlVehicle = { vehicleDef = \"vehicle/foe\"; } death = { " + death + " } } } } }\n", "game/test", nullptr, {}, error));
        VehicleOrders o;
        CHECK(readVehicleOrders(d.library, w.find("foe")->fields, o));
        return o;
    };
    const std::string back = "respawnType = \"RESPAWN_AT_SPAWN_POINT\"; ";
    CHECK(orders(back).respawns < 0);
    CHECK(orders(back + "numRespawns = 0; numWaves = 0;").respawns == 0);
    CHECK(orders(back + "numRespawns = 3;").respawns == 3);
    CHECK(orders("respawnType = \"NO_RESPAWN\";").respawns == 0 && orders("").respawns == 0);
    const VehicleOrders o = orders(back + "maxRespawnTime = 10; minBackgroundDistance = 1000;");
    CHECK(o.respawnMin <= 10 && o.respawnMax == 10 && o.backFrom == 1000);
}

// A wide one has much room between the balls that its body is made of. Nobody drives into it, and whoever is put there gets out.
TEST(vehicles_do_not_stand_in_each_other) {
    const Aabb large{{-110, -96, 0}, {183, 96, 91}};
    // How far a box reaches into another, on the ground: along the side on which it is the least.
    const auto within = [](const Vehicle& a, const Vehicle& b) {
        float least = 1e9f;
        const Vehicle* const both[] = {&a, &b};
        for (const Vehicle* v : both)
            for (int side = 0; side < 2; ++side) {
                const float yaw = v->yaw() + float(side) * kPi / 2;
                const Vec3 axis{std::cos(yaw), std::sin(yaw), 0};
                float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
                for (int k = 0; k < 2; ++k)
                    for (int i = 0; i < 4; ++i) {
                        const Aabb& box = both[k]->spec().box;
                        const RigidTransform at = both[k]->pose();
                        const float d = dot(at.translation + rotate(at.rotation, {i & 1 ? box.min.x : box.max.x, i & 2 ? box.min.y : box.max.y, 0}), axis);
                        lo[k] = std::min(lo[k], d), hi[k] = std::max(hi[k], d);
                    }
                least = std::min(least, std::min(hi[0] - lo[1], hi[1] - lo[0]));
            }
        return std::max(0.0f, least);
    };
    Yard yard;
    float deepest = 0, left = 0;
    Collision c;
    // From all sides, at full speed.
    for (int from = 0; from < 48; ++from) {
        Car wide(yard, {0, 0, 5}, 0, &large);
        const float yaw = float(from) * kPi / 24;
        Car small(yard, Vec3{-std::cos(yaw), -std::sin(yaw), 0} * 1500 + Vec3{float(from % 5 - 2) * 40, float(from % 7 - 3) * 25, 5}, yaw);
        DriveInput d;
        d.engine = true, d.throttle = 1;
        for (int i = 0; i < 240; ++i) {
            small.v.step(d), wide.v.step({});
            collide(small.v, wide.v, 1, 1, c);
            deepest = std::max(deepest, within(small.v, wide.v));
        }
    }
    // Put into it.
    for (int at = 0; at < 60; ++at) {
        Car wide(yard, {0, 0, 5}, 0, &large);
        Car small(yard, {float(at % 6) * 45 - 75, float(at / 6 % 5) * 35 - 70, 5}, at < 30 ? 0 : 1.2f);
        for (int i = 0; i < 180; ++i) {
            small.v.step({}), wide.v.step({});
            collide(small.v, wide.v, 1, 1, c);
        }
        left = std::max(left, within(small.v, wide.v));
    }
    CHECK(deepest < 40 && left < 15);
}
