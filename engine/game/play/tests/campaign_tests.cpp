// The campaign around the levels: things, the vehicle, ways out and saves, in made-up levels.
#include <unistd.h>

#include "engine/game/play/campaign.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const char* const kTown = Story::kFirstMap;
const char* const kKey = "inventory/keys/quad";
const char* const kLaterKey = "inventory/keys/later";

struct Trip {
    std::string file = "campaign_test_" + std::to_string(::getpid()) + ".sav";
    Rig rig;
    Campaign campaign;
    GameOptions options;
    std::string error, more;  // `more`: what else is in the level

    Trip() {
        std::remove(file.c_str());
        rig.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
        rig.files["inventoryitem/inventory/keys/quad"] = rig.files["inventoryitem/inventory/keys/later"] = "{ edit = { } }";
        campaign.open(rig.assets.decls, file);
        auto car = std::make_shared<GameAssets::Car>();
        car->entity = "quad", car->key = kKey;
        for (const Vec3 hub : {Vec3{40, 35, 19}, {40, -35, 19}, {-33, 35, 19}, {-33, -35, 19}}) {
            WheelSpec w;
            w.joint = "wheel", w.hub = hub, w.radius = 19, w.steering = hub.x > 0 ? 1.0f : 0.0f;
            car->spec.wheels.push_back(w);
        }
        rig.assets.car = car;
        auto later = std::make_shared<GameAssets::Car>(*car);
        later->entity = "parked", later->key = kLaterKey;
        for (WheelSpec& w : later->spec.wheels) w.hub.x *= 1.25f;
        rig.assets.laterCars = {later};
    }
    ~Trip() { std::remove(file.c_str()); }
    bool enter() {
        rig.assets.map = campaign.map();
        if (campaign.map() == kTown) {
            rig.assets.entities = "Version 3\n" + entity(Story::kFirstSpot, "idPlayerStart", at(0, 0, 10)) + entity("back", "idPlayerStart", at(900, 0, 10)) +
                                  entity("gun", "idProp_Moveable", at(90, 0, 50) + "inventoryDecl = \"weapon/pistol\"; triggerTargets = true; " + target("key")) +
                                  entity("key", "idTarget_GiveItems", "itemList = { num = 1; item[0] = { item = \"" + std::string(kKey) + "\"; count = 1; } }") +
                                  entity("quad", "idVehicle_Car", at(-300, 0, 30) + target("off")) + entity("give", "idTarget_AssignVehicle", "keyDecl = \"" + std::string(kLaterKey) + "\"; " + target("bay")) + entity("bay", "idInfo", at(400, 300, 30)) + entity("off", "idTarget_Count", "call = \"off\";") +
                                  entity("way", "idVolume_ShowGui_Leveltransition", at(0, 1000, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\n" + target("to_cave")) +
                                  entity("to_cave", "idTarget_LevelTransition", at(0, 0, 0) + "mapName = \"game/cave\"; spawnSpot = \"mouth\";");
        } else {
            rig.assets.entities = "Version 3\n" + entity("mouth", "idPlayerStart", at(50, 0, 10)) + entity("mouth_vehicle", "idPlayerStart", at(50, 0, 10)) +
                                  entity("press", "idTarget_Spawn", at(140, 0, 50) + target("jug") + "spawnEditable = { maxCount = 3; } entityDefs = { num = 1; item[0] = { name = \"jug\"; text = \"generated/maps/test/jug.decl\"; } }");
        }
        rig.assets.entities += more;
        rig.game = std::make_unique<Game>(rig.assets);
        options.trace = true;
        options.story = &campaign.story();
        const bool ok = rig.game->start(options, error);
        if (!ok) std::printf("%s\n", error.c_str());
        return ok;
    }
    bool reload() { return campaign.save(*rig.game, error) && campaign.resume(error) && enter(); }
    Game& game() { return *rig.game; }
    void press(bool GameInput::*button) {
        GameInput in;
        in.*button = true;
        rig.run(0.1, in);
        rig.run(0.1);
    }
};

}  // namespace

// The level showed him in the middle of it, and he may have to fall before a gate opens.
TEST(who_was_sent_after_the_player_still_is_when_the_game_goes_on) {
    for (const bool sent : {true, false}) {
        Trip t;
        t.more = entity("raider", "idAI2", at(-1500, 0, 0) + facing(-1, 0) + "health = 50; flags = { hide = true; }\n" +
                                               (sent ? "aiEditable = { spawnSettings = { initialState = \"AIOVERRIDE_FORCE_AWARENESS_OF_PLAYER\"; } }" : "")) +
                 entity("wave", "idTarget_Show", target("raider"));
        CHECK(t.enter());
        t.game().world().activateByName("wave", kNoEntity);
        t.rig.run(0.1);
        CHECK(t.reload());
        t.rig.run(0.5);
        CHECK(!t.rig.bandit("raider").fighting());
        t.rig.run(7);
        CHECK(t.rig.bandit("raider").fighting() == sent);
    }
}

TEST(a_campaign_starts_with_nothing_and_keeps_what_is_taken) {
    Trip t;
    SaveInfo info;
    CHECK(!t.campaign.saved(info, t.error) && t.error.empty());
    CHECK(t.enter() && t.campaign.map() == kTown);
    CHECK(t.game().inventory().count("weapon/pistol") == 0);
    t.rig.run(0.2);
    CHECK(t.game().takeSaveWish() && !t.game().takeSaveWish());
    CHECK(t.game().hud().prompt.compare(0, 4, "Take") == 0);  // it lies out of reach of the feet
    t.press(&GameInput::use);
    CHECK(t.game().inventory().count("weapon/pistol") == 1 && t.campaign.story().count("weapon/pistol") == 1);
    CHECK(t.game().inventory().count(kKey) == 1 && !t.game().world().find("gun"));
    t.rig.run(1.5);
    t.press(&GameInput::fire);
    const int clip = t.game().hud().clip;
    t.game().world().damage(t.game().world().player(), 30, kNoEntity);
    t.rig.run(0.1);
    CHECK(t.reload());
    CHECK(t.campaign.saved(info, t.error) && info.map == kTown);
    CHECK(t.game().hud().clip == clip && t.game().hud().health < 90 && !t.game().world().find("gun") && t.game().inventory().count(kKey) == 1);
}

// What keeps the player from climbing onto a counter does not keep the hands from what lies there; a wall does.
TEST(things_on_a_counter_are_in_reach) {
    for (const bool wall : {false, true}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{16, -200, 0}, {200, 200, 300}, wall ? 3u : uint32_t(kContentsPlayerClip)}}));
        CHECK(t.enter());
        t.rig.run(0.3);
        CHECK((t.game().hud().prompt.compare(0, 4, "Take") == 0) == !wall);
    }
}

