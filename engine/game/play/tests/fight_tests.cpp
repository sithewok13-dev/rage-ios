// The gunner on his mounted gun, and what keeps only some from passing.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/floor.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/play/turret.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const char* kOrders =
    "targets = { num = 1; item[0] = \"minions\"; } gunnerStartingHitPoints = 60; minTriggerDownDuration = 1; maxTriggerDownDuration = 1.5;"
    " minFireInterval = 3; maxFireInterval = 4; maxLivingMinions = 1; deathTrigger = \"gunner_died\";";

struct GunRig : Rig {
    GunRig() : Rig() {
        files["entitydef/misc/gun"] =
            "{ class = \"idVehicleMountedTurret\"; expandInheritance = false; edit = { renderModelInfo = { model = \"gun.md6\"; } gunnerDef = \"misc/gunner\";"
            " yawJointName = \"base\"; pitchJointName = \"barrel\"; weaponDecl = \"weapon/rifle\";"
            " shieldModels = { shieldModels[0] = \"shield.lwo\"; } shieldModelTags = { shieldModelTags[0] = \"front\"; } } }";
        files["entitydef/misc/gunner"] = "{ class = \"idTurretGunner\"; expandInheritance = false; edit = { renderModelInfo = { model = \"gunner.md6\"; } } }";
        files["maps/test/raider"] = "{ class = \"idAI2\"; expandInheritance = false; edit = { health = 50; " + carries("weapon/pistol") + " } }";
    }
    static std::string level() {
        return entity("wreck", "idAnimated_AnimWeb",
                      at(900, 0, 0) + facing(-1, 0) + "animWebParms = { initialWebNode = \"w/a/up\"; } startingAttachments = { num = 1; item[0] = { tag = \"mounted\"; entityDef = \"misc/gun\"; } }") +
               entity("fall", "idTarget_AnimWebChangeState", target("wreck") + "destAnimRef = \"w/a/crash\";") + entity("orders", "idTurretSpawnerControlGroup", kOrders) +
               entity("minions", "idTarget_Spawn", at(1200, 900, 0) + target("raider") + "spawnEditable = { maxCount = 9999; } entityDefs = { num = 1; item[0] = { name = \"raider\"; text = \"generated/maps/test/raider.decl\"; } }") +
               entity("gunner_died", "idTarget_Count", "call = \"way_is_open\";");
    }
    const Entity* gunner() {
        for (const Entity& e : game->world().entities())
            if (e.active && e.className == "idTurretGunner") return &e;
        return nullptr;
    }
    int alive() {
        int n = 0;
        for (const Entity& e : game->world().entities()) n += e.active && e.className == "idAI2" && e.actor && !e.actor->dead;
        return n;
    }
};

}  // namespace

TEST(orders_of_gunners_are_read_and_rubbish_is_not) {
    const auto read = [](const std::string& text) {
        Decl d;
        std::string error;
        CHECK(d.parse(text, error));
        return readOrders(fieldsFrom(&d.root()));
    };
    const GunnerOrders o = read(kOrders);
    CHECK(o.health == 60 && o.fireMin == 1 && o.fireMax == 1.5f && o.everyMin == 3 && o.everyMax == 4 && o.companions == 1 && o.deathTrigger == "gunner_died");
    const GunnerOrders bad = read("minTriggerDownDuration = 2714355505831036400000000000000; maxTriggerDownDuration = 264525222116209980000; minFireInterval = 0.0000003067;"
                                  " maxFireInterval = 18727987291901016000000000000000; maxLivingMinions = 305419896;");
    CHECK(bad.health == 0 && bad.fireMin == 3 && bad.fireMax == 4 && bad.everyMin == 8 && bad.everyMax == 12 && bad.companions == 0);
    GunRig r;
    const MountedGun g = readMountedGun(*r.assets.decls, "misc/gun");
    CHECK(g.gunner == "misc/gunner" && g.gunnerModel == "gunner.md6" && g.shield == "shield.lwo" && g.shieldTag == "front" && g.weapon == "weapon/rifle");
    CHECK(readMountedGun(*r.assets.decls, "misc/gunner").gunner.empty() && readMountedGun(*r.assets.decls, "misc/nothing").model.empty());
}

