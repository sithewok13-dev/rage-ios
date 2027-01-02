// The campaign around the levels: things, the vehicle, ways out and saves, in made-up levels.
#include <thread>
#include <unistd.h>

#include "engine/game/opening/opening_classes.h"
#include "engine/game/play/campaign.h"
#include "engine/game/story/save_history.h"
#include "engine/game/town/screen.h"
#include "engine/game/play/tests/floor.h"
#include "engine/game/play/tests/clips.h"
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
    ~Trip() {
        std::remove(file.c_str());
        deleteSudden(file);
        deleteEntrances(file);
        for (int n = 1; n <= kEarlierSaves; ++n) std::remove(earlierSave(file, n).c_str());
    }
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

// Two rooms beside each other, joined at y = -300 and y = 400, or not at all.
// `apart`: the one to the east is two, one behind each of the gaps.
void twoRooms(NavMesh& nav, bool joined = true, bool apart = false) {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250;
    f.planes = {{}, {1, 0, 0, 0}};
    f.vertices = {{-1000, -500, 0}, {-1000, 500, 0}, {-30, 500, 0}, {-30, -500, 0}, {30, -500, 0}, {30, 500, 0}, {1000, 500, 0}, {1000, -500, 0}};
    f.edges.resize(1), f.edgeRefs.push_back(0);
    for (uint32_t i = 0; i < 8; ++i) {
        AasEdge e;
        e.v[0] = i, e.v[1] = i % 4 == 3 ? i - 3 : i + 1, e.flags = 1;
        f.edges.push_back(e), f.edgeRefs.push_back(int32_t(i + 1));
    }
    if (apart) {
        f.vertices[4].y = f.vertices[7].y = 30;
        for (const Vec3 v : {Vec3{30, -500, 0}, Vec3{30, -30, 0}, Vec3{1000, -30, 0}, Vec3{1000, -500, 0}}) f.vertices.push_back(v);
        for (uint32_t i = 8; i < 12; ++i) {
            AasEdge e;
            e.v[0] = i, e.v[1] = i == 11 ? 8 : i + 1, e.flags = 1;
            f.edges.push_back(e), f.edgeRefs.push_back(int32_t(i + 1));
        }
        f.planes.push_back({0, 1, 0, 0});
    }
    const uint32_t rooms = apart ? 3 : 2;
    f.areas.resize(rooms + 1);
    for (uint32_t a = 1; a <= rooms; ++a) f.areas[a].contents = 8, f.areas[a].flags = 2, f.areas[a].firstEdge = a * 4 - 3, f.areas[a].numEdges = 4;
    f.nodes.resize(2);
    f.nodes[1].plane = 1, f.nodes[1].child[0] = -2, f.nodes[1].child[1] = -1;
    if (apart) f.nodes.resize(3), f.nodes[1].child[0] = 2, f.nodes[2].plane = 2, f.nodes[2].child[0] = -2, f.nodes[2].child[1] = -3;
    for (const float y : {-300.f, 400.f}) {
        if (!joined) break;
        AasReach r;
        r.type = AasReach::kWalk, r.from = 1, r.to = apart && y < 0 ? 3 : 2, r.start = {-30, y, 0}, r.end = {30, y, 0};
        f.reaches.push_back(r);
    }
    std::string error;
    CHECK(nav.build(f, error));
}

}  // namespace

TEST(a_parked_bomb_car_can_be_taken) {
    // It is a thing that breaks, and has something in it for the bag.
    Trip t;
    t.more = entity("parked", "idProp_Breakable", at(30, 0, 40) + "inventoryDecl = \"inventory/jug\";") + entity("barrel", "idProp_Breakable", at(-30, 0, 40));
    CHECK(t.enter());
    t.rig.run(1);
    CHECK(t.campaign.story().count("inventory/jug") == 1);
    const Entity* parked = t.game().world().find("parked");
    const Entity* barrel = t.game().world().find("barrel");
    CHECK((!parked || !parked->present()) && barrel && barrel->present());
}

// The short way back opens once he has what lies behind it, so the way there leads round it. If there is none, the arrow stays.
TEST(no_arrow_through_a_door_that_only_the_goal_unlocks) {
    for (const bool round : {true, false}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -255, 0}, {20, 355, 300}}, {{-20, -2000, 0}, {20, -345, 300}}, {{-20, 445, 0}, {20, 2000, 300}},
                                              // round the goal, so that only the paths of the characters know a way
                                              {{480, -420, 0}, {490, -180, 300}}, {{710, -420, 0}, {720, -180, 300}}, {{480, -190, 0}, {720, -180, 300}}, {{480, -420, 0}, {720, -410, 300}}}));
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idGuiEntity", at(600, -300, 40) + "initialState = \"INIT_STATE_READY\"; usable = true; " + target("unlock")) + entity("unlock", "idTarget_UnlockDoor", target("door")) +
                 entity("door", "idDoor_Parametric", at(0, -300, 0) + "locked = true; clipModelInfo = { clipModelName = \"test/crate\"; }") +
                 (round ? "" : entity("wall", "idDynamicEntity", at(0, 400, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }"));
        CHECK(t.enter());
        t.game().placePlayer({-500, -300, 1}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(4);
        const std::vector<Vec3>& line = t.game().guide().line();
        CHECK(t.game().hud().way && t.game().guide().known());
        CHECK(!round || std::any_of(line.begin(), line.end(), [](Vec3 p) { return p.y > 300; }));
    }
}

// Outside may be a yard with walls round it, and the paths of the characters lead through those.
TEST(who_can_only_crouch_from_a_niche_into_a_walled_yard_is_put_back) {
    for (const bool walled : {false, true}) {
        Trip t;
        t.rig.assets.nav = floorTo(2000);
        std::vector<rig::Box> all{{{-2000, -2000, -50}, {2000, 2000, 0}}, {{190, -30, 0}, {200, 30, 200}}, {{190, -40, 0}, {420, -30, 200}}, {{190, 30, 0}, {420, 40, 200}}, {{380, -30, 52}, {420, 30, 200}}};
        if (walled) all.insert(all.end(), {{{410, 150, 0}, {800, 160, 300}}, {{410, -160, 0}, {800, -150, 300}}, {{800, -160, 0}, {810, 160, 300}}, {{410, 40, 0}, {420, 160, 300}}, {{410, -160, 0}, {420, -40, 300}}});
        t.rig.assets.solids.build(boxes(all));
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("world", "idWorldspawn", "") + entity("start", "idPlayerStart", at(-300, 0, 1)) + entity("goal", "idGuiEntity", at(900, 450, 40) + "initialState = \"INIT_STATE_READY\"; usable = true;");
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(1);
        t.game().placePlayer({290, 0, 1}, 0);
        for (int i = 0; i < 900 && !t.rig.logged("crouching leads out of that niche"); ++i) t.rig.run(0.1, forward());
        CHECK(t.rig.logged("to where nothing leads on") == int(walled) && (t.game().playerFeet().x > 420) == !walled);
    }
}

// Round a gap at the edge of a hall there may be nothing but invisible walls, with the hall right before his eyes. After loading
// only the start of the level is known of all the places where he was, and that may be locked since.
TEST(who_is_wedged_between_invisible_walls_is_put_beside_them) {
    for (const bool seen : {false, true}) {
        Trip t;
        t.rig.assets.nav = floorTo(2000);
        const uint32_t what = seen ? 1u : uint32_t(kContentsPlayerClip);
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{270, -30, 0}, {280, 30, 400}, what}, {{320, -30, 0}, {330, 30, 400}, what}, {{270, -30, 0}, {330, -20, 400}, what}, {{270, 20, 0}, {330, 30, 400}, what}}));
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("world", "idWorldspawn", "") + entity("start", "idPlayerStart", at(-600, 0, 1)) + entity("goal", "idGuiEntity", at(900, 450, 40) + "initialState = \"INIT_STATE_READY\"; usable = true;");
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(1);
        t.game().placePlayer({300, 0, 1}, 0);
        t.rig.run(1);
        CHECK(t.reload());
        for (int i = 0; i < 400 && !t.rig.logged("wedged in there"); ++i) t.rig.run(0.1, forward());
        CHECK(t.rig.logged("wedged in there") == 1);
        CHECK((std::fabs(t.game().playerFeet().x - 300) < 250) == !seen);
    }
}

// Behind a counter, where nobody walks: the way there ends beside him, but he can use it from where he is.
TEST(the_arrow_leads_straight_to_what_is_at_hand) {
    Trip t;
    twoRooms(t.rig.assets.nav);
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.more = entity("world", "idWorldspawn", "") + entity("goal", "idGuiEntity", at(440, 570, 60) + "initialState = \"INIT_STATE_READY\"; usable = true;");
    CHECK(t.enter());
    t.game().world().applyJob("m", JobState::Accepted);
    const auto off = [&] {
        const Vec3 to = Vec3{440, 570, 0} - t.game().playerFeet();
        return std::fabs(std::remainder(t.game().hud().wayYaw + t.game().view().yaw - std::atan2(to.y, to.x), 2 * kPi));
    };
    t.game().placePlayer({380, 480, 1}, std::atan2(90.f, 60.f));
    t.rig.run(2);
    CHECK(t.game().useTarget() == t.game().world().find("goal")->id && t.game().hud().way);
    CHECK(off() < 0.05f && t.game().guide().line().size() == 2);
}

// Both gates are shut. The near one only opens from its other side; the far one does when somebody here is dead.
TEST(the_arrow_leads_to_the_gate_that_opens_from_here) {
    for (const bool guarded : {true, false}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.script = "object valve { entity playerClip; void onTrigger( entity by ); boolean use( entity actor, float state ); };\n"
                              "void valve::onTrigger( entity by ) { playerClip.hide(); }\nboolean valve::use( entity actor, float state ) { onTrigger( actor ); return true; }\n";
        const auto gate = [](const std::string& name, int y) { return entity(name, "idDynamicEntity", at(0, y, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }"); };
        const auto valve = [](const std::string& name, int x, int y, const std::string& of) { return entity(name, "idMover", at(x, y, 50) + "scriptObject = { type = \"valve\"; playerClip = \"" + of + "\"; }"); };
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + gate("near", -300) + gate("far", 400) + valve("near_valve", 400, -300, "near") + valve("far_valve", 400, 400, "far") +
                 entity("guard", "idAI2", at(-800, 450, 0) + facing(-1, 0) + "health = 10; aiEditable = { groupName = \"yard\"; }") +
                 entity("orders", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"yard\"; triggers = { num = 1; item[0] = { value = 1; op = \"TRIGGEROP_GREATER_THAN_EQUAL\"; type = \"GROUP_MEMBERS_DEAD\"; target = \"" +
                                                             std::string(guarded ? "far_valve" : "nothing") + "\"; } } } }");
        CHECK(t.enter());
        t.game().placePlayer({-500, -300, 1}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(4);
        const auto goesFar = [&] {
            const std::vector<Vec3>& line = t.game().guide().line();
            return t.game().guide().known() && std::any_of(line.begin(), line.end(), [](Vec3 p) { return p.y > 300; });
        };
        CHECK(t.game().guide().known() && goesFar() == guarded);
        // From the other side one can turn it, so nothing speaks against that way.
        t.game().placePlayer({500, -300, 1}, 0);
        t.game().world().use(t.game().world().find("near_valve")->id, t.game().world().player());
        t.game().placePlayer({-500, -300, 1}, 0);
        t.rig.run(4);
        CHECK(t.game().guide().known() && !goesFar());
    }
}

// The characters walk through what stops the player, or below it. He goes through the gap that they know nothing of.
TEST(the_arrow_leads_round_what_is_a_wall_only_for_the_player) {
    for (const uint32_t what : {uint32_t(kContentsPlayerClip), uint32_t(kContentsSolid)}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -2000, 0}, {20, 50, 300}, what}, {{-20, 150, 0}, {20, 2000, 300}, what}}));
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0));
        CHECK(t.enter());
        t.game().placePlayer({-500, -300, 1}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(6);
        const std::vector<Vec3>& line = t.game().guide().line();
        CHECK(t.game().guide().known() && line.size() > 2);
        for (size_t i = 1; i < line.size(); ++i)
            if (line[i - 1].x < 0 && line[i].x >= 0) {
                const Vec3 p = lerp(line[i - 1], line[i], -line[i - 1].x / (line[i].x - line[i - 1].x));
                CHECK(p.y > 50 && p.y < 150);
            }
    }
}

// Also in open country, where there are roads: both doors that the characters know of never open.
TEST(the_arrow_leads_round_the_house_whose_front_door_never_opens) {
    Trip t;
    twoRooms(t.rig.assets.nav);
    t.rig.assets.roads.build({{"road", {{{-1900, -1900, 0}}, {{0, -1900, 0}}, {{1900, -1900, 0}}}}});
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -2000, 0}, {20, -330, 300}}, {{-20, -270, 0}, {20, 50, 300}}, {{-20, 150, 0}, {20, 370, 300}}, {{-20, 430, 0}, {20, 2000, 300}}}));
    const auto door = [](const std::string& name, int y) { return entity(name, "idDoor_Parametric", at(0, y, 0) + "locked = true; clipModelInfo = { clipModelName = \"test/crate\"; }"); };
    t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + door("front", -300) + door("back", 400);
    CHECK(t.enter());
    t.game().placePlayer({-500, -300, 1}, 0);
    t.game().world().applyJob("m", JobState::Accepted);
    t.rig.run(8);
    const std::vector<Vec3>& line = t.game().guide().line();
    CHECK(t.game().guide().known() && line.size() > 2);
    for (size_t i = 1; i < line.size(); ++i)
        if (line[i - 1].x < 0 && line[i].x >= 0) {
            const Vec3 p = lerp(line[i - 1], line[i], -line[i - 1].x / (line[i].x - line[i - 1].x));
            CHECK(p.y > 50 && p.y < 150);
        }
}

// No way leads into the other room, but who walks into the trap wakes up there. One that only puts him elsewhere in his
// own room is no use.
TEST(the_arrow_leads_into_the_trap_that_puts_the_player_where_it_goes_on) {
    for (const bool across : {true, false}) {
        Trip t;
        twoRooms(t.rig.assets.nav, false);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -2000, 0}, {20, 2000, 900}}}));
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) +
                 entity("trap", "idTrigger", at(-700, 300, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }" + target("sleep")) + entity("sleep", "idTarget_Count", "count = 1; " + target("wake")) +
                 entity("wake", "idTarget_Teleport", at(across ? 500 : -300, 200, 10) + "targetActivator = true;");
        CHECK(t.enter());
        t.game().placePlayer({-500, -300, 1}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(15);
        const std::vector<Vec3>& line = t.game().guide().line();
        const bool there = t.game().guide().known() && !line.empty() && length(Vec3{line.back().x + 700, line.back().y - 300, 0}) < 80;
        CHECK(there == across);
    }
}

// Nobody opens that door by hand, key or not. Locked, a button beside it does; shut and not locked, nothing.
TEST(the_arrow_leads_to_the_button_beside_a_door) {
    for (const bool locked : {true, false}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.script = "object button { boolean use( entity actor, float state ); };\nboolean button::use( entity actor, float state ) { $door.activate( actor ); return true; }\n";
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -2000, 0}, {20, -330, 300}}, {{-20, -270, 0}, {20, 370, 300}}, {{-20, 430, 0}, {20, 2000, 300}}}));
        const auto door = [](const std::string& name, int y, const std::string& more) { return entity(name, "idDoor_Parametric", at(0, y, 0) + "playerUsable = false; requiredKey = \"" + kKey + "\"; clipModelInfo = { clipModelName = \"test/crate\"; }" + more); };
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + door("door", -300, locked ? "locked = true; opensWhenUnlocked = true;" : "") +
                 (locked ? door("other", 400, "locked = true;") + entity("push", "idMover", at(-500, 100, 50) + "scriptObject = { type = \"button\"; }") : "");
        t.campaign.story().give(kKey, 1);
        CHECK(t.enter());
        t.game().placePlayer({-500, -300, 1}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(9);
        const std::vector<Vec3>& line = t.game().guide().line();
        if (locked) CHECK(t.game().wayOpener() == t.game().world().find("push")->id);
        else CHECK(t.game().guide().known() && std::any_of(line.begin(), line.end(), [](Vec3 p) { return p.y > 300; }));
    }
}

// A blast door is made of several pieces, and beside the first one stands the next. The bomb car's way leads through there, where
// no path does.
TEST(a_door_of_several_pieces_is_shut_where_any_of_them_is) {
    Trip t;
    twoRooms(t.rig.assets.nav, false);
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.rig.assets.script = "object button { boolean use( entity actor, float state ); };\nboolean button::use( entity actor, float state ) { $door.activate( actor ); return true; }\n";
    t.rig.assets.solids.build(boxes({{{-800, -600, -50}, {800, 300, 0}}, {{-20, -2000, 0}, {20, -430, 300}}, {{-20, -270, 0}, {20, 2000, 300}}}));
    t.more = entity("world", "idWorldspawn", "") + entity("goal", "idTrigger_RcBombcar_Damage", at(600, -300, 0)) + entity("door", "idDoor_Parametric", at(0, -300, 0) + "locked = true; playerUsable = false; opensWhenUnlocked = true; clipModelInfo = { clipModelName = \"test/crate\"; }") + entity("push", "idMover", at(-500, 100, 50) + "scriptObject = { type = \"button\"; }");
    CHECK(t.enter());
    LevelSolids& solids = t.game().solids();
    for (const float y : {-345.0f, -400.0f}) solids.movePiece(solids.addPiece(t.game().world().find("door")->id, t.rig.assets.shapes("test/crate"), true), {0, y, 0}, Axis{});
    t.game().placePlayer({-500, -300, 1}, 0);
    t.game().world().applyJob("m", JobState::Accepted);
    t.rig.run(8);
    CHECK(t.game().wayOpener() == t.game().world().find("push")->id);
}

