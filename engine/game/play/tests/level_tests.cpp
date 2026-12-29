// The machinery of a level in the hands of the player: shots at cores and barrels, screens, failure.
#include "engine/game/world/entities.h"
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/world/entities_common2.h"
#include "engine/game/world/entities_regime.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const std::string kSize = "clipModelInfo = { type = \"CLIPMODEL_CYLINDER\"; size = { x = 64; y = 64; z = 128; } }\n";

std::string core(int x, int y, const std::string& to) {
    return entity("core", "idRegimeTile", at(x, y, 0) + kSize + "maxHealth = 20; damageable = true; nonEMPDamageScale = 1; powerDownTime = -1; propogationDelay = 10;\n" + target(to));
}
const std::string kGate = entity("gate", "idLaserGate", at(200, 0, 0) + "laserEndPoints = { num = 1; item[0] = { point1 = { x = -60; z = 40; } point2 = { x = 60; z = 40; } } }");

}  // namespace

TEST(shots_at_a_core_open_its_gate) {
    Rig r;
    CHECK(r.start(core(300, 100, "gate") + kGate));
    r.run(0.5);
    World& w = r.game->world();
    CHECK(laserGateOf(w.find("gate"))->powered());
    r.shoot({300, -100, 60});
    CHECK(tileOf(w.find("core"))->powered() && r.game->hud().hitMark == 0);
    r.shoot({300, 100, 60});
    r.shoot({300, 100, 60});
    r.run(0.5);
    CHECK(!tileOf(w.find("core"))->powered());
    CHECK(!laserGateOf(w.find("gate"))->powered());
}

TEST(lightning_before_the_eye_is_no_wider_than_farther_away) {
    const auto widest = [](float x) {
        Rig r;
        r.assets.effects.streak = 0;
        CHECK(r.start(entity("bolts", "idElectricBoltEmitter", at(x, -200, 60) + "targets = { num = 1; item[0] = \"end\"; }") + entity("end", "idInfoNull", at(x, 200, 60))));
        r.run(0.3);
        const uint32_t streak = r.game->assets().effects.streak;
        const Vec3 eye = r.game->view().eye;
        float most = 0;
        size_t count = 0;
        DynamicFrame frame;
        r.game->draw(frame);
        for (const DynamicInstance& i : frame.world) {
            if (i.mesh != streak) continue;
            const Mat4& t = i.transform;
            const Vec3 wide{t.at(0, 1), t.at(1, 1), t.at(2, 1)};  // see strip()
            const Vec3 from{t.at(0, 3), t.at(1, 3), t.at(2, 3)}, way{t.at(0, 0), t.at(1, 0), t.at(2, 0)};
            const float at = clampf(dot(eye - from, way) / dot(way, way), 0, 1);
            ++count, most = std::max(most, length(wide) / length(from + way * at - eye));
        }
        CHECK(count >= 14);
        return most;
    };
    const float near = widest(60), far = widest(300);
    CHECK(near > 0 && near < far * 1.5f);
}

TEST(a_barrel_is_solid_until_it_goes_off) {
    Rig r;
    r.files["damage/boom"] = "{ edit = { maxDamage = 60; radius = 200; } }";
    CHECK(r.start(entity("barrel", "idProp_Breakable", at(150, 0, 0) + kSize + "renderModelInfo = { model = \"barrel\"; } health = 20; explodes = true; explodeDamage = \"boom\";")));
    r.run(0.5);
    r.run(2, forward());
    CHECK(r.game->playerFeet().x < 120);
    r.game->placePlayer({-250, 0, 1}, 0);
    r.run(0.3);
    r.shoot({150, 0, 60});
    r.shoot({150, 0, 60});
    r.run(0.3);
    CHECK(r.game->world().find("barrel")->hidden);
    CHECK(r.game->hud().health > 99);
    r.game->placePlayer({0, 0, 1}, 0);
    r.run(2.5, forward());
    CHECK(r.game->playerFeet().x > 200);
}

