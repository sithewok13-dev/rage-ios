// The classes of entities_common2.cpp.
#include "engine/game/world/entities_common2.h"

#include <set>

#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

namespace {

std::string mark(const char* name) { return entity(name, "idDynamicEntity", ""); }  // hidden once it was activated
struct CommonRig : Rig {
    CommonRig() {
        files["damage/boom"] = "{ edit = { maxDamage = 100; radius = 200; playerDamageScale = 0.5; } }";
    }
    bool set(const char* name) { return world.find(name)->hidden; }
};

}  // namespace

TEST(a_facing_trigger_waits_for_the_look) {
    CommonRig r;
    CHECK(r.load(entity("t", "idTrigger_Facing", kBox + "facingTarget = \"spot\"; " + targets({"m"})) +
                 entity("spot", "idInfo_Trigger_Facing_Target", at(1000, 0, 84) + "radius = { value = 100; }") + mark("m") +
                 entity("lost", "idTrigger_Facing", kBox + "facingTarget = \"nowhere\"; " + targets({"m"}))));
    r.world.spawnPlayer();
    r.put(0);
    r.world.setPlayerView({0, 0, 84}, {0, 1, 0});
    r.steps(5);
    r.world.setPlayerView({0, 0, 84}, {-1, 0, 0});
    r.steps(5);
    r.world.setPlayerView({0, 0, 84}, normalize(Vec3{1, 0.15f, 0}));
    r.steps(5);
    CHECK(!r.set("m"));
    r.world.setPlayerView({0, 0, 84}, normalize(Vec3{1, 0.05f, 0}));
    r.steps(2);
    CHECK(r.set("m"));
}

TEST(height_can_be_left_out_of_a_look) {
    for (const bool vertical : {true, false}) {
        CommonRig r;
        CHECK(r.load(entity("t", "idTrigger_Facing", kBox + "facingTarget = \"spot\"; " + targets({"m"})) +
                     entity("spot", "idInfo_Trigger_Facing_Target", at(1000, 0, 700) + "radius = { value = 100; } " + (vertical ? "" : "doVerticleTest = false;")) + mark("m")));
        r.world.spawnPlayer();
        r.put(0);
        r.steps(3);
        CHECK(r.set("m") == !vertical);
    }
}

TEST(a_damage_trigger_wants_its_kind_and_enough) {
    CommonRig r;
    CHECK(r.load(entity("t", "idTrigger_TakeDamage", kBox + "health = 20; damageDef = \"shock\"; alternativeDamageDefs = { num = 1; item[0] = \"emp\"; } " + targets({"m"})) + mark("m")));
    r.world.spawnPlayer();
    const auto shoot = [&](const char* kind, float amount) { return r.world.strikeAlong({-200, 0, 50}, {200, 0, 50}, {amount, kind, r.world.player()}); };
    r.put(0);
    r.steps(5);
    CHECK(!r.set("m"));
    CHECK(!shoot("bullet", 500));
    r.world.find("t")->touchable = false;  // as a script switches it off
    CHECK(!shoot("shock", 500));
    r.world.find("t")->touchable = true;
    CHECK(shoot("Shock", 15));
    r.steps(1);
    CHECK(!r.set("m"));
    CHECK(shoot("emp", 10));
    r.steps(1);
    CHECK(r.set("m"));
    CHECK(!shoot("emp", 100));  // once
}

TEST(a_damage_trigger_names_itself_unless_it_passes_the_attacker_on) {
    for (const bool passes : {false, true}) {
        CommonRig r;
        CHECK(r.load(entity("t", "idTrigger_TakeDamage", kBox + (passes ? "passAttackerToActivatedTargets = true; " : "") + targets({"m"})) + entity("m", "idTarget_Count", "call = \"heard\";")));
        r.world.spawnPlayer();
        r.take();
        r.world.strikeAlong({-200, 0, 50}, {200, 0, 50}, {5, "bullet", r.world.player()});
        r.steps(2);
        r.take();
        const EntityId by = passes ? r.world.player() : r.world.find("t")->id;
        CHECK(std::any_of(r.seen.begin(), r.seen.end(), [&](const Event& e) { return e.type == Event::Type::ScriptCall && e.text == "heard" && e.other == by; }));
    }
}