// There is no way round the flame, and its valve is on this side, or another one on this side turns that. Not so a line that
// is only crossed.
TEST(the_arrow_leads_to_the_valve_of_a_flame) {
    for (const auto& [itself, line] : {std::pair{true, false}, std::pair{true, true}, std::pair{false, false}}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.script = "object valve { entity playerClip; void onTrigger( entity by ); boolean use( entity actor, float state ); };\n"
                              "void valve::onTrigger( entity by ) { playerClip.hide(); self.activateTargets( by ); }\nboolean valve::use( entity actor, float state ) { onTrigger( actor ); return true; }\n";
        const auto gate = [](const std::string& name, int y) { return entity(name, "idDynamicEntity", at(0, y, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }"); };
        const auto valve = [](const std::string& name, int x, int y, const std::string& of, const std::string& more) { return entity(name, "idMover", at(x, y, 50) + more + "scriptObject = { type = \"valve\"; playerClip = \"" + of + "\"; }"); };
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + gate("near", -300) + gate("far", 400) + gate("else", 5000) + valve("near_valve", itself ? -600 : 400, -300, "near", "") +
                 (itself ? "" : valve("other_valve", -700, 100, "else", target("near_valve"))) +
                 (line ? entity("line", "idTrigger", at(-700, 100, 0) + target("near_valve") + "clipModelInfo = { clipModelName = \"test/box\"; }") : "");
        CHECK(t.enter());
        t.game().placePlayer({-500, -300, 1}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(6);
        const EntityId valveHere = t.game().world().find(itself ? "near_valve" : "other_valve")->id;
        CHECK(t.game().wayOpener() == valveHere);
        t.game().world().use(valveHere, t.game().world().player());
        t.rig.run(3);
        CHECK(!t.game().world().find("near")->present() && t.game().wayOpener() == kNoEntity && t.game().guide().known());
    }
}

// Two ways out into the open: the nearer one is behind a door that stays locked this time. Whoever is through once that is open is not sent back.
TEST(the_arrow_leads_to_the_way_out_that_is_not_locked) {
    Trip t;
    twoRooms(t.rig.assets.nav, true, true);
    t.rig.assets.solids.build(boxes({{{-1000, -500, -50}, {1000, 500, 0}}, {{-20, -2000, 0}, {20, -330, 300}}, {{-20, -270, 0}, {20, 370, 300}}, {{-20, 430, 0}, {20, 2000, 300}}, {{20, -20, 0}, {2000, 20, 300}}}));
    t.rig.files["job/m"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"elsewhere\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; } }";
    const auto exit = [](const std::string& name, int y) { return entity(name, "idVolume_ShowGui_Leveltransition", at(600, y, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\n" + target("to_wild")); };
    t.more = entity("world", "idWorldspawn", "") + exit("near", -300) + exit("other", 400) + entity("to_wild", "idTarget_LevelTransition", at(0, 0, 0) + "mapName = \"game/wild/wild\"; spawnSpot = \"mouth\";") +
             entity("door", "idDoor_Parametric", at(0, -300, 0) + "locked = true; opensWhenUnlocked = true; clipModelInfo = { clipModelName = \"test/crate\"; }");
    CHECK(t.enter());
    World& w = t.game().world();
    t.game().placePlayer({-500, -300, 1}, 0);
    w.applyJob("m", JobState::Accepted);
    const auto pointed = [&] { return t.campaign.story().objective(w).entity; };
    CHECK(pointed() == w.find("near")->id);
    t.rig.run(25);
    CHECK(pointed() == w.find("other")->id);
    t.rig.run(5);  // and stays there
    CHECK(pointed() == w.find("other")->id && t.game().guide().known());
    w.activateByName("door", w.player());
    t.game().placePlayer({400, -300, 1}, 0);
    t.rig.run(4);
    CHECK(pointed() == w.find("near")->id);
}

// The nearer one is where nobody gets back to: he has jumped down from there, say.
TEST(the_arrow_leads_to_the_way_out_that_he_gets_to) {
    Trip t;
    twoRooms(t.rig.assets.nav, false, true);
    t.rig.assets.solids.build(boxes({{{-1000, -500, -50}, {1000, 500, 0}}, {{-20, -2000, 0}, {20, 370, 300}}, {{-20, 430, 0}, {20, 2000, 300}}, {{20, -20, 0}, {2000, 20, 300}}}));
    t.rig.files["job/m"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"elsewhere\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; } }";
    const auto exit = [](const std::string& name, int y) { return entity(name, "idVolume_ShowGui_Leveltransition", at(600, y, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\n" + target("to_wild")); };
    t.more = entity("world", "idWorldspawn", "") + exit("near", -300) + exit("other", 400) + entity("to_wild", "idTarget_LevelTransition", at(0, 0, 0) + "mapName = \"game/wild/wild\"; spawnSpot = \"mouth\";");
    CHECK(t.enter());
    World& w = t.game().world();
    t.game().placePlayer({-500, -300, 1}, 0);
    w.applyJob("m", JobState::Accepted);
    const auto pointed = [&] { return t.campaign.story().objective(w).entity; };
    CHECK(pointed() == w.find("near")->id);
    t.rig.run(25);
    CHECK(pointed() == w.find("other")->id && t.game().hud().way && t.game().guide().known());
    // Not for good: he may have been in a pit, and get up out of it or be put beside it.
    t.campaign.story().exitIsBarred(w.find("near")->id, kNoEntity, {0, 0, -100});
    CHECK(pointed() == w.find("near")->id);
    t.campaign.story().exitIsBarred(w.find("near")->id, kNoEntity, t.game().playerFeet());
    CHECK(pointed() == w.find("other")->id);
    t.game().placePlayer({700, -300, 1}, 0);
    CHECK(pointed() == w.find("near")->id);
    t.rig.run(5);
    CHECK(pointed() == w.find("near")->id);
}

// The core of a field stands behind it, and can be shot from this side, over a wall that nobody gets over.
TEST(on_the_way_to_a_console_the_core_of_another_gate_is_shot_first) {
    Trip t;
    twoRooms(t.rig.assets.nav, true, true);
    t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -2000, 0}, {20, -345, 300}}, {{-20, -255, 0}, {20, 340, 300}}, {{-20, 460, 0}, {20, 2000, 300}}, {{20, -20, 0}, {2000, 20, 300}}}));
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    const auto gate = [](const std::string& name, int y) { return entity(name, "idDynamicEntity", at(0, y, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }"); };
    t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + gate("near", -300) + gate("far", 400) +
             entity("console", "idGuiEntity", at(400, 300, 0) + "initialState = \"INIT_STATE_READY\"; usable = true; target = \"hide\";") + entity("hide", "idTarget_Hide", at(0, 0, 0) + target("near")) + entity("off", "idTarget_Remove", at(0, 0, 0) + "targets = { num = 2; item[0] = \"field\"; item[1] = \"far\"; }") +
             entity("field", "idTrigger_Hurt", at(0, 400, 0) + "damageDecl = \"damage/triggerhurt_regimefield\"; triggerOnce = false; wait = 0.1; clipModelInfo = { clipModelName = \"test/box\"; }") +
             entity("core", "idRegimeTile", at(-400, 450, 0) + "damageable = true; nonEMPDamageScale = 1; maxHealth = 20; powerDownTime = -1; propogationDelay = 10; clipModelInfo = { type = \"CLIPMODEL_CYLINDER\"; size = { x = 64; y = 64; z = 128; } } " + target("off"));
    CHECK(t.enter());
    World& w = t.game().world();
    t.game().placePlayer({-700, 0, 1}, 0);
    w.applyJob("m", JobState::Accepted);
    t.rig.run(12);
    CHECK(t.game().wayOpener() == w.find("console")->id);
    t.game().placePlayer({-200, 400, 1}, 0);
    t.rig.run(4);
    CHECK(t.game().wayOpener() == w.find("core")->id);
    w.activateByName("core", w.player()), w.activateByName("off", w.player());
    t.rig.run(12);
    CHECK(t.game().wayOpener() == w.find("console")->id);
}

TEST(the_arrow_leads_to_where_a_core_can_be_shot_from) {
    for (const bool solid : {true, false}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        // Before the core and all along the middle something is in the way, but for the gates.
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -255, 0}, {20, 60, 300}}, {{-20, -2000, 0}, {20, -345, 300}}, {{-20, 60, 0}, {20, 340, 50}}, {{-20, 460, 0}, {20, 2000, 300}}}));
        const std::string field = std::string("damageDecl = \"damage/triggerhurt_regimefield\"; triggerOnce = false; wait = 0.1; clipModelInfo = { clipModelName = \"test/box\"; }\n");
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + entity("field", "idTrigger_Hurt", at(0, -300, 0) + field) + entity("field_2", "idTrigger_Hurt", at(0, 400, 0) + field) +
                 (solid ? entity("clip", "idDynamicEntity", at(0, -300, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }") + entity("clip_2", "idDynamicEntity", at(0, 400, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }") : "") +
                 entity("off", "idTarget_Remove", at(0, 0, 0) + "targets = { num = 4; item[0] = \"field\"; item[1] = \"field_2\"; item[2] = \"clip\"; item[3] = \"clip_2\"; }") +
                 entity("core", "idRegimeTile", at(400, 160, 0) + "damageable = true; nonEMPDamageScale = 1; maxHealth = 20; powerDownTime = -1; propogationDelay = 10; clipModelInfo = { type = \"CLIPMODEL_CYLINDER\"; size = { x = 64; y = 64; z = 128; } } " + target("off"));
        CHECK(t.enter());
        World& w = t.game().world();
        t.game().placePlayer({-500, -400, 1}, 0);
        w.applyJob("m", JobState::Accepted);
        t.rig.run(10);  // jumps and crawling are looked at first
        const EntityId core = w.find("core")->id;
        CHECK(t.game().wayOpener() == core && !t.game().coreInView(*w.get(core), t.game().playerEye()) && t.game().guide().known());
        const Vec3 to = t.game().guide().line().empty() ? Vec3{} : t.game().guide().line().back();
        CHECK(to.x < -20 && t.game().coreInView(*w.get(core), to + Vec3{0, 0, 60}));
        // From there straight at it.
        t.game().placePlayer(to + Vec3{0, 0, 1}, 0);
        t.rig.run(2);
        CHECK(t.game().wayOpener() == core && t.game().guide().line().size() == 2);
        w.activateByName("core", w.player());
        t.rig.run(5);
        CHECK(t.game().wayOpener() == kNoEntity && t.game().guide().known());
    }
}

// Straight ahead stands a gate that nothing in the level ever touches, and on the way round one that somebody opens.
TEST(the_arrow_leads_to_the_gate_that_opens_and_not_through_a_dead_one) {
    for (const bool dead : {true, false}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -255, 0}, {20, 360, 300}}, {{-20, -2000, 0}, {20, -345, 300}}, {{-20, 440, 0}, {20, 2000, 300}}}));
        const auto gate = [](const std::string& name, int y) { return entity(name, "idDynamicEntity", at(0, y, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }"); };
        const auto opener = [](const std::string& name, int y, const std::string& what) {
            return entity(name, "idTrigger", at(-400, y, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } " + target(name + "_away")) + entity(name + "_away", "idTarget_Hide", target(what));
        };
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + gate("ahead", -300) + gate("round", 400) + opener("far", 700, "round") + (dead ? "" : opener("near", -700, "ahead"));
        CHECK(t.enter());
        World& w = t.game().world();
        t.game().placePlayer({-700, -300, 1}, 0);
        w.applyJob("m", JobState::Accepted);
        bool through = false;
        for (int n = 0; n < 24; ++n) {
            t.rig.run(0.5);
            const std::vector<Vec3>& line = t.game().guide().line();
            for (size_t i = 1; i < line.size(); ++i)
                if (line[i - 1].x < 0 && line[i].x >= 0) through |= lerp(line[i - 1], line[i], -line[i - 1].x / (line[i].x - line[i - 1].x)).y < 0;
        }
        CHECK(t.game().hud().way && !(through && dead));
        CHECK(t.game().openers().untouched(w, *w.find("ahead")) == dead && !t.game().openers().untouched(w, *w.find("round")));
    }
}

// Four walls without a door that nothing ever moves, too high to jump over. He is let out, but not where a script may open them.
TEST(who_is_shut_in_by_what_never_moves_is_let_out) {
    for (const bool opens : {false, true}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        const auto was = t.rig.assets.shapes;
        t.rig.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
            return name == "test/pit" ? makeShape(boxes({{{-200, -200, 0}, {200, -190, 200}}, {{-200, 190, 0}, {200, 200, 200}}, {{-200, -200, 0}, {-190, 200, 200}}, {{190, -200, 0}, {200, 200, 200}}})) : was(name);
        };
        const auto part = [](const std::string& name, const std::string& model, int x) { return entity(name, "idDynamicEntity", at(x, 0, 0) + "solid = true; clipModelInfo = { clipModelName = \"" + model + "\"; }"); };
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + part("walls", "test/pit", -500) + part("thin", "test/leaf", 900) + (opens ? entity("away", "idTarget_Hide", target("walls")) : "");
        CHECK(t.enter());
        World& w = t.game().world();
        CHECK(t.game().solids().stays(w.find("walls")->id) == !opens && !t.game().solids().stays(w.find("thin")->id));
        t.game().placePlayer({-350, 0, 1}, 0);
        w.applyJob("m", JobState::Accepted);
        t.rig.run(20);
        CHECK(t.game().playerFeet().x < -310);
        t.rig.run(50);
        CHECK((t.game().playerFeet().x > -300) == !opens);
    }
}

// An older save may have him in a room whose door is solid only now, and locked for good. He is let out, but not where
// something opens it, nor where he can make what grinds the lock open. And nobody gets in like that.
TEST(who_is_locked_in_for_good_is_let_out_but_not_in) {
    enum { Locked, Opened, Grinder, Outside };
    for (const int how : {Locked, Opened, Grinder, Outside}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.files["inventoryitem/inventory/ingredients/gears"] = "{ edit = { maxInventoryCount = 9; } }";
        t.rig.files["inventoryitem/inventory/recipes/lockgrinder"] = "{ edit = { recipe = \"grinder\"; } }";
        t.rig.files["recipe/grinder"] = "{ edit = { produces = \"inventory/lockgrinder\"; ingredients = { num = 1; item[0] = { inventoryDecl = \"inventory/ingredients/gears\"; count = 2; } } } }";
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-900, -200, 0}, {-500, -190, 200}}, {{-900, 190, 0}, {-500, 200, 200}}, {{-900, -200, 0}, {-890, 200, 200}},
                                         {{-510, -200, 0}, {-500, -40, 200}}, {{-510, 40, 0}, {-500, 200, 200}}}));
        const auto was = t.rig.assets.shapes;
        t.rig.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/door" ? makeShape(boxes({{{-4, -40, 0}, {4, 40, 200}}})) : was(name); };
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", how == Outside ? at(-800, 0, 0) : at(600, -300, 0)) +
                 entity("door", "idDoor_Parametric", at(-505, 0, 0) + "locked = true; clipModelInfo = { clipModelName = \"test/door\"; }") +
                 (how == Opened ? entity("switch", "idTrigger", at(900, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } " + target("door")) : "") +
                 (how == Grinder ? entity("lock", "idProp_LockGrinder", at(-520, 0, 50)) : "");
        CHECK(t.enter());
        t.game().give("inventory/recipes/lockgrinder", 1), t.game().give("inventory/ingredients/gears", how == Grinder ? 2 : 1);
        CHECK(t.game().inventory().count("inventory/ingredients/gears") == (how == Grinder ? 2 : 1));
        t.game().world().applyJob("m", JobState::Accepted);
        t.game().placePlayer({how == Outside ? -420.f : -600.f, 0, 1}, how == Outside ? kPi : 0);
        t.rig.run(10);
        const auto inside = [&] { return t.game().playerFeet().x < -500; };
        CHECK(inside() == (how != Outside));
        GameInput go;
        go.forward = 1;
        t.rig.run(50, go);
        CHECK(inside() == (how == Opened || how == Grinder));
    }
}

// The door of the first Ark is of its own kind and in several pieces, the first of them over his head. It shows, locked,
// once he has gone. During the opening another keeps him in, and has to.
TEST(nobody_is_left_behind_the_shut_door_of_the_first_ark) {
    // The paths know nothing of the inside of the real one; they begin beyond it.
    enum { Later, Opening, OffThePaths, NoneKnown };
    for (const int how : {Later, Opening, OffThePaths, NoneKnown}) {
        const bool opening = how == Opening;
        const float x = how >= OffThePaths ? -1000 : 0;
        Rig r;
        r.files["job/jobs/support/support_game_start"] = r.files["job/jobs/wasteland1/hagar/hidden/talk_to_dan_1"] = "{ edit = { } }";
        r.assets.map = Story::kFirstMap;
        twoRooms(r.assets.nav);
        r.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{x - 900, -200, 0}, {x - 500, -190, 300}}, {{x - 900, 190, 0}, {x - 500, 200, 300}}, {{x - 900, -200, 0}, {x - 890, 200, 300}},
                                     {{x - 510, -200, 0}, {x - 500, -40, 300}}, {{x - 510, 40, 0}, {x - 500, 200, 300}}, {{x - 510, -40, 240}, {x - 500, 40, 300}}}));
        CHECK(r.start(entity("world", "idWorldspawn", "") + entity("door", "idDoor_Animated", at(int(x) - 505, 0, 0) + "locked = true;")));
        World& w = r.game->world();
        // As they come with its picture.
        for (const Aabb& piece : {Aabb{{-4, -40, 160}, {4, 40, 240}}, Aabb{{-4, -40, 0}, {4, 0, 160}}, Aabb{{-4, 0, 0}, {4, 40, 160}}})
            r.game->solids().add(w, w.find("door")->id, makeShape(boxes({{piece.min, piece.max}})), {}, Axis());
        w.applyJob("jobs/support/support_game_start", JobState::Completed);
        if (!opening) w.applyJob("jobs/wasteland1/hagar/hidden/talk_to_dan_1", JobState::Accepted);
        const EntityId door = w.find("door")->id;
        CHECK(animatedDoorOf(w.find("door")) && animatedDoorOf(w.find("door"))->locked());
        r.game->placePlayer({x - 600, 15, 1}, 0);
        GameInput go;
        go.forward = 1;
        for (int n = 0; n < 90 && r.game->playerFeet().x < x - 500; ++n) r.run(1, go);
        CHECK((r.logged("shut in for good") > 0) == !opening);
        // It was away as he went out, and falls shut behind him.
        w.setHidden(door, true);
        if (how == OffThePaths) r.game->placePlayer({-800, 15, 1}, 0), r.run(6);  // a quiet moment that they do know
        r.game->placePlayer({x - 600, 15, 1}, 0);
        r.run(6);  // the quiet moment is inside, the next one well after
        r.game->placePlayer({how >= OffThePaths ? -900.f : -400.f, 15, 1}, 0);
        w.setHidden(door, false);
        r.run(1.5);
        w.damage(w.player(), 1000, kNoEntity);
        r.run(10);
        CHECK(r.game->playerAlive() && (r.logged("the way back is shut") > 0) == !opening);
        CHECK(opening || r.game->playerFeet().x > x - 500);
    }
}

// The same in a wide hall, where nothing shows that he is shut in. Only a save from when one still walked through locked
// doors lets him out of there; so it does once more if he saves again before that.
TEST(a_save_from_when_locked_doors_let_everybody_through_lets_him_out) {
    // An older save; one from today; an older one that is saved again; the first two with a door that something might open.
    for (const int how : {0, 1, 2, 3, 4}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}}));
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(800, 0, 0)) + entity("door", "idDoor_Parametric", at(0, 0, 0) + "locked = true; clipModelInfo = { clipModelName = \"test/wide\"; }");
        if (how > 2) t.more += entity("opener", "idTarget_Unlock", target("door"));
        CHECK(t.enter());
        auto& kept = t.campaign.story().extras();
        const auto again = [&] {
            t.game().store();
            return t.enter();
        };
        CHECK(again());
        if (how != 1 && how != 4) {
            t.game().store();
            CHECK(kept.erase("walked through doors") == 1);
            CHECK(t.enter());
        }
        if (how == 2) CHECK(again());
        t.game().world().applyJob("m", JobState::Accepted);
        t.game().placePlayer({-100, 0, 1}, 0);
        GameInput go;
        go.forward = 1;
        t.rig.run(50, go);
        CHECK((t.game().playerFeet().x > 0) == (how == 0 || how == 2));
        t.rig.run(300, go);
        CHECK((t.game().playerFeet().x > 0) == (how != 1 && how != 4));
    }
}

// While the gate to the hall is still shut, the only way seems to lead through a barrier that opens from its other side.
// Once the hall is open the arrow goes there, though the barrier still stands.
TEST(a_barrier_on_the_long_way_is_forgotten_once_the_hall_is_open) {
    Trip t;
    twoRooms(t.rig.assets.nav);
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -255, 0}, {20, 360, 300}}, {{-20, -2000, 0}, {20, -345, 300}}, {{-20, 440, 0}, {20, 2000, 300}}}));
    const auto gate = [](const std::string& name, int y) { return entity(name, "idDynamicEntity", at(0, y, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }"); };
    t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + gate("hall", -300) + gate("barrier", 400) +
             entity("behind", "idTrigger", at(500, 400, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } " + target("away")) + entity("away", "idTarget_Hide", target("barrier"));
    CHECK(t.enter());
    World& w = t.game().world();
    t.game().placePlayer({-48, 400, 1}, 0);
    w.applyJob("m", JobState::Accepted);
    t.rig.run(12);
    CHECK(t.game().wayOpener() == w.find("behind")->id);
    w.setHidden(w.find("hall")->id, true);
    t.game().placePlayer({-300, -300, 1}, 0);  // what the characters know as straight would lead through the wall from there
    t.rig.run(3);
    CHECK(t.game().wayOpener() == kNoEntity && t.game().guide().known() && w.find("barrier")->present());
    const std::vector<Vec3>& line = t.game().guide().line();
    CHECK(line.size() > 1 && length(line.back() - Vec3{600, -300, 0}) < 100);
    for (size_t i = 1; i < line.size(); ++i)
        if (line[i - 1].x < 0 && line[i].x >= 0) CHECK(lerp(line[i - 1], line[i], -line[i - 1].x / (line[i].x - line[i - 1].x)).y < 0);
}

// Gas behind bars holds the gate shut. Whoever has nothing left to shoot it with finds what has lain here once more, but
// not what lies on the other side, nor a second time while there is still a round.
TEST(who_has_no_round_for_what_has_to_be_shot_finds_some_again) {
    for (const std::string ammo : {"ammo/a", "ammo/r"}) {  // for the pistol, and for a gun that he does not have
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        // A window, and gates below and above it.
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -255, 0}, {20, 60, 300}}, {{-20, -2000, 0}, {20, -345, 300}}, {{-20, 60, 0}, {20, 340, 50}}, {{-20, 460, 0}, {20, 2000, 300}}}));
        const auto gate = [](const std::string& name, int y) { return entity(name, "idDynamicEntity", at(0, y, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }"); };
        const auto rounds = [](const std::string& name, int x, int y, const std::string& what) { return entity(name, "idProp_Moveable", at(x, y, 20) + "inventoryDecl = \"" + what + "\"; inventoryCount = 6;"); };
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + gate("near", -300) + gate("far", 400) + rounds("here", -700, 0, ammo) + rounds("beyond", 300, -100, "ammo/a") +
                 entity("off", "idTarget_Hide", "targets = { num = 2; item[0] = \"near\"; item[1] = \"far\"; }") +
                 entity("gas", "idProp_Breakable", at(400, 160, 0) + "explodes = true; health = 20; clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 60; y = 60; z = 100; } } " + target("off"));
        CHECK(t.enter());
        World& w = t.game().world();
        const auto lies = [&](const char* name) { const Entity* e = w.find(name); return e && e->present(); };
        w.applyJob("m", JobState::Accepted);
        t.game().give("weapon/pistol", 1), t.game().give("ammo/a", 6);
        t.game().placePlayer({-700, 0, 1}, 0);
        t.rig.run(1);
        CHECK(!lies("here"));  // taken
        t.game().placePlayer({-300, -300, 1}, 0);
        t.rig.run(10);
        CHECK(!lies("here") && t.game().wayOpener() == w.find("gas")->id);  // there are rounds in the gun
        const auto left = [&] {
            int n = t.game().inventory().count("ammo/a");
            for (const Inventory::Weapon& g : t.game().inventory().weapons()) n += g.clip;
            return n;
        };
        // Nobody shoots in this place, so they are taken away.
        CHECK(left() > 0 && t.game().spend("ammo/a", left()) && left() == 0);
        t.rig.run(8);
        CHECK(lies("here") && lies("beyond") && w.find("here") && t.game().wayOpener() == w.find("here")->id);
        // It is saved like that.
        CHECK(t.reload());
        World& again = t.game().world();
        t.rig.run(6);
        CHECK(again.find("here") && again.find("here")->present() && t.game().wayOpener() == again.find("here")->id);
        t.game().placePlayer({-700, 0, 1}, 0);
        t.rig.run(6);
        CHECK(!again.find("here") && left() > 0);
        CHECK(t.game().wayOpener() == again.find("gas")->id);
    }
}

