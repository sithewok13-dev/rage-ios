// The machinery of a level in the hands of the player: shots at cores and barrels, screens, failure.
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
    CHECK(r.start(entity("t", "idTrigger_Facing", "clipModelInfo = { clipModelName = \"box\"; } facingTarget = \"spot\";\n" + target("mark")) +
                  entity("spot", "idInfo_Trigger_Facing_Target", at(0, 800, 90) + "radius = { value = 80; }") + entity("mark", "idTarget_Count", "call = \"seen\";")));
    if (!r.game->world().find("t")->clip) return;  // no such volume in this rig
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

TEST(the_health_of_a_target_is_shown) {
    Rig r;
    CHECK(r.start(entity("tell", "idTarget_ShowTargetHealth", "trackedTargets = { num = 1; item[0] = \"friend\"; }") + entity("friend", "idAI2", at(900, 0, 0) + "health = 100; maxHealth = 100;")));
    r.run(0.2);
    CHECK(r.game->hud().objective.find('%') == std::string::npos);
    World& w = r.game->world();
    w.activateByName("tell", kNoEntity);
    r.run(0.1);
    w.damage(w.find("friend")->id, 25, kNoEntity);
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
