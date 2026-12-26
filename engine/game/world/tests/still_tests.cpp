// More of what level scripts can say and do: several values at once, swaying, and what the player carries.
#include "engine/game/world/script_machine.h"
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

TEST(scripts_set_several_at_once) {
    Rig r;
    useLevelScript(r.world, R"(
float a; float b; float c;
object box { float x; vector v; void init(); };
void box::init() {
    float y;
    v_y = x = y = 4;
    a = b = c = x + v_y + y;
    a += 1;
}
void main() { }
)");
    CHECK(r.load(entity("world", "idWorldspawn", "") + entity("box", "idMover", "scriptObject = { type = \"box\"; }\n")));
    const auto value = [&](const char* n) { return scriptGlobal(r.world, n).asNumber(); };
    CHECK(value("a") == 13 && value("b") == 12 && value("c") == 12);
}

TEST(scripts_let_things_sway) {
    Rig r;
    const std::string level = entity("world", "idWorldspawn", "") + entity("lamp", "idMover", "spawnPosition = { x = 5; y = 0; z = 0; }\n");
    std::vector<uint8_t> state;
    const auto roll = [](Rig& from) { return std::atan2(from.world.find("lamp")->axis.y.z, from.world.find("lamp")->axis.z.z) * 180 / kPi; };
    const char* text = "void main() { $lamp.sway( 2, 0, '0 0 10' ); }";
    useLevelScript(r.world, text);
    CHECK(r.load(level));
    float least = 0, most = 0;
    for (int i = 0; i < 240; ++i) r.steps(1), least = std::min(least, roll(r)), most = std::max(most, roll(r));
    CHECK_NEAR(least, -10, 0.1f);
    CHECK_NEAR(most, 10, 0.1f);
    CHECK_NEAR(r.world.find("lamp")->origin.x, 5, 0.01f);
    state = r.world.saveState();
    Rig later;
    useLevelScript(later.world, text);
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(later.load(level, o));
    r.steps(50), later.steps(50);
    CHECK_NEAR(roll(later), roll(r), 0.5f);
}

TEST(what_is_not_solid_is_not_for_using) {
    const char* text = R"(
object shelf { float n; void use( entity by, float state ); void onTrigger( entity by ); };
void shelf::use( entity by, float state ) { self.removeContentsFlag( CONTENTS_SOLID ); }
void shelf::onTrigger( entity by ) { self.addContentsFlag( CONTENTS_SOLID ); $player1.removeInventoryItem( "jug", 2 ); }
void main() { }
)";
    PlayerQuery pockets;
    pockets.items = [](const std::string& item) { return item == "jug" ? 1 : 0; };
    const std::string level = entity("world", "idWorldspawn", "") + entity("shelf", "idMover", "scriptObject = { type = \"shelf\"; }\n") + entity("start", "idPlayerStart", "");
    Rig r;
    useLevelScript(r.world, text);
    CHECK(r.load(level));
    r.world.spawnPlayer();
    r.world.setPlayerQuery(pockets);
    const auto offers = [](Rig& from) { return from.world.promptOf(*from.world.find("shelf")) != nullptr; };
    CHECK(offers(r));
    r.world.use(r.world.find("shelf")->id, r.world.player());
    r.steps(2);
    CHECK(!offers(r));
    const std::vector<uint8_t> state = r.world.saveState();
    Rig later;
    useLevelScript(later.world, text);
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(later.load(level, o) && !offers(later) && later.world.find("shelf")->passable);
    r.take();
    r.world.activateByName("shelf", r.world.player());
    r.steps(2);
    r.take();
    CHECK(offers(r) && !r.world.find("shelf")->passable);
    // No more than there is.
    int gone = 0;
    for (const Event& e : r.seen) if (e.type == Type::JobReward && e.text == "JOBREWARD_ITEM_REMOVE" && e.text2 == "jug") gone += int(e.value);
    CHECK(gone == 1);
}