// The only ones lie beyond the gate that the shot is to open, or behind a door whose padlock only a tool from elsewhere grinds open.
// Who has that tool is led there.
TEST(who_gets_to_no_rounds_at_all_finds_a_last_magazine) {
    for (const int how : {0, 1, 2}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -255, 0}, {20, 60, 300}}, {{-20, -2000, 0}, {20, -345, 300}}, {{-20, 60, 0}, {20, 340, 50}}, {{-20, 460, 0}, {20, 2000, 300}}}));
        const std::string crate = "clipModelInfo = { clipModelName = \"test/crate\"; }";
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + entity("far", "idDynamicEntity", at(0, 400, 0) + "solid = true; " + crate) +
                 entity("near", "idDynamicEntity", at(0, -300, 0) + "solid = true; " + crate) +
                 (how > 0 ? entity("caged", "idProp_Moveable", at(-700, -200, 20) + "inventoryDecl = \"ammo/a\"; inventoryCount = 6;") + entity("cage", "idDoor_Parametric", at(-500, 0, 0) + "locked = true; " + crate) +
                                entity("lock", "idProp_LockGrinder", at(-460, 0, 50) + "requiredInvDecl = \"inventory/lockgrinder\"; " + target("cage"))
                          : std::string()) +
                 entity("beyond", "idProp_Moveable", at(300, -100, 20) + "inventoryDecl = \"ammo/a\"; inventoryCount = 6;") + entity("off", "idTarget_Hide", "targets = { num = 2; item[0] = \"near\"; item[1] = \"far\"; }") +
                 entity("gas", "idProp_Breakable", at(400, 160, 0) + "explodes = true; health = 20; clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 60; y = 60; z = 100; } } " + target("off"));
        CHECK(t.enter());
        World& w = t.game().world();
        w.applyJob("m", JobState::Accepted);
        t.game().give("weapon/pistol", 1);
        const auto left = [&] {
            int n = t.game().inventory().count("ammo/a");
            for (const Inventory::Weapon& g : t.game().inventory().weapons()) n += g.clip;
            return n;
        };
        if (left() > 0) t.game().spend("ammo/a", left());
        if (how == 2) t.game().give("inventory/lockgrinder", 1);
        t.game().placePlayer({-300, 200, 1}, 0);
        t.rig.run(20);
        if (how == 2) {
            CHECK(left() == 0 && t.rig.logged("a last magazine") == 0 && t.game().wayOpener() == w.find("caged")->id);
            continue;
        }
        CHECK(left() > 0 && left() <= t.game().gun().def().clipSize && t.rig.logged("a last magazine") == 1);
        CHECK(t.game().wayOpener() == w.find("gas")->id);
    }
}

// Only a bomb car blows up a store of bombs. Without one he is led to the one that lies about; if that went to pieces it lies there
// once more, and if there never was one within reach he finds one on himself. Not while he has one.
TEST(who_has_no_bomb_car_left_is_led_to_one) {
    enum { Lies, Broken, None, Has };
    for (const int how : {Lies, Broken, None, Has}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}}));
        t.rig.assets.nav = floorTo(2000);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idTrigger_RcBombcar_Damage", at(900, 0, 0)) +
                 (how == None ? std::string() : entity("car", "idProp_Breakable", at(-300, 100, 10) + "inventoryDecl = \"vehicle/rcbombcontroller\"; health = 12;"));
        CHECK(t.enter());
        World& w = t.game().world();
        w.applyJob("m", JobState::Accepted);
        t.game().placePlayer({100, 0, 1}, 0);
        if (how == Has) t.game().give("vehicle/rcbombcontroller", 1);
        if (how == Broken) w.activateByName("car", w.player());
        const auto cars = [&] { return t.game().inventory().count("vehicle/rcbombcontroller"); };
        t.rig.run(7);
        CHECK(t.game().wayOpener() == kNoEntity && cars() == (how == Has));
        t.rig.run(13);
        const Entity* const car = w.find("car");
        CHECK(cars() == (how == Has || how == None));
        CHECK(t.rig.logged("a last one") == (how == None) && t.rig.logged("lie there again") == (how == Broken));
        if (how == Lies || how == Broken) CHECK(car->present() && t.game().wayOpener() == car->id);
        else CHECK(t.game().wayOpener() == kNoEntity);
        t.rig.run(30);
        CHECK(cars() <= 1);
    }
}

// The lock is on the only way on, and what the tool for it is made of may have been sold. Not while he has one, nor for a lock that the arrow
// does not lead through.
TEST(who_has_no_tool_for_the_lock_on_the_only_way_finds_a_last_one) {
    enum { Needed, Has, Beside };
    for (const int how : {Needed, Has, Beside}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        // The gap that the way leads through has a door, and there is no other.
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, 445, 0}, {20, 2000, 300}}, {{-20, -2000, 0}, {20, 355, 300}}}));
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(how == Beside ? -600 : 600, 400, 0)) +
                 entity("door", "idDoor_Parametric", at(0, 400, 0) + "locked = true; clipModelInfo = { clipModelName = \"test/crate\"; }") + entity("lock", "idProp_LockGrinder", at(-40, 400, 50) + target("door"));
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        if (how == Has) t.game().give("inventory/lockgrinder", 1);
        t.game().placePlayer({-150, 400, 1}, 0);
        const auto tools = [&] { return t.game().inventory().count("inventory/lockgrinder"); };
        t.rig.run(30);
        CHECK(tools() == (how == Has));
        t.rig.run(25);
        CHECK(tools() == (how != Beside) && t.rig.logged("a last one") == (how == Needed));
        t.rig.run(60);
        CHECK(tools() == (how != Beside));
    }
}

// One that lies about comes before the lock, and then nobody finds another in his bag.
TEST(the_arrow_leads_to_the_tool_for_a_lock_that_lies_about) {
    for (const bool lies : {true, false}) {
        Trip t;
        twoRooms(t.rig.assets.nav, true, true);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, 445, 0}, {20, 2000, 300}}, {{-20, -2000, 0}, {20, 355, 300}}}));
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, 400, 0)) + entity("door", "idDoor_Parametric", at(0, 400, 0) + "locked = true; clipModelInfo = { clipModelName = \"test/crate\"; }") +
                 entity("lock", "idProp_LockGrinder", at(-40, 400, 50)) + (lies ? entity("tool", "idProp_Moveable", at(-600, 300, 20) + "inventoryDecl = \"inventory/lockgrinder\";") : "");
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.game().placePlayer({-150, 400, 1}, 0);
        t.rig.run(30);
        const HudState h = t.game().hud();
        CHECK(h.way && (std::fabs(h.wayYaw) > 1.5f) == lies);  // it is behind him
    }
}

// While he steers his last one it is in the bag no more, but still on its way to the store.
TEST(who_steers_his_last_bomb_car_is_not_given_another) {
    Trip t;
    t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}}));
    t.rig.assets.nav = floorTo(2000);
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.rig.files["inventoryitem/vehicle/rcbombcontroller"] = "{ edit = { maxCount = 9; entityDef = \"vehicle/car\"; } }";
    t.rig.files["entitydef/vehicle/car"] = "{ class = \"idVehicle_Car\"; edit = { health = 12; remoteRange = 1000; remoteStaticRange = 300; startingWeapons = { num = 1; item[0] = \"weapon/bomb\"; } } }";
    t.rig.files["vehicleweapon/weapon/bomb"] = "{ edit = { initialAmmoDecl = \"ammo/bomb\"; } }";
    t.rig.files["ammo/ammo/bomb"] = "{ edit = { projectileDecl = \"bomb\"; } }";
    t.rig.files["projectile/bomb"] = "{ edit = { hitscan = false; splashDamageDecl = \"bomb\"; } }";
    t.rig.files["damage/bomb"] = "{ edit = { maxDamage = 10; radius = 40; } }";
    auto toy = std::make_shared<GameAssets::Car>();
    for (const Vec3 hub : {Vec3{12, 9, 5}, {12, -9, 5}, {-12, 9, 5}, {-12, -9, 5}}) {
        WheelSpec w;
        w.hub = hub, w.radius = 5, w.steering = hub.x > 0 ? 1.0f : 0.0f, w.up = 4, w.down = 2;
        toy->spec.wheels.push_back(w);
    }
    toy->spec.box = {{-18, -8, 4}, {18, 8, 14}}, toy->spec.centreOfMass = {0, 0, 6}, toy->spec.maxSpeed = 400;
    t.rig.assets.bombCars["vehicle/car"] = toy;
    t.more = entity("goal", "idTrigger_RcBombcar_Damage", at(900, 0, 0));
    CHECK(t.enter());
    t.game().world().applyJob("m", JobState::Accepted);
    t.game().placePlayer({-600, 0, 1}, 0);
    t.game().give("vehicle/rcbombcontroller", 1);
    t.rig.run(1);
    CHECK(t.game().useItem("vehicle/rcbombcontroller"));
    t.rig.run(25);
    const auto cars = [&] { return t.game().inventory().count("vehicle/rcbombcontroller"); };
    CHECK(t.game().seated() && cars() == 0 && t.rig.logged("a last one") == 0 && t.game().wayOpener() == kNoEntity);
    t.press(&GameInput::fire);
    CHECK(!t.game().seated() && t.rig.logged("set off the car") == 1);
    t.rig.run(7);
    CHECK(cars() == 0);
    t.rig.run(13);
    CHECK(cars() == 1 && t.rig.logged("a last one") == 1);
}

// All rounds lie behind a door that is shut just now, although somebody could open it: they are not offered at all.
TEST(rounds_behind_a_shut_door_are_not_offered) {
    enum { Shut, Open, Padlock };  // that one he can grind open
    for (const int how : {Shut, Open, Padlock}) {
        const bool shut = how == Shut;
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        // Beside the window with the gas, a room of its own at the back for the rounds.
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -255, 0}, {20, 60, 300}}, {{-20, -2000, 0}, {20, -345, 300}}, {{-20, 60, 0}, {20, 340, 50}}, {{-20, 460, 0}, {20, 2000, 300}}, {{-820, -2000, 0}, {-800, -335, 300}}, {{-820, -265, 0}, {-800, 2000, 300}}}));
        const std::string crate = "clipModelInfo = { clipModelName = \"test/crate\"; }";
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + entity("far", "idDynamicEntity", at(0, 400, 0) + "solid = true; " + crate) +
                 entity("near", "idDynamicEntity", at(0, -300, 0) + "solid = true; " + crate) + entity("off", "idTarget_Hide", "targets = { num = 2; item[0] = \"near\"; item[1] = \"far\"; }") +
                 (how != Open ? entity("door", "idDoor_Parametric", at(-810, -300, 0) + "locked = true; playerUsable = false; " + crate) + entity("push", "idTrigger", at(-600, 400, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } " + target("door")) : "") +
                 (how == Padlock ? entity("lock", "idProp_LockGrinder", at(-770, -300, 50) + target("door")) : "") +
                 entity("beyond", "idProp_Moveable", at(-900, -300, 20) + "inventoryDecl = \"ammo/a\"; inventoryCount = 6;") +
                 entity("gas", "idProp_Breakable", at(400, 160, 0) + "explodes = true; health = 20; clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 60; y = 60; z = 100; } } " + target("off"));
        CHECK(t.enter());
        World& w = t.game().world();
        w.applyJob("m", JobState::Accepted);
        t.game().give("weapon/pistol", 1);
        if (how == Padlock) t.game().give("inventory/lockgrinder", 1);
        const auto left = [&] {
            int n = t.game().inventory().count("ammo/a");
            for (const Inventory::Weapon& g : t.game().inventory().weapons()) n += g.clip;
            return n;
        };
        if (left() > 0) t.game().spend("ammo/a", left());
        t.game().placePlayer({-300, -300, 1}, 0);
        bool offered = false;
        for (int i = 0; i < 40; ++i) t.rig.run(0.5), offered |= t.game().wayOpener() == w.find("beyond")->id;
        CHECK(offered == !shut && (left() > 0) == shut);
        // The arrow leads to the lock, before which he may take his time.
        if (how == Padlock) t.game().placePlayer({-700, -300, 1}, 0), t.rig.run(70);
        CHECK(how != Padlock || (left() == 0 && t.game().wayOpener() == w.find("lock")->id && t.rig.logged("never gets to") == 0));
    }
}

// The search takes a door for a way through, and this one stays shut.
TEST(rounds_behind_a_door_that_stays_shut_are_given_up) {
    Trip t;
    twoRooms(t.rig.assets.nav);
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{-20, -255, 0}, {20, 60, 300}}, {{-20, -2000, 0}, {20, -345, 300}}, {{-20, 60, 0}, {20, 340, 50}}, {{-20, 460, 0}, {20, 2000, 300}}}));
    const std::string crate = "clipModelInfo = { clipModelName = \"test/crate\"; }";
    t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + entity("far", "idDynamicEntity", at(0, 400, 0) + "solid = true; " + crate) +
             entity("near", "idDynamicEntity", at(0, -300, 0) + "solid = true; " + crate) + entity("off", "idTarget_Hide", "targets = { num = 2; item[0] = \"near\"; item[1] = \"far\"; }") +
             entity("here", "idProp_Moveable", at(-900, 0, 20) + "inventoryDecl = \"ammo/a\"; inventoryCount = 6;") +
             entity("gas", "idProp_Breakable", at(400, 160, 0) + "explodes = true; health = 20; clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 60; y = 60; z = 100; } } " + target("off"));
    CHECK(t.enter());
    World& w = t.game().world();
    w.applyJob("m", JobState::Accepted);
    t.game().give("weapon/pistol", 1);
    const auto left = [&] {
        int n = t.game().inventory().count("ammo/a");
        for (const Inventory::Weapon& g : t.game().inventory().weapons()) n += g.clip;
        return n;
    };
    if (left() > 0) t.game().spend("ammo/a", left());
    t.game().placePlayer({-300, 200, 1}, 0);
    t.rig.run(20);
    CHECK(t.game().wayOpener() == w.find("here")->id && left() == 0);
    t.rig.run(60);  // he never moves, as if it were shut
    CHECK(t.rig.logged("never gets to these rounds") == 1 && t.rig.logged("a last magazine") == 1 && left() > 0);
    CHECK(t.game().wayOpener() == w.find("gas")->id);
}

// A machine shows what it has made while its hatch is still shut. What stands about does not matter, nor what holds the thing.
TEST(nobody_takes_a_thing_through_a_shut_hatch) {
    for (const bool hatch : {true, false}) {
        Trip t;
        t.more = entity("switch", "idMover", at(900, 900, 40) + (hatch ? "scriptObject = { type = \"machine\"; door = \"leaf\"; holder = \"deck\"; }" : "")) +
                 entity("leaf", "idMover", at(30, 470, 0) + "clipModelInfo = { clipModelName = \"test/leaf\"; }") + entity("deck", "idMover", at(60, 500, 10) + "clipModelInfo = { clipModelName = \"test/deck\"; }") +
                 entity("jug", "idProp_Moveable", at(60, 500, 0) + "inventoryDecl = \"weapon/pistol\";");
        CHECK(t.enter());
        World& w = t.game().world();
        t.game().placePlayer({60, 446, 1}, kPi / 2);
        t.rig.run(1);
        const auto lies = [&] { const Entity* e = w.find("jug"); return e && e->present(); };
        CHECK(lies() == hatch);
        w.setHidden(w.find("leaf")->id, true);
        t.rig.run(1);
        CHECK(!lies());
    }
}

TEST(gas_is_shot_through_a_grille_but_not_from_beside_it) {
    for (const uint32_t bars : {uint32_t(kContentsPlayerClip), 0x1u}) {  // what only stops the player, and what stops everything
        Trip t;
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{190, -300, 0}, {210, 300, 300}, bars}}));
        t.more = entity("world", "idWorldspawn", "") + entity("gas", "idProp_Breakable", at(400, 0, 0) + "explodes = true; health = 20; clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 30; y = 30; z = 60; } }");
        CHECK(t.enter());
        World& w = t.game().world();
        CHECK(t.game().coreInView(*w.find("gas"), {-100, 0, 60}).has_value() == (bars != 1));
        CHECK(!t.game().coreInView(*w.find("gas"), {300, 0, 60}));
    }
}

TEST(a_core_half_behind_a_pillar_can_still_be_shot) {
    for (const float side : {10.0f, 60.0f}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{190, -60, 0}, {210, side, 300}}}));
        t.more = entity("world", "idWorldspawn", "") + entity("core", "idRegimeTile", at(400, 0, 0) + "damageable = true; nonEMPDamageScale = 1; maxHealth = 20; clipModelInfo = { type = \"CLIPMODEL_CYLINDER\"; size = { x = 64; y = 64; z = 128; } }");
        CHECK(t.enter());
        t.game().placePlayer({-400, 0, 1}, 0);
        t.rig.run(1);
        const std::optional<Vec3> at = t.game().coreInView(*t.game().world().find("core"), t.game().playerEye());
        CHECK(at.has_value() == (side < 20) && (!at || at->y > 10));
    }
}

// How far it goes only its script knows, and one gets on from every side.
TEST(a_pump_that_rises_is_a_way_up_with_the_levers_that_move_it) {
    Trip t;
    t.rig.assets.script = "object pump { void onTrigger( entity a ); };\nvoid pump::onTrigger( entity a ) { if ( up ) { self.move( DIR_DOWN, 176 ); } else { self.move( DIR_UP, 176 ); } }\n";
    t.more = entity("deck", "idMover", at(500, 0, 200) + "clipModelInfo = { clipModelName = \"test/deck\"; } scriptObject = { type = \"pump\"; }") + entity("switch", "idMover", at(560, 0, 240) + target("deck")) +
             entity("other", "idMover", at(0, 500, 40));
    CHECK(t.enter());
    World& w = t.game().world();
    size_t n = 0;
    float left = 1e9f, right = -1e9f;
    for (const World::Passage& p : w.passages()) {
        if (p.floor != w.find("deck")->id) continue;
        ++n, left = std::min(left, p.a.x), right = std::max(right, p.a.x);
        CHECK(p.lever == w.find("switch")->id && !p.down && std::fabs(p.a.z - 200) < 2 && std::fabs(p.b.z - 376) < 2);
    }
    CHECK(n == 16 && left < 400 && right > 600);
}

TEST(who_stands_under_a_lift_that_comes_down_is_crushed) {
    for (const bool crushes : {true, false}) {
        Trip t;
        t.rig.files["damage/flat"] = "{ edit = { minDamage = 9999; maxDamage = 9999; } }";
        t.more = entity("deck", "idMover", at(500, 0, 300) + "clipModelInfo = { clipModelName = \"test/deck\"; }" + " noPush = false;" + (crushes ? " crushDamage = \"flat\";" : ""));
        CHECK(t.enter());
        World& w = t.game().world();
        const EntityId deck = w.find("deck")->id;
        t.game().placePlayer({500, 0, 1}, 0);
        t.rig.run(0.5);
        const auto send = [&](float from, float to) {
            for (float z = from; std::fabs(z - to) > 0.1f; z += from < to ? 1.0f : -1.0f) w.setTransform(deck, {500, 0, z}, Axis()), t.rig.run(1 / 60.0);
        };
        send(300, 130);  // not as long as there is room
        CHECK(t.game().playerAlive());
        send(130, 60);
        CHECK(t.game().playerAlive() == !crushes);
        if (crushes) continue;
        // Down to the ground: he is beside it, and not below the level.
        send(60, 20);
        t.rig.run(1);
        const Vec3 feet = t.game().playerFeet();
        CHECK(t.game().playerAlive() && std::fabs(feet.z) < 2 && std::max(std::fabs(feet.x - 500), std::fabs(feet.y)) > 165);
    }
}

// It has come to rest where he fell, and he is not put back into it; and who is in it all the same, from an earlier game, gets out.
TEST(nobody_stays_in_what_has_come_to_rest) {
    for (const bool dies : {true, false}) {
        Trip t;
        t.rig.files["damage/flat"] = "{ edit = { minDamage = 9999; maxDamage = 9999; } }";
        t.more = entity("deck", "idMover", at(500, 0, 300) + "clipModelInfo = { clipModelName = \"test/" + (dies ? "deck" : "hall") + "\"; } noPush = false; crushDamage = \"flat\";");
        CHECK(t.enter());
        World& w = t.game().world();
        const EntityId deck = w.find("deck")->id;
        t.rig.run(1);
        const auto filled = [&] { return t.game().solids().filledBy(Mover::Player, {16, 88}, t.game().playerFeet()) != kNoEntity; };
        if (dies) {
            t.game().placePlayer({500, 0, 1}, 0);
            t.rig.run(20);  // long enough to come back to
            for (float z = 300; z > 60; z -= 1) w.setTransform(deck, {500, 0, z}, Axis()), t.rig.run(1 / 60.0);
            CHECK(!t.game().playerAlive());
            t.rig.run(6);
            CHECK(t.game().playerAlive() && !filled());
        } else {
            w.setTransform(deck, {500, 0, 60}, Axis());
            t.rig.run(0.5);
            t.game().placePlayer({500, 0, 1}, 0);
            CHECK(filled());
            // To and fro, as somebody does who finds no way.
            for (int n = 0; n < 16 && filled(); ++n) {
                GameInput in = forward();
                if (n % 2) in.forward = -1;
                t.rig.run(0.5, in);
            }
            CHECK(!filled() && t.rig.logged("something came to rest on him") == 1);
        }
    }
}

