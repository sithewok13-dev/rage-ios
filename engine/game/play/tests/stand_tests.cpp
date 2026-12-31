// Jobs in which the player shoots from a stand, and all that comes along below: enemies with somebody else in mind,
// vehicles that drive by orders, volumes that say how far one is noticed. In a made-up level without models.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const char* const kJob = "jobs/shoot";

// Comes with the job.
std::string posted(const std::string& name, const std::string& cls, const std::string& edit) {
    return "entity {\nlayers { \"lay/post/shoot\" }\n" + entity(name, cls, edit).substr(9);
}
std::string guy(const std::string& name, int x, int y, const std::string& more, int fx = -1, int fy = 0) { return posted(name, "idAI2", at(x, y, 0) + facing(fx, fy) + more); }
std::string relay(const std::string& name) { return posted(name, "idTarget_Count", at(0, 0, 0) + "count = 1; repeat = true; call = \"" + name + "\";"); }

const std::string kTown = "faction = { myFaction = \"faction/town\"; }\n", kGang = "faction = { myFaction = \"faction/gang\"; }\n";

struct Stand : Rig {
    explicit Stand(bool shoots = true) {
        assets.solids.build(boxes({{{-20000, -20000, -50}, {20000, 20000, 0}}}));
        files[std::string("job/") + kJob] = std::string("{ edit = { ") + (shoots ? "sniperMission = true; " : "") +
                                            "jobAutoTransitionInfo = { acceptSpawnInfo = { spawnSpot = \"start\"; mapName = \"game/test\"; layerList = { num = 1; item[0] = \"lay/post/shoot\"; } } } } }";
        files["weapon/weapon/long"] =
            "{ edit = { initialAmmoDecl = \"ammo/a\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/a\"; clipSize = 6; } }"
            " firingInterval = 200; maxRange = 4000; hasScopeUpgrade = true; scopeZoom = { num = 1; item[0] = { zoomedFOV = 20; zoomTime = 100; hideHandsOnZoom = true; } } } }";
        const auto two = [](const char* player, const char* other) {
            return std::string("{ edit = { relationships = { relationships = { num = 2; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_") + player + "\"; } item[1] = { otherFaction = \"" + other +
                   "\"; attitude = \"ATTITUDE_HATE\"; } } } } }";
        };
        files["faction/faction/town"] = two("LIKE", "faction/gang"), files["faction/faction/gang"] = two("HATE", "faction/town");
        auto car = std::make_shared<GameAssets::Car>();
        for (const Vec3 hub : {Vec3{40, 35, 19}, {40, -35, 19}, {-33, 35, 19}, {-33, -35, 19}}) {
            WheelSpec w;
            w.joint = "wheel", w.hub = hub, w.radius = 19, w.steering = hub.x > 0 ? 1.0f : 0.0f;
            car->spec.wheels.push_back(w);
        }
        assets.rideCars["car"] = car;
    }
    // Takes the job and goes there.
    bool go(const std::string& entities, const std::string& gun = {}, int rounds = 0) {
        level = entity("world", "idWorldspawn", "") + entities;
        story = std::make_unique<Story>(*assets.decls);
        story->newGame("game/test", "start");
        if (!enter()) return false;
        if (!gun.empty()) CHECK(game->give(gun) == 1), game->give("ammo/a", rounds);
        game->world().applyJob(kJob, JobState::Accepted);
        for (int i = 0; i < 300 && !story->leaving(); ++i) run(1 / 60.0);
        CHECK(story->leaving());
        game->store();
        story->leave(game->world());
        log.clear();
        return enter() && story->trip();
    }
    bool enter() {
        GameOptions o;
        o.story = story.get();
        return start(level, o);
    }
    // As after a save and a new start of the program.
    void reload() {
        game->store();
        const std::vector<uint8_t> bytes = story->save(game->world());
        story = std::make_unique<Story>(*assets.decls);
        CHECK(story->load(bytes, error) && enter());
    }
    Vec3 where(const char* name) const { return game->world().find(name)->origin; }
    void set(const char* name) { game->world().activateByName(name, game->world().player()); }
    std::string level;
    std::unique_ptr<Story> story;
};

// A car that waits, drives past two places and stops for good, or as often as it is set off.
std::string rides(const std::string& orders, bool hidden = false) {
    return posted("car", "idVehicle_Car", at(1500, 0, 0) + (hidden ? "flags = { hide = true; }" : "")) +
           posted("driver", "idVehicleAI", at(1500, 0, 0) + "setup = { controlVehicle = { vehicleEnt = \"car\"; } death = { trigger = \"lost\"; } " + orders + " }") + relay("lost") + relay("arrived") +
           posted("way_1", "idSplineWaypoint", at(3500, 0, 0) + target("way_2")) + posted("way_2", "idSplineWaypoint", at(6000, 0, 0));
}
const std::string kThere =
    "commands = { num = 2; item[0] = { type = \"CMD_TRAVEL\"; travel = { waypoint = \"way_1\"; normalSpeed = 40; } } item[1] = { type = \"CMD_TO_TRIGGER\"; toTrigger = { toTriggerEntity = \"arrived\"; } } }";

}  // namespace

