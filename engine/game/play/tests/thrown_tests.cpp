// Off a vehicle that one sits on: over its handlebars when it runs into something.
#include "engine/game/play/tests/rig.h"

using namespace rig;
using namespace rage;
using namespace rage::game;

namespace {

// A guard rail at x = 1500. The invisible wall on it goes up to `wall`, and behind it may be a gorge.
struct Rail : Rig {
    explicit Rail(float wall, bool easily = true, float behind = 0) {
        std::vector<Box> level = {{{-20000, -20000, -50}, {1510, 20000, 0}}, {{1510, -20000, behind - 50}, {20000, 20000, behind}}, {{1500, -4000, 0}, {1510, 4000, 60}}};
        if (wall > 0) level.push_back({{1498, -4000, 60}, {1512, 4000, wall}, kContentsPlayerClip | kContentsVehicleClip});
        assets.solids.build(boxes(level));
        assets.car = std::make_shared<GameAssets::Car>();
        assets.car->entity = "car";
        VehicleSpec& s = assets.car->spec;
        s.entityDef = "vehicle/quad", s.throwsDriver = easily;
        for (const Vec3 hub : {Vec3{40, 35, 19}, {40, -35, 19}, {-33, 35, 19}, {-33, -35, 19}}) {
            WheelSpec w;
            w.joint = "wheel", w.hub = hub, w.radius = 19, w.steering = hub.x > 0 ? 1.0f : 0.0f;
            s.wheels.push_back(w);
        }
        CHECK(start(entity("car", "idVehicle_Car", at(200, 0, 10)) + entity("goal", "idTrigger", at(1700, 0, 0) + "vehicleOccupantCanActivate = true; clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 40; y = 300; z = 400; } }\n" + target("scored")) +
                    entity("scored", "idTarget_Relay", at(0, 0, 0))));
        game->seat(*assets.car, {-1500, 0, 10}, 0);
    }
    // At it, until he sits no more or it has come to rest.
    void ram(float speed) {
        GameInput in;
        for (int i = 0; i < 60 * 12 && game->driving(); ++i) {
            in.forward = game->car()->vehicle.speed() < speed ? 1.0f : 0.0f;
            run(1 / 60.0, in);
        }
    }
};

}  // namespace

TEST(a_crash_throws_one_over_the_handlebars) {
    Rail r(0);
    r.ram(900);
    CHECK(!r.game->driving() && r.logged("thrown off the vehicle") == 1);
    const float health = r.game->hud().health;
    r.run(3);
    CHECK(r.game->playerFeet().x > 1700 && std::fabs(r.game->playerFeet().z) < 10 && r.game->playerAlive() && r.game->hud().health == health);
    CHECK(r.logged("back beside the vehicle") == 0);
}

TEST(who_is_thrown_past_an_invisible_wall_comes_back) {
    Rail r(1000);
    r.ram(900);
    CHECK(!r.game->driving());
    float farthest = 0;
    for (int i = 0; i < 180; ++i) r.run(1 / 60.0), farthest = std::max(farthest, r.game->playerFeet().x);
    CHECK(farthest > 1700 && r.logged("back beside the vehicle") == 1);
    CHECK(r.game->playerFeet().x < 1500 && r.game->playerAlive() && length(r.game->playerFeet() - r.game->car()->vehicle.position()) < 300);
    // On foot the wall holds him as before.
    r.game->placePlayer({1300, 0, 0}, 0);
    GameInput in;
    in.forward = 1, in.jump = true;
    r.run(3, in);
    CHECK(r.game->playerFeet().x < 1500);
}

TEST(who_is_thrown_into_a_gorge_comes_back_unhurt) {
    Rail r(0, true, -2500);
    const float health = r.game->hud().health;
    r.ram(900);
    r.run(5);
    CHECK(r.logged("back beside the vehicle") == 1 && r.game->playerFeet().x < 1500 && r.game->playerFeet().z > -10 && r.game->hud().health == health);
}

TEST(a_bump_or_a_seat_in_a_vehicle_throws_nobody) {
    Rail slow(0);
    slow.ram(350);
    CHECK(slow.game->driving() && slow.logged("thrown off the vehicle") == 0);
    // Too late on the brakes: a hard stop, but he stays on it.
    Rail late(0);
    late.ram(750);
    CHECK(late.game->driving() && late.logged("thrown off the vehicle") == 0);
    Rail held(0, false);
    held.ram(900);
    CHECK(held.game->driving() && held.logged("thrown off the vehicle") == 0);
}

// Whoever gives a task by radio would else be left behind with the place that the level gives the voice.
TEST(a_radio_comes_along_in_the_car) {
    Rail r(0);
    const auto cue = [&](bool everywhere) {
        r.game->takeSounds();
        r.game->tell("somebody/line", {-9000, 0, 0}, 7, everywhere);
        const auto s = r.game->takeSounds();
        CHECK(s.size() == 1);
        return s.empty() ? SoundCue() : s.back();
    };
    CHECK(r.game->driving());
    SoundCue c = cue(true);
    CHECK(!c.positioned && c.task && c.owner == 7);
    c = cue(false);
    CHECK(c.positioned && !c.task);
    r.ram(900);
    CHECK(!r.game->driving());
    c = cue(true);
    CHECK(c.positioned && c.task && c.position.x == -9000);
}

TEST(who_keeps_falling_on_it_hears_that_his_other_one_stands_more) {
    for (const int kind : {0, 1, 2, 3}) {  // has another; has none; this one is no such vehicle; long between the falls
        Rail r(0, kind != 2);
        auto other = std::make_shared<GameAssets::Car>();
        other->entity = "other", other->key = "inventory/keys/other", other->spec.entityDef = "vehicle/other";
        r.assets.laterCars.push_back(other);
        r.files["inventoryitem/inventory/keys/other"] = "{ edit = { maxCount = 1; } }";
        if (kind != 1) r.game->give("inventory/keys/other", 1, true);
        for (int fall = 1; fall <= 4; ++fall) {
            r.game->seat(*r.assets.car, {-1500, 0, 10}, 0);
            CHECK(r.game->driving());
            r.game->world().damage(r.game->world().player(), 1e6f, kNoEntity);
            r.run(0.1);
            CHECK(!r.game->playerAlive());
            for (int i = 0; i < 40 && !r.game->playerAlive(); ++i) r.run(0.5);
            CHECK(r.game->playerAlive());
            r.run(kind == 3 ? 320 : 8);
            CHECK(r.logged("hint own/bare_vehicle") == (kind == 0 && fall >= 3 ? 1 : 0));  // once
        }
    }
}