// Whoever went through it and is before it again gets behind it once more. But nobody does who has not been there, nor
// when what shut it lies on this side.
TEST(whoever_is_shut_out_of_where_he_has_been_gets_back_there) {
    for (const int how : {0, 1, 2, 3}) {  // 3: no path leads there either
        Trip t;
        twoRooms(t.rig.assets.nav, how != 3);
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}}));
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(800, 0, 0)) +
                 entity("gate", "idMover", at(0, 0, 0) + "flags = { hide = true; } clipModelInfo = { clipModelName = \"test/wide\"; }") + entity("show", "idTarget_Show", target("gate")) +
                 entity("plate", "idTrigger", at(how == 2 ? -300 : 300, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } " + target("show"));
        CHECK(t.enter());
        World& w = t.game().world();
        t.game().world().applyJob("m", JobState::Accepted);
        if (how == 1) w.activate(w.find("show")->id, w.player());
        else t.game().placePlayer({how == 2 ? -300.0f : 300.0f, 0, 1}, 0);
        t.rig.run(1);
        CHECK(w.find("gate")->present());
        t.game().placePlayer({-100, 0, 1}, 0);
        t.rig.run(55, forward());
        CHECK(t.game().playerFeet().x < 0);
        t.rig.run(80, forward());
        CHECK((t.game().playerFeet().x > 0) == (how == 0 || how == 3));
        CHECK(t.rig.logged("shut out of where he has been") == (how == 0 || how == 3 ? 1 : 0));
    }
}

// The same if the trigger calls a function that shows what bars the way.
TEST(whoever_is_shut_out_by_what_a_script_shows_gets_back_there) {
    for (const int how : {0, 1, 2}) {  // the trigger lies beyond it; on this side; beyond it, but shows something else
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}}));
        t.rig.assets.script = std::string("void drop( entity a, entity b ) { ") + (how == 2 ? "$other.show(); }\nvoid never() { $bar.show(); }\n" : "$bar.show(); }\n");
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        const std::string wide = "flags = { hide = true; } solid = true; clipModelInfo = { clipModelName = \"test/wide\"; }";
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(800, 0, 0)) + entity("bar", "idDynamicEntity", at(0, 0, 0) + wide) + entity("other", "idDynamicEntity", at(0, 5000, 0) + wide) +
                 entity("plate", "idTrigger", at(how == 1 ? -300 : 300, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } call = \"drop\";");
        CHECK(t.enter());
        World& w = t.game().world();
        w.applyJob("m", JobState::Accepted);
        t.game().placePlayer({how == 1 ? -300.0f : 300.0f, 0, 1}, 0);
        t.rig.run(1);
        w.setHidden(w.find("bar")->id, false);
        t.game().placePlayer({-100, 0, 1}, 0);
        t.rig.run(130, forward());
        CHECK((t.game().playerFeet().x > 0) == (how == 0));
        CHECK(t.rig.logged("shut out of where he has been") == (how == 0 ? 1 : 0));
    }
}

// The same with a door that a script has shut, so that nothing on the map says why.
TEST(whoever_is_shut_out_by_a_door_gets_back_there) {
    for (const int how : {0, 1, 2}) {  // he has been behind it; he has not; it opens by hand
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}}));
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(800, 0, 0)) +
                 entity("door", "idDoor_Parametric", at(0, 0, 0) + (how == 2 ? "" : "locked = true; ") + "clipModelInfo = { clipModelName = \"test/wide\"; }") +
                 entity("plate", "idTrigger", at(300, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } " + target("nothing"));
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        if (how != 1) t.game().placePlayer({300, 0, 1}, 0);
        t.rig.run(1);
        t.game().placePlayer({-100, 0, 1}, 0);
        t.rig.run(130, forward());
        CHECK((t.game().playerFeet().x > 0) == (how == 0));
        CHECK(t.rig.logged("shut out of where he has been") == (how == 0 ? 1 : 0));
        CHECK(t.rig.logged("no way on from here") == (how == 1 ? 1 : 0));  // told of the menu, if nothing else helps
    }
}

// The way out hangs in the middle of a ladder, where nothing is to stand on.
TEST(the_arrow_leads_up_the_ladder_that_the_goal_hangs_on) {
    Trip t;
    twoRooms(t.rig.assets.nav);
    t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{700, -400, 0}, {900, -200, 900}}, {{694, -320, 0}, {699, -280, 700}, kContentsPlayerClip, kSurfaceLadder}}));
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(690, -300, 400));
    CHECK(t.enter());
    CHECK(t.game().solids().ladders().size() == 1);
    t.game().placePlayer({-500, -300, 1}, 0);
    t.game().world().applyJob("m", JobState::Accepted);
    t.rig.run(4);
    const std::vector<Vec3>& line = t.game().guide().line();
    CHECK(t.game().guide().known() && line.size() > 2);
    if (line.size() < 2) return;
    CHECK(line.back().z > 350 && line[line.size() - 2].z < 60);
    CHECK(length(line[line.size() - 2] - t.game().solids().ladders()[0].foot) < 60);
}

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

// Whoever hunts the player goes on with that after a load, to where he had last seen him, and gets back neither his armour
// nor what he has thrown; whoever finds the level again after he had left it finds him on his way back to his post.
TEST(an_enemy_goes_on_with_a_save_as_he_was) {
    for (const bool left : {false, true}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{-1000, -3000, 0}, {-960, 3000, 300}}}));
        t.more = entity("raider", "idAI2", at(-3000, 0, 0) + facing(-1, 0) + "health = 500; maxHealth = 500;\n" + carries("weapon/pistol") +
                                               "actorEditable = { damageGroups = { num = 1; item[0] = { groupName = \"torso\"; locationArmor = 50; armoredDamageScale = 0.1; } } }");
        CHECK(t.enter());
        t.rig.run(0.2);
        const Vec3 post = t.rig.bandit("raider").feet();
        t.rig.bandit("raider").hear(t.game(), {-1500, 0, 0});
        t.rig.run(3.5);
        Bandit& b = t.rig.bandit("raider");
        CHECK(b.fighting() && !b.threatens() && length(b.feet() - post) > 200);
        HitBox torso;
        torso.damageGroup = "torso";
        bool stopped = false;
        b.takes(t.game(), &torso, 60, {}, false, stopped);
        CHECK(b.armour().pieces() == 0);
        const Vec3 was = b.feet();
        if (left) {
            t.campaign.story().goTo("game/cave", "mouth");
            t.campaign.leave(t.game());
            CHECK(t.enter());
            t.rig.run(0.2);
            t.campaign.story().goTo(kTown, Story::kFirstSpot);
            t.campaign.leave(t.game());
            CHECK(t.enter());
        } else {
            CHECK(t.reload());
        }
        Bandit& now = t.rig.bandit("raider");
        CHECK(length(now.feet() - was) < 5 && now.armour().pieces() == 0 && !now.fighting());
        t.rig.run(5);
        CHECK(!now.fighting());  // a moment to look about
        t.rig.run(3);
        CHECK(now.fighting() == !left);
        if (!left) continue;
        t.rig.run(30);
        CHECK(length(now.feet() - post) < 60);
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

// Else it would be gone, and nobody had anything of it.
TEST(what_one_cannot_carry_more_of_stays_on_the_counter) {
    Trip t;
    t.rig.files["inventoryitem/inventory/parts/rag"] = "{ edit = { displayName = \"Rag\"; maxCount = 10; } }";
    t.rig.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{16, -200, 0}, {200, 200, 300}, uint32_t(kContentsPlayerClip)}}));
    t.more = entity("rag", "idProp_Moveable", at(80, 14, 50) + "inventoryDecl = \"inventory/parts/rag\"; ");
    CHECK(t.enter());
    t.rig.run(0.3);
    t.press(&GameInput::use);  // the gun beside it
    t.rig.run(0.3);
    t.game().give("inventory/parts/rag", 10, true);
    t.rig.run(0.1);
    CHECK(t.game().hud().prompt == "You cannot carry more of this");
    t.press(&GameInput::use);
    t.rig.run(0.3);
    CHECK(t.game().world().find("rag") && t.game().inventory().count("inventory/parts/rag") == 10);
    t.game().spend("inventory/parts/rag", 1);
    t.rig.run(0.1);
    CHECK(t.game().hud().prompt.compare(0, 4, "Take") == 0);
    t.press(&GameInput::use);
    CHECK(!t.game().world().find("rag") && t.game().inventory().count("inventory/parts/rag") == 10);
    // Not where taking it sets something off: nobody got on then.
    Trip w;
    w.rig.files["inventoryitem/inventory/parts/rag"] = t.rig.files["inventoryitem/inventory/parts/rag"];
    w.rig.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{16, -200, 0}, {200, 200, 300}, uint32_t(kContentsPlayerClip)}}));
    w.more = entity("rag", "idProp_Moveable", at(80, 14, 50) + "inventoryDecl = \"inventory/parts/rag\"; triggerTargets = true; ");
    CHECK(w.enter());
    w.rig.run(0.3);
    w.press(&GameInput::use);
    w.game().give("inventory/parts/rag", 10, true);
    w.rig.run(0.3);
    CHECK(w.game().hud().prompt.compare(0, 4, "Take") == 0);
    w.press(&GameInput::use);
    CHECK(!w.game().world().find("rag"));
}

// On the glass one stick is all that he has. With a controller the gas is a trigger, and without it he only rolls, whatever
// the stick does.
TEST(with_triggers_the_stick_only_steers) {
    float speed[2] = {};
    for (const bool triggers : {false, true}) {
        Trip t;
        CHECK(t.enter());
        t.campaign.story().give(kKey, 1);
        t.game().placePlayer({-300, 85, 0}, -kPi / 2);
        t.press(&GameInput::use);
        CHECK(t.game().driving());
        GameInput in;
        in.triggers = triggers, in.right = 1;
        t.rig.run(3, in);
        speed[triggers] = t.game().hud().speed;
        in.forward = 1, in.right = 0;
        t.rig.run(1, in);
        CHECK(!triggers || t.game().hud().speed < 2);
        in.throttle = 1;
        t.rig.run(2, in);
        CHECK(t.game().hud().speed > 10);
    }
    std::printf("the stick to the side, for 3 s: %.0f km/h by touch, %.0f with triggers\n", double(speed[0]), double(speed[1]));
    CHECK(speed[0] > 5 && speed[1] < 2);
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

TEST(what_works_in_the_player_goes_with_him_from_level_to_level) {
    for (const bool loads : {false, true}) {
        Trip t;
        const auto on = [&](const std::string& map, const std::string& spot) {
            t.campaign.story().goTo(map, spot);
            t.campaign.leave(t.game());
            std::string error;
            return (!loads || (t.campaign.write(t.campaign.pack(), error) && t.campaign.resume(error))) && t.enter();
        };
        for (const char* n : {"twice", "thrice"}) {
            t.rig.files["damageboost/damageboost/" + std::string(n)] = std::string("{ edit = { damageBoostMultiplier = ") + (n[1] == 'w' ? "2" : "3") + "; damageBoostDuration = 20; maxCount = 9; } }";
            t.rig.files["inventoryitem/damageboost/" + std::string(n)] = t.rig.files["damageboost/damageboost/" + std::string(n)];
        }
        t.rig.files["health/inventory/health/bandages"] = "{ edit = { healthAmount = 60; } }";
        t.rig.files["throwable/throwable/wing"] = "{ edit = { projectileDecl = \"wing\"; maxCount = 9; } }";
        t.rig.files["projectile/wing"] = "{ edit = { hitscan = false; maxRange = 1500; notHitscanInfo = { speed = 900; entityDef = \"wing\"; wingstickInfo = { a = 1; } physicsProperties = { noGravity = true; } } } }";
        t.rig.files["entitydef/wing"] = "{ edit = { inventoryItem = \"throwable/wing\"; } }";
        t.campaign.newGame();
        CHECK(t.enter());
        t.game().give("damageboost/twice", 2), t.game().give("inventory/health/bandages", 1), t.game().give("throwable/wing", 2);
        CHECK(t.game().useItem("damageboost/twice"));
        t.rig.run(5);
        Actor& self = *t.game().world().get(t.game().world().player())->actor;
        self.health = 20;
        GameInput both;
        both.heal = both.throwItem = true;
        t.rig.run(1.0 / 60, both);
        t.rig.run(0.6f);
        CHECK(t.game().inventory().count("throwable/wing") == 1 && t.game().flying().size() == 1 && self.health < 70);
        CHECK(on("game/cave", "mouth"));
        t.rig.run(0.2f);
        // The bandage has done all it does, the wingstick is with him, and the boost goes on where it was.
        CHECK(t.game().world().get(t.game().world().player())->actor->health >= 79);
        CHECK(t.game().inventory().count("throwable/wing") == 2);
        CHECK_NEAR(t.game().hud().stronger, 14.2f, 0.5f);
        CHECK(t.game().hud().gadget == "Damage boost" || !t.game().hud().gadget.empty());
        t.rig.run(16);
        CHECK(t.game().hud().stronger == 0);
        // It does not wait for him where he was.
        CHECK(on(kTown, "back"));
        t.rig.run(0.2f);
        CHECK(t.game().hud().stronger == 0);
    }
}

TEST(the_vehicle_mends_while_he_is_elsewhere) {
    Trip t;
    t.campaign.newGame();
    CHECK(t.enter());
    t.campaign.story().give(kKey, 1);
    t.game().placePlayer({-300, 70, 0}, 0);
    t.rig.run(0.2);
    t.press(&GameInput::use);
    CHECK(t.game().driving());
    t.rig.run(5);
    t.game().hurtPlayer(300, {0, 0, 0}, kNoEntity);
    t.rig.run(0.1);
    const float hurt = t.game().hud().vehicleHealth;
    CHECK(hurt < 750 && t.reload() && t.game().driving());
    t.rig.run(0.1);
    CHECK_NEAR(t.game().hud().vehicleHealth, hurt, 10);
    CHECK(t.game().playerAlive());
    t.press(&GameInput::use);
    CHECK(!t.game().driving());
    for (const float away : {1.0f, 40.0f}) {
        t.campaign.story().goTo("game/cave", "mouth");
        t.campaign.leave(t.game());
        CHECK(t.enter());
        t.rig.run(away);
        t.campaign.story().goTo(kTown, "back");
        t.campaign.leave(t.game());
        CHECK(t.enter() && t.game().car());
        t.rig.run(0.2);
        t.game().placePlayer(t.game().car()->vehicle.position() + Vec3{0, 80, -25}, 0);
        t.rig.run(0.1);
        t.press(&GameInput::use);
        CHECK(t.game().driving());
        t.rig.run(0.1);
        CHECK(away > 9 ? t.game().hud().vehicleHealth > 990 : t.game().hud().vehicleHealth < hurt + 80);
    }
}

// A save of an earlier version: he has sat in it, but was not told what comes next.
TEST(getting_in_gives_the_next_goal_even_if_it_was_missed_before) {
    for (const bool missed : {true, false}) {
        Trip t;
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"mount\"; } } } }";
        t.rig.files["jobnotes/mount"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; } }";
        t.rig.files["jobnotes/north"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; removeNote = \"mount\"; } }";
        t.rig.assets.car->entity = "atv";
        t.more = entity("atv", "idVehicle_Car", at(-300, 0, 30) + target("north")) + entity("north", "idTarget_GiveJobNote", "jobNote = \"north\";");
        CHECK(t.enter());
        t.campaign.story().give(kKey, 1);
        const auto in = [&] {
            t.game().placePlayer({-300, 85, 0}, -kPi / 2);
            t.press(&GameInput::use);
            CHECK(t.game().driving());
        };
        JobLog& jobs = t.game().world().jobs();
        in(), t.press(&GameInput::use);
        CHECK(!t.game().driving() && jobs.removeNote("north"));
        if (missed) t.game().world().applyJob("m", JobState::Accepted);
        in();
        CHECK(jobs.notes() == (missed ? std::vector<std::string>{"north"} : std::vector<std::string>{}));
        t.press(&GameInput::use), in();
        CHECK(jobs.notes().size() == (missed ? 1u : 0u));
    }
}

// Who takes one thing off that shelf gets the others too: they are gone with their layer. Another shelf stays as it is.
TEST(what_goes_away_with_the_first_thing_taken_comes_along) {
    for (const bool goes : {true, false}) {
        Trip t;
        const auto layered = [](std::string e) { return e.insert(e.find('{') + 1, " layers { \"lay/shelf\" }"); };
        const auto thing = [&](const char* name, float x, float y, const std::string& what) { return layered(entity(name, "idProp_Moveable", at(x, y, 20) + "inventoryDecl = \"" + what + "\"; ")); };
        t.more = entity("shelf", "idVolume_ItemGroup", at(600, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\n" + (goes ? target("off_with_it") : "")) + thing("a", 560, 0, "ammo/a") + thing("b", 640, 40, "ammo/b") +
                 entity("off_with_it", "idTarget_LayerChange", "layerChanges = { num = 1; item[0] = { layerDecl = \"lay/shelf\"; action = \"TARGETLAYERCHANGE_DEACTIVATE\"; } }");
        CHECK(t.enter());
        t.game().world().changeLayers({}, {"lay/shelf"});
        t.rig.run(0.1);
        const auto there = [&](const char* name) { const Entity* const e = t.game().world().find(name); return e && e->present(); };
        CHECK(there("a") && there("b"));
        const int a = t.game().inventory().count("ammo/a"), b = t.game().inventory().count("ammo/b");
        t.game().placePlayer({530, 0, 0}, 0);
        t.rig.run(0.2);
        CHECK(!there("a") && there("b") != goes);
        CHECK(t.game().inventory().count("ammo/a") == a + 1 && t.game().inventory().count("ammo/b") == b + (goes ? 1 : 0));
    }
}

TEST(who_wakes_up_far_from_the_vehicle_finds_it_near) {
    for (const bool own : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-12000, -2000, -50}, {3000, 2000, 0}}}));
        t.rig.assets.roads.build({{"road", {{{-300, 300, 0}}, {{-5000, 300, 0}}, {{-11000, 300, 0}}}}});
        CHECK(t.enter());
        if (own) {
            t.campaign.story().give(kKey, 1);
            t.game().placePlayer({-300, 85, 0}, -kPi / 2);
            t.press(&GameInput::use);
            t.rig.run(1);
            t.press(&GameInput::use);
            CHECK(!t.game().driving());
        }
        const Vec3 left = t.game().car()->vehicle.position();
        t.game().placePlayer({-9000, 0, 1}, 0);
        t.rig.run(3, forward());
        t.rig.run(60);
        t.game().world().damage(t.game().world().player(), 1000, kNoEntity);
        t.rig.run(1);
        CHECK(!t.game().playerAlive());
        for (int i = 0; i < 100 && !t.game().playerAlive(); ++i) t.rig.run(0.1);
        t.rig.run(1);
        const Vec3 car = t.game().car()->vehicle.position(), feet = t.game().playerFeet();
        CHECK(own ? length(car - feet) < 1600 : length(car - left) < 50);
        CHECK(length(feet - Vec3{-9000, 0, 0}) < 1000);
    }
}

// He drove in one country, and a ferryman brought him to the other: that one knows nothing of his vehicle.
TEST(who_comes_to_the_other_country_on_foot_finds_the_vehicle_near) {
    enum Case { Plain, NoRoad, Garage, NeverDriven, Known };
    for (const Case c : {Plain, NoRoad, Garage, NeverDriven, Known}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-12000, -2000, -50}, {3000, 2000, 0}}}));
        t.rig.assets.roads.build({{"road", {{{-300, 300, 0}}, {{-5000, 300, 0}}, {{-11000, 300, 0}}}}});
        CHECK(t.enter());
        t.campaign.story().give(kKey, 1);
        if (c != NeverDriven) {
            t.game().placePlayer({-300, 85, 0}, -kPi / 2);
            t.press(&GameInput::use);
            CHECK(t.game().driving());
            t.rig.run(1);
            t.press(&GameInput::use);
        }
        if (c == Garage) t.more = entity("gate_vehicle", "idPlayerStart", at(700, 0, 10));
        if (c == NoRoad || c == Garage) t.rig.assets.roads.build({{"far", {{{-10000, 300, 0}}, {{-11000, 300, 0}}}}});
        t.campaign.story().goTo("game/cave", "mouth");
        t.campaign.leave(t.game());
        CHECK(t.enter());
        const auto car = [&] { return t.game().car(); };
        CHECK((car() != nullptr) == (c == Plain || c == Garage || c == Known));
        if (!car()) continue;
        const Vec3 stands = car()->vehicle.position();
        CHECK(c != Garage || std::hypot(stands.x - 700, stands.y) < 40);
        CHECK(length(stands - t.game().playerFeet()) < 1600 && car()->kind->key == kKey && !t.game().driving());
        // From then on it is there like any other, and the first country has none until he goes back.
        CHECK(t.reload() && car() && length(car()->vehicle.position() - stands) < 60);
        if (c != Known) continue;
        t.campaign.story().goTo(kTown, "back");
        t.campaign.leave(t.game());
        CHECK(t.enter() && car() && length(car()->vehicle.position() - t.game().playerFeet()) < 1600);
    }
}