TEST(a_stand_has_a_script_of_its_own_and_long_sight) {
    for (const bool shoots : {true, false}) {
        Stand r(shoots);
        r.assets.script = "void main() { sys.wait( 0.1 ); sys.trigger( $usual ); }", r.assets.jobScript = "void main() { sys.wait( 0.1 ); sys.trigger( $posted ); }";
        CHECK(r.go(relay("usual") + relay("posted") + guy("bob", 4600, 0, "health = 900;"), "weapon/long", 90));
        r.run(0.5);
        CHECK(r.game->stand() == shoots);
        CHECK((r.logged("ScriptCall posted") > 0) == shoots && (r.logged("ScriptCall usual") > 0) == !shoots);
        // What has a scope carries further there.
        CHECK(r.game->gun().def().name == "weapon/long");
        for (int i = 0; i < 40 && r.logged("Damaged bob") == 0; ++i) r.shoot(r.bandit("bob").chest());
        CHECK((r.logged("Damaged bob") > 0) == shoots);
    }
}

TEST(whoever_has_no_round_left_on_a_stand_gets_a_few) {
    const std::string gun = posted("hand", "idTarget_EquipItem", at(0, 0, 0) + "itemToEquip = \"weapon/pistol\"; ammoDecl = \"ammo/a\";");
    for (const bool shoots : {true, false}) {
        Stand r(shoots);
        r.files["ammo/ammo/a"] = "{ edit = { projectileDecl = \"a\"; maxInventoryCount = 100; } }";
        CHECK(r.go(gun, "weapon/pistol", 8));
        r.set("hand");
        r.run(3);
        CHECK(r.logged("more rounds") == 0);
        for (int i = 0; i < 30 && r.logged("more rounds") == 0; ++i) r.shoot({3000, 0, 300}), r.run(0.5);
        CHECK((r.logged("more rounds") > 0) == shoots);
    }
}

// Or each new try would be harder than the one before.
TEST(whoever_loses_the_show_gets_back_what_he_shot) {
    for (const bool shoots : {true, false}) {
        Stand r(false);
        std::string& job = r.files[std::string("job/") + kJob];
        job.replace(job.find("edit = { "), 9, "edit = { completion = { num = 1; item[0] = { triggerMessage = \"#str_show\"; } } ");
        CHECK(r.assets.strings.load("{ \"#str_show\" \"Win the show\" }") == 1);
        CHECK(r.go(posted("show", "idBashTVEncounter", std::string("bashTvJob = \"") + kJob + "\";"), "weapon/pistol", 40));
        r.run(1);
        const auto rounds = [&] { return r.game->inventory().count("ammo/a") + r.game->hud().clip; };
        const int brought = rounds();
        CHECK(brought >= 40);
        for (int i = 0; i < 20 && shoots; ++i) r.shoot({3000, 0, 300}), r.run(0.5);
        CHECK((rounds() < brought) == shoots);
        if (!shoots) r.game->give("ammo/a", 5);
        const std::string task = r.game->hud().objective;
        r.game->world().damage(r.game->world().player(), 1e6f, kNoEntity);
        CHECK(r.game->hud().dead && !task.empty() && r.game->hud().objective == task);  // not that of another job as he lies there
        for (int i = 0; i < 40 && r.logged("contest: lost") == 0; ++i) r.run(0.5);
        CHECK(r.logged("contest: lost") == 1 && r.game->playerAlive());
        CHECK(rounds() == brought);  // nor does he keep what he found there
    }
}

TEST(enemies_below_a_stand_mind_whom_they_came_for) {
    Stand r;
    CHECK(r.go(guy("ann", 3000, 0, carries("weapon/pistol") + kTown + "health = 4000; maxHealth = 4000;", 1) + guy("bob", 3900, 0, carries("weapon/pistol") + kGang + "health = 500;")));
    CHECK(r.bandit("bob").quarry() && !r.bandit("ann").quarry());
    r.run(6);
    CHECK(r.bandit("bob").fighting() && r.bandit("bob").foe() == r.game->world().find("ann")->id);
    CHECK(r.logged("Damaged player1") == 0);
}

