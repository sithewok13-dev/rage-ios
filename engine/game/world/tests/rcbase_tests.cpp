// Animated doors and stores for bomb cars, in made-up levels.
#include "engine/game/world/entities_rcbase.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

TEST(an_animated_door_opens_with_its_clip) {
    Rig r;
    CHECK(r.load(entity("start", "idPlayerStart", at(0, 0, 0)) + entity("door", "idDoor_Animated", at(100, 0, 0) + "locked = true; opensWhenUnlocked = true; requiredKey = \"inventory/card\"; forceUnusableWhenOpened = true;") +
                 entity("shut", "idDoor_Animated", at(300, 0, 0) + "playerUsable = false;")));
    r.world.spawnPlayer("start");
    Entity& door = *r.world.find("door");
    auto* logic = dynamic_cast<JointDoorLogic*>(door.logic.get());
    CHECK(logic && logic == doorOf(&door));
    logic->setSeconds(1);
    const Vec3 before = door.axis.x;
    CHECK(std::string(r.world.promptOf(door)) == "Locked" && !r.world.promptOf(*r.world.find("shut")));
    r.world.use(door.id, r.world.player());
    for (int i = 0; i < 10; ++i) r.world.step();
    CHECK(logic->locked() && logic->angle() == 0);
    int cards = 1;
    r.world.setPlayerQuery({[&](const std::string& item) { return item == "inventory/card" ? cards : 0; }, [](const std::string&) { return 0; }});
    r.world.use(door.id, r.world.player());
    for (int i = 0; i < 30; ++i) r.world.step();
    CHECK(logic->angle() > 0.4f && logic->angle() < 0.6f);
    for (int i = 0; i < 600; ++i) r.world.step();
    CHECK(logic->angle() == 1 && logic->state() == DoorLogic::State::Open && !r.world.promptOf(door));  // stays open
    CHECK(length(door.axis.x - before) < 1e-6f);
    logic->close(r.world, door);
    for (int i = 0; i < 70; ++i) r.world.step();
    CHECK(logic->angle() == 0 && logic->state() == DoorLogic::State::Closed);
}

TEST(only_a_bomb_car_blows_up_a_store_and_once) {
    Rig r;
    CHECK(r.load(entity("start", "idPlayerStart", at(0, 0, 0)) + entity("store", "idTrigger_RcBombcar_Damage", at(500, 0, 0) + "cinimaticViewPoint = \"eye\"; targets = { num = 1; item[0] = \"bang\"; }") +
                 entity("bang", "idTarget_Count", "count = 1; repeat = true; call = \"bang\";") + entity("eye", "idInfo", at(0, 0, 50))));
    r.world.spawnPlayer("start");
    r.world.takeEvents();
    CHECK(bombCarWentOff(r.world, {100, 0, 0}, 200, r.world.player()) == 0);
    int bangs = 0, watched = 0;
    for (int n = 0; n < 2; ++n) {
        CHECK(bombCarWentOff(r.world, {400, 0, 0}, 200, r.world.player()) == 1);
        for (int i = 0; i < 5; ++i) r.world.step();
        for (const Event& e : r.world.takeEvents()) {
            bangs += e.type == Event::Type::ScriptCall && e.text == "bang";
            watched += e.type == Event::Type::Signal && e.text == "watch" && e.text2 == "eye";
        }
    }
    CHECK(bangs == 1 && watched == 1);
}