// He got out of it up on a rock, and slid down. A step up is no reason, and nor is it that he looks about nearby.
TEST(a_vehicle_that_cannot_be_reached_comes_to_the_road) {
    for (const float height : {600.0f, 12.0f}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-14000, -5000, -50}, {5000, 5000, 0}}, {{600, -500, 0}, {1600, 500, height}}}));
        t.rig.assets.roads.build({{"road", {{{-300, 1200, 0}}, {{-5000, 1200, 0}}, {{-11000, 1200, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(-11000, 1200, 0));
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.campaign.story().give(kKey, 1);
        Vehicle& v = t.game().car()->vehicle;
        t.game().placePlayer(v.position() + Vec3{0, 85, 0}, -kPi / 2);
        t.press(&GameInput::use);
        t.rig.run(1);
        CHECK(t.game().driving());
        t.press(&GameInput::use);
        CHECK(!t.game().driving());
        CHECK(v.moveTo({1000, 0, height}, 0));
        t.game().placePlayer({300, 0, 0}, 0);
        t.rig.run(5);
        const Vec3 left = v.position();
        CHECK(t.game().hud().wayName == "Your vehicle");
        // He stands and looks.
        t.rig.run(30);
        CHECK(length(v.position() - left) < 50);
        t.rig.run(25, forward());
        const Vec3 car = v.position(), feet = t.game().playerFeet();
        if (height > 100) CHECK(car.z < 100 && std::fabs(car.y - 1200) < 100 && length(car - feet) < 3000 && v.freeAhead());
        else CHECK(length(car - left) < 100);
    }
}

// The nearest place of the road is the middle of a bridge, and a gorge between: to where the bridge begins.
TEST(the_arrow_does_not_lead_over_an_edge_to_the_road) {
    for (const bool gorge : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-4000, -2000, -50}, {-500, 2000, 0}}, {{-500, 500, -50}, {400, 2000, 0}}, {{-500, -100, -50}, {4000, 100, 0}}, {{-500, -2000, gorge ? -1500.0f : -50.0f}, {4000, 2000, gorge ? -1450.0f : 0.0f}}}));
        t.rig.assets.roads.build({{"road", {{{-3500, 0, 0}}, {{0, 0, 0}}, {{3500, 0, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(3500, 0, 0));
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.game().placePlayer({-300, 800, 0}, 0);
        t.rig.run(1.5);
        const std::vector<Vec3>& line = t.game().guide().line();
        CHECK(line.size() > 2 && (line[1].x < -500) == gorge && std::fabs(line[1].y) < 120);
    }
}

// Nor where no straight line leads past the gorge: he stands in a corner of it, with a wall in between.
TEST(the_arrow_leads_in_a_curve_round_a_gorge_to_the_road) {
    for (const bool open : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-4000, -2000, -50}, {-500, 2000, 0}}, {{-500, 500, -50}, {400, 2000, 0}}, {{-500, -100, -50}, {4000, 100, 0}}, {{-500, -2000, -1500}, {4000, 2000, -1450}}, {{-540, 500, 0}, {-500, open ? 1100.0f : 2000.0f, 300}}}));
        t.rig.assets.roads.build({{"road", {{{-3500, 0, 0}}, {{0, 0, 0}}, {{3500, 0, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(3500, 0, 0));
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.game().placePlayer({-300, 800, 0}, 0);
        t.rig.run(2.5);
        const std::vector<Vec3>& line = t.game().guide().line();
        const auto passes = [&](float x, float y) { return std::any_of(line.begin(), line.end(), [&](Vec3 p) { return std::hypot(p.x - x, p.y - y) < 150; }); };
        CHECK(passes(-520, 1170) == open && passes(-600, 0) == open);
    }
}

// A ledge under the rim, too high to jump up from; below it only what kills. Not if a jump gets him up, or he lives if he drops.
TEST(whoever_is_caught_on_a_ledge_by_a_gorge_comes_back_to_the_road) {
    struct Case { float ledge, ground; bool back; };
    for (const Case& c : {Case{-150, -1500, true}, Case{-45, -1500, false}, Case{-150, -400, false}}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-4000, -4000, -200}, {4000, 200, 0}}, {{-300, 200, -200}, {300, 400, c.ledge}}, {{-4000, 200, -1600}, {4000, 4000, c.ground}}, {{-4000, 3000, -1600}, {-3000, 4000, 0}}}));
        t.rig.assets.roads.build({{"road", {{{-3500, 0, 0}}, {{0, 0, 0}}, {{3500, 0, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(3500, 0, 0));
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.game().placePlayer({0, 300, c.ledge + 1}, kPi / 2);
        GameInput against;
        against.forward = -1;  // toward the wall
        t.rig.run(25, against);
        CHECK(t.game().playerFeet().z < c.ledge + 5);
        t.rig.run(12, against);
        const bool back = std::any_of(t.rig.log.begin(), t.rig.log.end(), [](const std::string& l) { return l.find("back to the road") != std::string::npos; });
        CHECK(back == c.back);
        if (c.back) CHECK(t.game().playerFeet().z > -5);
    }
}

// Two things on the road, with room between them for who walks but not for a vehicle. It is not brought to where it could
// never leave again, and who has got stuck before them in it comes out behind. A gate, though, may open yet.
TEST(a_vehicle_is_not_brought_to_where_it_is_shut_in) {
    for (const char* const kind : {"", "idDynamicEntity", "idMover"}) {
        Trip t;
        const bool thing = *kind, stays = std::string(kind) == "idDynamicEntity";
        t.rig.assets.solids.build(boxes({{{-14000, -5000, -50}, {14000, 5000, 0}}, {{-4000, -1000, 0}, {-600, 1000, 600}}, {{1000, -180, 0}, {1400, -160, 300}}, {{1000, 160, 0}, {1400, 180, 300}}}));
        const auto was = t.rig.assets.shapes;
        t.rig.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/bar" ? makeShape(boxes({{{-15, -65, 0}, {15, 65, 100}}})) : was(name); };
        t.rig.assets.nav = floorTo(12500);
        t.rig.assets.roads.build({{"road", {{{-300, 0, 0}}, {{5000, 0, 0}}, {{12000, 0, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(12000, 0, 0));
        if (thing)
            for (const int side : {-1, 1}) t.more += entity(side < 0 ? "right" : "left", kind, at(1200, float(side) * 95, 0) + "clipModelInfo = { clipModelName = \"test/bar\"; }");
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.campaign.story().give(kKey, 1);
        Vehicle& v = t.game().car()->vehicle;
        const auto enter = [&] {
            t.game().placePlayer(v.position() + Vec3{0, 85, 0}, -kPi / 2);
            t.press(&GameInput::use);
            t.rig.run(1);
            CHECK(t.game().driving());
        };
        enter();
        t.press(&GameInput::use);
        CHECK(!t.game().driving() && v.moveTo({-1200, 0, 600}, 0));
        t.game().placePlayer({-200, 0, 0}, kPi);
        t.rig.run(60, forward());
        CHECK(v.position().z < 100 && (v.position().x > 1200) == stays);
        // As an earlier save may have it.
        CHECK(v.moveTo({600, 0, 0}, 0));
        enter();
        for (int i = 0; i < 3; ++i) {
            t.rig.run(5, forward());
            CHECK(!thing || v.position().x < 1200);
            t.press(&GameInput::recover);
        }
        CHECK((v.position().x > 1200) == (!thing || stays));
        const std::vector<std::string>& log = t.rig.log;
        CHECK(std::any_of(log.begin(), log.end(), [](const std::string& l) { return l.find("too narrow for a vehicle") != std::string::npos; }) == stays);
    }
}

// A footbridge is built too narrow for a vehicle. Whoever keeps trying is told to get off, but not where nobody gets on on foot either.
TEST(who_drives_against_what_is_built_too_narrow_is_told_to_walk) {
    for (const bool walks : {true, false}) {
        Trip t;
        std::vector<rig::Box> all{{{-14000, -5000, -50}, {14000, 5000, 0}}, {{1000, -900, 0}, {1400, -35, 300}}, {{1000, 35, 0}, {1400, 900, 300}}};
        if (!walks) all.push_back({{1600, -900, 0}, {1640, 900, 300}});
        t.rig.assets.solids.build(boxes(all));
        t.rig.assets.nav = floorTo(12500);
        t.rig.assets.roads.build({{"road", {{{-300, 0, 0}}, {{1000, 0, 0}}, {{3000, 0, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(3000, 0, 0));
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.campaign.story().give(kKey, 1);
        Vehicle& v = t.game().car()->vehicle;
        t.rig.run(1);
        CHECK(v.moveTo({600, 0, 0}, 0));
        t.game().placePlayer(v.position() + Vec3{0, 85, 0}, -kPi / 2);
        t.press(&GameInput::use);
        t.rig.run(1);
        CHECK(t.game().driving());
        const auto told = [&] { return t.rig.logged("too narrow for a vehicle"); };
        t.rig.run(6, forward());
        CHECK(told() == 0);
        t.rig.run(14, forward());
        CHECK(v.position().x < 1100 && told() == (walks ? 1 : 0));
    }
}

// The road comes down from a hill to them, and he is put back to somewhere up there: he still comes out behind them.
TEST(who_gets_stuck_below_a_hill_comes_out_behind_the_narrow_place) {
    Trip t;
    std::vector<rig::Box> level{{{-14000, -5000, -50}, {14000, 5000, 0}}, {{1000, -180, 0}, {1400, -160, 300}}, {{1000, 160, 0}, {1400, 180, 300}}, {{-14000, -1000, 0}, {450, 1000, 260}}};
    for (int i = 1; i < 65; ++i) level.push_back({{449, -1000, 0}, {450 + float(i) * 8, 1000, 260 - float(i) * 4}});
    t.rig.assets.solids.build(boxes(level));
    const auto was = t.rig.assets.shapes;
    t.rig.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/bar" ? makeShape(boxes({{{-15, -65, 0}, {15, 65, 100}}})) : was(name); };
    t.rig.assets.nav = floorTo(12500);
    t.rig.assets.roads.build({{"road", {{{-6000, 0, 260}}, {{450, 0, 260}}, {{970, 0, 0}}, {{5000, 0, 0}}, {{12000, 0, 0}}}}});
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.more = entity("goal", "idInfo", at(12000, 0, 0));
    for (const int side : {-1, 1}) t.more += entity(side < 0 ? "right" : "left", "idDynamicEntity", at(1200, float(side) * 95, 0) + "clipModelInfo = { clipModelName = \"test/bar\"; }");
    CHECK(t.enter());
    t.game().world().applyJob("m", JobState::Accepted);
    t.campaign.story().give(kKey, 1);
    Vehicle& v = t.game().car()->vehicle;
    CHECK(v.moveTo({-600, 0, 260}, 0));
    t.game().placePlayer(v.position() + Vec3{0, 85, 0}, -kPi / 2);
    t.press(&GameInput::use);
    t.rig.run(1);
    CHECK(t.game().driving());
    for (int i = 0; i < 3; ++i) {
        CHECK(v.position().x < 1200);
        t.rig.run(8, forward());
        CHECK(v.position().x > 1000 && v.position().x < 1200);
        t.press(&GameInput::recover);
    }
    CHECK(v.position().x > 1200);
}

// Saved when one who has to live had next to nothing left: he gets a chance. Not so one who is to be beaten, nor any
// whose health is not shown, or who has enough.
TEST(whoever_has_to_live_has_a_chance_when_a_save_goes_on) {
    Trip t;
    const auto feels = [](const char* player) { return std::string("{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_") + player + "\"; } } } } }"; };
    t.rig.files["faction/faction/town"] = feels("LIKE"), t.rig.files["faction/faction/gang"] = feels("HATE");
    const auto one = [](const char* name, int y, const char* side) { return entity(name, "idAI2", at(-2500, y, 0) + "faction = { myFaction = \"faction/" + side + "\"; } health = 1000; maxHealth = 1000;"); };
    t.more = one("weak", 0, "town") + one("well", 200, "town") + one("unshown", 400, "town") + one("foe", 600, "gang") +
             entity("tell", "idTarget_ShowTargetHealth", "trackedTargets = { num = 3; item[0] = \"weak\"; item[1] = \"well\"; item[2] = \"foe\"; }");
    CHECK(t.enter());
    const auto health = [&](const char* name) -> float& { return t.game().world().find(name)->actor->health; };
    t.game().world().activateByName("tell", kNoEntity);
    for (const char* name : {"weak", "unshown", "foe"}) health(name) = 7;
    health("well") = 800;
    t.rig.run(1);
    CHECK(health("weak") == 7);
    CHECK(t.reload());
    t.rig.run(0.2);
    CHECK(health("weak") == 500 && health("well") == 800 && health("unshown") == 7 && health("foe") == 7);
    health("weak") = 7;  // once only
    t.rig.run(1);
    CHECK(health("weak") == 7);
}

// It rolled into a pit that kills whoever jumps after it, and each fall would have begun the count of the seconds anew. On
// the ground beside something that hurts it can stay.
TEST(a_vehicle_in_a_deadly_pit_comes_back_at_once) {
    for (const bool deep : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-14000, -5000, -50}, {500, 5000, 0}}, {{500, -5000, -2050}, {3000, 5000, -2000}}, {{3000, -5000, -50}, {5000, 5000, 0}}}));
        t.rig.assets.roads.build({{"road", {{{-300, 1200, 0}}, {{-5000, 1200, 0}}, {{-11000, 1200, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(-11000, 1200, 0)) +
                 entity("pit", "idTrigger_Hurt", at(1000, 0, deep ? -600 : -2000) + "triggerOnce = false; clipModelInfo = { clipModelName = \"test/box\"; }");
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.campaign.story().give(kKey, 1);
        Vehicle& v = t.game().car()->vehicle;
        t.game().placePlayer(v.position() + Vec3{0, 85, 0}, -kPi / 2);
        t.press(&GameInput::use);
        t.rig.run(1);
        CHECK(t.game().driving());
        t.press(&GameInput::use);
        CHECK(!t.game().driving());
        CHECK(v.moveTo({1000, 0, -2000}, 0));
        t.game().placePlayer({300, 0, 0}, 0);
        t.rig.run(5);
        const Vec3 car = v.position();
        if (deep) CHECK(std::fabs(car.z) < 100 && std::fabs(car.y - 1200) < 100 && v.freeAhead());
        else CHECK(car.z < -1900);
    }
}

// Back at the road after he was shot, the vehicle hangs in the air for a moment: a save from then is not from where he fell.
TEST(who_wakes_up_in_the_vehicle_is_not_saved_where_he_fell) {
    Trip t;
    t.rig.assets.solids.build(boxes({{{-14000, -5000, -50}, {5000, 5000, 0}}}));
    CHECK(t.enter());
    t.campaign.story().give(kKey, 1);
    Vehicle& v = t.game().car()->vehicle;
    t.game().placePlayer(v.position() + Vec3{0, 85, 0}, -kPi / 2);
    t.press(&GameInput::use);
    t.rig.run(1);
    CHECK(t.game().driving() && v.moveTo({-6000, 0, 0}, 0));
    t.rig.run(1);
    t.game().world().damage(t.game().world().player(), 1000000, kNoEntity);
    t.rig.run(0.3);
    CHECK(!t.game().playerAlive());
    t.game().respawn();
    v.put({axisAngle({0, 0, 1}, 0), {-3000, 0, 90}});
    for (int i = 0; i < 120 && !(t.game().driving() && t.game().canLeave()); ++i) t.rig.run(1 / 60.0);
    CHECK(t.game().driving() && t.game().canLeave());
    CHECK(t.reload());
    CHECK(t.game().car() && std::fabs(t.game().car()->vehicle.position().x + 3000) < 400);
}

// The only way leads through what kills him, as over the shaft of a lift that is gone: in the end he comes back behind it.
TEST(whoever_dies_again_and_again_on_the_only_way_comes_back_behind_it) {
    for (const bool there : {true, false}) {
        Trip t;
        t.rig.assets.nav = floorTo(1500);
        t.rig.assets.volumes = [was = t.rig.assets.volumes](const std::string& name, ClipVolume& v) {
            if (name != "test/across") return was(name, v);
            v.pieces.push_back({{{-60, -700, -50}, {60, 700, 50}}, {}});  // no way round it
            return true;
        };
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(1400, 0, 0)) + entity("pit", "idTrigger_Hurt", at(1150, 0, 0) + "triggerOnce = false; clipModelInfo = { clipModelName = \"test/across\"; }");
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        World& w = t.game().world();
        t.game().placePlayer({0, 0, 1}, 0), t.rig.run(5);
        const Aabb box = w.find("pit")->clipBounds;
        for (int falls = 1; falls <= 6; ++falls) {
            CHECK(t.game().playerFeet().x < box.min.x);
            t.game().placePlayer({box.min.x - 60, 0, 1}, 0), t.rig.run(0.6);
            w.damage(w.player(), 1000, there ? w.find("pit")->id : kNoEntity);
            t.rig.run(0.2);
            CHECK(!t.game().playerAlive());
            t.game().respawn(), t.rig.run(0.2);
        }
        CHECK(t.rig.logged("no other way than through") == int(there) && (t.game().playerFeet().x > box.max.x) == there);
    }
}

// On the run-up of a leap, whose road ends at the edge: nobody walks on from there, so the arrow leads to the vehicle.
TEST(the_arrow_leads_to_the_vehicle_where_only_a_leap_leads_on) {
    for (const bool his : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-4000, -2000, -50}, {500, 2000, 0}}, {{500, -2000, -1500}, {1500, 2000, -1450}}, {{1500, -2000, -950}, {9000, 2000, -900}}}));
        t.rig.assets.roads.build({{"road", {{{1700, 0, -900}}, {{5000, 0, -900}}, {{8500, 0, -900}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(5000, 0, -900));
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        Vehicle& v = t.game().car()->vehicle;
        if (his) {
            t.campaign.story().give(kKey, 1);
            t.game().placePlayer(v.position() + Vec3{0, 85, 0}, -kPi / 2);
            t.press(&GameInput::use);
            t.rig.run(1);
            t.press(&GameInput::use);
        }
        CHECK(!t.game().driving() && v.moveTo({-600, 0, 0}, 0));
        t.game().placePlayer({200, 0, 0}, 0);
        t.rig.run(1.5);
        const std::vector<Vec3>& line = t.game().guide().line();
        CHECK(!line.empty() && (length(line.back() - v.position()) < 100) == his);
    }
}

// Again and again over the same edge: the third time he comes back by his vehicle, if it is his and not far. What carries the two of them
// may be nothing solid for anybody else, as on a bridge.
TEST(who_falls_there_again_and_again_comes_back_by_the_vehicle) {
    for (const int how : {0, 1, 2}) {
        const bool his = how > 0;
        const uint32_t floor = how == 2 ? uint32_t(kContentsPlayerClip | kContentsVehicleClip) : 1u;
        Trip t;
        t.rig.assets.solids.build(boxes({{{-14000, -5000, -50}, {500, 5000, 0}, floor}, {{500, -5000, -2050}, {3000, 5000, -2000}}}));
        t.rig.assets.roads.build({{"road", {{{-300, 1200, 0}}, {{-5000, 1200, 0}}, {{-11000, 1200, 0}}}}});
        CHECK(t.enter());
        if (his) t.campaign.story().give(kKey, 1);
        Vehicle& v = t.game().car()->vehicle;
        if (his) {
            t.game().placePlayer(v.position() + Vec3{0, 85, 0}, -kPi / 2);
            t.press(&GameInput::use);
            t.rig.run(1);
            CHECK(t.game().driving());
            t.press(&GameInput::use);
        }
        CHECK(!t.game().driving() && v.moveTo({-1500, 900, 0}, 0));
        t.game().placePlayer({300, 0, 0}, 0);
        t.rig.run(1);
        const auto toCar = [&] { return length(v.position() - t.game().playerFeet()); };
        for (int falls = 1; falls <= 3; ++falls) {
            GameInput in = forward();
            in.yaw = -t.game().yaw();
            t.rig.run(1 / 60.0, in);
            for (int i = 0; i < 100 && t.game().playerAlive(); ++i) t.rig.run(0.1, forward());
            CHECK(!t.game().playerAlive());
            for (int i = 0; i < 200 && !t.game().playerAlive(); ++i) t.rig.run(0.1);
            CHECK(t.game().playerAlive() && (toCar() < 200) == (his && falls == 3));
            if (falls < 3) t.game().placePlayer({300, 0, 0}, 0), t.rig.run(1);
        }
    }
}

TEST(what_bars_the_way_during_a_fight_does_not_outlast_the_visit) {
    Trip t;
    const auto thing = [](const char* name, int y, const char* shape) { return entity(name, "idDynamicEntity", at(500, y, 0) + "solid = true; flags = { hide = true; } clipModelInfo = { clipModelName = \"" + std::string(shape) + "\"; }"); };
    t.more = thing("bar", 500, "test/bar") + thing("rubble", 700, "test/crate") + entity("show", "idTarget_Show", "targets = { num = 2; item[0] = \"bar\"; item[1] = \"rubble\"; }");
    CHECK(t.enter());
    const auto there = [&](const char* name) { return t.game().world().find(name)->present(); };
    t.game().world().activateByName("show", kNoEntity);
    t.rig.run(0.2);
    CHECK(there("bar") && there("rubble"));
    // Saved and gone on in the middle of it: it is still there.
    CHECK(t.reload());
    CHECK(there("bar") && there("rubble"));
    for (const char* map : {"game/cave", kTown}) {
        t.campaign.story().goTo(map, map == kTown ? "back" : "mouth");
        t.campaign.leave(t.game());
        CHECK(t.enter());
    }
    CHECK(!there("bar") && there("rubble"));
}

TEST(a_lift_takes_the_parked_vehicle_along) {
    Trip t;
    t.more = entity("deck", "idMover", at(-300, 0, 1) + "clipModelInfo = { clipModelName = \"test/deck\"; }");
    CHECK(t.enter());
    t.rig.run(2);
    const Vec3 before = t.game().car()->vehicle.position();
    const EntityId deck = t.game().world().find("deck")->id;
    const auto send = [&](float z) {
        for (float at = t.game().world().get(deck)->origin.z; at != z; t.rig.run(1 / 60.0)) t.game().world().setTransform(deck, {-300, 0, at = at < z ? std::min(z, at + 5) : std::max(z, at - 5)}, Axis());
        t.rig.run(1);
        return t.game().car()->vehicle.position() - before;
    };
    CHECK(length(send(601) - Vec3{0, 0, 600}) < 5);
    // It still stands there after a while, and in a saved game.
    t.rig.run(6);
    CHECK(length(t.game().car()->vehicle.position() - before - Vec3{0, 0, 600}) < 5);
    CHECK(t.reload());
    t.rig.run(6);
    CHECK(t.game().car() && length(t.game().car()->vehicle.position() - before - Vec3{0, 0, 600}) < 5);
    CHECK(length(send(1)) < 5);
    // From below it is not taken.
    t.game().car()->vehicle.shift({500, 0, 0});
    CHECK(length(send(401) - Vec3{500, 0, 0}) < 5);
}

TEST(beside_the_mark_of_a_goal_the_arrow_leads_to_what_is_to_be_used_there) {
    Trip t;
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.rig.assets.script = "object machine { boolean use( entity actor, float state ); };\nboolean machine::use( entity actor, float state ) { return true; }\n";
    t.more = entity("world", "idWorldspawn", "") + entity("goal", "idTarget_Count", at(350, 0, 40)) + entity("near", "idMover", at(350, 150, 40) + "scriptObject = { type = \"machine\"; }") +
             entity("far", "idMover", at(350, -900, 40) + "scriptObject = { type = \"machine\"; }");
    CHECK(t.enter());
    t.game().world().applyJob("m", JobState::Accepted);
    t.rig.run(2);
    CHECK(t.game().wayOpener() == t.game().world().find("near")->id);
    t.game().world().find("near")->hidden = true;
    t.rig.run(2);
    CHECK(t.game().wayOpener() == kNoEntity);
}

// Some doors are drawn where they stand and hung up at the middle of the level.
TEST(a_door_far_from_where_it_is_hung_up_can_be_opened) {
    Rig r;
    const auto volumes = r.assets.volumes;
    r.assets.volumes = [volumes](const std::string& name, ClipVolume& v) {
        if (name != "test/leaf") return volumes(name, v);
        v.pieces.push_back({{{1000, -50, 30}, {1010, 50, 90}}, {}});
        return true;
    };
    CHECK(r.start(entity("leaf", "idMover", at(-940, 0, 0) + "clipModelInfo = { clipModelName = \"test/leaf\"; } scriptObject = { type = \"wolf_door\"; }")));
    r.run(0.2f);
    CHECK(r.game->hud().prompt == "Open");
    GameInput in;
    in.use = true;
    r.run(0.1f, in);
    r.run(1.6f);
    CHECK(r.game->world().find("leaf")->origin.y > 100);
    // Not from where it is hung up.
    CHECK(r.start(entity("leaf", "idMover", at(60, 0, 0) + "clipModelInfo = { clipModelName = \"test/leaf\"; } scriptObject = { type = \"wolf_door\"; }")));
    r.run(0.2f);
    CHECK(r.game->hud().prompt.empty());
}

// The lid of a fuse box, for one. A script says how fast; without any speed of its own it still falls.
TEST(what_a_script_throws_flies_and_comes_to_rest) {
    Rig r;
    CHECK(r.start(entity("lid", "idProp_Moveable", at(300, 0, 80)) + entity("drops", "idProp_Moveable", at(300, 300, 80)) + entity("barrel", "idProp_Breakable", at(300, -300, 80)) + entity("stays", "idProp_Moveable", at(300, 600, 80))));
    World& w = r.game->world();
    const auto pos = [&](const char* n) { return w.find(n)->origin; };
    w.emit(Event::Type::Signal, w.find("lid")->id, kNoEntity, "throw", "200 0 0");
    w.emit(Event::Type::Signal, w.find("lid")->id, kNoEntity, "script spin", "0 -200 90");
    w.emit(Event::Type::Signal, w.find("drops")->id, kNoEntity, "throw", "0 0 0");
    w.emit(Event::Type::Signal, w.find("barrel")->id, kNoEntity, "throw", "-200 0 100");
    r.run(0.2);
    CHECK(pos("lid").x > 325 && pos("lid").z > 30 && pos("lid").z < 80);
    r.run(4);
    CHECK(pos("lid").x > 360 && pos("lid").x < 700 && pos("lid").z > 0 && pos("lid").z < 10);
    CHECK(std::fabs(pos("drops").x - 300) < 1 && pos("drops").z > 0 && pos("drops").z < 10);
    CHECK(pos("barrel").x < 240 && pos("barrel").z > 0 && pos("barrel").z < 10);
    CHECK(length(pos("stays") - Vec3{300, 600, 80}) < 0.1f);
    const Vec3 lies = pos("lid");
    r.run(1);
    CHECK(length(pos("lid") - lies) < 0.01f);
}

TEST(up_on_a_platform_the_arrow_leads_to_what_brings_the_vehicle_down) {
    Trip t;
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.rig.assets.script = "object console { entity plat_ref; boolean use( entity actor, float state ); };\nboolean console::use( entity actor, float state ) { return true; }\n"
                          "object platform { entity e_bot_pos; entity e_top_pos; void init(); };\nvoid platform::init() { }\n";
    t.rig.assets.roads.build({{"road", {{{0, -2500, 0}}, {{10000, 0, 0}}, {{20000, 0, 0}}}}});
    t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(20000, 0, 0)) + entity("low", "idInfo", at(-300, 0, 1)) + entity("high", "idInfo", at(-300, 0, 601)) +
             entity("deck", "idMover", at(-300, 0, 1) + "clipModelInfo = { clipModelName = \"test/deck\"; } scriptObject = { type = \"platform\"; e_bot_pos = \"low\"; e_top_pos = \"high\"; }") +
             entity("console", "idMover", at(-250, 60, 640) + "scriptObject = { type = \"console\"; plat_ref = \"deck\"; }");
    t.campaign.story().give(kKey, 1);
    CHECK(t.enter());
    t.game().world().applyJob("m", JobState::Accepted);
    t.rig.run(2);
    CHECK(t.game().hud().way && t.game().wayOpener() == kNoEntity);
    const EntityId deck = t.game().world().find("deck")->id, console = t.game().world().find("console")->id;
    const auto send = [&](float z) {
        for (float at = t.game().world().get(deck)->origin.z; at != z; t.rig.run(1 / 60.0)) t.game().world().setTransform(deck, {-300, 0, at = at < z ? std::min(z, at + 5) : std::max(z, at - 5)}, Axis());
        t.rig.run(1);
    };
    // On the way nobody should get in and drive over the edge.
    send(301);
    CHECK(!t.game().hud().way);
    send(601);
    CHECK(t.game().hud().way && t.game().wayOpener() == console);
    // But not from where he wants to be.
    t.game().world().setTransform(t.game().world().find("goal")->id, {900, 0, 600}, Axis());
    t.rig.run(1);
    CHECK(t.game().wayOpener() == kNoEntity);
    t.game().world().setTransform(t.game().world().find("goal")->id, {20000, 0, 0}, Axis());
    send(1);
    CHECK(t.game().hud().way && t.game().wayOpener() == kNoEntity);
}

// The goal lies in a valley close by, and the road goes a long way round to get down there.
TEST(where_the_road_winds_the_arrow_leads_to_the_vehicle) {
    for (const bool winds : {false, true}) {
        Trip t;
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        if (winds) t.rig.assets.roads.build({{"road", {{{-300, 0, 0}}, {{-15300, 0, 0}}, {{-15300, 4800, -1000}}, {{-300, 4800, -2000}}}}});
        else t.rig.assets.roads.build({{"road", {{{-300, 0, 0}}, {{-300, 4800, 0}}}}});
        t.more = entity("goal", "idInfo", at(-300, 4800, winds ? -2000 : 0));
        t.campaign.story().give(kKey, 1);
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.game().placePlayer({700, -700, 0}, 0);
        t.rig.run(1);
        CHECK(t.game().hud().way);
        const Vec3 car = t.game().car()->vehicle.position();
        CHECK(!t.game().guide().line().empty() && (length(t.game().guide().line().back() - car) < 100) == winds);
    }
}

// The way to the vehicle turned out longer than it had seemed, so on foot after all. From further back it seems short again.
TEST(the_arrow_does_not_change_its_mind_about_the_vehicle_for_ever) {
    Trip t;
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.rig.assets.roads.build({{"road", {{{-300, 0, 0}}, {{-6300, 0, 0}}, {{-6300, 4800, -1000}}, {{-300, 4800, -2000}}}}});
    t.more = entity("goal", "idInfo", at(-300, 4800, -2000));
    t.campaign.story().give(kKey, 1);
    CHECK(t.enter());
    t.game().world().applyJob("m", JobState::Accepted);
    const Vec3 car = t.game().car()->vehicle.position();
    const auto leadsToIt = [&](Vec3 from) {
        t.game().placePlayer(from, 0), t.rig.run(1);
        CHECK(t.game().hud().way && !t.game().guide().line().empty());
        return length(t.game().guide().line().back() - car) < 100;
    };
    const Vec3 far{3000, -14000, 0}, half{-6300, 4800, -1000};
    CHECK(leadsToIt(far) && !leadsToIt(half) && !leadsToIt(far));
    // Another goal, or a drive in between, and it is asked afresh.
    t.game().world().setTransform(t.game().world().find("goal")->id, {-300, 4900, -2000}, Axis());
    CHECK(leadsToIt(far));
}

TEST(the_arrow_waits_while_somebody_near_fights_the_player) {
    for (const float far : {500.f, 1600.f}) {
        Trip t;
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(0, -2000, 0)) + entity("raider", "idAI2", at(far, -200, 0) + facing(-1, 0) + "health = 50;\n" + carries("weapon/pistol"));
        CHECK(t.enter());
        t.game().placePlayer({0, -200, 0}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        bool waits = false;
        for (int i = 0; i < 40; ++i) t.rig.run(0.1), waits |= t.game().hud().wayWaits;
        CHECK(t.game().hud().way && waits == (far < 1000));
        // Whoever lies there no longer hinders him.
        for (const auto& b : t.game().bandits())
            if (const Entity* e = t.game().world().get(b->entity())) t.game().world().damage(e->id, 500, t.game().world().player());
        t.rig.run(0.5);
        CHECK(t.game().hud().way && !t.game().hud().wayWaits);
    }
}

// The door opens once he is dead, who stands on a gallery that nobody gets up to. The arrow stays on him as long as he can be
// hit from here, says where he is, and does not fade because of him. From further away it leads to below him, if anything does.
TEST(the_arrow_names_the_man_the_door_waits_for) {
    for (const int which : {0, 1, 2}) {
        const float x = which == 0 ? -300.f : -950.f;
        const bool near = which == 0, leads = which == 2;
        Trip t;
        twoRooms(t.rig.assets.nav, leads);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"count\"; } }";
        t.rig.assets.effects.glow = 7;
        t.rig.assets.solids.build(boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}, {{600, -400, 250}, {900, 0, 300}}}));
        t.more = entity("world", "idWorldspawn", "") + entity("count", "idTarget_Count", at(1500, 0, 0)) +
                 entity("raider", "idAI2", at(800, -200, 300) + facing(-1, 0) + "health = 50; aiEditable = { death = { trigger = \"count\"; } }\n" + carries("weapon/pistol"));
        CHECK(t.enter());
        t.game().placePlayer({x, -200, 1}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        const auto marks = [&] {
            DynamicFrame f;
            t.game().draw(f);
            return std::count_if(f.world.begin(), f.world.end(), [](const auto& i) { return i.mesh == 7 && i.transform.m[14] > 380; });
        };
        bool waits = false;
        for (int i = 0; i < 80; ++i) t.rig.run(0.1), waits |= t.game().hud().wayWaits;
        const HudState h = t.game().hud();
        CHECK(t.game().guide().known() == leads && h.way == (near || leads) && h.wayName == (h.way ? "Enemy above" : "") && !waits && marks() == int(h.way));
        if (leads) CHECK(h.wayMeters > 20);
        // Without a round left nobody gets at him up there: then there is one more magazine, but not where a way leads to him.
        t.game().give("weapon/pistol", 1), t.game().give("ammo/a", 3), t.rig.run(2);
        const auto left = [&] {
            int n = t.game().inventory().count("ammo/a");
            for (const Inventory::Weapon& g : t.game().inventory().weapons()) n += g.clip;
            return n;
        };
        const auto heals = [&](float s) {
            for (float f = 0; f < s; f += 0.5f) t.game().world().get(t.game().world().player())->actor->health = 100, t.rig.run(0.5);
        };
        heals(30);
        CHECK(t.rig.logged("a last magazine") == 0);
        t.game().spend("ammo/a", left());
        CHECK(left() == 0);
        heals(30);
        CHECK(t.rig.logged("a last magazine") == (near ? 1 : 0) && (left() > 0) == near);
        t.game().world().damage(t.game().world().find("raider")->id, 500, t.game().world().player());
        t.rig.run(1);
        CHECK(!t.game().wayMan() && t.game().hud().wayName.empty() && marks() == 0);
    }
}

// A rail that is there only while the lift moves is not shut for good, so nobody has to go and open it.
TEST(the_arrow_waits_for_a_lift_that_moves) {
    for (const bool moves : {true, false}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.script = "void open( entity a, entity b ) { $rail.hide(); }\n";
        const auto shut = [](const std::string& name, int y) { return entity(name, "idDynamicEntity", at(0, y, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }"); };
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + shut("rail", -300) + shut("far", 400) + entity("deck", "idMover", at(0, -300, moves ? 300 : 600)) +
                 entity("plate", "idTrigger", at(-600, 200, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } call = \"open\";");
        CHECK(t.enter());
        t.game().world().passages().push_back({{0, -300, 0}, {0, -300, 600}, 100, kNoEntity, false, t.game().world().find("deck")->id});
        t.game().placePlayer({-60, -300, 1}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(12);
        CHECK((t.game().wayOpener() == t.game().world().find("plate")->id) == !moves);
    }
}

// What opens the way lies where the paths end, as on the deck of a lift: onto it, and not up to the edge and back.
TEST(the_arrow_leads_onto_a_plate_beyond_the_paths) {
    for (const bool wall : {false, true}) {
        Trip t;
        twoRooms(t.rig.assets.nav);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.rig.assets.script = "void open( entity a, entity b ) { $rail.hide(); }\n";
        const auto shut = [](const std::string& name, int x, int y) { return entity(name, "idDynamicEntity", at(x, y, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }"); };
        t.more = entity("world", "idWorldspawn", "") + entity("goal", "idInfo", at(600, -300, 0)) + shut("rail", 0, -300) + shut("far", 0, 400) + entity("deck", "idMover", at(0, -300, 600)) +
                 entity("plate", "idTrigger", at(-600, 570, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } call = \"open\";") + shut("post", -600, 470);
        CHECK(t.enter());
        t.game().world().passages().push_back({{0, -300, 0}, {0, -300, 600}, 100, kNoEntity, false, t.game().world().find("deck")->id});
        const EntityId post = t.game().world().find("post")->id;
        t.game().world().setHidden(post, true);
        t.game().placePlayer({-60, -300, 1}, 0);
        t.game().world().applyJob("m", JobState::Accepted);
        t.rig.run(12);
        const Entity* const plate = t.game().world().find("plate");
        CHECK(t.game().wayOpener() == plate->id);
        t.game().world().setHidden(post, !wall);
        t.game().placePlayer({-600, 380, 1}, 0);
        t.rig.run(0.6);
        const std::vector<Vec3>& line = t.game().guide().line();
        CHECK(!line.empty());
        if (line.empty()) continue;
        const bool on = std::hypot(line.back().x - plate->clipBounds.center().x, line.back().y - plate->clipBounds.center().y) < 5;
        if (wall) CHECK(line.size() != 2 || !on);
        else CHECK(line.size() == 2 && on);
    }
}

// Lifts without a lever, which start with whoever steps onto them, and a platform that a script takes up to its first stop.
TEST(the_way_leads_over_what_starts_by_itself) {
    Trip t;
    const auto crate = [](const char* name, int x, const std::string& more) { return entity(name, "idMover", at(x, 0, 0) + "clipModelInfo = { clipModelName = \"test/crate\"; }" + more); };
    t.more = crate("lift", 300, "scriptObject = { type = \"lift\"; up_pos = \"high\"; down_pos = \"low\"; lift_trigger = \"plate\"; }") + entity("low", "idInfo", at(300, 0, 0)) + entity("high", "idInfo", at(300, 0, 500)) +
             entity("plate", "idTrigger", at(300, 0, 40) + "clipModelInfo = { clipModelName = \"test/box\"; }") + crate("platform", -600, "scriptObject = { type = \"big\"; first_pos = \"stop\"; }") + entity("stop", "idInfo", at(-600, 0, 700)) +
             crate("other", 600, "scriptObject = { type = \"lift\"; up_pos = \"high\"; }");
    CHECK(t.enter());
    const std::vector<World::Passage>& all = t.game().world().passages();
    CHECK(all.size() == 2);
    for (const World::Passage& p : all) {
        const bool lift = p.a.x > 0;
        CHECK(p.floor == t.game().world().find(lift ? "lift" : "platform")->id && p.lever == kNoEntity && p.down == !lift);
        CHECK(std::fabs(p.b.z - p.a.z - (lift ? 500 : 700)) < 1 && p.radius > 10);
    }
}

// Nobody is to walk on over the edge that it hangs above, not even before the arrow knows that he is there.
TEST(the_way_along_a_zipline_ends_where_one_gets_hold_of_it) {
    Trip t;
    t.rig.assets.solids.build(boxes({{{-1000, -600, -50}, {500, 1200, 0}}, {{1500, -600, -350}, {3000, 1200, -300}}}));
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.more = entity("goal", "idInfo", at(2500, 300, -300)) + entity("line", "idProp_Zipline", at(470, 300, 90) + "ziplinePathParams = { travelPath = \"path\"; }") +
             entity("path", "idInfo", at(470, 300, 90) + "controlPoints = { num = 2; item[0] = { x = 470; y = 300; z = 90; } item[1] = { x = 1600; y = 300; z = -210; } }");
    CHECK(t.enter());
    t.game().world().applyJob("m", JobState::Accepted);
    CHECK(t.game().world().passages().size() == 1);
    for (const float x : {200.0f, 420.0f, 460.0f}) {
        t.game().placePlayer({x, 300, 1}, 0);
        t.rig.run(4);
        CHECK(t.game().guide().known() && t.game().guide().line().back().x > 2300);
        CHECK(t.game().wayAhead(90).x < 480 && t.game().wayAhead(300).x < 480);
    }
}

// Whatever moment before a cliff is saved: whoever goes on from there without doing anything is not lost.
TEST(a_vehicle_saved_at_a_cliff_does_not_go_over_it) {
    int saved = 0;
    for (int moment = 0; moment < 24; ++moment) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-1000, -600, -50}, {700, 1200, 0}}}));
        CHECK(t.enter());
        t.campaign.story().give(kKey, 1);
        t.game().placePlayer({-300, 85, 0}, -kPi / 2);
        t.press(&GameInput::use);
        CHECK(t.game().driving());
        while (t.game().driving() && t.game().playerFeet().x < 560) t.rig.run(1 / 60.0, forward());
        t.rig.run(moment / 60.0, forward());
        if (!t.game().canLeave()) continue;
        ++saved;
        CHECK(t.reload());
        t.rig.run(12);
        CHECK(t.game().phase() == Game::Phase::Playing && t.game().playerFeet().z > -40 && t.game().hud().health > 90);
        if (t.game().playerFeet().z <= -40) std::printf("moment %d: %f %f\n", moment, t.game().playerFeet().x, t.game().playerFeet().z);
    }
    CHECK(saved > 20);  // over the edge as well: it is put back to where it was last on its wheels
}

// The app can be put away at any moment, in the middle of a jump too, and with something in the air.
TEST(who_leaves_in_the_middle_of_a_jump_goes_on_where_he_jumped_off) {
    int saved = 0;
    for (int moment = 0; moment < 90; moment += 3) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-1000, -600, -50}, {0, 600, 0}}, {{-1000, -600, -1000}, {3000, 600, -900}}}));
        CHECK(t.enter());
        t.game().placePlayer({-120, 0, 1}, 0);
        t.rig.run(0.5);
        GameInput jump = forward();
        jump.jump = true;
        t.rig.run(moment / 60.0, forward());
        t.rig.run(4 / 60.0, jump);
        const Vec3 at = t.game().playerFeet();
        const bool air = !t.game().playerGrounded();
        if (!t.game().canLeave()) {
            CHECK(air);  // too far down by now
            continue;
        }
        CHECK(!air || !t.game().calm());
        saved += air;
        CHECK(t.reload());
        t.rig.run(2);
        CHECK(t.game().playerGrounded() && t.game().playerFeet().z > -15 && length(t.game().playerFeet() - at) < 240);  // the edge is round for him
    }
    CHECK(saved > 3);
}

// On a zipline he goes on from where he took hold of it.
TEST(who_leaves_on_a_zipline_can_take_it_again) {
    Trip t;
    t.more = entity("line", "idProp_Zipline", at(130, 0, 80) + "ziplinePathParams = { travelPath = \"cable\"; }") +
             entity("cable", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 130; y = 0; z = 180; } item[1] = { x = 1900; y = 0; z = 180; } }");
    CHECK(t.enter());
    t.game().placePlayer({60, 0, 1}, 0);
    t.rig.run(0.3);
    const Vec3 from = t.game().playerFeet();
    GameInput use;
    use.use = true;
    CHECK(!t.game().hud().hangs);
    t.rig.run(0.1, use);
    CHECK(t.game().riding() && t.game().hud().hangs && t.game().hud().prompt.empty());
    t.rig.run(1);
    CHECK(t.game().riding() && length(t.game().playerFeet() - from) > 100 && t.game().canLeave() && !t.game().calm());
    CHECK(t.reload());
    t.rig.run(0.5);
    CHECK(!t.game().riding() && length(t.game().playerFeet() - from) < 10);
    t.rig.run(0.1, use);
    CHECK(t.game().riding());
}

