// Tests of the training with wingsticks. Everything here is made up.
#include "engine/game/play/projectile.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

constexpr float kTick = 1 / 60.0f;

void stock(Rig& r) {
    for (const std::string n : {"wingstick", "practice"}) {
        r.files["throwable/throwable/" + n] = "{ edit = { projectileDecl = \"" + n + "\"; maxCount = 9; } }";
        r.files["projectile/" + n] = "{ edit = { hitscan = false; maxRange = 1500; damageDecl = \"w\"; notHitscanInfo = { speed = 900; entityDef = \"w\"; isRetrievable = " +
                                     std::string(n == "wingstick" ? "true" : "false") + "; wingstickInfo = { a = 1; } } } }";
    }
    r.files["entitydef/w"] = "{ edit = { inventoryItem = \"throwable/wingstick\"; } }";
    r.files["damage/w"] = "{ edit = { maxDamage = 100; } }";
}

std::string range(const std::string& more = "") {
    // The board lies on its face with the hinge towards the player.
    const std::string board = "clipModelInfo = { clipModelName = \"test/leaf\"; } points = 2; popupAngle = 90; popupAngleToRotateAround = \"RA_PITCH\"; popupSettings = { popupSpeed = 45; downSpeed = 30; }\n"
                              "spawnOrientation = { mat = { mat[0] = { x = 0; z = -1; } mat[1] = { y = 1; } mat[2] = { x = 1; z = 0; } } }\n";
    return entity("game", "idMiniGameVolume_Wingstick",
                  at(100, 0, 0) + "wingStickDecl = \"throwable/practice\"; gameLength = 12; goalPoints = 6; minDelayBetweenThrows = 1500; maxYaw = 45; maxPitch = 45; bindTarget = \"spot\"; teleportPlayerBack = true;"
                                  " teleportPos = \"back\"; targetPopup = { num = 3; item[0] = \"a\"; item[1] = \"b\"; item[2] = \"nowhere\"; }\n" + more) +
           entity("spot", "idInfo", at(100, 0, 0)) + entity("back", "idInfo", at(-300, 40, 0)) + entity("a", "idWingStickGameTarget", at(800, 200, 60) + board) +
           entity("b", "idWingStickGameTarget", at(800, -200, 60) + board) + entity("go", "idTarget_Count", "repeat = true; " + target("game"));
}

void begin(Rig& r) {
    r.game->world().activateByName("go", r.game->world().player());
    r.run(0.1);
}

// Looks at what is up and throws.
void play(Rig& r, double seconds) {
    for (const double end = r.game->seconds() + seconds; r.game->seconds() < end;) {
        GameInput in;
        if (!r.game->dummies.empty()) {
            const Vec3 d = r.game->dummies[0].at - r.game->playerEye();
            in.yaw = std::remainder(std::atan2(d.y, d.x) - r.game->yaw(), 2 * kPi), in.pitch = std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y)) - r.game->pitch();
            in.fire = int(r.game->seconds() * 60) % 2 == 0;
        }
        r.run(kTick, in);
    }
}

}  // namespace

TEST(the_training_is_won_by_hitting_enough_targets) {
    Rig r;
    stock(r);
    CHECK(r.start(range()));
    r.game->give("throwable/wingstick", 2);
    begin(r);
    CHECK(length(r.game->playerFeet() - Vec3{100, 0, 0}) < 2 && r.game->hud().objective == "Get ready");
    // Held where he is, and no further round than the level says.
    GameInput in;
    in.forward = 1, in.jump = true, in.yaw = 3;
    r.run(0.5, in);
    CHECK(length(r.game->playerFeet() - Vec3{100, 0, 0}) < 2 && std::fabs(r.game->yaw() - kPi / 4) < 0.01f);
    play(r, 11);
    CHECK(r.logged("wingstick game won") == 1 && r.logged("6 points") == 1);
    CHECK(length(r.game->playerFeet() - Vec3{-300, 40, 0}) < 4);
    // What was thrown there is not his.
    CHECK(r.game->inventory().count("throwable/practice") == 0 && r.game->inventory().count("throwable/wingstick") == 2 && r.game->inventory().throwable() == "throwable/wingstick");
    r.run(1);
    CHECK(r.game->dummies.empty() && std::fabs(r.game->world().find("a")->axis.x.z + 1) < 0.001f);  // lies down again
}

TEST(the_training_is_lost_when_time_is_up_and_can_be_tried_again) {
    Rig r;
    stock(r);
    CHECK(r.start(range()));
    begin(r);
    r.run(4);
    CHECK(r.game->dummies.size() == 1 && r.game->dummies[0].at.z > 100);  // it stands
    r.run(12);
    CHECK(r.logged("wingstick game lost") == 1 && r.logged("wingstick game won") == 0 && r.game->dummies.empty());
    begin(r);
    play(r, 12);
    CHECK(r.logged("wingstick game starts") == 2 && r.logged("wingstick game won") == 1);
}

TEST(a_training_without_targets_does_not_begin) {
    Rig r;
    stock(r);
    CHECK(r.start(entity("game", "idMiniGameVolume_Wingstick", at(100, 0, 0) + "targetPopup = { num = 1; item[0] = \"gone\"; }") + entity("go", "idTarget_Count", target("game"))));
    begin(r);
    GameInput in;
    in.forward = 1;
    r.run(1, in);
    CHECK(r.logged("no targets for game") == 1 && r.game->playerFeet().x > 60);
}
