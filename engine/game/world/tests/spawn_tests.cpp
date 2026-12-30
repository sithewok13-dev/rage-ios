// Enemies that come into the level during play.
#include "engine/game/world/entities_spawn.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

const char* kDefs = "entityDefs = { num = 1; item[0] = { name = \"raider\"; text = \"generated/maps/test/raider.decl\"; } }\n";

struct SpawnRig : Rig {
    SpawnRig() {
        files["maps/test/raider"] =
            "{ class = \"idAI2\"; expandInheritance = false; edit = { health = 60; hide = true; targets = { num = 1; item[0] = \"path_1\"; }"
            " aiEditable = { groupName = \"old\"; } } }";
    }
    // Calls the spawner so many times, some steps apart.
    void call(const char* name, int times, double apart = 0.1) {
        for (int i = 0; i < times; ++i) world.activateByName(name, world.player()), run(apart);
    }
    void run(double seconds) {
        for (int n = int(ticksFor(seconds)); n > 0; --n) world.step();
    }
    std::vector<Entity*> made() {
        std::vector<Entity*> out;
        for (const Entity& e : world.entities())
            if (e.active && !e.removed && e.className == "idAI2") out.push_back(world.get(e.id));
        return out;
    }
    // Out of the way of the next.
    void clear() {
        for (Entity* e : made()) world.setTransform(e->id, e->origin + Vec3{500, 0, 0}, Axis());
    }
};

}  // namespace

TEST(a_spawner_works_once_unless_told_otherwise) {
    SpawnRig r;
    CHECK(r.load(entity("one", "idTarget_Spawn", at(0, 0, 0) + targets({"raider"}) + kDefs) +
                 entity("three", "idTarget_Spawn", at(0, 1000, 0) + targets({"raider"}) + kDefs + "spawnEditable = { maxCount = 3; }") +
                 entity("many", "idTarget_Spawn", at(0, 2000, 0) + targets({"raider"}) + kDefs + "spawnEditable = { maxCount = 0; }")));
    r.world.spawnPlayer();
    r.call("one", 3, 1);
    CHECK(r.made().size() == 1);
    Entity& e = *r.made()[0];
    CHECK(e.present() && e.actor && e.actor->health == 60 && e.origin.y == 0 && lastSpawned(r.world, r.world.find("one")->id) == e.id);
    CHECK(e.targets.empty());  // the pattern's own are not for it
    r.clear();
    for (int i = 0; i < 5; ++i) r.call("three", 1, 0.5), r.clear();
    CHECK(r.made().size() == 4);
    for (int i = 0; i < 7; ++i) r.call("many", 1, 0.5), r.clear();
    CHECK(r.made().size() == 11);
}

TEST(a_spawner_waits_for_its_time_and_for_room) {
    SpawnRig r;
    CHECK(r.load(entity("slow", "idTarget_Spawn", at(0, 0, 0) + targets({"raider"}) + kDefs + "spawnEditable = { maxCount = 0; minSpawnInterval = 2000; maxSpawnInterval = 3000; }") +
                 entity("tight", "idTarget_Spawn", at(0, 1000, 0) + targets({"raider"}) + kDefs + "spawnEditable = { maxCount = 0; }")));
    r.world.spawnPlayer();
    r.call("slow", 2, 0.5);
    CHECK(r.made().size() == 1);
    r.clear();
    r.run(0.5);
    CHECK(r.made().size() == 1);
    r.run(3);
    CHECK(r.made().size() == 2);
    // Somebody stands there: the next one comes when he has gone, or after a while all the same.
    r.call("tight", 2, 1);
    CHECK(r.made().size() == 3);
    r.clear();
    r.run(0.5);
    CHECK(r.made().size() == 4);
    r.call("tight", 1, 14);
    CHECK(r.made().size() == 5);
}