// Its model is one that falls to pieces, and says nothing about a shape.
TEST(a_crate_is_solid_until_it_is_shot_to_pieces) {
    Rig r;
    const auto was = r.assets.volumes;
    r.assets.volumes = [was](const std::string& name, ClipVolume& v) {
        if (name != "breakable/crate.break") return was(name, v);
        v.pieces.push_back({{{-40, -40, 0}, {40, 40, 70}}, {}});
        return true;
    };
    const std::string look = "renderModelInfo = { model = \"breakable/crate.break\"; } clipModelInfo = { overrideClipMaterial = \"surfaceonly/wood\"; }";
    CHECK(r.start(entity("crate", "idDamageableEntity", at(200, 0, 0) + look) + entity("panel", "idProp_Breakable", at(-200, 0, 0) + look)));
    const EntityId crate = r.game->world().find("crate")->id;
    CHECK(r.game->solids().boxOf(crate).valid() && !r.game->solids().boxOf(r.game->world().find("panel")->id).valid());
    r.game->placePlayer({0, 0, 1}, 0);
    r.run(2, forward());
    CHECK(r.game->playerFeet().x > 100 && r.game->playerFeet().x < 160);
    TraceHit hit;
    CHECK(r.game->solids().trace({0, 0, 40}, {300, 0, 40}, kContentsSolid, hit) && std::string(surfaceName(hit.surfaceType)) == "wood");
    r.game->placePlayer({0, 0, 1}, 0);
    r.run(0.3);
    for (int i = 0; i < 3; ++i) r.shoot({200, 30, 60});  // well beside its middle
    r.run(0.3);
    CHECK(r.game->world().find("crate")->hidden);
    r.run(2.5, forward());
    CHECK(r.game->playerFeet().x > 260);
}

TEST(the_player_uses_a_screen) {
    Rig r;
    CHECK(r.start(entity("screen", "idGuiEntity", at(80, 0, 60) + "usable = true; initialState = \"INIT_STATE_READY\"; target = \"gate\";") + kGate));
    r.run(0.3);
    CHECK(r.game->hud().prompt == "Use");
    GameInput in;
    in.use = true;
    r.run(1 / 60.0, in);
    r.run(0.2);
    CHECK(!laserGateOf(r.game->world().find("gate"))->powered());
    CHECK(r.game->hud().prompt.empty());
}

TEST(a_facing_trigger_follows_the_players_eyes) {
    Rig r;
    CHECK(r.start(entity("t", "idTrigger_Facing", "clipModelInfo = { clipModelName = \"test/box\"; } facingTarget = \"spot\";\n" + target("mark")) +
                  entity("spot", "idInfo_Trigger_Facing_Target", at(0, 800, 90) + "radius = { value = 80; }") + entity("mark", "idTarget_Count", "call = \"seen\";")));
    r.run(0.5);
    CHECK(r.logged("seen") == 0);
    GameInput in;
    in.yaw = kPi / 2;
    r.run(1 / 60.0, in);
    r.run(0.1);
    CHECK(r.logged("seen") > 0);
}

TEST(a_failed_mission_is_told_and_not_saved) {
    Rig r;
    CHECK(r.start(entity("fail", "idTarget_RestartMapForMissionFailure", "")));
    r.run(1);
    CHECK(r.game->calm() && !r.game->failed());
    r.game->world().activateByName("fail", kNoEntity);
    r.run(1);
    CHECK(!r.game->calm() && !r.game->failed() && r.game->hud().title == "Mission failed");
    r.run(5);
    CHECK(r.game->failed());
    std::string error;
    CHECK(r.game->start({}, error) && !r.game->failed() && r.game->hud().title.empty());
}

TEST(nothing_is_saved_between_a_failed_job_and_the_start_over) {
    for (const bool restarts : {true, false}) {
        Rig r;
        CHECK(r.start(entity("lose", "idTarget_Job", "jobDecl = \"jobs/test/one\"; action = \"TARGETJOB_FAILED\";") + (restarts ? entity("fail", "idTarget_RestartMapForMissionFailure", "") : "")));
        r.run(1);
        CHECK(r.game->calm());
        r.game->world().activateByName("lose", kNoEntity);
        r.run(1);
        CHECK(r.logged("JobChanged") == 1);
        CHECK(r.game->calm() == !restarts && r.game->canLeave() == !restarts);
        r.run(25);  // it did not start over after all
        CHECK(r.game->calm());
    }
}