TEST(a_gunner_fires_in_bursts_until_he_dies_and_opens_the_way) {
    GunRig r;
    CHECK(r.start(GunRig::level()));
    r.run(2);
    CHECK(!r.gunner());
    r.game->world().activateByName("fall", r.game->world().player());
    r.run(1);
    CHECK(r.gunner() && r.gunner()->actor->health == 60);
    CHECK(r.game->world().get(r.game->world().player())->actor->health == 100 && r.alive() == 0);  // still falling
    r.run(20);
    CHECK(r.logged("Damaged player1 by gunner") > 2 && r.alive() == 1);
    CHECK(length(r.gunner()->origin - Vec3{900, 0, 60}) < 5);
    // Another comes for one that is gone.
    for (const Entity& e : r.game->world().entities())
        if (e.className == "idAI2" && e.actor) r.game->world().damage(e.id, 1000, r.game->world().player());
    r.run(6);
    CHECK(r.alive() == 1 && r.logged("Died raider") == 1 && r.logged("Spawned raider") == 2);
    // And he can be shot where he sits.
    CHECK(r.logged("way_is_open") == 0);
    Bandit* who = r.game->banditAt(r.gunner()->id);
    CHECK(who);
    r.game->respawn();
    for (int i = 0; i < 12 && !who->dead(); ++i) r.game->world().get(r.game->world().player())->actor->health = 100, r.shoot(who->feet() + Vec3{0, 0, 45});
    CHECK(who->dead());
    r.run(0.2);
    CHECK(r.logged("way_is_open") == 1);
    for (const Entity& e : r.game->world().entities())
        if (e.className == "idAI2" && e.actor && !e.actor->dead) r.game->world().damage(e.id, 1000, r.game->world().player());
    r.log.clear();
    r.run(10);
    CHECK(r.alive() == 0 && r.logged("by gunner") == 0);
}

// Behind the wall he hits nobody, but he goes on firing at it. With no places there he waits.
TEST(a_gunner_fires_at_the_places_around_where_one_hides) {
    for (const bool places : {true, false}) {
        GunRig r;
        const std::string crate = "clipModelInfo = { clipModelName = \"test/wide\"; } solid = true;\n";
        const auto was = r.assets.shapes;
        const std::shared_ptr<const SolidShape> wide = makeShape(boxes({{{-20, -200, 0}, {20, 200, 300}}}));
        r.assets.shapes = [was, wide](const std::string& name) { return name == "test/wide" ? wide : was(name); };
        const char* const kind = places ? "idAICombatHint_SuppressionFirePoint" : "idInfo";
        CHECK(r.start(GunRig::level() + entity("cover", "idDynamicEntity", at(200, 0, 0) + crate) +
                      entity("p1", kind, at(230, 150, 40) + target("p2") + "sprayTime = 100;") + entity("p2", kind, at(230, -150, 60) + target("p1") + "sprayTime = 100;")));
        r.game->placePlayer({100, 400, 1}, 0);
        r.game->world().activateByName("fall", r.game->world().player());
        r.game->world().activateByName("minions", kNoEntity);
        r.run(6);
        r.game->world().get(r.game->world().player())->actor->health = 100;
        for (const Entity& e : r.game->world().entities())
            if (e.className == "idAI2" && e.actor) r.game->world().damage(e.id, 1000, kNoEntity);
        r.game->placePlayer({100, 0, 1}, 0);
        r.run(5);  // what he had begun is over
        r.log.clear();
        r.game->takeSounds();
        r.run(12);
        size_t shots = 0;
        for (const SoundCue& c : r.game->takeSounds()) shots += c.sound == "weapon/vehicle/mounted_turret/mono_fire_01";
        CHECK(places ? shots > 5 : shots == 0);
        CHECK(r.logged("Damaged player1 by gunner") == 0);
    }
}

TEST(characters_go_round_what_stops_nobody) {
    Rig r;
    const auto was = r.assets.shapes;
    BcmModel round = boxes({{{-20, -50, 0}, {20, 50, 9}, 0x8000000}});
    BcmBrush brush{};
    brush.min[0] = -20, brush.min[1] = -50, brush.max[0] = 20, brush.max[1] = 50, brush.max[2] = 9;
    round.chunks[0].brushes.push_back(brush);
    const std::shared_ptr<const SolidShape> made = makeShape(round);
    r.assets.shapes = [was, made](const std::string& name) { return name == "test/round" ? made : was(name); };
    const std::string shape = "clipModelInfo = { clipModelName = \"test/round\"; }";
    CHECK(r.start(entity("on", "idAASObstacle", at(300, 0, 0) + "startOn = true; " + shape) + entity("off", "idAASObstacle", at(-300, 0, 0) + shape) +
                  entity("other", "idDynamicEntity", at(0, 300, 0) + shape)));
    const LevelSolids& s = r.game->solids();
    CHECK(s.obstacles(Mover::Player).empty() && s.obstacles().size() == 1 && s.obstacles()[0].min.x == 280 && s.obstacles()[0].max.y == 50);
    for (const char* name : {"on", "off"}) r.game->world().activateByName(name, r.game->world().player());
    r.run(0.1f);
    CHECK(s.obstacles().size() == 1 && s.obstacles()[0].max.x == -280);
    GameInput in;
    in.yaw = -r.game->yaw(), in.forward = 1;
    r.run(4, in);
    CHECK(r.game->playerFeet().x > 400);
}