TEST(nobody_appears_at_the_back_of_the_player) {
    using Sight = World::Sight;
    // Whether somebody has come after so many seconds.
    const auto comes = [](const char* flag, Vec3 spot, Sight sight, double seconds) {
        SpawnRig r;
        CHECK(r.load(entity("door", "idTarget_Spawn", at(int(spot.x), int(spot.y), int(spot.z)) + targets({"raider"}) + kDefs + "spawnEditable = { " + flag + " }")));
        r.world.spawnPlayer();
        r.world.setTransform(r.world.player(), {0, 0, 0}, Axis());
        r.world.setSight([sight](Vec3) { return sight; });
        r.call("door", 1, seconds);
        return r.made().size() == 1;
    };
    const char *const safe = "safeSpawnFlag = true;", *const plain = "";
    // With the flag a while passes, without it only his back matters.
    CHECK(!comes(safe, {100, 0, 0}, Sight::None, 2) && comes(safe, {100, 0, 0}, Sight::None, 14) && comes(safe, {400, 0, 0}, Sight::Aside, 0.5));
    CHECK(comes(plain, {100, 0, 0}, Sight::Ahead, 0.5) && comes(plain, {100, 0, 0}, Sight::None, 0.5));
    CHECK(comes(plain, {400, 0, 0}, Sight::Aside, 0.5) && comes(plain, {100, 0, -150}, Sight::Aside, 0.5));
    CHECK(!comes(plain, {100, 0, 0}, Sight::Aside, 30) && !comes(safe, {100, 0, 0}, Sight::Aside, 30));
    // As soon as he has turned he comes.
    SpawnRig r;
    CHECK(r.load(entity("door", "idTarget_Spawn", at(100, 0, 0) + targets({"raider"}) + kDefs)));
    r.world.spawnPlayer();
    r.world.setTransform(r.world.player(), {0, 0, 0}, Axis());
    Sight sight = Sight::Aside;
    r.world.setSight([&sight](Vec3) { return sight; });
    r.call("door", 1, 20);
    CHECK(r.made().empty());
    sight = Sight::Ahead;
    r.run(0.5);
    CHECK(r.made().size() == 1);
}

TEST(no_more_than_a_dozen_fight_at_a_time) {
    SpawnRig r;
    CHECK(r.load(entity("many", "idTarget_Spawn", at(0, 0, 0) + targets({"raider"}) + kDefs + "spawnEditable = { maxCount = 0; }")));
    r.world.spawnPlayer();
    for (int i = 0; i < 12; ++i) {
        r.call("many", 1, 0.5);
        for (Entity* e : r.made()) r.world.setInCombat(e->id, true);
        r.clear();
    }
    CHECK(r.made().size() == 12);
    r.call("many", 1, 20);
    CHECK(r.made().size() == 12);
    r.world.damage(r.made()[3]->id, 1000, r.world.player());
    r.run(0.5);
    CHECK(r.made().size() == 13);
}

TEST(a_spawner_says_what_is_different) {
    SpawnRig r;
    CHECK(r.load(entity("spot", "idTarget_Spawn_Target", at(300, 40, 5)) + entity("told", "idTarget_Count", "call = \"he_died\";") +
                 entity("s", "idTarget_Spawn", at(0, 0, 0) + targets({"raider"}) + kDefs +
                                                   "spawnEditable = { spawnAt = \"spot\"; copyTargets = true; groupName = \"new\"; deathTrigger = \"told\";"
                                                   " additionalTargets = { num = 1; item[0] = \"path_9\"; } }")));
    r.world.spawnPlayer();
    r.call("s", 1);
    CHECK(r.made().size() == 1);
    Entity& e = *r.made()[0];
    CHECK(e.origin.x == 300 && e.origin.z == 5 && e.actor->group == "new");
    CHECK(e.targets.size() == 2 && e.targets[0] == "path_1" && e.targets[1] == "path_9");
    r.world.takeEvents();
    r.world.damage(e.id, 1000, r.world.player());
    r.run(0.1);
    bool told = false;
    for (const Event& v : r.world.takeEvents()) told |= v.type == Type::ScriptCall && v.text == "he_died";
    CHECK(told);
}

TEST(spawners_go_on_after_a_break) {
    const std::string level = entity("two", "idTarget_Spawn", at(0, 0, 0) + targets({"raider"}) + kDefs + "spawnEditable = { maxCount = 2; }");
    SpawnRig r;
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.call("two", 1, 0.5);
    r.clear();
    const std::vector<uint8_t> saved = r.world.saveState();
    SpawnRig s;
    WorldOptions o;
    o.state = &saved, o.resume = true;
    CHECK(s.load(level, o));
    CHECK(s.made().size() == 1 && lastSpawned(s.world, s.world.find("two")->id) == s.made()[0]->id);
    s.call("two", 3, 0.5);
    CHECK(s.made().size() == 2);
}

TEST(places_to_go_round_can_be_switched) {
    SpawnRig r;
    CHECK(r.load(entity("off", "idAASObstacle", at(0, 0, 0)) + entity("on", "idAASObstacle", at(0, 0, 0) + "startOn = true;")));
    r.world.spawnPlayer();
    CHECK(!r.world.find("off")->present() && r.world.find("on")->present());
    r.call("off", 1), r.call("on", 1);
    CHECK(r.world.find("off")->present() && !r.world.find("on")->present());
}