TEST(a_vehicle_needs_its_key_and_stays_where_it_was_left) {
    Trip t;
    CHECK(t.enter());
    CHECK(t.game().car() && !t.game().driving());
    t.game().placePlayer({-300, 85, 0}, -kPi / 2);
    t.press(&GameInput::use);
    CHECK(!t.game().driving() && !t.game().hud().prompt.empty());
    t.campaign.story().give(kKey, 1);
    t.press(&GameInput::use);
    CHECK(t.game().driving() && t.rig.logged("off") > 0 && t.game().hud().driving);
    t.rig.run(3, forward());
    CHECK(t.game().hud().speed > 10 && t.game().playerFeet().x > 0 && length(t.game().view().eye - t.game().playerFeet()) > 60);
    CHECK(t.game().hud().prompt.empty());  // too fast to get off
    t.press(&GameInput::use);
    CHECK(t.game().driving() && t.reload() && t.game().driving());
    for (int i = 0; i < 40; ++i) t.rig.run(0.1);
    const Vec3 left = t.game().car()->vehicle.position();
    GameInput brake;
    brake.handbrake = true;
    t.rig.run(4, brake);
    t.press(&GameInput::use);
    CHECK(!t.game().driving() && t.game().playerGrounded() && length(t.game().playerFeet() - left) < 900);
    // It is still there after a trip elsewhere.
    const Vec3 parked = t.game().car()->vehicle.position();
    t.game().placePlayer({0, 1000, 0}, 0);
    t.rig.run(0.1);
    t.press(&GameInput::use);
    t.rig.run(1);
    CHECK(t.game().leaving());
    t.campaign.leave(t.game());
    CHECK(t.campaign.map() == "game/cave" && t.enter());
    CHECK(!t.game().car() && t.game().inventory().count(kKey) == 1 && std::fabs(t.game().playerFeet().x - 50) < 1);
    CHECK(t.reload() && t.campaign.map() == "game/cave");
    t.campaign.story().goTo(kTown, "back");
    t.campaign.leave(t.game());
    CHECK(t.enter() && t.game().car() && length(t.game().car()->vehicle.position() - parked) < 5);
}

