// Enemies' bomb cars and stores that only the player's own blows up, in a made-up level without models.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

struct Base : Rig {
    explicit Base(std::vector<rig::Box> level = {}) : Rig(std::move(level)) {
        const auto edit = [](const std::string& f) { return "{ edit = { " + f + " } }"; };
        files["inventoryitem/vehicle/rcbombcontroller"] = edit("maxCount = 9; entityDef = \"vehicle/car\";");
        files["entitydef/vehicle/car"] = "{ class = \"idVehicle_Car\"; edit = { health = 12; remoteRange = 1000; remoteStaticRange = 300; startingWeapons = { num = 1; item[0] = \"weapon/bomb\"; } } }";
        files["vehicleweapon/weapon/bomb"] = edit("initialAmmoDecl = \"ammo/bomb\";");
        files["ammo/ammo/bomb"] = edit("projectileDecl = \"bomb\";");
        files["projectile/bomb"] = edit("hitscan = false; splashDamageDecl = \"bomb\";");
        files["damage/bomb"] = edit("maxDamage = 60; radius = 400;");
        auto car = std::make_shared<GameAssets::Car>();
        for (const Vec3 hub : {Vec3{12, 9, 5}, {12, -9, 5}, {-12, 9, 5}, {-12, -9, 5}}) {
            WheelSpec w;
            w.hub = hub, w.radius = 5;
            w.steering = hub.x > 0 ? 1.0f : 0.0f, w.up = 4, w.down = 2;
            car->spec.wheels.push_back(w);
        }
        car->spec.box = {{-18, -8, 4}, {18, 8, 14}};
        car->spec.centreOfMass = {0, 0, 6};
        car->spec.maxSpeed = 400;
        assets.bombCars["vehicle/car"] = car;
    }
    static std::string enemy(const std::string& more) {
        return entity("car", "idVehicleAI", at(900, 0, 0) + facing(-1, 0) + "setup = { controlVehicle = { vehicleDef = \"vehicle/car\"; } death = { trigger = \"over\"; } engage = { guard = { num = 1; item[0] = { engageDist = 2000; } } } } " + more) +
               entity("over", "idTarget_Count", at(0, 0, 0) + "count = 1; repeat = true; call = \"over\";") +
               entity("send", "idTarget_VehicleAi", at(0, 0, 0) + "state = \"FORCE_PLAYER_ENEMY\"; targets = { num = 1; item[0] = \"car\"; }");
    }
};

}  // namespace

TEST(a_bomb_car_of_the_enemy_waits_until_it_is_sent) {
    Base r;
    CHECK(r.start(Base::enemy("")));
    r.run(3);
    CHECK(r.logged("a bomb car") == 0);
    r.game->world().activateByName("send", r.game->world().player());
    r.run(8);
    CHECK(r.logged("a bomb car comes") == 1 && r.logged("a bomb car goes off") == 1);
    CHECK(r.game->hud().health < 100 && r.game->hud().health > 0);
    CHECK(!r.game->world().find("car"));
}

TEST(a_bomb_car_that_is_awake_comes_by_itself) {
    Base r;
    CHECK(r.start(Base::enemy("startActive = true;")));
    r.run(8);
    CHECK(r.logged("a bomb car comes") == 1 && r.logged("a bomb car goes off") == 1);
}

TEST(only_the_players_bomb_car_blows_up_a_store_and_he_sees_it) {
    Base r;
    CHECK(r.start(entity("store", "idTrigger_RcBombcar_Damage", at(160, 0, 0) + "cinimaticViewPoint = \"eye\";") + entity("eye", "idInfo", at(-50, 700, 60) + facing(0, -1))));
    ProjectileDef bomb;
    CHECK(readProjectile(*r.assets.decls, "bomb", bomb));
    r.game->explode(bomb, {600, 0, 10}, r.game->world().player());  // too far
    r.game->explode(bomb, {160, 0, 10}, kNoEntity);                // not his
    r.run(0.1);
    CHECK(r.logged("blew up") == 0);
    r.game->explode(bomb, {160, 0, 10}, r.game->world().player());
    r.run(0.2);
    CHECK(r.logged("blew up 1") == 1);
    CHECK(std::fabs(r.game->view().eye.y - 700) < 1);
    r.run(5);
    CHECK(std::fabs(r.game->view().eye.y) < 50);
}

// A level that goes on for hours is saved hundreds of times.
TEST(saving_again_and_again_does_not_make_the_save_grow) {
    Base r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(r.start(Base::enemy(""), o));
    const auto kept = [&]() -> size_t {
        r.game->store();
        for (const auto& [key, bytes] : story.extras())
            if (key.find("part rcbase") == 0) return bytes.size();
        return 0;
    };
    const size_t once = kept();
    CHECK(once > 0);
    for (int i = 0; i < 300; ++i) CHECK(kept() == once);
    // It is still known where it went.
    r.game->world().activateByName("send", r.game->world().player());
    r.run(8);
    CHECK(r.logged("a bomb car goes off") == 1 && kept() == once);
    CHECK(r.start(Base::enemy(""), o));
    r.run(8);
    CHECK(r.logged("a bomb car goes off") == 1);
}