TEST(clips_stop_only_those_they_are_for) {
    Rig r;
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        const Vec3 a{-20, -500, 0}, b{20, 500, 200};
        return name == "test/player" ? makeShape(boxes({{a, b, 0x8}})) : name == "test/others" ? makeShape(boxes({{a, b, 0x10}})) : was(name);
    };
    CHECK(r.start(entity("p", "idDynamicEntity", at(300, 0, 0) + "clipModelInfo = { clipModelName = \"test/player\"; }") +
                  entity("o", "idDynamicEntity", at(-300, 0, 0) + "clipModelInfo = { clipModelName = \"test/others\"; }")));
    const LevelSolids& s = r.game->solids();
    CHECK(s.obstacles(Mover::Player).size() == 1 && s.obstacles(Mover::Player)[0].min.x == 280);
    CHECK(s.obstacles(Mover::Character).size() == 1 && s.obstacles(Mover::Character)[0].max.x == -280);
    GameInput in;
    in.yaw = -r.game->yaw(), in.forward = 1;
    r.run(4, in);
    CHECK(std::fabs(r.game->playerFeet().x - (280 - 16)) < 4);
    in.yaw = 0, in.forward = -1;
    r.run(6, in);
    CHECK(r.game->playerFeet().x < -400);
}

// A platform of many pieces, with a pillar in its middle: its floor does not keep characters from walking on it.
TEST(a_large_platform_is_no_block_for_path_finding) {
    std::vector<rig::Box> all{{{-40, -40, 0}, {40, 40, 200}, 0x1}};
    for (int x = -4; x < 4; ++x)
        for (int y = -4; y < 4; ++y) all.push_back({{x * 100.f, y * 100.f, -40}, {x * 100.f + 100, y * 100.f + 100, 0}, 0x1});
    const auto shape = makeShape(boxes(all));
    CHECK(shape);
    const std::vector<Aabb>& parts = shape->parts[size_t(Mover::Character)];
    CHECK(!parts.empty() && parts.size() < 80);
    Aabb high, whole;
    for (const Aabb& b : parts) {
        whole.add(b);
        if (b.max.z > 10) high.add(b);
    }
    CHECK(high.valid() && high.max.z == 200 && high.min.x > -100 && high.max.x < 100 && high.min.y > -100 && high.max.y < 100);
    CHECK(whole.min.x == -400 && whole.max.y == 400 && whole.min.z == -40);
}

TEST(pieces_of_the_scenery_that_are_entities_are_solid) {
    Rig r;
    r.assets.shapes = [](const std::string&) { return makeShape(boxes({{Vec3{-20, -500, 0}, Vec3{20, 500, 200}, 0x1}})); };
    CHECK(r.start(entity("crate", "idStaticEntity", at(300, 0, 0) + "clipModelInfo = { clipModelName = \"test/player\"; }") +
                  entity("ghost", "idStaticEntity", at(-300, 0, 0) + "clipModelInfo = { type = \"CLIPMODEL_NONE\"; clipModelName = \"test/player\"; }")));
    r.run(0.1);
    const LevelSolids& s = r.game->solids();
    CHECK(s.movingCount() == 1);
    GameInput in;
    in.yaw = -r.game->yaw(), in.forward = 1;
    r.run(4, in);
    CHECK(std::fabs(r.game->playerFeet().x - (280 - 16)) < 4);
    // Ways go around it without being told.
    CHECK(s.obstacles(Mover::Player).empty() && s.obstacles().empty());
}

// He looks along x, the player stands at right angles to that.
TEST(the_level_says_how_wide_somebody_sees) {
    for (const auto& [width, seen] : {std::pair{"", false}, {"fieldOfView = { value = 120; }", false}, {"fieldOfView = { value = 240; }", true}, {"fieldOfView = { value = 0; }", false}}) {
        Rig r;
        CHECK(r.start(entity("man", "idAI2", at(0, 700, 0) + facing(1, 0) + "health = 100; " + carries("weapon/pistol") + "aiEditable = { perception = { " + width + " } }")));
        r.run(3);
        CHECK(r.bandit("man").fighting() == seen);
    }
}