TEST(the_health_of_a_target_is_shown) {
    Rig r;
    CHECK(r.start(entity("tell", "idTarget_ShowTargetHealth", "trackedTargets = { num = 1; item[0] = \"friend\"; }") + entity("friend", "idAI2", at(900, 0, 0) + "health = 100; maxHealth = 100;")));
    r.run(0.2);
    CHECK(r.game->hud().objective.find('%') == std::string::npos);
    World& w = r.game->world();
    w.activateByName("tell", kNoEntity);
    r.run(0.1);
    w.damage(w.find("friend")->id, 25, kNoEntity);
    r.run(0.05);
    CHECK(r.game->hud().objective.find("75 %") != std::string::npos);
}

TEST(static_entities_are_solid) {
    Rig r;
    CHECK(r.start(entity("crate", "idStaticEntity", at(150, 0, 0) + "clipModelInfo = { type = \"CLIPMODEL_CUSTOM\"; clipModelName = \"test/crate\"; }")));
    r.run(0.3);
    r.run(2, forward());
    CHECK(r.game->playerFeet().x < 120);
}

// A lift that the level's script sends up and down again, and somebody who stands on it.
TEST(a_scripted_lift_carries_the_player) {
    Rig r;
    r.assets.script = "object up_and_down { void onTrigger( entity activator ); };\n"
                      "void up_and_down::onTrigger( entity activator ) {\n"
                      "  self.time( 2 ); self.accelTime( 0.5 ); self.decelTime( 0.5 );\n"
                      "  self.move( DIR_UP, 300 ); sys.waitFor( self ); sys.wait( 1 ); self.move( DIR_DOWN, 300 );\n"
                      "}\n";
    CHECK(r.start(entity("world", "idWorldspawn", "") + entity("lift", "idMover", at(0, 0, -88) + "clipModelInfo = { type = \"CLIPMODEL_CUSTOM\"; clipModelName = \"test/crate\"; } scriptObject = { type = \"up_and_down\"; }")));
    r.run(0.5);
    const float low = r.game->playerFeet().z;
    r.game->world().activateByName("lift", r.game->world().player());
    r.run(2.5);
    CHECK_NEAR(r.game->playerFeet().z, low + 300, 1.0);
    r.run(3.5);
    CHECK_NEAR(r.game->playerFeet().z, low, 1.0);
}

TEST(a_lift_takes_the_player_along) {
    Rig r;
    CHECK(r.start(entity("lift", "idMover", at(0, 0, -60) + "clipModelInfo = { clipModelName = \"test/crate\"; } ")));
    r.game->placePlayer({0, 0, 32}, 0);
    r.run(0.5);
    CHECK(std::fabs(r.game->playerFeet().z - 30) < 2);
    Entity* e = r.game->world().find("lift");
    MoverLogic* m = moverOf(e);
    m->setTimes(2, 0.5f, 0.5f), m->moveTo(r.game->world(), *e, e->origin + Vec3{40, 0, 200});
    const Vec3 before = r.game->playerFeet();
    r.run(2.5);
    CHECK(std::fabs(r.game->playerFeet().z - before.z - 200) < 3 && std::fabs(r.game->playerFeet().x - before.x - 40) < 2);
    m->rotateBy(r.game->world(), *e, 0, 90, 0);
    const float yaw = r.game->yaw();
    r.run(2.5);
    CHECK(std::fabs(std::remainder(r.game->yaw() - yaw - kPi / 2, 2 * kPi)) < 0.02f);
    m->moveTo(r.game->world(), *e, e->origin - Vec3{0, 0, 200});
    r.run(1);
    CHECK(r.game->playerFeet().z < before.z + 150);
    r.run(1.5);
    CHECK(std::fabs(r.game->playerFeet().z - before.z) < 3);
}

