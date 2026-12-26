// The entities of a level that change who is whose enemy.
#include "engine/game/play/allegiance.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using rage::game::test::at;
using rage::game::test::entity;
using rage::game::test::targets;

namespace {

struct SidesRig : test::Rig {
    Allegiance allegiance{decls};
    SidesRig() {
        const auto hates = [](const char* a, const char* b) {
            return std::string("{ edit = { relationships = { relationships = { num = 2; item[0] = { otherFaction = \"faction/") + a +
                   "\"; attitude = \"ATTITUDE_HATE\"; } item[1] = { otherFaction = \"faction/" + b + "\"; attitude = \"ATTITUDE_HATE\"; } } } } }";
        };
        files["faction/faction/bandits"] = hates("player", "settlers");
        files["faction/faction/settlers"] = hates("bandits", "muties");
        Allegiance::classes(world);
    }
    void go(int n) {
        while (n--) {
            world.step();
            for (const Event& e : world.takeEvents()) seen.push_back(e), allegiance.event(world, e);
        }
    }
    EntityId id(const char* name) { return world.find(name)->id; }
};

const std::string kLevel =
    entity("raider", "idAI2", at(100, 0, 0) + "aiEditable = { groupName = \"g\"; } faction = { myFaction = \"faction/bandits\"; }") +
    entity("guard", "idAI2", at(200, 0, 0) + "factionType = \"FACTIONTYPE_BANDIT\"; faction = { myFaction = \"faction/settlers\"; }") +
    entity("join", "idTarget_SwapFaction", targets({"raider", "nobody"}) + "targetFaction = { myFaction = \"faction/settlers\"; }") +
    entity("orders", "idEncounterGroupMgr",
           "groups = { num = 1; item[0] = { groupName = \"g\"; combatStages = { num = 2; item[0] = { name = \"one\"; fakeEnemy = \"dummy\"; } item[1] = { name = \"two\"; fakeEnemy = \"dummy\"; } } } }") +
    entity("next", "idTarget_SetGroupCombatStage", "groupName = \"g\"; combatStage = \"two\";") + entity("dummy", "idTarget_FakeEnemy", at(700, 80, 9)) +
    entity("own", "idTarget_FakeEnemy", at(700, 80, 9) + "faction = { myFaction = \"faction/bandits\"; }") + entity("enough", "idTarget_ClearFakeEnemy", targets({"raider"})) +
    entity("bang", "idTarget_AIEvent", "eventType = \"AIEVENTTYPE_EXPLOSION\"; eventRadius = 512;") + entity("tell", "idTarget_GroupMessage", "groupName = \"g\";");

}  // namespace

TEST(allegiance_swap) {
    SidesRig r;
    CHECK(r.load(kLevel));
    const EntityId player = r.world.spawnPlayer(), raider = r.id("raider"), guard = r.id("guard");
    CHECK(r.allegiance.hostile(r.world, raider, player) && r.allegiance.hostile(r.world, raider, guard) && r.allegiance.hostile(r.world, guard, raider));
    CHECK(!r.allegiance.hostile(r.world, guard, player) && !r.allegiance.hostile(r.world, raider, raider) && !r.allegiance.hostile(r.world, player, EntityId(9999)));
    const uint32_t version = r.allegiance.version();
    r.world.activateByName("join", kNoEntity), r.go(2);
    CHECK(!r.allegiance.hostile(r.world, raider, player) && r.allegiance.friends(r.world, raider, guard) && r.allegiance.version() != version);
    StateIo out;
    r.allegiance.state(out);
    SidesRig other;
    CHECK(other.load(kLevel));
    other.world.spawnPlayer();
    StateIo in(out.bytes());
    other.allegiance.state(in);
    CHECK(!in.failed() && !in.left() && !other.allegiance.hostile(other.world, raider, player));
    for (size_t cut = 0; cut < out.bytes().size(); ++cut) {
        StateIo bad(out.bytes().data(), cut);
        SidesRig().allegiance.state(bad);
        CHECK(bad.failed());
    }
}

TEST(allegiance_fake_enemy) {
    SidesRig r;
    CHECK(r.load(kLevel));
    r.world.spawnPlayer();
    r.go(2);
    EncounterBoard board;
    const EntityId raider = r.id("raider");
    const auto spot = [&] { return r.allegiance.fakeEnemy(r.world, raider, board.orders(r.world, "g")); };
    CHECK(spot() && spot()->x == 700 && !r.allegiance.fakeEnemy(r.world, raider, nullptr));
    CombatOrders own;
    own.fakeEnemy = "own";
    CHECK(!r.allegiance.fakeEnemy(r.world, raider, &own) && r.allegiance.fakeEnemy(r.world, r.id("guard"), &own));
    CHECK(spot());
    r.world.activateByName("enough", kNoEntity), r.go(2);
    CHECK(!spot());
    r.world.activateByName("next", kNoEntity), r.go(2);
    CHECK(spot());
    r.world.remove(r.id("dummy")), r.go(2);
    CHECK(!spot());
}

TEST(allegiance_signals) {
    SidesRig r;
    CHECK(r.load(kLevel));
    r.world.spawnPlayer();
    r.world.activateByName("bang", kNoEntity), r.world.activateByName("tell", kNoEntity), r.go(2);
    int bangs = 0, words = 0;
    for (const Event& e : r.seen) {
        bangs += e.type == Event::Type::Signal && e.text == "aiEvent" && e.text2 == "AIEVENTTYPE_EXPLOSION" && e.value == 512;
        words += e.type == Event::Type::Signal && e.text == "groupMessage" && e.text2 == "g";
    }
    CHECK(bangs == 1 && words == 1);
}