TEST(characters_set_off_a_damage_trigger_only_where_they_may) {
    for (const bool may : {false, true}) {
        CommonRig r;
        CHECK(r.load(entity("t", "idTrigger_TakeDamage", kBox + (may ? "aiCanActivate = true; " : "") + targets({"m"})) + mark("m") + entity("guard", "idAI2", at(900, 0, 0))));
        r.world.spawnPlayer();
        r.world.strikeAlong({-200, 0, 50}, {200, 0, 50}, {10, {}, r.world.find("guard")->id});
        r.steps(1);
        CHECK(r.set("m") == may);
    }
}

TEST(a_random_relay_takes_some_of_its_targets) {
    std::set<int> seen;
    for (uint32_t seed = 1; seed < 30; ++seed) {
        CommonRig r;
        WorldOptions o;
        o.seed = seed;
        CHECK(r.load(entity("any", "idTarget_Count_Random", "count = 1; numToActivate = 2; " + targets({"a", "b", "c", "gone"})) + mark("a") + mark("b") + mark("c"), o));
        r.world.spawnPlayer();
        for (int i = 0; i < 3; ++i) r.world.activateByName("any", kNoEntity), r.steps(1);  // only the first counts
        const int which = r.set("a") + 2 * r.set("b") + 4 * r.set("c");
        CHECK(r.set("a") + r.set("b") + r.set("c") == 2);
        seen.insert(which);
    }
    CHECK(seen.size() == 3);
}

TEST(a_random_relay_can_take_its_time) {
    CommonRig r;
    CHECK(r.load(entity("any", "idTarget_Count_Random", "numToActivate = 3; incrementalActivate = true; incrementalDelayMin = 1; incrementalDelayMax = 2; " + targets({"a", "b", "c"})) + mark("a") + mark("b") + mark("c")));
    r.world.spawnPlayer();
    const auto n = [&] { return r.set("a") + r.set("b") + r.set("c"); };
    r.world.activateByName("any", kNoEntity);
    r.steps(2);
    CHECK(n() == 1);
    r.steps(121);
    CHECK(n() >= 2);
    r.steps(121);
    CHECK(n() == 3);
}

TEST(a_random_relay_can_wait_before_it_starts) {
    CommonRig r;
    CHECK(r.load(entity("any", "idTarget_Count_Random", "delay = 1; numToActivate = 2; " + targets({"a", "b"})) + mark("a") + mark("b")));
    r.world.spawnPlayer();
    r.world.activateByName("any", kNoEntity);
    r.steps(50);
    CHECK(!r.set("a") && !r.set("b"));
    r.steps(15);
    CHECK(r.set("a") && r.set("b"));
}

TEST(barrels_set_each_other_off) {
    CommonRig r;
    const std::string barrel = "health = 60; explodes = true; explodeDamage = \"boom\"; breakable = \"barrel\"; sound_break = \"bang\"; ";
    CHECK(r.load(entity("b1", "idProp_Breakable", barrel + at(0, 0, 0) + targets({"m"})) + entity("b2", "idProp_Breakable", barrel + at(60, 0, 0)) +
                 entity("far", "idProp_Breakable", barrel + at(900, 0, 0)) + mark("m") + entity("guard", "idAI2", at(-80, 0, 0) + "health = 40;")));
    r.world.spawnPlayer();
    r.world.strike(r.world.find("b1")->id, {30, {}, r.world.player()});
    r.steps(20);
    CHECK(!r.set("b1"));
    r.world.strike(r.world.find("b1")->id, {30, {}, r.world.player()});
    r.steps(8);
    CHECK(r.set("b1") && r.set("m"));
    r.steps(20);
    CHECK(r.set("b2") && !r.set("far"));
    CHECK(r.world.find("guard")->actor->dead);
    r.take();
    CHECK(r.count(Type::Signal, "break") == 2 && r.count(Type::DoorSound, "bang") == 2);
}

TEST(a_wall_that_ignores_damage_breaks_when_told) {
    CommonRig r;
    CHECK(r.load(entity("wall", "idBreakable", "health = 999; ignoreDamageType = \"DAMAGETYPE_HEALTH\";") + entity("deaf", "idProp_Breakable", "breakFromTrigger = false;")));
    r.world.spawnPlayer();
    CHECK(!r.world.strike(r.world.find("wall")->id, {5000, {}, kNoEntity}));
    r.world.activateByName("wall", kNoEntity), r.world.activateByName("deaf", kNoEntity);
    r.steps(3);
    CHECK(r.set("wall") && !r.set("deaf"));
}