// With the last bit of health and somebody at his heels he would be dead before he has looked about.
TEST(who_leaves_nearly_dead_goes_on_with_enough_to_fight) {
    for (const bool fights : {true, false}) {
        Trip t;
        t.options.damageToPlayer = 0;
        if (fights) t.more = entity("guy", "idAI2", at(800, 0, 0) + facing(-1, 0) + "health = 60;" + carries("weapon/rifle"));
        CHECK(t.enter());
        t.game().placePlayer({0, 0, 1}, 0);
        t.rig.run(3);
        CHECK(t.game().calm() == !fights && t.game().canLeave());
        t.game().world().get(t.game().world().player())->actor->health = 5;
        CHECK(t.reload());
        const float health = t.game().world().get(t.game().world().player())->actor->health;
        CHECK(fights ? health >= 40 && health < 50 : health < 40);
    }
}

TEST(saving_in_the_air_leaves_the_jump_alone) {
    Trip t;
    CHECK(t.enter());
    t.rig.run(0.5);
    GameInput jump;
    jump.jump = true;
    t.rig.run(0.15, jump);
    CHECK(!t.game().playerGrounded() && t.game().canLeave());
    const Vec3 at = t.game().playerFeet(), was = t.game().world().get(t.game().world().player())->origin;
    t.campaign.pack(t.game());
    CHECK(length(t.game().playerFeet() - at) == 0 && length(t.game().world().get(t.game().world().player())->origin - was) == 0);
}

