// Drones over the hills, and driving into them.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"

using namespace rig;
using namespace rage;
using namespace rage::game;

namespace {

struct Hill : Rig {
    explicit Hill(const std::string& drone) {
        files["specialevent/jumps/one"] = "{ edit = { eventHudText = \"#str_one\"; rewards = { num = 2; item[0] = { inventoryDecl = \"inventory/wire\"; } item[1] = { inventoryDecl = \"vehicle/vehiclejump\"; } } "
                                          "cameras = { num = 1; item[0] = \"slow\"; } cameraIndex = 0; } }";
        files["cameratrigger/slow"] = "{ edit = { triggers = { num = 3; item[0] = { movement = { entityOffset = { x = -400; z = 200; } timing = { duration = 1; } frameLerp = { duration = 0.5; } } timeScale = { scale = 0.5; } } "
                                      "item[1] = { movement = { timing = { duration = 1; } frameLerp = { duration = 0.5; } } } item[2] = { timeScale = { timing = { duration = 1; } } } } } }";
        for (const char* item : {"inventory/wire", "vehicle/vehiclejump"}) files[std::string("inventoryitem/") + item] = "{ edit = { maxCount = 18; stackable = true; } }";
        CHECK(assets.strings.load("{ \"#str_one\" \"The First\" }") == 1);
        CHECK(start(entity("drone", "idProp_VehicleJump", drone + "clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 100; y = 100; z = 150; } } yScale = 20; zScale = 39; zLength = 8; sound_pickup = \"ding\";\n")));
    }
    bool there() { return game->world().find("drone")->present(); }
};

}  // namespace

TEST(a_drone_hovers_and_is_not_for_who_walks) {
    Hill r(at(0, 0, 60) + "specialEvent = \"jumps/one\";\n");
    float low = 1e9f, high = -1e9f;
    for (int i = 0; i < 90; ++i) {
        r.run(0.1);
        const float z = r.game->world().find("drone")->origin.z;
        low = std::min(low, z), high = std::max(high, z);
    }
    CHECK(high - low > 30 && high - low < 45 && low > 35 && high < 85);
    CHECK(r.there() && r.game->inventory().count("inventory/wire") == 0);
}

TEST(what_is_only_a_flag_stays_where_it_is) {
    Hill r(at(0, 0, 60));
    r.run(3);
    CHECK(r.there() && r.game->world().find("drone")->origin.z == 60);
}