TEST(another_vehicle_takes_the_place_of_the_first) {
    Trip t;
    CHECK(t.enter());
    t.campaign.story().give(kKey, 1);
    // A file from before there was a second one does not say which it is.
    CHECK(t.campaign.save(t.game(), t.error));
    std::vector<uint8_t>& kept = t.campaign.story().extras()["car"];
    StateIo tail;
    std::string key = kKey;
    tail.io(key);
    CHECK(kept.size() > tail.bytes().size() && kept[0] == 2);
    kept[0] = 1, kept.resize(kept.size() - tail.bytes().size());
    CHECK(t.enter() && t.game().car()->kind == t.rig.assets.car.get() && length(t.game().car()->vehicle.position() - Vec3{-300, 0, 30}) < 40);

    t.game().world().activateByName("give", kNoEntity);
    t.rig.run(0.5);
    const auto later = [&] { return t.game().car()->kind == t.rig.assets.laterCars[0].get() && length(t.game().car()->vehicle.position() - Vec3{400, 300, 30}) < 40; };
    CHECK(later());
    t.game().placePlayer({400, 385, 0}, -kPi / 2);
    t.press(&GameInput::use);
    CHECK(!t.game().driving());  // its key is another one
    CHECK(t.reload() && later());
    t.campaign.story().give(kLaterKey, 1);
    t.game().placePlayer({400, 385, 0}, -kPi / 2);
    t.press(&GameInput::use);
    CHECK(t.game().driving());
    t.game().world().activateByName("give", kNoEntity);
    t.rig.run(2, forward());
    CHECK(t.game().driving() && t.game().hud().speed > 5 && t.reload() && t.game().driving() && t.game().car()->kind->key == kLaterKey);
}

TEST(a_vehicle_waits_far_from_the_one_left_behind) {
    Trip t;
    CHECK(t.enter());
    t.rig.assets.map = kTown;
    t.rig.assets.entities += entity("spare", "idVehicle_Car", at(4600, 0, 30)) + entity("hand_over", "idTarget_AssignVehicle", at(4600, 0, 30) + "keyDecl = \"" + std::string(kKey) + "\"; " + target("spare"));
    t.rig.game = std::make_unique<Game>(t.rig.assets);
    CHECK(t.game().start(t.options, t.error));
    const auto car = [&] { return t.game().car()->vehicle.position(); };
    t.game().placePlayer({4400, 0, 0}, 0);
    t.rig.run(1);
    CHECK(length(car() - Vec3{-300, 0, 30}) < 40);  // no key, no vehicle
    t.campaign.story().give(kKey, 1);
    t.rig.run(1);
    CHECK(length(car() - Vec3{4600, 0, 30}) < 40 && !t.game().world().find("spare")->present());
    // Only once.
    t.game().car()->vehicle.place({-300, 0, 30}, 0);
    t.rig.run(1);
    CHECK(length(car() - Vec3{-300, 0, 30}) < 40);
}

