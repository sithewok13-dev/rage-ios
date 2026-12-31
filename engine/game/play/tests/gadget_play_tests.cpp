// The player's own machines in a made-up level. No models: everything must also do without.
#include "engine/game/play/part.h"
#include "engine/game/play/gadget.h"
#include "engine/game/play/tests/clips.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/world/entities_common2.h"

using namespace rig;
using namespace rage;
using namespace rage::game;

namespace {

struct Yard : Rig {
    explicit Yard(std::vector<rig::Box> level = {}) : Rig(std::move(level)) {
        const auto edit = [](const std::string& f) { return "{ edit = { " + f + " } }"; };
        files["inventoryitem/deployable/turret"] = edit("displayName = \"#t\"; maxCount = 9; entityDef = \"prop/turret\"; dropSound = \"drop\";");
        files["inventoryitem/deployable/bot"] = edit("maxCount = 9; entityDef = \"ai/bot\";");
        files["inventoryitem/vehicle/rcbombcontroller"] = edit("maxCount = 9; entityDef = \"vehicle/car\";");
        files["damageboost/damageboost/twice"] = edit("damageBoostMultiplier = 2; damageBoostDuration = 2; maxCount = 9;");
        files["inventoryitem/damageboost/twice"] = files["damageboost/damageboost/twice"];
        files["monocular/inventory/monocular"] = files["inventoryitem/inventory/monocular"] = edit("zoom = { zoomedFOV = 20; sensitivity_scale = 0.15; zoomTime = 300; }");
        files["entitydef/prop/turret"] = "{ class = \"idTurret\"; edit = { health = 70; turnSpeed = 1; maxTurnAngle = 60; turretFOV = 45; maxFireAngle = 5; windupTime = 30; initTime = 500; "
                                         "soundDying = \"broken\"; weapon = { decl = \"weapon/rifle\"; } disassembleLoot = { lootBoxes = { num = 2; "
                                         "item[0] = { loot = { num = 1; item[0] = { item = \"deployable/turret\"; dropPercent = 100; } } } item[1] = { loot = { num = 0; } } } } } }";
        files["entitydef/ai/bot"] = "{ class = \"idAI2\"; edit = { health = 300; startingInventory = { num = 1; item[0] = { inventoryDecl = \"weapon/rifle\"; } } } }";
        files["entitydef/vehicle/car"] = "{ class = \"idVehicle_Car\"; edit = { health = 12; remoteRange = 1000; remoteStaticRange = 300; startingWeapons = { num = 1; item[0] = \"weapon/bomb\"; } } }";
        files["vehicleweapon/weapon/bomb"] = edit("initialAmmoDecl = \"ammo/bomb\";");
        files["ammo/ammo/bomb"] = edit("projectileDecl = \"bomb\";");
        files["projectile/bomb"] = edit("hitscan = false; splashDamageDecl = \"bomb\";");
        files["damage/bomb"] = edit("maxDamage = 200; radius = 400;");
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
    static std::string guy(const std::string& name, int x, int y) {
        return entity(name, "idAI2", at(x, y, 0) + facing(1, 0) + "aiEditable = { death = { trigger = \"\"; } }\n");
    }
    void press(bool GameInput::*button) {
        GameInput in;
        in.*button = true;
        run(1 / 60.0, in);
        run(1 / 60.0);
    }
    HudState hud() { return game->hud(); }
};

}  // namespace

TEST(a_turret_fights_for_the_player_and_can_be_taken_back) {
    Yard r;
    CHECK(r.start(Yard::guy("guy", 700, 60)));
    CHECK(r.hud().gadgets == 0);
    r.press(&GameInput::gadget);  // nothing to use
    CHECK(r.game->give("deployable/turret", 2) == 2);
    r.run(0.1);
    CHECK(r.hud().gadgets == 2);
    r.press(&GameInput::gadget);
    CHECK(r.logged("put down deployable/turret") == 1 && r.hud().gadgets == 1);
    CHECK(!r.game->useItem("deployable/turret") && r.hud().gadgets == 1);  // not into the first one
    CHECK(!r.bandit("guy").dead());
    r.run(8);
    CHECK(r.bandit("guy").dead() && r.logged("hit guy") == 0);  // the player did not do it
    // Looking down at it.
    GameInput in;
    in.pitch = -0.5f;
    r.run(1 / 60.0, in);
    r.run(0.1);
    CHECK(r.hud().prompt == "Pick it up");
    r.press(&GameInput::use);
    CHECK(r.logged("took back") == 1);
    r.run(0.1);
    CHECK(r.hud().gadgets == 2 && r.hud().prompt.empty());
}

// Neither a turret nor a bot goes for whom the player's own shots do not hurt, not even if he stands in the way.
TEST(the_players_machines_leave_his_friends_alone) {
    for (const char* const item : {"deployable/turret", "deployable/bot"}) {
        Yard r;
        r.files["faction/faction/settlers"] =
            "{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_LIKE\"; } } } } }";
        const auto friendAt = [](const char* name, int x, int y) { return entity(name, "idAI2", at(x, y, 0) + facing(1, 0) + "health = 100;\nfaction = { myFaction = \"faction/settlers\"; } factionType = \"FACTIONTYPE_BANDIT\";\n" + carries("weapon/club")); };
        CHECK(r.start(Yard::guy("guy", 700, 60) + friendAt("near", 300, 200) + friendAt("between", 400, 34)));
        CHECK(r.bandit("near").friendly() && r.bandit("between").friendly() && !r.bandit("guy").friendly());
        r.game->give(item, 1);
        r.run(0.1);
        r.press(&GameInput::gadget);
        r.run(15);
        for (const char* const name : {"near", "between"}) CHECK(!r.bandit(name).dead() && r.game->world().find(name)->actor->health == 100);
        if (item == std::string("deployable/bot")) CHECK(r.bandit("guy").dead());  // it walks round
    }
}

// The parts of its body and what makes it reel are in the data of the hostile ones too.
TEST(a_bot_is_hurt_by_where_it_is_hit_and_reels) {
    for (const bool better : {false, true}) {
        Yard r;
        r.files["aibehavior/bot"] = std::string("{ edit = { damageBehaviors = { minStaggerPainInterval = 2000; staggerThresholdStanding = ") + (better ? "1" : "0.1") + "; } } }";
        r.files["entitydef/ai/bot"] = "{ class = \"idAI2\"; edit = { health = 300; renderModelInfo = { model = \"bot.md6\"; } startingInventory = { num = 1; item[0] = { inventoryDecl = \"weapon/rifle\"; } }"
                                      " actorEditable = { damageGroups = { num = 2; item[0] = { groupName = \"Head\"; damageScale = 1.5; } item[1] = { groupName = \"leg\"; } } } aiEditable = { behaviors = { decl = \"bot\"; } } } }";
        auto body = std::make_shared<CharacterModel>();
        body->def = body->model.def.name = "bot.md6";
        Skeleton& s = body->model.skeleton;
        s.names = {"origin", "body"}, s.parents = {-1, 0};
        for (int i = 0; i < 2; ++i) s.bind.push_back({{}, {}, {1, 1, 1}});
        modelMatrices(s, s.bind, s.inverseBind);
        body->hitBoxes = {{0, {{-10, -10, 26}, {10, 10, 46}}, "head", "pain_head"}, {0, {{-10, -10, 0}, {10, 10, 12}}, "leg", "pain_left_leg"}};
        r.assets.models["bot.md6"] = body;
        const auto reel = makeClip("reel", 30, {}, {});
        r.assets.anims = [reel](const Md6Def&, const std::string& alias, size_t) { return alias == "pain/stagger/front/head" || alias == "pain/stagger/back/head" ? reel : nullptr; };
        CHECK(r.start(""));
        r.game->give("deployable/bot", 1);
        CHECK(r.game->useItem("deployable/bot"));
        r.run(1.5);
        CHECK(r.game->targets().size() == 1);
        Target& bot = *r.game->targets()[0];
        const Vec3 feet = bot.middle() - Vec3{0, 0, 48 * 0.6f};
        const auto hit = [&](float up, float damage) { bot.struck(*r.game, {damage, kHarmHealth}, feet + Vec3{-24, 0, up}, {1, 0, 0}, kNoEntity), r.run(1 / 60.0); };
        hit(6, 10);
        CHECK(r.logged("the bot reels") == 0);
        hit(36, 20);  // 10 and 30 are over a tenth
        CHECK(r.logged("the bot reels") == (better ? 0 : 1));
        hit(36, 40);
        CHECK(r.logged("the bot reels") == (better ? 0 : 1));  // not again so soon
        hit(6, 195);  // in all 295
        CHECK(r.logged("lost deployable/bot") == 0);
        hit(36, 4);
        CHECK(r.logged("lost deployable/bot") == 1);
    }
}

// The gun of a sentry reaches far. Those who are in the fight learn that, the others are let be.
TEST(a_turret_reaches_far_but_wakes_nobody_far_off) {
    for (const bool fights : {false, true}) {
        Yard r;
        const std::string aware = fights ? "spawnSettings = { initialState = \"AIOVERRIDE_FORCE_AWARENESS_OF_PLAYER\"; }" : "";
        CHECK(r.start(entity("guy", "idAI2", at(1950, 0, 0) + facing(1, 0) + "aiEditable = { " + aware + " }\n")));
        r.game->give("deployable/turret", 1);
        CHECK(r.game->useItem("deployable/turret"));
        const EntityId id = r.game->world().find("guy")->id;
        for (const bool hidden : {true, false}) r.game->world().setHidden(id, hidden), r.run(1 / 60.0);  // as if the mission sent him
        const float before = r.game->world().find("guy")->actor->health;
        r.run(3);
        CHECK((r.game->world().find("guy")->actor->health < before) == fights);
    }
}

// Nor does a barrel that he shoots, though it hurts everybody else; what a script blows up asks nobody.
TEST(a_barrel_that_the_player_shoots_leaves_his_friends_alone) {
    Yard r;
    r.files["faction/faction/settlers"] =
        "{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_LIKE\"; } } } } }";
    const auto friendAt = [](const char* name, int x, int y) { return entity(name, "idAI2", at(x, y, 0) + facing(1, 0) + "health = 100;\nfaction = { myFaction = \"faction/settlers\"; } factionType = \"FACTIONTYPE_BANDIT\";\n" + carries("weapon/club")); };
    r.files["damage/boom"] = "{ edit = { minDamage = 50; maxDamage = 50; radius = 300; } }";
    CHECK(r.start(Yard::guy("guy", 700, 60) + friendAt("near", 700, -60) +
                  entity("barrel", "idProp_Breakable", at(700, 0, 0) + "clipModelInfo = { size = { x = 40; y = 40; z = 60; } } renderModelInfo = { model = \"barrel\"; } health = 20; explodes = true; explodeDamage = \"boom\";")));
    World& w = r.game->world();
    const auto health = [&](const char* name) { return w.find(name)->actor->health; };
    const float foe = health("guy"), kin = health("near");
    w.strike(w.find("barrel")->id, {50, {}, w.player()});
    r.run(0.3);
    CHECK(health("guy") < foe && health("near") == kin);
    blast(w, {700, 0, 16}, "boom", w.player());
    CHECK(health("near") < kin);
}

TEST(a_booster_does_what_its_upgrades_say) {
    Yard r;
    const auto edit = [](const std::string& s) { return "{ edit = { " + s + " } }"; };
    r.files["authorityboost/inventory/authorityboost/force"] =
        edit("displayName = \"force\"; duration = 3; boostedDuration = 5; itemEffects = { num = 2; item[0] = { upgradeItem = \"inventory/authorityboostupgrade/hits\"; damageBoostMultiplier = 4; } item[1] = { upgradeItem = \"inventory/authorityboostupgrade/slow\"; bulletTimeScale = 0.35; } }");
    r.files["authorityboostupgrade/inventory/authorityboostupgrade/hits"] = edit("");
    r.files["playerarmor/playerarmor/fitter"] = edit("engineerBoost = true;");
    CHECK(r.start(""));
    r.game->give("inventory/authorityboost/force", 2);
    CHECK(!r.game->useItem("inventory/authorityboost/force") && r.game->inventory().count("inventory/authorityboost/force") == 2);
    r.game->give("inventory/authorityboostupgrade/hits", 1);
    CHECK(r.game->useItem("inventory/authorityboost/force"));
    r.run(0.1);
    CHECK(r.hud().stronger > 2.5f && r.hud().stronger < 3.1f);
    r.run(4);
    CHECK(r.hud().stronger == 0 && r.logged("the boost is over") == 1);
    r.game->give("playerarmor/fitter", 1);  // who makes more of everything
    CHECK(r.game->useItem("inventory/authorityboost/force"));
    r.run(0.1);
    CHECK(r.hud().stronger > 4.5f);
}

TEST(things_from_the_bag_and_the_button_for_the_last_one) {
    Yard r;
    CHECK(r.start(""));
    CHECK(r.game->usable("deployable/turret").empty() && !r.game->useItem("deployable/turret"));
    for (const char* i : {"deployable/turret", "deployable/bot", "damageboost/twice"}) r.game->give(i, 2);
    r.game->give("inventory/monocular", 1);
    r.run(0.1);
    CHECK(r.game->usable("Deployable/Bot") == "Set it up" && r.game->usable("inventory/monocular") == "Look through it" && r.game->usable("damageboost/twice") == "Use");
    CHECK(r.game->useItem("damageboost/twice"));
    r.run(0.1);
    CHECK(r.hud().gadgets == 1 && r.hud().gadget == "Damage boost" && r.hud().stronger > 1);
    r.press(&GameInput::gadget);
    CHECK(r.game->inventory().count("damageboost/twice") == 0);
    // Nothing left of that: another.
    CHECK(r.hud().gadgets > 0 && r.hud().gadget != "Damage boost");
}

TEST(a_turret_of_an_earlier_version_comes_along) {
    Yard r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    const std::string level = entity("old", "idTurret", at(300, 0, 0) + "disassembleLoot = { lootBoxes = { num = 1; item[0] = { loot = { num = 1; item[0] = { item = \"deployable/turret\"; } } } } }\n");
    const auto load = [&] {
        r.game->store();
        const std::vector<uint8_t> bytes = story.save(r.game->world());
        std::string error;
        CHECK(story.load(bytes, error));
        CHECK(r.start(level, o));
    };
    CHECK(r.start(level, o));
    CHECK(r.game->targets().empty() && r.game->world().find("old"));  // that one belongs to the level
    // As such a save has it: health, and that it is the player's.
    Entity* e = r.game->world().get(r.game->world().find("old")->id);
    StateIo out;
    float health = 40;
    bool own = true;
    out.io(health), out.io(own);
    StateIo in(out.bytes());
    e->logic->state(in);
    CHECK(!in.failed());
    load();
    r.run(0.1);
    CHECK(r.game->targets().size() == 1);
    const Entity* gone = r.game->world().find("old");
    CHECK(!gone || !gone->present());
    load();
    r.run(0.1);
    CHECK(r.game->targets().size() == 1);
}

TEST(there_has_to_be_room_for_it) {
    Yard r({{{60, -200, 0}, {90, 200, 200}}});
    CHECK(r.start(""));
    r.game->give("deployable/turret", 1);
    r.run(0.2);
    r.press(&GameInput::gadget);
    CHECK(r.logged("put down") == 0 && r.hud().gadgets == 1 && !r.hud().text.empty());
}

TEST(turrets_do_not_stand_in_each_other) {
    Yard r;
    CHECK(r.start(""));
    r.game->give("deployable/turret", 2);
    r.run(0.2);
    CHECK(r.game->useItem("deployable/turret"));
    r.run(0.2);
    r.game->useItem("deployable/turret");
    CHECK(r.logged("put down") == 1 && r.game->inventory().count("deployable/turret") == 1);
    r.game->placePlayer({0, 300, 0}, 0);
    r.run(0.5);
    CHECK(r.game->useItem("deployable/turret"));
    r.run(0.1);
    CHECK(r.logged("put down") == 2);
}

TEST(others_can_break_a_turret_but_not_the_player) {
    Yard r;
    CHECK(r.start(""));
    r.game->give("deployable/turret", 1);
    r.run(0.2);
    r.press(&GameInput::gadget);
    r.run(0.1);
    Game::TargetHit hit;
    const Vec3 a{75, 400, 30}, b{75, -400, 30};
    CHECK(r.game->targets().size() == 1 && !r.game->targetOn(a, b, hit));
    Target* t = r.game->friendOn(a, b, hit);
    CHECK(t && hit.fraction > 0.4f && hit.fraction < 0.5f && hit.normal.y > 0.9f);
    t->struck(*r.game, {1000, kHarmHealth}, a, {}, r.game->world().player());
    r.run(0.1);
    CHECK(r.game->targets().size() == 1);
    WeaponDef gun;
    gun.damage = 40, gun.range = 2000;
    CHECK(!r.game->shootAtPlayer(gun, a, {0, -1, 0}, 77));
    CHECK(r.game->targets().size() == 1);
    r.game->shootAtPlayer(gun, a, {0, -1, 0}, 77);
    r.run(0.1);
    CHECK(r.game->targets().empty() && r.logged("lost deployable/turret") == 1);
}

TEST(enemies_turn_on_a_turret_that_is_nearer_than_the_player) {
    for (const bool put : {true, false}) {
        Yard r;
        CHECK(r.start(entity("guy", "idAI2", at(-700, 0, 0) + facing(1, 0) + carries("weapon/pistol"))));
        const float full = r.game->world().get(r.game->world().player())->actor->health;
        if (put) {
            r.game->give("deployable/turret", 1);
            r.run(0.2);
            r.press(&GameInput::gadget);
            r.run(0.1);
            CHECK(r.game->targets().size() == 1 && r.game->targets()[0]->ofPlayer());
        }
        // The turret cannot turn that far, and the player is out of the line between the two.
        r.game->placePlayer({400, 700, 0}, 0);
        r.run(1.5);
        const float now = r.game->world().get(r.game->world().player())->actor->health;
        if (put) CHECK(now == full && r.bandit("guy").foe() != r.game->world().player());
        else CHECK(r.bandit("guy").foe() == r.game->world().player());
        if (!put) continue;
        for (int i = 0; i < 40 && !r.game->targets().empty(); ++i) r.run(1);
        CHECK(r.logged("lost deployable/turret") == 1);
        r.run(1);
        CHECK(r.bandit("guy").foe() == r.game->world().player());
    }
}

TEST(a_bot_keeps_to_the_player_and_fights) {
    Yard r;
    CHECK(r.start(""));
    r.game->give("deployable/bot", 1);
    r.run(0.2);
    r.press(&GameInput::gadget);
    r.run(2);
    r.game->placePlayer({0, 1500, 0}, 0);
    r.run(10);
    CHECK(r.game->targets().size() == 1);
    const float away = length(r.game->targets()[0]->middle() - r.game->playerFeet());
    CHECK(away > 60 && away < 300);

    Yard f;
    CHECK(f.start(Yard::guy("guy", -900, 0)));  // behind both
    f.game->give("deployable/bot", 1);
    f.run(0.2);
    f.press(&GameInput::gadget);
    f.run(8);
    CHECK(f.bandit("guy").dead());
}

TEST(a_car_is_steered_from_afar_and_set_off) {
    Yard r;
    CHECK(r.start(Yard::guy("guy", 950, 0)));
    r.game->give("vehicle/rcbombcontroller", 2);
    r.run(0.2);
    const Vec3 stood = r.game->playerFeet();
    r.press(&GameInput::gadget);
    CHECK(r.logged("sent") == 1 && r.hud().remote && r.game->seated());
    CHECK(r.game->targets().size() == 1 && !r.game->targets()[0]->ofPlayer());  // enemies leave it alone, or it would never arrive
    GameInput ahead;
    ahead.forward = 1, ahead.yaw = 0.3f;
    for (int i = 0; i < 600 && r.game->targets().size() == 1 && length(r.game->targets()[0]->middle() - r.bandit("guy").chest()) > 130; ++i) r.run(1 / 60.0, ahead);
    CHECK(length(r.game->playerFeet() - stood) < 1 && !r.bandit("guy").dead() && r.hud().signal < 1);
    CHECK(length(r.game->view().eye - r.game->playerEye()) > 200);
    r.press(&GameInput::fire);
    CHECK(r.logged("set off the car") == 1 && !r.hud().remote && !r.game->seated() && r.bandit("guy").dead());
    CHECK(std::fabs(r.game->yaw()) < 0.01f && r.game->playerAlive());
    // The other one goes where it is no longer heard.
    r.run(0.5);
    GameInput turn;
    turn.yaw = kPi / 2;
    r.run(1 / 60.0, turn);
    r.press(&GameInput::gadget);
    CHECK(r.hud().remote);
    ahead.yaw = 0;
    r.run(8, ahead);
    CHECK(r.logged("lost the car") == 1 && !r.hud().remote && r.hud().gadgets == 0);
}

TEST(a_bomb_car_has_a_boost_and_a_handbrake_if_the_data_gives_it_them) {
    float speed[2] = {};
    for (const bool has : {false, true}) {
        Yard r;
        VehicleSpec& spec = r.assets.bombCars["vehicle/car"]->spec;
        if (has) spec.setBoost(3), spec.boostSpeed = 2;
        for (WheelSpec& w : spec.wheels) w.handbrake = has && w.hub.x < 0;
        CHECK(r.start(""));
        r.game->give("vehicle/rcbombcontroller", 1);
        r.run(0.2);
        CHECK(!r.hud().seated && !r.hud().remoteBoost);
        r.press(&GameInput::gadget);
        CHECK(r.hud().remote && r.hud().remoteBoost == has && r.hud().remoteHandbrake == has);
        GameInput in;
        in.forward = 1, in.boost = true;
        r.run(0.8, in);
        speed[has] = r.hud().speed;
        std::vector<VehicleEvent> heard;
        CHECK(r.game->steered(heard) != nullptr);
        CHECK(std::any_of(heard.begin(), heard.end(), [](const VehicleEvent& e) { return e.type == VehicleEvent::Type::BoostStarted; }) == has);
        CHECK(r.game->steered(heard) && heard.empty());
        CHECK((r.hud().boost < 1) == has);
        in = {}, in.handbrake = true;
        r.run(0.3, in);
        CHECK(r.hud().remote && r.hud().speed < speed[has]);
        r.press(&GameInput::fire);
        CHECK(!r.game->steered(heard));
    }
    CHECK(speed[1] > speed[0] * 1.2f);
}

// As when he is sent elsewhere while it drives about.
TEST(a_car_that_was_out_is_with_him_in_the_next_level) {
    Yard r;
    CHECK(r.start(""));
    Story story(*r.assets.decls);
    GameOptions options;
    std::string error;
    options.story = &story;
    const auto enter = [&](const char* map) {
        story.goTo(map, "");
        if (r.game->story()) r.game->store(), story.leave(r.game->world());
        else story.goThere();
        r.assets.map = map;
        r.game = std::make_unique<Game>(r.assets);
        return r.game->start(options, error);
    };
    CHECK(enter("game/one"));
    r.game->give("vehicle/rcbombcontroller", 2), r.game->give("damageboost/twice", 1);
    r.run(0.2);
    CHECK(r.game->useItem("vehicle/rcbombcontroller"));
    r.run(0.1);
    CHECK(r.hud().remote && r.game->inventory().count("vehicle/rcbombcontroller") == 1);
    CHECK(enter("game/two") && r.game->inventory().count("vehicle/rcbombcontroller") == 2);
    r.run(0.2);
    CHECK(r.hud().gadgets == 2);  // still the chosen one
    CHECK(enter("game/one") && r.game->inventory().count("vehicle/rcbombcontroller") == 2);
}

// The real one is modelled with its middle at zero, not its wheels.
TEST(a_car_drawn_lower_drives_too) {
    Yard r;
    VehicleSpec& s = r.assets.bombCars["vehicle/car"]->spec;
    for (WheelSpec& w : s.wheels) w.hub.z -= 8;
    s.box.min.z -= 8, s.box.max.z -= 8, s.centreOfMass.z -= 8;
    CHECK(r.start(""));
    r.game->give("vehicle/rcbombcontroller", 1);
    r.run(0.2);
    r.press(&GameInput::gadget);
    CHECK(r.hud().remote && r.game->targets().size() == 1);
    const Vec3 from = r.game->targets()[0]->middle();
    GameInput ahead;
    ahead.forward = 1;
    r.run(1.5, ahead);
    CHECK(length(r.game->targets()[0]->middle() - from) > 100 && r.game->targets()[0]->middle().z > 2);
}

TEST(a_boost_and_the_monocular) {
    Yard r;
    CHECK(r.start(Yard::guy("guy", 700, 0)));
    r.game->give("damageboost/twice", 1);
    r.run(0.2);
    const float before = r.game->world().get(r.bandit("guy").entity())->actor->health;
    r.press(&GameInput::gadget);
    CHECK(r.hud().stronger > 1.5f && r.hud().gadgets == 0);
    r.game->strikeBody(r.bandit("guy"), nullptr, 5, {}, {1, 0, 0}, r.game->world().player());
    r.game->strikeBody(r.bandit("guy"), nullptr, 5, {}, {1, 0, 0}, kNoEntity);
    CHECK_NEAR(before - r.game->world().get(r.bandit("guy").entity())->actor->health, 15, 0.01);
    r.run(2.1);
    CHECK(r.hud().stronger == 0);

    r.game->give("inventory/monocular", 1);
    r.run(0.1);
    const float wide = r.game->view().fovY;
    r.press(&GameInput::gadget);
    r.run(0.5);
    CHECK(r.game->view().fovY < wide * 0.3f && r.hud().gadgets == 1);
    const float yaw = r.game->yaw();
    GameInput turn;
    turn.yaw = 0.1f;
    r.run(1 / 60.0, turn);
    CHECK_NEAR(r.game->yaw() - yaw, 0.015, 0.001);
    r.press(&GameInput::fire);
    r.run(0.5);
    CHECK_NEAR(r.game->view().fovY, wide, 0.01);
}

TEST(an_engineer_builds_sturdier_ones) {
    Yard r;
    r.files["inventoryitem/deployable/turret"] = "{ edit = { maxCount = 9; entityDef = \"prop/turret\"; boostEntityDef = \"prop/better\"; } }";
    r.files["entitydef/prop/better"] = "{ class = \"idTurret\"; edit = { health = 90; } }";
    r.files["playerarmor/playerarmor/fitter"] = "{ edit = { engineerBoost = true; } }";
    GadgetDef d;
    CHECK(r.start("") && readGadget(*r.assets.decls, "deployable/turret", d) && d.health == 70 && d.engineerHealth == 90 && d.engineerEntity == "prop/better");
    CHECK(readGadget(*r.assets.decls, "deployable/bot", d) && d.engineerEntity.empty());
    r.game->give("deployable/turret", 2);
    // What stands there takes a hit of 80; whether it is still there afterwards.
    const auto stands = [&] {
        r.run(0.3);
        CHECK(r.game->useItem("deployable/turret"));
        r.run(0.2);
        CHECK(!r.game->targets().empty());
        if (r.game->targets().empty()) return false;
        Target& t = *r.game->targets().back();
        const int lost = r.logged("lost deployable/turret");
        r.game->strikeTarget(t, {80, kHarmHealth}, t.middle(), {1, 0, 0}, kNoEntity);
        r.run(0.1);
        return r.logged("lost deployable/turret") == lost;
    };
    CHECK(!stands());
    r.run(5);
    r.game->placePlayer({0, 400, 0}, 0);
    r.game->give("playerarmor/fitter", 1);
    CHECK(stands());
}

TEST(what_an_engineer_built_stays_so_when_it_is_hit_and_saved) {
    for (const bool engineer : {true, false}) {
        Yard r;
        r.files["inventoryitem/deployable/turret"] = "{ edit = { maxCount = 9; entityDef = \"prop/turret\"; boostEntityDef = \"prop/better\"; } }";
        r.files["entitydef/prop/better"] = "{ class = \"idTurret\"; edit = { health = 900; } }";
        r.files["playerarmor/playerarmor/fitter"] = "{ edit = { engineerBoost = true; } }";
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        CHECK(r.start("", o));
        r.game->give("deployable/turret", 1);
        if (engineer) r.game->give("playerarmor/fitter", 1);
        r.run(0.3);
        CHECK(r.game->useItem("deployable/turret"));
        r.run(0.2);
        const auto hit = [&](float with) {
            CHECK(r.game->targets().size() == 1);
            if (r.game->targets().empty()) return;
            Target& t = *r.game->targets().back();
            r.game->strikeTarget(t, {with, kHarmHealth}, t.middle(), {1, 0, 0}, kNoEntity);
            r.run(0.1);
        };
        hit(engineer ? 860 : 30);  // now less is left of it than a plain one has
        for (int i = 0; i < 2; ++i) {
            r.game->store();
            const std::vector<uint8_t> bytes = story.save(r.game->world());
            std::string error;
            CHECK(story.load(bytes, error) && r.start("", o));
            r.run(0.1);
        }
        CHECK(r.game->targets().size() == 1);
        // 40 are left of either.
        hit(39);
        CHECK(r.logged("lost deployable/turret") == 0);
        hit(5);
        CHECK(r.logged("lost deployable/turret") == 1);
    }
}

TEST(a_bot_strikes_who_is_close_and_leaps_at_who_is_not_far) {
    for (const bool strikes : {true, false}) {
        Yard r;
        r.files["aibehavior/behavior/bot"] = "{ edit = { closeMeleeDist = 110; closeMeleePunchDamage = \"strike\"; maxLeapAttackDistance = 400; } }";
        r.files["damage/strike"] = "{ edit = { maxDamage = 50; } }";
        r.files["entitydef/ai/bot"] = std::string("{ class = \"idAI2\"; edit = { health = 300; ") + (strikes ? "aiEditable = { behaviors = { decl = \"behavior/bot\"; } } " : "") +
                                      "startingInventory = { num = 1; item[0] = { inventoryDecl = \"weapon/rifle\"; } } } }";
        CHECK(r.start(entity("guy", "idAI2", at(420, 0, 0) + facing(1, 0) + "health = 900; aiEditable = { death = { trigger = \"\"; } }\n")));
        r.game->give("deployable/bot", 1);
        r.run(0.2);
        r.press(&GameInput::gadget);
        r.run(12);
        CHECK((r.logged("the bot leaps") + r.logged("the bot strikes") > 0) == strikes);
    }
}

TEST(a_car_that_went_off_leaves_something) {
    Yard r;
    r.files["entitydef/vehicle/car"] = "{ class = \"idVehicle_Car\"; edit = { health = 12; remoteRange = 1000; remoteStaticRange = 300; rcBombDropItem = \"prop/scraps\"; "
                                       "startingWeapons = { num = 1; item[0] = \"weapon/bomb\"; } } }";
    r.files["entitydef/prop/scraps"] = "{ class = \"idProp_Loot\"; edit = { randomLootPool = { num = 2; item[0] = \"loot/a\"; item[1] = \"loot/b\"; } } }";
    r.files["inventoryitem/loot/a"] = r.files["inventoryitem/loot/b"] = "{ edit = { maxCount = 9; } }";
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(r.start("", o));
    r.game->give("vehicle/rcbombcontroller", 1);
    r.run(0.2);
    r.press(&GameInput::gadget);
    GameInput ahead;
    ahead.forward = 1;
    r.run(2, ahead);
    const Vec3 there = r.game->targets().empty() ? Vec3{} : r.game->targets()[0]->middle();
    r.press(&GameInput::fire);
    r.run(0.5);
    const auto lies = [&] {
        int n = 0;
        for (const Entity& e : r.game->world().entities()) n += e.className == "idProp_Loot" && e.present();
        return n;
    };
    CHECK(r.logged("set off the car") == 1 && lies() == 1);
    r.game->store();
    const std::vector<uint8_t> bytes = story.save(r.game->world());
    std::string error;
    CHECK(story.load(bytes, error) && r.start("", o));
    r.run(0.1);
    CHECK(lies() == 1);
    r.game->placePlayer({there.x - 10, there.y, 0}, 0);
    r.run(0.3);
    CHECK(r.logged("took loot/a") + r.logged("took loot/b") == 1 && lies() == 0);
}