// He sets a charge and steps back by a clip that carries and turns him, onto what sets it off. Saved in the middle of it he
// still gets there, and what he sets off with his hands on the way happens once.
TEST(who_is_carried_by_a_clip_goes_on_in_the_middle_of_it) {
    for (const float at : {0.3f, 1.0f, 1.8f}) {
        Trip t;
        const auto m = std::make_shared<CharacterModel>();
        m->def = "test/man.md6", m->meshName = m->def, m->mesh = 7;
        Skeleton& s = m->model.skeleton;
        s.names = {"origin", "body"}, s.parents = {-1, 0};
        s.bind.resize(2), s.inverseBind.resize(2);
        AnimEvent sets;
        sets.type = "ae_trigger", sets.frame = 6, sets.parameters = {{"string", "gate"}};
        m->model.def.events.push_back({"go", {sets}});
        t.rig.assets.models[m->def] = m;
        const std::map<std::string, std::shared_ptr<const AnimClip>> clips{{"body/squat", rig::makeClip("squat", 30, {}, {})}, {"body/go", rig::makeClip("go", 60, {}, {300, 0, 0}, {}, true)}};
        t.rig.assets.anims = [&clips](const Md6Def&, const std::string& alias, size_t) {
            const auto it = clips.find(alias);
            return it == clips.end() ? nullptr : it->second;
        };
        const auto step = [](int n, const std::string& name, const std::string& parms) { return "item[" + std::to_string(n) + "] = { eventName = \"action_" + name + "\"; parms = { " + parms + " } }\n"; };
        t.more = entity("guard", "idAI2", rig::at(3000, 600, 0) + "health = 100; renderModelInfo = { model = \"test/man.md6\"; }") + entity("gate", "idTarget_Count", "call = \"gate_opens\";") +
                 entity("scene", "idTarget_ActionScript", target("guard") + "actionScript = { num = 3;\n" + step(0, "SetScriptAbort", "num = 2; item[0] = { type = 1; intVal = 0; } item[1] = { type = 1; intVal = 0; }") +
                                                              step(1, "ChangeAnimStateVia", "num = 3; item[0] = { type = 1; intVal = 0; } item[1] = { type = 3; strVal = \"web/body/squat\"; } item[2] = { type = 3; strVal = \"web/body/go\"; }") +
                                                              step(2, "LoopAnim", "num = 2; item[0] = { type = 3; strVal = \"web/body/squat\"; } item[1] = { type = 1; intVal = -1; }") + "}\n");
        CHECK(t.enter());
        t.rig.run(1);
        const auto x = [&] { return t.game().world().find("guard")->origin.x; };
        const float from = x();
        t.game().world().activateByName("scene", t.game().world().player());
        t.rig.run(double(at));
        const float before = x();
        CHECK(before > from + 20 && before < from + 295);
        CHECK(t.game().canLeave() && t.reload());
        t.rig.run(3);
        CHECK(std::fabs(x() - from - 300) < 6);
        CHECK(t.rig.logged("gate_opens") == 1);
    }
}

// Some clips come with a line, which is said once each time.
TEST(a_clip_can_have_somebody_speak) {
    Trip t;
    const auto m = std::make_shared<CharacterModel>();
    m->def = "test/man.md6", m->meshName = m->def, m->mesh = 7;
    m->model.skeleton.names = {"origin"}, m->model.skeleton.parents = {-1};
    m->model.skeleton.bind.resize(1), m->model.skeleton.inverseBind.resize(1);
    AnimEvent says;
    says.type = "ae_voiceOver", says.frame = 6, says.parameters = {{"voiceover", "man/this_way"}};
    m->model.def.events.push_back({"go", {says}});
    t.rig.assets.models[m->def] = m;
    const std::shared_ptr<const AnimClip> go = rig::makeClip("go", 60, {}, {});
    t.rig.assets.anims = [&](const Md6Def&, const std::string& alias, size_t) { return alias == "body/go" ? go : nullptr; };
    t.more = entity("guard", "idAI2", rig::at(3000, 600, 0) + "health = 100; renderModelInfo = { model = \"test/man.md6\"; }") +
             entity("scene", "idTarget_ActionScript", target("guard") + "actionScript = { num = 1; item[0] = { eventName = \"action_WaitForAnim\"; parms = { num = 1; item[0] = { type = 3; strVal = \"web/body/go\"; } } } }");
    CHECK(t.enter());
    t.rig.run(1);
    t.game().takeSounds();
    t.game().world().activateByName("scene", t.game().world().player());
    int said = 0;
    for (int i = 0; i < 180; ++i) {
        t.rig.run(1 / 60.0);
        for (const SoundCue& c : t.game().takeSounds()) said += c.kind == SoundCue::Kind::Voice && c.sound == "man/this_way" && c.owner == uint64_t(t.game().world().find("guard")->id);
    }
    CHECK(said == 1);
}

// Between two rounds the app may be put away: each round is paid once, and the next one comes with what goes on after it.
TEST(a_contest_goes_on_between_its_rounds) {
    Trip t;
    t.rig.files["job/jobs/test/show"] = "{ edit = { } }";
    const auto round = [&](const std::string& n, const std::string& then) {
        return entity("round" + n, "idTarget_JobTimerStart", "phaseName = \"R" + n + "\"; cashPerScore = 10; actuallyTime = false; continueTarget = \"" + then + "\"; numPhases = 2;");
    };
    t.more = entity("show", "idBashTVEncounter", "bashTvJob = \"jobs/test/show\";") + round("1", "go1") + round("2", "go2") + entity("hit", "idTarget_JobTimerIncrementScore", "") + entity("over", "idTarget_JobTimerStop", "") +
             entity("prize", "idTarget_JobTimerGiveMoney", "cashAmount = 7;") + entity("card", "idTarget_ShowGui", "specialCase = \"SHOWGUI_BASHTV_INPROGRESS\";") + entity("go1", "idTarget_Hide", target("lamp1")) + entity("go2", "idTarget_Hide", target("lamp2")) +
             entity("lamp1", "idStaticEntity", "") + entity("lamp2", "idStaticEntity", "") + entity("a2doorgate", "idMover", at(300, 0, 0));
    CHECK(t.enter());
    t.rig.run(3);
    const auto set = [&](const char* name) { t.game().world().activateByName(name, t.game().world().player()), t.rig.run(0.2); };
    const auto dollars = [&] { return t.game().inventory().count("inventory/currency/currency_unit"); };
    const auto closed = [&] {
        CHECK(t.game().screen());
        if (!t.game().screen()) return;
        const auto page = t.game().screen()->page({800, 400});
        for (const auto& w : page.widgets)
            if (w.kind == std::decay_t<decltype(w)>::Kind::Button) {
                t.game().screen()->press(w.id), t.rig.run(0.3);
                return;
            }
    };
    CHECK(!t.game().calm() && t.game().canLeave());
    const int before = dollars();
    set("round1"), set("hit");
    CHECK(!t.game().canLeave());
    set("hit"), set("over");
    set("card");
    CHECK(!t.game().canLeave());  // it is not paid yet
    closed();
    CHECK(dollars() == before + 20 && t.game().world().find("lamp1")->hidden && !t.game().calm() && t.game().canLeave());
    for (int again = 0; again < 2; ++again) {
        CHECK(t.reload());
        t.rig.run(0.5);
        CHECK(dollars() == before + 20 && t.game().canLeave());
    }
    set("card");
    CHECK(!t.game().screen() && dollars() == before + 20);
    // Found after the round was over.
    set("prize");
    CHECK(dollars() == before + 27);
    set("round2"), set("hit"), set("over"), set("card");
    closed();
    CHECK(dollars() == before + 37 && t.game().world().find("lamp2")->hidden);
    // The gate that comes next has gone down into the floor meanwhile: the arrow leads to where it stood all the same.
    t.rig.run(1.5);
    CHECK(t.game().hud().way && t.game().hud().wayMeters < 8.5f);
    t.game().world().find("a2doorgate")->origin.z -= 320;
    CHECK(t.reload());
    t.rig.run(1.5);
    CHECK(t.game().world().find("a2doorgate")->origin.z < -300);
    CHECK(t.game().hud().way && t.game().hud().wayMeters < 8.5f);
}

// In a fight that does not end nothing is saved for good, but there is something for when the app breaks off.
TEST(a_long_fight_is_kept_for_a_sudden_end) {
    Trip t;
    t.options.damageToPlayer = 0;
    t.more = entity("guy", "idAI2", at(800, 0, 0) + facing(-1, 0) + "health = 100000;" + carries("weapon/rifle"));
    CHECK(t.enter());
    t.game().placePlayer({0, 0, 1}, 0);
    t.rig.run(3);
    int spares = 0;
    for (int i = 0; i < 130 * 60; ++i) {
        t.rig.run(1.0 / 60);
        CHECK(!t.game().calm());
        if (!t.game().takeSpareWish()) continue;
        ++spares;
        // Which changes nothing for who goes on.
        const float health = 5;
        t.game().world().get(t.game().world().player())->actor->health = health;
        std::string error;
        CHECK(t.campaign.writeSudden(t.campaign.pack(t.game()), error) && error.empty());
        CHECK(t.game().world().get(t.game().world().player())->actor->health == health);
    }
    CHECK(spares == 4);
}

// Its nose stands against a wall, and the way leads back.
TEST(who_comes_out_finds_the_vehicle_ready_to_leave) {
    for (const bool there : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{-220, -500, 0}, {-200, -100, 300}}, {{-220, 60, 0}, {-200, 500, 300}}, {{-220, -100, 0}, {-200, 60, 300}}}));
        t.rig.assets.roads.build({{"road", {{{-350, 250, 0}}, {{-2000, 250, 0}}, {{-4000, 250, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(-4000, 250, 0));
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        if (!there) t.game().placePlayer({700, 0, 0}, 0);
        t.rig.run(1);
        CHECK(t.reload());
        const Vehicle& v = t.game().car()->vehicle;
        CHECK(std::cos(v.yaw()) < -0.9f && v.freeAhead() && length(v.position() - Vec3{-300, 0, 0}) < 900);  // a wall before it is reason enough anywhere
        t.campaign.story().give(kKey, 1);
        t.game().placePlayer(v.position() + Vec3{0, 85, 0}, -kPi / 2);
        t.press(&GameInput::use);
        t.rig.run(2, forward());
        CHECK(t.game().driving() && t.game().playerFeet().x < -900);
    }
}

// The goal is up on a rock, and the road only ends below it: to the switch that brings the lift, and not once one is up.
TEST(the_arrow_leads_to_the_switch_of_a_lift) {
    for (const bool lift : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{1500, -1000, 0}, {4000, 1000, 1000}}, {{800, -1000, 0}, {820, -300, 300}}}));
        t.rig.assets.roads.build({{"road", {{{0, 100, 0}}, {{700, 100, 0}}, {{1300, 100, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(2500, 0, 1000)) + entity("switch", "idAnimatedInteractable", at(1200, -400, 60) + "clipModelInfo = { clipModelName = \"test/box\"; }");
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        const EntityId lever = t.game().world().find("switch")->id;
        if (lift) t.game().world().passages().push_back({{1350, -400, 0}, {1550, -400, 1000}, 200, lever});
        t.game().placePlayer({400, 0, 0}, 0);
        t.rig.run(1.2);
        CHECK(t.game().world().promptOf(*t.game().world().get(lever)));
        CHECK(t.game().wayOpener() == (lift ? lever : kNoEntity));
        CHECK(!lift || length(t.game().guide().line().back() - Vec3{1200, -400, 60}) < 100);
        CHECK(!lift || t.game().guide().line().size() == 2);
        t.game().placePlayer({400, -400, 0}, 0);  // a wall is between
        t.rig.run(1.2);
        CHECK(!lift || (t.game().wayOpener() == lever && t.game().guide().line().size() > 2));
        t.game().placePlayer({1700, 0, 1000}, 0);
        t.rig.run(1.2);
        CHECK(t.game().wayOpener() == kNoEntity);
    }
}

// The road that ends nearest to the goal does so far below it, or leads through a gate that is shut; the lift is elsewhere.
TEST(the_arrow_leads_to_a_lift_from_the_vehicle_as_well) {
    for (const bool lift : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-9000, -9000, -50}, {9000, 9000, 0}}, {{1500, -1000, 0}, {4000, 4000, 6000}}}));
        t.rig.assets.roads.build({{"road", {{{-300, 0, 0}}, {{600, 0, 0}}, {{1300, 0, 0}}}}, {"side", {{{600, 0, 0}}, {{600, 1500, 0}}, {{1100, 3000, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(1600, 0, 6000)) + entity("switch", "idAnimatedInteractable", at(1200, 3000, 60) + "clipModelInfo = { clipModelName = \"test/box\"; }");
        t.campaign.story().give(kKey, 1);
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        const Vec3 lever{1200, 3000, 60};
        if (lift) t.game().world().passages().push_back({{1350, 3000, 0}, {1550, 3000, 6000}, 200, t.game().world().find("switch")->id});
        t.game().placePlayer({-300, 85, 0}, -kPi / 2);
        t.press(&GameInput::use);
        CHECK(t.game().driving());
        t.rig.run(1.2);
        CHECK(!t.game().guide().line().empty() && (length(t.game().guide().line().back() - lever) < 100) == lift);
    }
}

TEST(before_a_shut_gate_the_arrow_leads_back_to_the_vehicle_if_another_road_gets_there) {
    for (const bool lift : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-9000, -9000, -50}, {9000, 9000, 0}}}));
        t.rig.assets.roads.build({{"road", {{{-300, 0, 0}}, {{600, 0, 0}}, {{6000, 0, 0}}}}, {"side", {{{-300, 0, 0}}, {{-300, -4000, 0}}, {{4000, -4000, 0}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(6000, 0, 400)) + entity("switch", "idAnimatedInteractable", at(4000, -3900, 60) + "clipModelInfo = { clipModelName = \"test/box\"; }") +
                 entity("gate", "idDynamicEntity", at(600, 0, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }") +
                 entity("fire", "idTrigger_Hurt", at(600, 0, 40) + "clipModelInfo = { clipModelName = \"test/box\"; } damageDecl = \"damage/regimefield\";");
        t.campaign.story().give(kKey, 1);
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        if (lift) t.game().world().passages().push_back({{4200, -3900, 0}, {4200, -3900, 400}, 200, t.game().world().find("switch")->id});
        t.game().placePlayer({480, 0, 1}, 0);
        t.rig.run(3);
        const std::vector<Vec3>& line = t.game().guide().line();
        CHECK(!line.empty() && (length(line.back() - t.game().car()->vehicle.position()) < 100) == lift);
    }
}

// High up: the road is right below the cliff, and the only way down begins far along its edge.
TEST(from_a_mountain_the_arrow_leads_down_where_one_can_walk) {
    for (const bool stairs : {true, false}) {
        Trip t;
        std::vector<rig::Box> ground{{{-9000, -9000, -700}, {9000, 9000, -600}}, {{-9000, -9000, -600}, {9000, 1000, 0}}};
        for (int i = 1; stairs && i < 30; ++i) ground.push_back({{-5000, 940 + 60.0f * float(i), -600}, {-4000, 1000 + 60.0f * float(i), -20.0f * float(i)}});
        t.rig.assets.solids.build(boxes(ground));
        t.rig.assets.roads.build({{"road", {{{-6000, 3200, -600}}, {{0, 1300, -600}}, {{6000, 3200, -600}}}}});
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(6000, 3200, -600));
        t.campaign.story().give(kKey, 1);
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        // Along the edge as well he is not drawn back to the road below him.
        const auto leadsDown = [&](Vec3 from, int seconds) {
            t.game().placePlayer(from, 0);
            const auto down = [&] {
                const std::vector<Vec3>& line = t.game().guide().line();
                return std::any_of(line.begin(), line.end(), [](Vec3 p) { return p.x < -3900 && p.x > -5100 && p.y > 1000 && p.z > -590; });
            };
            GameInput go;
            go.forward = 1;
            for (int i = 0; i < seconds && !down(); ++i) t.rig.run(0.5), t.game().placePlayer(from, kPi / 2), t.rig.run(0.5, go);
            return down();
        };
        CHECK(leadsDown({0, 850, 0}, 60) == stairs);
    }
}

// Nobody says so in the first minutes, and there is no note yet.
TEST(at_the_very_beginning_the_arrow_leads_out_and_down) {
    Trip t;
    t.more = entity("door_arkdoor_intro", "idInfo", at(700, 0, 0)) + entity("triggers_trigger_ghost_ambush", "idTrigger", at(1500, 900, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }") + entity(Story::kArkSpot, "idPlayerStart", at(0, 0, 10));
    t.campaign.story().newGameInArk();
    CHECK(t.enter());
    const auto leadsTo = [&](Vec3 to) {
        t.rig.run(3);
        const std::vector<Vec3>& line = t.game().guide().line();
        return !line.empty() && std::hypot(line.back().x - to.x, line.back().y - to.y) < 60;
    };
    CHECK(leadsTo({700, 0, 0}) && t.game().hud().objective.empty());
    // And whoever has not got on after a while is told so.
    GameInput go;
    go.forward = -1;  // away from the gun
    t.rig.run(0.2, go);
    for (int i = 0; i < 90 && t.game().hud().hintTouch.find("The arrow leads you out") != 0; ++i) t.rig.run(1);
    CHECK(t.game().hud().hintTouch.find("The arrow leads you out") == 0 && t.game().hud().hintPad.find("The arrow leads you out") == 0);
    t.game().world().setHidden(t.game().world().find("door_arkdoor_intro")->id, true);
    CHECK(leadsTo({1500, 900, 0}));
    t.game().world().applyJob("jobs/wasteland1/hagar/hidden/talk_to_dan_1", JobState::Accepted);
    CHECK(!leadsTo({1500, 900, 0}));
}

// The back door of a garage, with the front door shut as well, belongs to the level and never opens.
TEST(round_what_stands_on_the_road_for_good_the_arrow_takes_another_road) {
    for (const auto& [another, drives] : {std::pair{true, false}, {true, true}, {false, false}, {false, true}}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-9000, -9000, -50}, {9000, 9000, 0}}}));
        std::vector<RoadNetwork::Road> roads = {{"road", {{{-300, 0, 0}}, {{1000, 0, 0}}, {{2000, 0, 0}}}}};
        if (another) roads.push_back({"round", {{{-300, 0, 0}}, {{-300, -3000, 0}}, {{2000, -3000, 0}}, {{2000, 0, 0}}}});
        t.rig.assets.roads.build(roads);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(2000, 0, 0));
        t.campaign.story().give(kKey, 1);
        for (const char* const x : {"800", "1200"}) t.more += entity(std::string("door") + x, "idDynamicEntity", at(std::stoi(x), 0, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }");
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        t.game().placePlayer(drives ? Vec3{-300, 85, 1} : Vec3{300, 0, 1}, drives ? -kPi / 2 : 0);
        if (drives) t.press(&GameInput::use);
        CHECK(t.game().driving() == drives);
        t.rig.run(3);
        const std::vector<Vec3>& line = t.game().guide().line();
        const auto passes = [&](float x, float y) { return std::any_of(line.begin(), line.end(), [&](Vec3 p) { return std::hypot(p.x - x, p.y - y) < 300; }); };
        CHECK(line.size() > 1 && length(line.back() - Vec3{2000, 0, 0}) < 100);
        CHECK(passes(2000, -3000) == another);
    }
}