TEST(a_vehicle_on_its_back_can_be_used_again) {
    Trip t;
    CHECK(t.enter());
    t.campaign.story().give(kKey, 1);
    Vehicle& v = t.game().car()->vehicle;
    v.put({axisAngle({1, 0, 0}, kPi), v.position() + Vec3{0, 0, 90}});
    t.rig.run(2);
    CHECK(v.up().z < 0.3f);
    t.game().placePlayer(v.position() + Vec3{0, 90, 0} - Vec3{0, 0, v.position().z}, -kPi / 2);
    CHECK(!v.canEnter(t.game().playerFeet()) && v.canTurnOver(t.game().playerFeet()));
    t.rig.run(0.1);
    CHECK(!t.game().hud().prompt.empty());
    t.press(&GameInput::use);
    CHECK(t.game().driving() && v.up().z > 0.9f);
    t.rig.run(2, forward());
    CHECK(t.game().hud().speed > 10);
}

TEST(dying_in_the_vehicle_leads_back_along_the_road) {
    Trip t;
    CHECK(t.enter());
    t.campaign.story().give(kKey, 1);
    t.game().placePlayer({-300, 85, 0}, -kPi / 2);
    t.press(&GameInput::use);
    CHECK(t.game().driving());
    t.rig.run(3, forward());
    const Vec3 at = t.game().playerFeet();
    t.game().world().damage(t.game().world().player(), 1e6f, kNoEntity);
    t.rig.run(0.5);
    CHECK(!t.game().playerAlive() && t.game().hud().prompt.empty());
    t.rig.run(5);
    CHECK(t.game().playerAlive() && t.game().driving() && t.game().playerFeet().x < at.x - 200);
    t.rig.run(1, forward());
    CHECK(t.game().hud().speed > 5);
}

TEST(a_trip_is_saved_before_the_next_level_loads) {
    Trip t;
    CHECK(t.enter());
    t.campaign.story().give(kKey, 1);
    t.campaign.story().goTo("game/cave", "mouth");
    t.campaign.leave(t.game());
    CHECK(t.campaign.write(t.campaign.pack(), t.error));
    // The app ends here and starts again.
    CHECK(t.campaign.resume(t.error) && t.campaign.map() == "game/cave" && t.enter());
    CHECK(std::fabs(t.game().playerFeet().x - 50) < 1 && t.game().inventory().count(kKey) == 1);
}

TEST(a_save_that_cannot_be_read_is_kept) {
    Trip t;
    CHECK(t.enter());
    const auto put = [&](const char* text) {
        std::FILE* f = std::fopen(t.file.c_str(), "wb");
        std::fputs(text, f);
        std::fclose(f);
    };
    const auto size = [](const std::string& file) {
        std::FILE* f = std::fopen(file.c_str(), "rb");
        if (!f) return -1L;
        std::fseek(f, 0, SEEK_END);
        const long n = std::ftell(f);
        std::fclose(f);
        return n;
    };
    const std::string stem = t.file.substr(0, t.file.size() - 4);
    put("abc");
    CHECK(t.campaign.save(t.game(), t.error) && size(stem + " (old).sav") == 3);
    CHECK(t.campaign.save(t.game(), t.error) && size(stem + " (old 2).sav") == -1);  // a good one is replaced
    put("abcd");
    CHECK(t.campaign.save(t.game(), t.error) && size(stem + " (old).sav") == 3 && size(stem + " (old 2).sav") == 4);
    SaveInfo info;
    CHECK(t.campaign.saved(info, t.error));
    std::remove((stem + " (old).sav").c_str()), std::remove((stem + " (old 2).sav").c_str());
}