TEST(a_lift_takes_enemies_along) {
    Rig r;
    CHECK(r.start(entity("lift", "idMover", at(0, 0, -60) + "clipModelInfo = { clipModelName = \"test/crate\"; } ") + entity("rider", "idAI2", at(0, 0, 32) + facing(1, 0) + carries("weapon/pistol"))));
    r.game->placePlayer({-900, 0, 32}, kPi);  // behind his back
    r.run(0.5);
    const Entity* rider = r.game->world().find("rider");
    const float before = rider->origin.z;
    Entity* e = r.game->world().find("lift");
    MoverLogic* m = moverOf(e);
    m->setTimes(2, 0.5f, 0.5f), m->moveTo(r.game->world(), *e, e->origin + Vec3{0, 0, 400});
    r.run(2.5);
    CHECK(std::fabs(rider->origin.z - before - 400) < 3);
    m->moveTo(r.game->world(), *e, e->origin - Vec3{0, 0, 400});
    r.run(2.5);
    CHECK(std::fabs(rider->origin.z - before) < 3);
}

TEST(who_dies_on_a_lift_wakes_up_on_it) {
    Rig r;
    CHECK(r.start(entity("lift", "idMover", at(0, 0, -60) + "clipModelInfo = { clipModelName = \"test/crate\"; } ")));
    r.game->placePlayer({0, 0, 32}, 0);
    r.run(8);  // a quiet moment to come back to
    const float before = r.game->playerFeet().z;
    Entity* e = r.game->world().find("lift");
    MoverLogic* m = moverOf(e);
    m->setTimes(2, 0.5f, 0.5f), m->moveTo(r.game->world(), *e, e->origin + Vec3{0, 0, 600});
    r.run(1.5);
    r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
    for (int i = 0; i < 20 * 60 && (i < 60 || !r.game->playerAlive()); ++i) r.game->step({});
    r.run(1);
    CHECK(r.game->playerAlive() && std::fabs(r.game->playerFeet().z - before - 600) < 3);
}

TEST(who_got_on_a_lift_does_not_wake_up_where_it_was) {
    Rig r;
    CHECK(r.start(entity("lift", "idMover", at(0, 0, -60) + "clipModelInfo = { clipModelName = \"test/crate\"; } ")));
    r.game->placePlayer({-600, 0, 0}, 0);
    r.run(8);  // the quiet moment is before that
    r.game->placePlayer({0, 0, 32}, 0);
    r.run(0.5);
    const float before = r.game->playerFeet().z;
    Entity* e = r.game->world().find("lift");
    MoverLogic* m = moverOf(e);
    m->setTimes(2, 0.5f, 0.5f), m->moveTo(r.game->world(), *e, e->origin + Vec3{0, 0, 600});
    r.run(1);
    r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
    for (int i = 0; i < 20 * 60 && (i < 60 || !r.game->playerAlive()); ++i) r.game->step({});
    r.run(1);
    CHECK(r.game->playerAlive() && std::fabs(r.game->playerFeet().z - before - 600) < 3);
}

TEST(a_lift_lets_go_of_whom_a_script_takes_away) {
    Rig r;
    CHECK(r.start(entity("lift", "idMover", at(0, 0, -60) + "clipModelInfo = { clipModelName = \"test/crate\"; } ") + entity("later", "idTarget_Count", "delay = 0.2; targets = { num = 1; item[0] = \"away\"; } ") +
                  entity("away", "idTarget_Teleport", at(300, 0, 0) + "targetActivator = true; ")));
    r.game->placePlayer({0, 0, 32}, 0);
    r.run(0.5);
    World& w = r.game->world();
    Entity* e = w.find("lift");
    MoverLogic* m = moverOf(e);
    m->setTimes(2, 0, 0), m->moveTo(w, *e, e->origin + Vec3{0, 0, 200});
    r.run(0.5);
    w.activateByName("later", w.player());
    r.run(0.5);
    CHECK(std::fabs(r.game->playerFeet().x - 300) < 2 && r.game->playerFeet().z < 20);
}