TEST(a_volume_says_how_far_one_is_noticed) {
    const auto bob = guy("bob", 1500, 0, carries("weapon/pistol") + kGang);
    const auto around = [](const char* name, const std::string& more) { return posted(name, "idPerceptionVolume", at(0, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }" + more); };
    const auto notices = [&](const std::string& volumes) {
        Stand r;
        CHECK(r.go(bob + volumes));
        r.run(7);  // some of it in peace
        return r.bandit("bob").fighting();
    };
    CHECK(notices(""));
    CHECK(!notices(around("quiet", "scale = 0.000001;")));
    CHECK(!notices(around("quiet", "distanceScale = 0.1;")));
    CHECK(notices(around("quiet", "scale = 0.000001; startEnabled = false;")));
    CHECK(!notices(around("quiet", "scale = 0.000001;") + around("loud", "scale = 2;")));  // the smaller one counts
}

TEST(who_has_only_a_club_draws_it) {
    Stand r;
    CHECK(r.go(guy("bob", 3000, 0, "startingInventory = { num = 1; item[0] = { inventoryDecl = \"weapon/club\"; startSlot = \"HOLSTERED\"; } }\n" + kGang) + guy("cid", 3000, 500, kGang)));
    CHECK(r.bandit("bob").weapon().melee && r.bandit("bob").weapon().name == "weapon/club");
}

TEST(a_gun_that_is_put_away_is_drawn_for_the_fight) {
    Stand r;
    CHECK(r.go(guy("bob", 1500, 0, "startingInventory = { num = 1; item[0] = { inventoryDecl = \"weapon/pistol\"; startSlot = \"HOLSTERED\"; } }\n" + kGang) +
               guy("dan", 3000, 500, "startingInventory = { num = 2; item[0] = { inventoryDecl = \"weapon/club\"; startSlot = \"EQUIPPED\"; } item[1] = { inventoryDecl = \"weapon/pistol\"; startSlot = \"HOLSTERED\"; } }\n" + kGang)));
    CHECK(r.bandit("bob").weapon().name == "weapon/pistol" && r.bandit("bob").stowed());
    CHECK(r.bandit("dan").weapon().melee && !r.bandit("dan").stowed());
    for (int i = 0; i < 20 && r.bandit("bob").stowed(); ++i) r.run(1);
    CHECK(!r.bandit("bob").stowed() && r.bandit("bob").fighting());
}

TEST(a_car_drives_by_its_orders_and_riders_get_off) {
    Stand r;
    CHECK(r.go(rides(kThere, true) + guy("bob", 1500, 0, carries("weapon/pistol") + kGang + "bindInfo = { bindParent = \"car\"; }") +
               posted("late", "idAI2", at(9000, 0, 0) + "flags = { hide = true; }")));
    r.run(1);
    CHECK(r.game->world().find("car")->hidden && r.where("car").x == 1500);
    r.set("driver");  // which shows it too
    r.run(2);
    CHECK(!r.game->world().find("car")->hidden && r.where("car").x > 1550);
    CHECK(length(r.where("bob") - r.where("car")) < 200);
    r.game->world().unbind(r.game->world().find("bob")->id);
    r.run(1);
    const float off = r.where("bob").x;
    // Somebody else who comes does not tie him to it again; nor does loading the game.
    r.game->world().setHidden(r.game->world().find("late")->id, false);
    r.run(0.5);
    r.reload();
    CHECK(r.game->world().find("bob")->bindParent == kNoEntity);
    const float along = r.where("car").x;
    CHECK(along > off + 20 && along < 5900);
    for (int i = 0; i < 40 && r.logged("ScriptCall arrived") == 0; ++i) r.run(1);
    CHECK(r.logged("ScriptCall arrived") == 1 && std::fabs(r.where("car").x - 6000) < 250);
    r.reload();
    r.run(3);
    CHECK(r.logged("ScriptCall arrived") == 1 && std::fabs(r.where("car").x - 6000) < 250);  // that was all
}

TEST(a_car_on_a_trip_can_be_shot_to_pieces) {
    Stand r;
    r.files["damage/rocket"] = "{ edit = { maxDamage = 60; radius = 200; } }";
    r.assets.jobScript = "void boom() { sys.radiusDamage( '9000 0 0', $driver, $player1, $player1, \"damage/rocket\", 1.0 ); }\nvoid main() { }";
    CHECK(r.go(rides(kThere) + guy("bob", 1500, 0, carries("weapon/pistol") + kGang + "bindInfo = { bindParent = \"car\"; }") + posted("blow", "idTarget_Script", at(0, 0, 0) + "call = \"boom\";")));
    r.run(0.5);
    r.game->world().setHidden(r.game->world().find("car")->id, true);
    r.run(0.1);
    r.game->world().emit(Event::Type::Signal, r.game->world().find("driver")->id, kNoEntity, "script blast");
    r.run(0.2);
    CHECK(r.logged("blows up") == 0);  // it is not there yet
    r.game->world().setHidden(r.game->world().find("car")->id, false);
    r.run(0.2);
    r.game->world().emit(Event::Type::Signal, r.game->world().find("driver")->id, kNoEntity, "script blast");
    r.run(0.2);
    CHECK(r.logged("ride car blows up") == 1 && r.logged("ScriptCall lost") == 1 && r.bandit("bob").dead());
    r.reload();
    r.set("driver");
    r.run(3);
    CHECK(r.logged("blows up") == 1 && std::fabs(r.where("car").x - 1500) < 200);
}

TEST(a_car_that_is_about_to_blow_up_does_so_after_loading) {
    for (const int steps : {0, 1}) {
        Stand r;
        CHECK(r.go(rides(kThere)));
        r.run(0.5);
        r.game->world().emit(Event::Type::Signal, r.game->world().find("driver")->id, kNoEntity, "script blast");
        r.run(steps * 1.01 / kTicksPerSecond);
        CHECK(r.logged("blows up") == 0);
        r.reload();
        r.run(0.2);
        CHECK(r.logged("ride car blows up") == 1 && r.logged("ScriptCall lost") == 1);
    }
}

TEST(who_drives_keeps_clear_of_his_own_and_sets_off_what_waits_for_him) {
    // None of them is an enemy of the player there.
    Stand r;
    for (const char* const f : {"faction/faction/bandits", "faction/faction/settlers"})
        r.files[f] = "{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_LIKE\"; } } } } }";
    CHECK(r.go(rides(kThere + " faction = { myFaction = \"faction/bandits\"; }") + guy("cal", 2600, 0, carries("weapon/pistol") + "faction = { myFaction = \"faction/bandits\"; }\n") + guy("dot", 3000, 0, carries("weapon/pistol") + "faction = { myFaction = \"faction/settlers\"; }\n") + relay("passed") +
               posted("gate", "idTrigger", at(2300, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\nplayerCanActivate = false; entityCanActivate = \"driver\";" + target("passed"))));
    r.run(0.5);
    CHECK(r.bandit("cal").friendly() && r.bandit("dot").friendly() && r.logged("ScriptCall passed") == 0);
    r.set("driver");
    for (int i = 0; i < 20 && r.where("car").x < 3300; ++i) r.run(0.5);
    CHECK(r.where("car").x >= 3300 && !r.bandit("cal").dead() && r.bandit("dot").dead());
    CHECK(r.logged("ScriptCall passed") == 1);
}

TEST(one_with_a_way_goes_it_first_and_does_what_is_to_be_done_there) {
    const auto stop = [](const char* name, int x, const std::string& more) { return posted(name, "idInfoPath", at(x, 600, 0) + "abortForCombat = false; walkState = \"WALKSTATE_RUNNING\";" + more); };
    const std::string does = "actionScript = { num = 1; item[0] = { eventName = \"action_Trigger\"; parms = { num = 1; item[0] = { type = 1; strVal = \"bell\"; } } } }";
    Stand r;
    CHECK(r.go(guy("bob", 2500, 600, carries("weapon/pistol") + kGang + target("p1")) + stop("p1", 2800, target("p2")) + stop("p2", 3400, does) + relay("bell")));
    for (int i = 0; i < 25 && r.logged("ScriptCall bell") == 0; ++i) r.run(1);
    CHECK(r.logged("ScriptCall bell") == 1);
    CHECK(std::fabs(r.where("bob").x - 3400) < 120);
}

TEST(the_player_cannot_shoot_up_the_vehicle_of_settlers) {
    for (const char* const whose : {"faction/settlers", "faction/regime", "faction/bandits"}) {
        Stand r(true);
        CHECK(r.go(rides(kThere + std::string(" faction = { myFaction = \"") + whose + "\"; }"), "weapon/long", 90));
        r.run(0.5);
        World& w = r.game->world();
        const Vec3 at = r.where("car") + Vec3{0, 0, 20};
        Game::TargetHit met;
        Target* const car = r.game->targetOn(at - Vec3{300, 0, 0}, at + Vec3{300, 0, 0}, met);
        CHECK(car != nullptr);
        if (!car) continue;
        r.game->strikeTarget(*car, {1e5f, kHarmHealth}, at, {1, 0, 0}, w.player());
        r.run(0.2);
        const bool settlers = whose == std::string("faction/settlers");
        CHECK((r.logged("blows up") == 1) == !settlers);
        // Anybody else can.
        if (settlers) r.game->strikeTarget(*car, {1e5f, kHarmHealth}, at, {1, 0, 0}, kNoEntity), r.run(0.2);
        CHECK(r.logged("blows up") == 1);
    }
}