// High up on a lift that hangs over the only floor the paths know of: down with it. Without one there is no way.
TEST(everywhere_on_a_lift_the_arrow_leads_to_where_it_goes) {
    for (const bool lift : {true, false}) {
        Trip t;
        t.rig.assets.solids.build(boxes({{{-1000, -500, -50}, {3000, 500, 0}}}));
        t.rig.assets.nav = floorTo(3000);
        t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.more = entity("goal", "idInfo", at(1500, 0, 0)) + entity("lift", "idMover", at(0, 0, 1000) + "solid = true; clipModelInfo = { clipModelName = \"test/deck\"; }");
        CHECK(t.enter());
        t.game().world().applyJob("m", JobState::Accepted);
        if (lift) t.game().world().passages().push_back({{0, 0, 0}, {0, 0, 1000}, 100, kNoEntity, false, t.game().world().find("lift")->id});
        for (const Vec3 from : {Vec3{100, 100, 1001}, Vec3{-90, 60, 1001}, Vec3{0, 0, 1001}}) {
            t.game().placePlayer(from, 0);
            t.rig.run(2);
            const std::vector<Vec3>& line = t.game().guide().line();
            CHECK(t.game().hud().way == lift);
            CHECK(!lift || (line.size() > 2 && std::any_of(line.begin(), line.end(), [](Vec3 p) { return length(p) < 30; }) && length(line.back() - Vec3{1500, 0, 0}) < 100));
        }
        // Then he is told of what the menu has for that: once, after a while, and again only much later.
        t.rig.run(10);
        CHECK(t.rig.logged("no way on from here") == 0);
        t.rig.run(80);
        CHECK(t.rig.logged("no way on from here") == (lift ? 0 : 1));
    }
}

// Near in a straight line, but beyond a gorge: walking on there is no shorter than from a bit further away.
TEST(a_road_that_goes_round_a_gorge_is_no_detour) {
    RoadNetwork roads;
    roads.build({{"round", {{{0, 0, 0}}, {{0, 30000, 0}}, {{6000, 30000, 0}}, {{6000, 0, 0}}}}});
    const auto walk = [&](float x, bool fetches) { return WayGuide::effort(roads, {x, 0, 0}, {6000, 0, 0}, false, {}, false, fetches); };
    CHECK(walk(900, false) > 60000 && walk(1100, false) > 60000);
    // Where it only winds, one goes straight there; but who is on the way to his vehicle does not turn round at once.
    RoadNetwork bent;
    bent.build({{"bent", {{{0, 0, 0}}, {{0, 3000, 0}}, {{6000, 3000, 0}}, {{6000, 0, 0}}}}});
    const auto across = [&](float x, bool fetches) { return WayGuide::effort(bent, {x, 0, 0}, {6000, 0, 0}, false, {}, false, fetches); };
    CHECK(across(900, false) > 11000 && across(1100, false) < 7000 && across(1100, true) > 11000 && across(3000, true) < 5000);
}

// Over a ravine, and the road runs within the box of the bridge.
TEST(the_arrow_leads_along_the_bridge_that_one_stands_on) {
    Trip t;
    t.rig.assets.solids.build(boxes({{{-5000, -5000, -50}, {500, 5000, 0}}, {{780, -5000, -50}, {5000, 5000, 0}}, {{-5000, -5000, -3000}, {5000, 5000, -2900}}}));
    t.rig.assets.roads.build({{"bridge", {{{0, 0, -20}}, {{1000, 0, -60}}}}, {"beyond", {{{1000, 0, -60}}, {{1000, 900, 5}}, {{1000, 1800, 5}}}}});
    t.rig.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    t.rig.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    t.more = entity("goal", "idInfo", at(1000, 1800, 0)) + entity("bridge", "idDynamicEntity", at(640, 0, 15) + "solid = true; clipModelInfo = { clipModelName = \"test/deck\"; }");
    CHECK(t.enter());
    t.game().world().applyJob("m", JobState::Accepted);
    for (const float x : {560.f, 600.f, 640.f}) {
        t.game().placePlayer({x, 0, 16}, 0);
        t.rig.run(1.2);
        const std::vector<Vec3>& line = t.game().guide().line();
        CHECK(std::any_of(line.begin(), line.end(), [](Vec3 p) { return std::fabs(p.y) < 60 && p.x > 780 && p.x < 1100; }));
    }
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

TEST(of_a_vehicle_and_a_way_out_the_player_uses_the_one_in_view) {
    for (const bool car : {true, false}) {
        Trip t;
        CHECK(t.enter());
        t.campaign.story().give(kKey, 1);
        const Vec3 door = t.game().world().find("way")->clipBounds.center();
        const Vec3 feet{door.x, door.y - 20, 1};
        t.game().car()->vehicle.place({door.x, door.y - 110, 30}, 0);
        t.rig.run(1);
        t.game().placePlayer(feet, car ? -kPi / 2 : kPi / 2);
        CHECK(t.game().car()->vehicle.canEnter(feet));
        t.rig.run(0.1);
        t.press(&GameInput::use);
        t.rig.run(0.2);
        CHECK(t.game().driving() == car && t.campaign.story().leaving() != car);
    }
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

// The app writes on a thread of its own while the game goes on, and waits for it only before the file is read. For the build
// that looks for data that two threads use.
TEST(what_is_written_beside_the_game_does_not_mind_how_that_goes_on) {
    Trip t;
    CHECK(t.enter());
    for (int round = 0; round < 3; ++round) {
        const std::vector<uint8_t> packed = t.campaign.pack(t.game());
        std::string why;
        bool good = false;
        std::thread saver([&] { good = t.campaign.write(packed, why); });
        t.campaign.story().give(kKey, 1);
        t.rig.run(0.5);
        const std::vector<uint8_t> later = t.campaign.pack(t.game());
        if (round == 2) t.campaign.story().goTo("game/cave", "mouth"), t.campaign.leave(t.game()), t.campaign.pack();
        saver.join();
        CHECK(good && why.empty() && !later.empty());
    }
    SaveInfo info;
    CHECK(t.campaign.saved(info, t.error) && info.map != "game/cave");  // what was packed, and not what came after
}

TEST(a_trip_is_saved_before_the_next_level_loads) {
    Trip t;
    CHECK(t.enter());
    t.campaign.story().give(kKey, 1);
    t.campaign.story().goTo("game/cave", "mouth");
    t.campaign.leave(t.game());
    CHECK(t.campaign.write(t.campaign.pack(), t.error));
    // The app ends here and starts again.
    CHECK(t.campaign.resume(t.error) && t.campaign.map() == "game/cave");
    // Known before the level runs: it is loaded with what the garage has put on the vehicle.
    CHECK(t.campaign.story().count(kKey) == 1 && t.campaign.story().count("inventory/keys/none") == 0);
    CHECK(t.enter());
    CHECK(std::fabs(t.game().playerFeet().x - 50) < 1 && t.game().inventory().count(kKey) == 1);
}

TEST(who_goes_on_with_a_save_can_look_about_first) {
    Trip t;
    CHECK(t.enter() && !t.game().spared());
    t.rig.run(5);
    CHECK(t.reload() && t.game().spared());
    const float had = t.game().hud().health;
    t.game().hurtPlayer(50, {100, 0, 50}, kNoEntity);
    CHECK(t.game().hud().health == had);
    t.rig.run(4);
    CHECK(!t.game().spared());
    t.game().hurtPlayer(20, {100, 0, 50}, kNoEntity);
    CHECK(t.game().hud().health < had);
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

TEST(a_job_for_several_things_says_how_many_there_are) {
    Trip t;
    t.rig.files["inventoryitem/inventory/parts/rag"] = "{ edit = { displayName = \"Rag\"; maxCount = 10; } }";
    t.rig.files["job/jobs/rags"] = "{ edit = { jobNameId = \"Rags\"; jobSummaryId = \"Bring rags.\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/parts/rag\"; count = 5; } } } }";
    CHECK(t.enter());
    t.game().world().applyJob("jobs/rags", JobState::Accepted);
    t.game().give("inventory/parts/rag", 3, true);
    const std::vector<Game::OpenJob> jobs = t.game().openJobs();
    CHECK(jobs.size() == 1 && jobs[0].text == "Bring rags.\nYou have 3 of 5.");
}

TEST(a_way_without_its_files_says_so) {
    Trip t;
    t.options.noWayTo = [](const std::string& map) { return map == "game/cave" ? Campaign::missingText("game/cave", "virtualtextures/cave.pages") : std::string(); };
    CHECK(t.enter());
    t.game().placePlayer({0, 1000, 0}, 0);
    t.rig.run(0.1);
    t.press(&GameInput::use);
    t.rig.run(1);
    CHECK(!t.campaign.story().leaving() && !t.game().leaving());
    CHECK(t.game().hud().text.find("\nMissing: cave.pages") != std::string::npos);
}

TEST(a_job_whose_place_is_missing_says_so_when_it_is_taken) {
    for (const bool there : {false, true}) {
        Trip t;
        t.options.noWayTo = [there](const std::string& map) { return map == "game/cave" && !there ? Campaign::missingText("game/cave", "virtualtextures/cave.pages") : std::string(); };
        t.rig.files["job/dig"] = "{ edit = { jobNameId = \"#str_dig\"; relevantMaps = { num = 1; item[0] = \"maps/game/cave.map\"; } } }";
        t.rig.files["job/here"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/game/other.map\"; } } }";
        CHECK(t.enter());
        CHECK(t.game().lacking("here").empty() && t.game().lacking("nothing").empty() && t.game().lacking("dig").empty() == there);
        t.game().world().applyJob("dig", JobState::Accepted);
        bool said = false;
        for (int i = 0; i < 40; ++i) t.rig.run(0.5), said |= t.game().hud().text.find("\nMissing: cave.pages") != std::string::npos;
        CHECK(said == !there);
        CHECK(t.game().world().jobs().state("dig") == JobState::Accepted);  // the files may come later
    }
}

// A job that takes one elsewhere at once, while the files of that place are still missing. They come later.
TEST(a_journey_that_could_not_be_made_begins_when_its_files_are_there) {
    Trip t;
    bool there = false;
    t.options.noWayTo = [&](const std::string& map) { return map == "game/cave" && !there ? Campaign::missingText("game/cave", "virtualtextures/cave.pages") : std::string(); };
    t.more = entity("taken", "idTarget_JobTriggered", "jobDecl = \"journey\"; jobStatus = \"JOBSTATUS_ACCEPTED\"; " + target("to_cave"));
    CHECK(t.enter());
    t.rig.run(3);
    CHECK(!t.campaign.story().leaving());  // nobody has taken it
    t.game().world().applyJob("journey", JobState::Accepted);
    t.rig.run(3);
    CHECK(!t.campaign.story().leaving() && t.game().hud().text.find("\nMissing: cave.pages") != std::string::npos);
    CHECK(t.reload());
    t.rig.run(3);
    CHECK(!t.campaign.story().leaving() && t.game().hud().text.find("\nMissing: cave.pages") != std::string::npos);
    there = true;
    CHECK(t.reload());
    t.rig.run(3);
    CHECK(t.campaign.story().leaving());
}

// Where no door leads there, the line for the goal says how to get on, for as long as it takes.
TEST(a_story_that_waits_for_its_files_keeps_saying_so) {
    for (const std::string map : {"game/island", "game/cave"}) {
        Trip t;
        bool there = false;
        t.options.noWayTo = [&](const std::string& to) { return to == map && !there ? Campaign::missingText(map, "virtualtextures/some.pages") : std::string(); };
        t.more = entity("to_there", "idTarget_LevelTransition", "mapName = \"" + map + "\"; ") + entity("taken", "idTarget_JobTriggered", "jobDecl = \"journey\"; jobStatus = \"JOBSTATUS_ACCEPTED\"; " + target("to_there"));
        CHECK(t.enter());
        t.rig.run(3);
        const auto told = [&] { return t.game().hud().objective.find("Copy more of the game") != std::string::npos; };
        CHECK(t.game().storyWaitsFor().empty() && !told());
        t.game().world().applyJob("journey", JobState::Accepted);
        t.rig.run(30);
        const bool door = map == "game/cave";
        CHECK(!t.campaign.story().leaving() && told() == !door && t.game().storyWaitsFor() == (door ? "" : map));
        CHECK(t.reload());
        t.rig.run(30);
        CHECK(told() == !door);
        there = true;
        CHECK(t.reload());
        t.rig.run(3);
        CHECK(t.campaign.story().leaving() && !told());
    }
}

// Every arrival, by a door or out of a saved game, is seen out of the black.
TEST(one_comes_to_a_level_out_of_the_black) {
    Trip t;
    CHECK(t.enter());
    for (int i = 0; i < 2; ++i) {
        t.rig.run(0.1);
        CHECK(t.game().hud().fade == 1);
        t.rig.run(0.5);
        CHECK_NEAR(t.game().hud().fade, 0.5, 0.1);
        t.rig.run(0.35);
        CHECK(t.game().hud().fade == 0);
        CHECK(t.reload());
    }
}

// One that is nothing but a journey and may be made again and again.
TEST(a_journey_for_its_own_sake_can_be_asked_for_again) {
    Trip t;
    t.options.noWayTo = [](const std::string&) { return Campaign::missingText("game/cave", "virtualtextures/cave.pages"); };
    t.rig.files["job/fly"] = "{ edit = { jobType = \"JOBTYPE_JUSTGUI\"; jobAutoTransitionInfo = { acceptSpawnInfo = { mapName = \"game/cave\"; spawnSpot = \"mouth\"; } } } }";
    CHECK(t.enter());
    t.game().world().applyJob("fly", JobState::Accepted);
    t.rig.run(12);
    CHECK(!t.campaign.story().leaving() && t.game().world().jobs().state("fly") == JobState::Failed);
}

// What the level does with him while he lies there holds when he is up again.
TEST(a_film_or_a_new_place_while_he_is_dead_holds) {
    for (const bool film : {false, true}) {
        Trip t;
        t.more = entity("move", "idTarget_Teleport", at(700, 300, 10) + "targetActivator = true;") + entity("lens", "idInteractionCamera", at(0, 200, 90));
        CHECK(t.enter());
        t.rig.run(0.5);
        World& w = t.game().world();
        w.damage(w.player(), 1000, kNoEntity);
        t.rig.run(0.2);
        CHECK(!t.game().playerAlive());
        if (film) w.emit(Event::Type::CinematicStarted, w.find("lens")->id, w.player());
        else w.activateByName("move", w.player());
        for (int i = 0; i < 300 && !(t.game().playerAlive() && t.game().phase() == Game::Phase::Playing); ++i) t.rig.run(0.1);
        CHECK(t.game().playerAlive() && t.game().phase() == Game::Phase::Playing);
        if (!film) CHECK(length(t.game().playerFeet() - Vec3{700, 300, 0}) < 60);
        const Vec3 from = t.game().playerFeet();
        GameInput on;
        on.forward = 1;
        for (int i = 0; i < 10; ++i) t.rig.run(0.1, on);
        CHECK(length(t.game().playerFeet() - from) > 60);
    }
}

TEST(whoever_is_dead_as_the_level_changes_arrives_well) {
    Trip t;
    CHECK(t.enter());
    t.rig.run(0.5);
    t.game().world().damage(t.game().world().player(), 1000, kNoEntity);
    t.rig.run(0.2);
    CHECK(!t.game().playerAlive());
    t.game().world().activateByName("to_cave", t.game().world().player());
    for (int i = 0; i < 60 && !t.game().leaving(); ++i) t.rig.run(0.1);
    CHECK(t.game().leaving());
    t.campaign.leave(t.game());
    CHECK(t.enter());
    CHECK(t.game().playerAlive() && t.game().hud().health == t.game().hud().maxHealth);
}

TEST(a_door_to_a_missing_place_says_so_before_one_is_there) {
    for (const bool near : {false, true}) {
        Trip t;
        t.options.notHere = [](const std::string& map) { return map == "game/cave" ? Campaign::missingText("game/cave", "virtualtextures/cave.pages") : std::string(); };
        CHECK(t.enter());
        t.game().placePlayer({0, near ? 600.0f : 5000.0f, 0}, 0);
        int times = 0;
        bool shown = false;
        for (int i = 0; i < 60; ++i) {
            t.rig.run(0.5);
            const bool is = t.game().hud().text.find("\nMissing: cave.pages") != std::string::npos;
            times += is && !shown, shown = is;
        }
        CHECK(times == (near ? 1 : 0) && !t.game().leaving());
    }
}

TEST(whoever_comes_to_the_end_of_what_is_finished_is_told_so) {
    Trip t;
    const auto why = t.campaign.wayCheck();
    for (const char* open : {"game/wasteland1/prison", "game/wasteland1/sewer_level_01", "game/wasteland1/sewer_level_07", "game/wasteland2/wasteland2", "game/wasteland2/subway_town", "game/wasteland2/mutantcave", "game/wasteland2/plaza", "game/wasteland2/distillery", "game/wasteland2/power_surge", "game/wasteland2/jackalcanyon", "game/wasteland2/authority_base", "game/wasteland2/sewer_level_08", "game/wasteland2/sewer_level_09"}) CHECK(why(open).empty());
    for (const char* shut : {"game/wasteland1/plaza", "game/wasteland2/sewer_level_10", "game/online/another"}) CHECK(why(shut).find("cannot play this place") != std::string::npos);
    // At the door he stays where he is, and whatever he does then still counts.
    t.options.noWayTo = [&](const std::string&) { return why("game/wasteland2/sewer_level_10"); };
    CHECK(t.enter());
    t.game().placePlayer({0, 1000, 0}, 0);
    t.rig.run(0.1);
    t.press(&GameInput::use);
    t.rig.run(1);
    CHECK(!t.campaign.story().leaving() && !t.game().leaving() && t.game().hud().text.find("cannot play this place") != std::string::npos);
}

TEST(the_picture_of_a_sewer_is_in_the_file_they_share) {
    CHECK(Campaign::pagesOf("game/wasteland1/sewer_level_03") == "dlc/dlc2/virtualtextures/sewer_boneyard_export");
    CHECK(Campaign::pagesOf("game/town") == "virtualtextures/town");
}

TEST(the_ground_of_a_track_is_in_a_file_of_its_own) {
    CHECK(Campaign::groundOf("game/tracks/dusty8") == "virtualtextures/dirttrack_terrain");
    CHECK(Campaign::groundOf("game/online/online_meteor") == "virtualtextures/online_meteor_terrain");
    CHECK(Campaign::groundOf("game/wasteland1/wasteland1").empty());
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

// It hangs where it was drawn to, and comes on from there.
TEST(a_bomb_that_comes_is_still_there_after_loading) {
    Trip t;
    t.rig.files["damage/damage/bomb"] = "{ edit = { maxDamage = 50; radius = 600; } }";
    t.more = entity("bomb", "idSplineFollower", at(1200, 300, 60) + target("line") + "damageDecl = \"damage/bomb\"; moveSpeed = 0.5; drawnToPlayerSpeed = 100; drawnToPlayerDistance = 2222; detonationPlayerDistance = 450; preExplosionTime = 1500; ") +
             entity("line", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 1200; y = 300; z = 60; } item[1] = { x = 1200; y = 900; z = 60; } }");
    CHECK(t.enter());
    t.rig.run(4);
    const Entity* e = t.game().world().find("bomb");
    CHECK(e && e->present());
    if (!e) return;
    const Vec3 at = e->origin;
    CHECK(at.x < 900);
    CHECK(t.reload());
    t.rig.run(0.1);
    e = t.game().world().find("bomb");
    CHECK(e && e->present() && length(e->origin - at) < 40);
    t.rig.run(10);
    CHECK(t.rig.logged("bomb goes off") == 1);
}

TEST(a_level_loaded_for_the_opening_is_only_for_that) {
    Trip t;
    t.campaign.newGame(Campaign::Beginning::Ark);
    GameAssets& a = t.rig.assets;
    a.map = t.campaign.map(), a.wishes = t.campaign.carWishes();
    CHECK(t.campaign.opening() && !t.campaign.fits(a));
    a.opening = true;
    CHECK(t.campaign.fits(a));
    t.campaign.newGame(), a.wishes = t.campaign.carWishes();
    CHECK(!t.campaign.opening() && !t.campaign.fits(a));
    a.opening = false;
    CHECK(t.campaign.fits(a));
    // A trip has layers of its own, and the level without them is another one.
    a.tripLayers = {"lay/trip"};
    CHECK(!t.campaign.fits(a));
    a.tripLayers.clear(), a.map = "game/cave";
    CHECK(!t.campaign.fits(a));
}

// What a save would hold after a few seconds, but for the time of day.
std::vector<uint8_t> after(Trip& t, double seconds) {
    t.rig.run(seconds);
    t.game().store();
    t.campaign.story().extras().erase("entrances");
    return t.campaign.story().save(t.game().world(), 0);
}

TEST(nothing_of_one_game_is_left_in_the_next) {
    Trip fresh, used;
    const std::string other = fresh.file + ".other";
    CHECK(fresh.enter());
    fresh.rig.run(1);
    fresh.press(&GameInput::use);
    CHECK(fresh.campaign.write(fresh.campaign.pack(fresh.game()), fresh.error, other));
    const std::vector<std::string> beside = entranceSaves(other, fresh.campaign.story().entrances());
    const std::vector<uint8_t> begun = [] {
        Trip t;
        return t.enter() ? after(t, 3) : std::vector<uint8_t>();
    }();
    CHECK(!begun.empty());

    // A long game with things of all kinds in it, through another level.
    CHECK(used.enter());
    used.campaign.story().give(kKey, 1), used.campaign.story().give(kLaterKey, 1), used.campaign.story().give("inventory/currency/currency_unit", 77);
    used.campaign.story().setGameState("somewhere", 3);
    used.rig.run(5);
    used.campaign.story().goTo("game/cave", "mouth");
    used.campaign.leave(used.game());
    used.campaign.pack();
    CHECK(used.enter());
    used.rig.run(2);
    // Then a new one, in the same program.
    used.rig.game.reset();
    used.campaign.newGame();
    CHECK(used.enter() && after(used, 3) == begun);
    // And one from another file, while that is played.
    CHECK(used.campaign.resume(used.error, other) && used.enter());
    CHECK(fresh.campaign.resume(fresh.error, other) && fresh.enter());
    CHECK(after(used, 3) == after(fresh, 3));
    std::remove(other.c_str());
    for (const std::string& f : beside) std::remove(f.c_str());
}