TEST(a_blast_spares_what_is_out_of_reach) {
    CommonRig r;
    CHECK(r.load(entity("near", "idAI2", at(100, 0, -48) + "health = 100;") + entity("off", "idAI2", at(400, 0, 0) + "health = 100;")));
    r.world.spawnPlayer();
    blast(r.world, {0, 0, 0}, "boom", kNoEntity);
    blast(r.world, {0, 0, 0}, "missing", kNoEntity);
    CHECK_NEAR(r.world.find("near")->actor->health, 50, 0.5);
    CHECK_NEAR(r.world.find("off")->actor->health, 100, 0.01);
}

TEST(a_volume_knows_who_is_in_it) {
    CommonRig r;
    CHECK(r.load(entity("v", "idVolume", kBox) + entity("in", "idAI2", "") + entity("out", "idAI2", at(500, 0, 0))));
    r.world.spawnPlayer();
    r.put(0);
    CHECK(actorsIn(r.world, *r.world.find("v")).size() == 2);
    CHECK(removeAiIn(r.world, *r.world.find("v")) == 1);
    CHECK(!r.world.find("in") && r.world.find("out"));
}

TEST(what_a_level_tells_the_game) {
    CommonRig r;
    CHECK(r.load(entity("item", "idTarget_GiveItem", "item = \"key\"; count = 2;") + entity("fail", "idTarget_RestartMapForMissionFailure", "") +
                 entity("end", "idTarget_CompleteGame", "") + entity("bolt", "idElectricBoltEmitter", "startOff = true; sndPowerUp = \"zap\"; electricBoltSystem = \"cage\";") +
                 entity("health", "idTarget_ShowTargetHealth", "trackedTargets = { num = 2; item[0] = \"guard\"; item[1] = \"nobody\"; }") + entity("guard", "idAI2", "") +
                 entity("line", "idTarget_PlayVoiceOver", "voiceOver = \"vo\"; " + targets({"guard"}))));
    r.world.spawnPlayer();
    const auto* health = dynamic_cast<TargetHealthLogic*>(r.world.find("health")->logic.get());
    CHECK(health->tracked(r.world, *r.world.find("health")).empty());
    for (const char* n : {"item", "fail", "end", "bolt", "health", "line"}) r.world.activateByName(n, r.world.player());
    r.steps(1);
    r.take();
    for (const char* s : {"mission failed", "game complete", "bolt on", "health on", "voice"}) CHECK(r.count(Type::Signal, s) == 1);
    CHECK(r.count(Type::ItemGiven, "key") == 1 && r.count(Type::DoorSound, "zap") == 1);
    CHECK(boltOf(r.world.find("bolt"))->powered());
    CHECK(health->tracked(r.world, *r.world.find("health")).size() == 1);
    r.world.damage(r.world.find("guard")->id, 1e6f, kNoEntity);
    CHECK(health->tracked(r.world, *r.world.find("health")).empty());
}

TEST(a_key_opens_its_door) {
    Rig r;
    CHECK(r.load(entity("office", "idDoor_Parametric", at(100, 0, 0) + "locked = true; requiredKey = \"inventory/keys/office\"; locked_sound = \"no\"; unlock_sound = \"click\";")));
    r.world.spawnPlayer();
    int keys = 0;
    PlayerQuery q;
    q.items = [&](const std::string& item) { return item == "inventory/keys/office" ? keys : 0; };
    r.world.setPlayerQuery(q);
    const EntityId door = r.world.find("office")->id;
    r.world.use(door, r.world.player());
    r.steps(60), r.take();
    CHECK(doorOf(r.world.get(door))->locked() && r.count(Type::DoorSound, "no") == 1);
    keys = 1;
    r.world.use(door, r.world.player());
    r.steps(60), r.take();
    CHECK(!doorOf(r.world.get(door))->locked() && doorOf(r.world.get(door))->state() == DoorLogic::State::Open);
    CHECK(r.count(Type::DoorSound, "click") == 1);
}