TEST(who_may_wander_goes_about_near_his_place) {
    for (const auto& [radius, told] : {std::pair{0, ""}, {256, ""}, {256, "spawnSettings = { initialState = \"AIOVERRIDE_FORCE_AWARENESS_OF_PLAYER\"; }"}}) {
        Rig r;
        r.assets.nav = floorTo(1000);
        CHECK(r.start(entity("man", "idAI2", at(-900, 0, 0) + facing(-1, 0) + "health = 100; " + carries("weapon/club") + "aiEditable = { movement = { wanderRadius = " + std::to_string(radius) + "; } " + told + " }")));
        r.game->placePlayer({1900, 4000, 0}, 0);  // out of his sight
        float far = 0;
        for (int i = 0; i < 80; ++i) {
            r.run(0.5);
            const Vec3 d = r.bandit("man").feet() - Vec3{-900, 0, 0};
            far = std::max(far, std::sqrt(d.x * d.x + d.y * d.y));
        }
        CHECK(radius ? far > 60 && far < 300 : far < 5);
        CHECK(!r.bandit("man").fighting());  // whoever was told has given up by now
    }
}

// Somebody busy with something else, whom the level lets notice nobody.
TEST(who_is_to_notice_nobody_waits_until_he_is_hit_or_touched_or_hears_something) {
    for (const std::string how : {"", "sees", "hit", "touched", "shot past"}) {
        Rig r;
        CHECK(r.start(entity("man", "idAI2", at(700, 0, 0) + facing(-1, 0) + "health = 100; " + carries("weapon/club") + "aiEditable = { perception = { " + (how == "sees" ? "" : "actorPerceptionRadius = 0; ") + "fieldOfView = { value = 180; } } }")));
        r.run(4);
        CHECK(r.bandit("man").fighting() == (how == "sees"));
        if (how == "hit") r.shoot(r.bandit("man").chest());
        if (how == "touched") r.game->placePlayer({650, 0, 1}, 0);
        if (how == "shot past") r.shoot({0, 700, 60});
        r.run(1.5);
        CHECK(r.bandit("man").fighting() == !how.empty());
    }
}

TEST(the_motor_of_a_mounted_gun_stops_with_its_gunner) {
    GunRig r;
    std::string level = GunRig::level();
    level.replace(level.find("gunnerStartingHitPoints"), 0, "startTurretSound = \"motor_on\"; endTurretSound = \"motor_off\"; ");
    CHECK(r.start(level));
    r.game->world().activateByName("fall", r.game->world().player());
    Sounding s;
    for (int i = 0; i < 1800 && !s.of("motor_on"); ++i) r.run(1 / 60.0), s.hear(*r.game);
    CHECK(s.of("motor_on") == 1 && r.gunner());
    if (!r.gunner()) return;
    r.game->world().damage(r.gunner()->id, 1000, r.game->world().player());
    r.run(0.2), s.hear(*r.game);
    CHECK(s.of("motor_on") == 0);
}

// His eyes are over the wall and his gun is not: he comes out from behind it before he fires.
TEST(nobody_fires_through_what_he_looks_over) {
    Rig r({{{550, -12, 0}, {560, 12, 80}}});
    GameOptions o;
    o.damageToPlayer = 0.01f;
    CHECK(r.start(entity("raider", "idAI2", at(600, 0, 0) + facing(-1, 0) + "health = 100; " + carries("weapon/pistol")), o));
    Bandit& b = r.bandit("raider");
    bool fired = false;
    for (int i = 0; i < 900 && !fired; ++i) {
        r.run(1 / 60.0);
        fired = b.firing();
        const auto open = [&](float up) { return r.game->solids().shootsPast(b.barrel(), r.game->playerFeet() + (r.game->playerEye() - r.game->playerFeet()) * up); };
        CHECK(!fired || open(1) || open(0.6f));
    }
    CHECK(fired);
}

// By himself he comes nearer first. Shot at, he does not wait until then.
TEST(who_is_shot_at_from_afar_shoots_back) {
    for (const bool shot : {false, true}) {
        Rig r;
        GameOptions o;
        o.damageToPlayer = 0.01f;
        CHECK(r.start(entity("raider", "idAI2", at(1300, 0, 0) + facing(-1, 0) + "health = 1000; " + carries("weapon/pistol")), o));
        Bandit& b = r.bandit("raider");
        float from = 0;
        for (int i = 0; i < 40 && from == 0; ++i) {
            if (shot) r.shoot(b.feet() + Vec3{0, 0, 60});
            else r.run(0.3);
            if (b.firing()) from = length(b.feet() - r.game->playerFeet());
        }
        CHECK(from > 0 && (from > 950) == shot);
    }
}