TEST(what_is_carried_is_listed_for_people) {
    Trip t;
    t.rig.files["inventoryitem/inventory/parts/rag"] = "{ edit = { displayName = \"Rag\"; maxCount = 10; } }";
    CHECK(t.enter());
    t.game().give("weapon/pistol", 1, true);
    t.game().give("inventory/parts/rag", 3, true);
    t.campaign.story().give(kKey, 1);  // has no name to show
    const std::vector<Game::Thing> all = t.game().things();
    int rags = 0, keys = 0;
    for (const Game::Thing& x : all) rags += x.name == "Rag" ? x.count : 0, keys += x.item == kKey;
    CHECK(!all.empty() && all[0].item == "weapon/pistol" && rags == 3 && keys == 0);
    CHECK(t.game().openJobs().empty() && t.game().hud().throwableKinds == 0);
}

TEST(a_way_without_its_files_says_so) {
    Trip t;
    t.options.noWayTo = [](const std::string& map) { return map == "game/cave" ? Campaign::missingText("virtualtextures/cave.pages") : std::string(); };
    CHECK(t.enter());
    t.game().placePlayer({0, 1000, 0}, 0);
    t.rig.run(0.1);
    t.press(&GameInput::use);
    t.rig.run(1);
    CHECK(!t.campaign.story().leaving() && !t.game().leaving());
    CHECK(t.game().hud().text.find("virtualtextures/cave.pages") != std::string::npos);
}

TEST(the_picture_of_a_sewer_is_in_the_file_they_share) {
    CHECK(Campaign::pagesOf("game/wasteland1/sewer_level_03") == "dlc/dlc2/virtualtextures/sewer_boneyard_export");
    CHECK(Campaign::pagesOf("game/town") == "virtualtextures/town");
}

TEST(a_damaged_save_leaves_the_campaign_alone) {
    Trip t;
    CHECK(t.enter());
    t.campaign.story().give(kKey, 1);
    CHECK(t.campaign.save(t.game(), t.error));
    std::vector<uint8_t> bytes = {1, 2, 3};
    std::FILE* f = std::fopen(t.file.c_str(), "wb");
    std::fwrite(bytes.data(), 1, bytes.size(), f);
    std::fclose(f);
    SaveInfo info;
    CHECK(!t.campaign.saved(info, t.error) && !t.error.empty());
    CHECK(!t.campaign.resume(t.error) && t.campaign.story().count(kKey) == 1);
}

TEST(one_arrives_in_the_best_vehicle_one_has_the_key_of) {
    // Neither stands anywhere in the cave. 0: on foot.
    const auto arrive = [](std::vector<std::string> keys) {
        Trip t;
        t.rig.files["inventoryitem/inventory/keys/dunebuster"] = t.rig.files["inventoryitem/inventory/keys/cuprino"] = "{ edit = { } }";
        t.rig.assets.car->key = "inventory/keys/dunebuster", t.rig.assets.laterCars[0]->key = "inventory/keys/cuprino";
        t.campaign.story().newGame("game/cave", "mouth_vehicle");
        for (const std::string& k : keys) t.campaign.story().give(k, 1);
        CHECK(t.enter());
        return !t.game().driving() ? 0 : t.game().car()->kind == t.rig.assets.car.get() ? 1 : 2;
    };
    CHECK(arrive({}) == 0 && arrive({"inventory/keys/dunebuster"}) == 1);
    CHECK(arrive({"inventory/keys/dunebuster", "inventory/keys/cuprino"}) == 2);
}

TEST(what_appears_later_can_be_taken_too) {
    Trip t;
    t.rig.files["maps/test/jug"] = "{ class = \"idProp_Moveable\"; expandInheritance = false; edit = { inventoryDecl = \"inventory/jug\"; } }";
    t.rig.files["inventoryitem/inventory/jug"] = "{ edit = { } }";
    t.campaign.story().newGame("game/cave", "mouth");
    CHECK(t.enter());
    t.rig.run(0.2);
    CHECK(t.game().hud().prompt.empty());
    t.game().world().activateByName("press", kNoEntity);
    t.rig.run(0.2);
    CHECK(t.game().hud().prompt.compare(0, 4, "Take") == 0);
    t.press(&GameInput::use);
    CHECK(t.game().inventory().count("inventory/jug") == 1 && t.game().hud().prompt.empty());
}