TEST(a_script_holds_and_spares_the_player) {
    Rig r;
    CHECK(r.start(""));
    World& w = r.game->world();
    const auto tell = [&](const char* what, float value, const char* more = "") { w.emit(Event::Type::Signal, w.player(), kNoEntity, what, more, value), r.run(0.1); };
    GameInput go;
    go.forward = 1;
    w.get(w.player())->actor->unhurt = true;
    tell("hold player", 1), tell("fade", 1, "0.5");
    const Vec3 at = r.game->playerFeet();
    for (int i = 0; i < 60; ++i) r.game->step(go);
    w.damage(w.player(), 1000, kNoEntity);
    r.run(0.1);
    CHECK(length(r.game->playerFeet() - at) < 1 && r.game->playerAlive() && r.game->hud().fade > 0.99f);
    w.get(w.player())->actor->unhurt = false;
    tell("hold player", 0), tell("fade", 0, "0.2");
    for (int i = 0; i < 60; ++i) r.game->step(go);
    CHECK(length(r.game->playerFeet() - at) > 50 && r.game->hud().fade < 0.01f);
    w.damage(w.player(), 1000, kNoEntity);
    r.run(0.1);
    CHECK(!r.game->playerAlive());
}

// The player's own turrets are of the same class as those of the levels.
TEST(a_turret_of_the_level_hears_about_its_power) {
    Rig r;
    CHECK(r.start(entity("turret", "idTurret", at(300, 0, 0))));
    const auto* l = dynamic_cast<const PoweredLogic*>(r.game->world().find("turret")->logic.get());
    CHECK(l && l->powered());
    r.game->world().activateByName("turret", kNoEntity);
    r.run(0.2);
    CHECK(l && !l->powered());
}

TEST(who_is_shut_in_wakes_up_inside) {
    Rig r;
    CHECK(r.start(entity("door", "idDoor_Animated", at(0, 0, 0) + "playerUsable = false; clipModelInfo = { clipModelName = \"test/crate\"; }")));
    Entity* e = r.game->world().find("door");
    DoorLogic* d = dynamic_cast<DoorLogic*>(e->logic.get());
    d->open(r.game->world(), *e, kNoEntity);
    r.game->placePlayer({-150, 0, 0}, 0);
    r.run(6);  // the quiet moment is before it, the next one well after
    r.game->placePlayer({150, 0, 0}, 0);
    r.run(0.5);
    const auto dies = [&] {
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        for (int i = 0; i < 20 * 60 && (i < 60 || !r.game->playerAlive()); ++i) r.game->step({});
        return r.game->playerFeet().x;
    };
    CHECK(dies() < -100);
    r.game->placePlayer({150, 0, 0}, 0);
    r.run(0.5);
    d->close(r.game->world(), *e);
    r.run(0.5);
    CHECK(dies() > 100);
}

// A gate that a script lets down: the leaf hangs on what moves, and neither is a door.
TEST(who_is_shut_in_by_a_gate_wakes_up_inside) {
    for (const bool across : {true, false}) {
        Rig r;
        const std::string leaf = "clipModelInfo = { clipModelName = \"test/crate\"; }";
        const int y = across ? 0 : 400;
        CHECK(r.start(entity("gate", "idMover", at(0, y, 700) + leaf) + entity("leaf", "idDynamicEntity", at(0, y, 300) + "solid = true; " + leaf + " bindInfo = { bindParent = \"gate\"; }")));
        Entity* e = r.game->world().find("gate");
        CHECK(e && r.game->world().find("leaf")->bindParent == e->id);
        r.game->placePlayer({-150, 0, 0}, 0);
        r.run(6);
        r.game->placePlayer({150, 0, 0}, 0);
        r.run(0.2);
        MoverLogic* m = moverOf(e);
        m->setTimes(1, 0.5f, 0.5f), m->moveTo(r.game->world(), *e, e->origin - Vec3{0, 0, 300});
        r.run(1.5);
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        for (int i = 0; i < 20 * 60 && (i < 60 || !r.game->playerAlive()); ++i) r.game->step({});
        // One that comes down somewhere else changes nothing.
        CHECK(across ? r.game->playerFeet().x > 100 : r.game->playerFeet().x < -100);
    }
}
