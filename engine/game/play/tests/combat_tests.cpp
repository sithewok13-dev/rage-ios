// Tests of the weapons, of what one carries and of how bandits fight. Everything here is made up.
#include "engine/game/world/entities.h"
#include "engine/game/play/loot.h"
#include "engine/game/play/projectile.h"
#include "engine/game/play/tests/clips.h"
#include "engine/game/play/tests/floor.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

constexpr float kTick = 1 / 60.0f;

// More weapons and things for the rig.
void stock(Rig& r) {
    r.files["weapon/weapon/pump"] =
        "{ edit = { initialAmmoDecl = \"ammo/shot\"; weaponSlot = 2; validAmmoClips = { num = 2; item[0] = { validAmmoDecl = \"ammo/shot\"; clipSize = 4; ammoPerReload = 1; }"
        " item[1] = { validAmmoDecl = \"ammo/slug\"; clipSize = 2; } } firingInterval = 300; maxRange = 2000; maxOptimalRange = 200; loopingReloadAnim = true; } }";
    r.files["ammo/ammo/shot"] = "{ edit = { projectileDecl = \"shot\"; maxCount = 20; } }";
    r.files["ammo/ammo/slug"] = "{ edit = { projectileDecl = \"slug\"; } }";
    r.files["projectile/shot"] = "{ edit = { damageDecl = \"shot\"; spawnCount = 8; damageFalloff = 0.25; maxRange = 1000; } }";
    r.files["projectile/slug"] = "{ edit = { damageDecl = \"slug\"; } }";
    r.files["damage/shot"] = "{ edit = { maxDamage = 5; } }";
    r.files["damage/slug"] = "{ edit = { maxDamage = 70; } }";
    r.files["weapon/weapon/fists"] = "{ edit = { initialAmmoDecl = \"ammo/fists\"; weaponSlot = 9; } }";
    r.files["ammo/ammo/fists"] = "{ edit = { projectileDecl = \"melee/fist\"; } }";
    r.files["projectile/melee/fist"] = "{ edit = { damageDecl = \"fist\"; maxRange = 100; } }";
    r.files["damage/fist"] = "{ edit = { maxDamage = 30; } }";

    r.files["throwable/throwable/wingstick"] = "{ edit = { projectile = \"wing\"; projectileDecl = \"wing\"; maxCount = 3; } }";
    r.files["projectile/wing"] =
        "{ edit = { hitscan = false; maxRange = 1500; damageDecl = \"wing\"; notHitscanInfo = { speed = 900; entityDef = \"wing\"; wingstickInfo = { a = 1; } physicsProperties = { noGravity = true; } } } }";
    r.files["entitydef/wing"] = "{ edit = { inventoryItem = \"throwable/wingstick\"; } }";
    r.files["damage/wing"] = "{ edit = { maxDamage = 100; } }";
    r.files["throwable/throwable/bomb"] = "{ edit = { projectile = \"bomb\"; projectileDecl = \"bomb\"; } }";
    r.files["projectile/bomb"] = "{ edit = { hitscan = false; splashDamageDecl = \"bomb\"; notHitscanInfo = { grenadeInfo = { maxDetonationDelay = 2000; maxSpeed = 600; } } } }";
    r.files["damage/bomb"] = "{ edit = { maxDamage = 120; radius = 300; } }";
}

std::string guy(const std::string& name, int x, int y, const std::string& more, int fx = -1, int fy = 0) {
    return entity(name, "idAI2", at(x, y, 0) + facing(fx, fy) + more);
}

GameInput press(bool GameInput::*button) {
    GameInput in;
    in.*button = true;
    return in;
}

// One flat area that covers the floor on this side of the wall.
void floorPaths(Rig& r, const std::vector<AasCover>& cover, float half = 1900) {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250, f.settings.gravity = 1066, f.settings.maxFallHeight = 900;
    f.planes.resize(1);
    f.vertices = {{-1900, -half, 0}, {-1900, half, 0}, {1900, half, 0}, {1900, -half, 0}};
    f.edges.resize(1);
    f.edgeRefs.push_back(0);
    for (uint32_t i = 0; i < 4; ++i) {
        AasEdge e;
        e.v[0] = i, e.v[1] = (i + 1) % 4, e.flags = 1;
        f.edges.push_back(e);
        f.edgeRefs.push_back(int32_t(i + 1));
    }
    f.areas.resize(2);
    f.areas[1].contents = 8, f.areas[1].flags = 2, f.areas[1].firstEdge = 1, f.areas[1].numEdges = 4;
    f.nodes.resize(2);
    f.cover = cover;
    f.cover.insert(f.cover.begin(), AasCover());  // the first one of a file does not count
    for (AasCover& c : f.cover) c.area = 1;
    std::string error;
    CHECK(r.assets.nav.build(f, error));
    if (!error.empty()) std::printf("%s\n", error.c_str());
}

}  // namespace

TEST(weapons_come_from_their_decls) {
    Rig r;
    stock(r);
    CHECK(r.start(""));
    DeclLibrary& d = *r.assets.decls;
    WeaponDef w;
    CHECK(!readWeapon(d, "weapon/nothing", w));
    CHECK(readWeapon(d, "weapon/pump", w));
    CHECK(w.pellets == 8 && w.clipSize == 4 && w.shellsPerReload == 1 && w.loads.size() == 2 && !w.melee && w.hitscan && w.slot == 2);
    CHECK_NEAR(damageAt(w, 100), 1, 1e-4);
    CHECK_NEAR(damageAt(w, 5000), 0.25, 1e-4);
    CHECK(damageAt(w, 500) < 1 && damageAt(w, 500) > damageAt(w, 800));
    CHECK(readWeapon(d, "weapon/pump", w, "AMMO/Slug"));
    CHECK(w.pellets == 1 && w.clipSize == 2 && w.damage == 70);
    CHECK(readWeapon(d, "weapon/fists", w));
    CHECK(w.melee && w.blow.damage == 30 && w.blow.reach == 100);
}

// The second set of a gun leaves out the least pause that the first one names.
TEST(a_pause_that_is_left_out_is_that_of_the_others) {
    Rig r;
    const auto gun = [](const char* second) { return std::string("{ edit = { skillSettings = { skillSettings[0] = { minRepullTriggerInterval = 900; maxRepullTriggerInterval = 1000; } skillSettings[1] = { maxRepullTriggerInterval = 1000; ") + second + " } } } }"; };
    r.files["weapon/weapon/a"] = gun(""), r.files["weapon/weapon/b"] = gun("minRepullTriggerInterval = 500;");
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/a", w) && std::fabs(w.pauseMin - 0.9f) < 1e-4f && w.pauseMax == 1);
    CHECK(readWeapon(*r.assets.decls, "weapon/b", w) && w.pauseMin == 0.5f);
    // A harder set may leave out the longest one, too.
    r.files["weapon/weapon/c"] = "{ edit = { skillSettings = { skillSettings[1] = { minRepullTriggerInterval = 2500; maxRepullTriggerInterval = 3000; } skillSettings[2] = { minRepullTriggerInterval = 1500; } } } }";
    CHECK(readWeapon(*r.assets.decls, "weapon/c", w, {}, 2) && w.pauseMin == 1.5f && w.pauseMax == 3);
}

TEST(only_the_rifle_has_its_own_scope) {
    Rig r;
    const std::string zoom = "{ edit = { ironSightZoom = { zoomedFOV = 60; zoomTime = 100; } scopeZoom = { num = 2; item[0] = { zoomedFOV = 20; zoomTime = 200; hideHandsOnZoom = true; scopeGuiNum = \"SCOPE_";
    r.files["weapon/weapon/long"] = zoom + "RIFLE\"; } item[1] = { zoomedFOV = 7; } } hasScopeUpgrade = true; } }";
    r.files["weapon/weapon/short"] = zoom + "MONOCULAR\"; } } } }";
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/long", w) && w.scoped && w.scopes.size() == 1 && std::fabs(w.scopes[0].fov - radians(20.0f)) < 1e-4f && std::fabs(w.zoomSeconds - 0.2f) < 1e-4f);
    CHECK(readWeapon(*r.assets.decls, "weapon/short", w) && !w.scoped && std::fabs(w.zoomFov - radians(60.0f)) < 1e-4f);
}

// Only the second kind of round is there: the gun comes up loaded with it.
TEST(a_gun_takes_what_rounds_there_are) {
    Rig r;
    r.files["weapon/weapon/pump"] =
        "{ edit = { initialAmmoDecl = \"ammo/first_kind_of_shell\"; validAmmoClips = { num = 2; item[0] = { validAmmoDecl = \"ammo/first_kind_of_shell\"; clipSize = 4; }"
        " item[1] = { validAmmoDecl = \"ammo/second_kind_of_shell\"; clipSize = 2; } } } }";
    r.files["ammo/ammo/first_kind_of_shell"] = r.files["ammo/ammo/second_kind_of_shell"] = "{ edit = { projectileDecl = \"a\"; maxCount = 20; } }";
    GameOptions o;
    Inventory::State carried;
    carried.weapons = {{"weapon/pump", "ammo/first_kind_of_shell", 0}};
    carried.items["ammo/second_kind_of_shell"] = 6;
    carried.held = "weapon/pump";
    o.inventory = carried;
    CHECK(r.start("", o));
    CHECK(r.game->inventory().weapons().size() >= 1);
    for (const Inventory::Weapon& w : r.game->inventory().weapons())
        if (w.name == "weapon/pump") CHECK(w.ammo == "ammo/second_kind_of_shell");
    CHECK(r.game->inventory().heldName() == "weapon/pump");
}

TEST(guns_fire_on_and_shells_go_in_one_by_one) {
    WeaponDef rifle;
    rifle.automatic = true, rifle.clipSize = 30, rifle.interval = 0.1f;
    Gun g;
    g.equip(rifle, 30, 60, 1);
    int shots = 0;
    for (int i = 0; i < 60; ++i) shots += g.step(kTick, true, false, false).fired;
    CHECK(shots >= 9 && shots <= 11);
    shots = 0;
    for (int i = 0; i < 30; ++i) shots += g.step(kTick, false, false, false).fired;
    CHECK(shots == 0);

    WeaponDef pump;
    pump.clipSize = 4, pump.interval = 0.2f, pump.shellsPerReload = 1;
    g.equip(pump, 0, 10, ReloadTimes{0.5f, 0.5f, 0.3f});
    for (int i = 0; i < 40; ++i) g.step(kTick, false, false, false);
    CHECK(g.clip() == 1 && g.reloading() && g.reserve() == 9);
    // A pull stops it: the shell that is in can be fired.
    bool fired = false;
    g.step(kTick, true, false, false);
    for (int i = 0; i < 25; ++i) g.step(kTick, false, false, false);
    CHECK(!g.reloading() && g.clip() == 1);
    for (int i = 0; i < 5; ++i) fired |= g.step(kTick, true, false, false).fired;
    CHECK(fired);
    for (int i = 0; i < 240; ++i) g.step(kTick, false, false, false);
    CHECK(g.clip() == 4 && g.reserve() == 5 && !g.reloading());
}

TEST(the_inventory_counts_and_comes_back) {
    Rig r;
    stock(r);
    CHECK(r.start(""));
    DeclLibrary& d = *r.assets.decls;
    Inventory i;
    CHECK(i.give(d, "weapon/fists") == 1 && i.give(d, "Weapon/Pump") == 1);
    CHECK(i.weapons().size() == 2 && i.weapons()[0].name == "weapon/pump" && i.weapons()[0].clip == 4);  // by slot
    CHECK(i.give(d, "weapon/pump") == 1 && i.count("ammo/shot") == 4);  // a second one is its rounds
    CHECK(i.give(d, "ammo/shot", 100) == 16 && i.count("ammo/shot") == 20);
    CHECK(i.give(d, "ammo/shot", 1) == 0);
    CHECK(!i.take("ammo/shot", 21) && i.count("ammo/shot") == 20 && i.take("ammo/shot", 20) && i.count("ammo/shot") == 0);
    CHECK(i.hold("weapon/pump") && !i.hold("weapon/none") && i.next(1) == "weapon/fists" && i.next(-1) == "weapon/fists");
    CHECK(i.throwable().empty());
    CHECK(i.give(d, "throwable/wingstick", 5) == 3 && i.give(d, "throwable/bomb") == 1);
    CHECK(i.throwable() == "throwable/wingstick");
    i.nextThrowable();
    CHECK(i.throwable() == "throwable/bomb" && i.take("throwable/bomb") && i.throwable() == "throwable/wingstick");
    CHECK(i.give(d, "throwable/bomb") == 1 && i.chooseThrowable("throwable/bomb") && i.throwable() == "throwable/bomb");
    CHECK(!i.chooseThrowable("throwable/none") && !i.chooseThrowable("ammo/shot") && i.throwable() == "throwable/bomb");
    CHECK(i.take("throwable/bomb") && i.throwable() == "throwable/wingstick");
    CHECK(isItem("inventory/x") && !isItem("faction/x"));

    // The next level starts with it.
    GameOptions o;
    o.inventory = i.state();
    CHECK(r.start("", o));
    CHECK(r.game->inventory().state() == i.state());
    CHECK(r.game->gun().def().name == "weapon/pump" && r.game->gun().clip() == 4 && r.game->hud().throwables == 3);
}

// Of rounds that fit none of the player's guns half are for the one in his hands, but only when he is low there.
TEST(the_dead_have_rounds_for_the_gun_that_is_there) {
    const auto search = [](int had, const std::string& carried, int count, bool owns, std::string* said = nullptr) {
        Rig r;
        stock(r);
        r.files["weapon/weapon/settlermachinegun"] =
            "{ edit = { displayName = \"Chatter\"; initialAmmoDecl = \"ammo/m\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/m\"; clipSize = 30; } } } }";
        r.files["ammo/ammo/m"] = "{ edit = { displayName = \"Belts\"; projectileDecl = \"r\"; } }";
        Inventory bag;
        bag.give(*r.assets.decls, "weapon/pistol");
        if (owns) bag.give(*r.assets.decls, "weapon/settlermachinegun");
        bag.set("ammo/a", had);
        GameOptions o;
        o.inventory = bag.state();
        CHECK(r.start(entity("guy", "idAI2", at(600, 0, 0) + facing(1, 0) +
                                                 "startingInventory = { num = 2; item[0] = { inventoryDecl = \"weapon/club\"; } item[1] = { inventoryDecl = \"" + carried + "\"; lootable = true; count = " +
                                                 std::to_string(count) + "; } }"), o));
        r.game->world().damage(r.bandit("guy").entity(), 1e6f, r.game->world().player());
        r.run(1.5);
        r.game->placePlayer({570, 0, 0}, 0);
        r.run(0.3);
        if (said) *said = r.game->hud().text;
        return std::pair(r.game->inventory().count("ammo/a") - had, r.game->inventory().count("ammo/m"));
    };
    std::string said;
    CHECK(search(0, "ammo/m", 20, false, &said) == std::pair(10, 10));
    CHECK(said.find("Chatter") != std::string::npos && said.find("Wellspring") != std::string::npos);
    CHECK(search(0, "ammo/m", 5, false) == std::pair(6, 3));       // a magazine at least
    CHECK(search(6, "ammo/m", 20, false, &said) == std::pair(0, 20));  // six in it and six more: enough
    CHECK(search(0, "ammo/m", 20, true, &said) == std::pair(0, 20));   // it fits
    CHECK(said.find("Wellspring") == std::string::npos);
    CHECK(search(0, "ammo/a", 4, false) == std::pair(4, 0));
}

TEST(what_one_gets_is_told_once_there_is_time) {
    Rig r;
    stock(r);
    for (const char* n : {"cup", "pan", "tin", "saw", "mop", "rag"}) r.files[std::string("inventoryitem/inventory/") + n] = std::string("{ edit = { displayName = \"#") + n + "\"; stackable = true; } }";
    r.files["inventoryitem/inventory/count"] = "{ edit = { displayName = \"#count\"; noPickupMessage = true; } }";
    CHECK(r.assets.strings.load("{ \"#cup\" \"Cup\" \"#pan\" \"Pan\" \"#tin\" \"Tin\" \"#saw\" \"Saw\" \"#mop\" \"Mop\" \"#rag\" \"Rag\" \"#count\" \"Count\" }") == 7);
    CHECK(r.start(entity("pot", "idProp_Moveable", at(60, 0, 20) + "inventoryDecl = \"inventory/pan\"; sound_pickup = \"clang\";")));
    r.run(0.1);
    bool rang = false;
    for (int i = 0; i < 10; ++i) {
        r.game->step({});
        for (const SoundCue& c : r.game->takeSounds()) rang |= c.sound == "clang";
    }
    r.game->placePlayer({60, 0, 0}, 0);
    for (int i = 0; i < 10; ++i) {
        r.game->step({});
        for (const SoundCue& c : r.game->takeSounds()) rang |= c.sound == "clang";
    }
    CHECK(rang && r.game->hud().text == "Pan");
    r.game->give("inventory/cup"), r.game->give("inventory/cup");
    CHECK(r.game->hud().text == "Pan, Cup x2");
    r.game->give("inventory/count");
    CHECK(r.game->hud().text == "Pan, Cup x2");  // only there to be counted
    r.run(4);
    CHECK(r.game->hud().text.empty());
    // News of a mission are not wiped away, and what came with them is told after them.
    r.game->message("Mission", "Go there", 2);
    r.game->give("inventory/tin");
    r.run(1);
    CHECK(r.game->hud().title == "Mission" && r.game->hud().text == "Go there");
    r.run(1.2);
    CHECK(r.game->hud().title.empty() && r.game->hud().text == "Tin");
    // Something else at once: it comes again.
    r.game->message("Mission", "Now here", 1);
    r.run(1.2);
    CHECK(r.game->hud().text == "Tin");
    r.run(4);
    for (const char* n : {"cup", "pan", "tin", "saw", "mop", "rag"}) r.game->give(std::string("inventory/") + n);
    CHECK(r.game->hud().text == "Tin, Saw, Mop, Rag and 2 more");
}

TEST(loot_goes_by_kind_and_chance) {
    Rig r;
    stock(r);
    r.files["entitydef/people/bad"] = "{ inherit = \"people\"; edit = { } }";
    r.files["entitydef/people/bad/worse"] = "{ inherit = \"people/bad\"; edit = { } }";
    r.files["entitydef/people"] = "{ edit = { } }";
    r.files["lootpool/bad"] =
        "{ edit = { lootBox = { loot = { num = 2; item[0] = { item = \"ammo/slug\"; minCount = 2; maxCount = 4; } item[1] = { item = \"ammo/a\"; dropPercent = 0; } } } } }";
    r.files["lootpool/any"] = "{ edit = { lootBox = { loot = { num = 1; item[0] = { item = \"ammo/a\"; dropPercent = 50; } } } } }";
    CHECK(r.start(entity("l1", "idRandomLoot", "lootClass = \"people/bad\"; lootPool = \"bad\";") + entity("l2", "idRandomLoot", "lootPool = \"any\";") +
                  entity("box", "idLoot_Blocker", at(60, 0, 40) + "loot = { loot = { num = 1; item[0] = { item = \"weapon/pump\"; } } }") +
                  entity("guy", "idAI2", at(600, 0, 0) + facing(1, 0) + carries("weapon/club"), "people/bad/worse")));
    DeclLibrary& d = *r.assets.decls;
    LootTables t;
    t.collect(r.game->world());
    CHECK(t.poolFor(d, "people/bad/worse") == "bad" && t.poolFor(d, "people") == "any");
    std::mt19937 rng(1);
    int some = 0;
    for (int i = 0; i < 200; ++i) {
        const auto got = rollPool(d, "bad", rng);
        CHECK(got.size() == 1 && got[0].item == "ammo/slug" && got[0].count >= 2 && got[0].count <= 4);
        some += int(rollPool(d, "any", rng).size());
    }
    CHECK(some > 60 && some < 140);
    // A box to search, once.
    r.run(0.1);
    CHECK(r.game->hud().prompt == "Search");
    r.run(0.1, press(&GameInput::use));
    CHECK(r.game->inventory().count("weapon/pump") == 1);
    r.run(1);
    CHECK(r.game->hud().prompt.empty() && r.game->gun().def().name == "weapon/pump");
    // And a body.
    r.game->world().damage(r.bandit("guy").entity(), 1e6f, r.game->world().player());
    r.run(1.5);
    r.game->placePlayer({570, 0, 0}, 0);
    r.run(0.2);
    for (int i = 0; i < 40 && r.game->inventory().count("ammo/slug") == 0; ++i) r.run(kTick, press(&GameInput::use)), r.run(0.1);
    CHECK(r.game->inventory().count("ammo/slug") >= 2 && r.game->inventory().count("ammo/slug") <= 4);
}

TEST(a_shotgun_hits_harder_up_close) {
    float hurt[2] = {};
    for (int k = 0; k < 2; ++k) {
        Rig r;
        stock(r);
        CHECK(r.start(guy("guy", k ? 900 : 120, 0, carries("weapon/club") + "health = 1000;", 1)));
        CHECK(r.game->give("weapon/pump") == 1 && r.game->selectWeapon("weapon/pump"));
        r.run(1);
        const EntityId id = r.bandit("guy").entity();
        const float before = r.game->world().get(id)->actor->health;
        r.shoot(r.bandit("guy").chest());
        hurt[k] = before - r.game->world().get(id)->actor->health;
        CHECK(r.game->gun().clip() == 3);
    }
    CHECK(hurt[0] >= 39.9f && hurt[1] > 0 && hurt[1] < 0.7f * hurt[0]);
}

TEST(other_rounds_and_other_weapons) {
    Rig r;
    stock(r);
    CHECK(r.start(""));
    r.game->give("weapon/pump"), r.game->give("ammo/shot", 7), r.game->give("ammo/slug", 5);
    CHECK(r.game->hud().weapons == 3);
    const std::string before = r.game->inventory().heldName();
    r.run(kTick, press(&GameInput::nextWeapon));
    r.run(1);
    CHECK(r.game->inventory().heldName() == "weapon/pump");
    CHECK(r.game->gun().clip() == 4 && r.game->gun().reserve() == 7 && r.game->hud().ammoKinds == 2);
    r.run(kTick, press(&GameInput::nextAmmo));
    r.run(2.5);
    CHECK(r.game->gun().def().ammo == "ammo/slug" && r.game->inventory().count("ammo/shot") == 11);
    CHECK(r.game->gun().clip() == 2 && r.game->gun().reserve() == 3);
    CHECK(r.game->spend("ammo/slug", 3) && !r.game->spend("ammo/slug", 1) && r.game->gun().reserve() == 0);
    // Coming back to it, everything is as it was.
    GameInput first;
    first.weapon = 0;
    r.run(kTick, first);
    r.run(1);
    CHECK(r.game->inventory().heldName() != "weapon/pump");
    CHECK(r.game->selectWeapon("weapon/pump"));
    r.run(1);
    CHECK(r.game->gun().def().ammo == "ammo/slug" && r.game->gun().clip() == 2);
    // None left of that kind, but of the other.
    for (int i = 0; i < 2; ++i) r.run(kTick, press(&GameInput::fire)), r.run(1.5);
    r.run(kTick, first), r.run(1);
    CHECK(r.game->selectWeapon("weapon/pump"));
    r.run(3);
    CHECK(r.game->gun().def().ammo == "ammo/shot" && r.game->gun().clip() + r.game->gun().reserve() > 0 && r.game->inventory().count("ammo/slug") == 0);
    // When there is nothing left for it, the next one that has rounds comes by itself.
    r.game->spend("ammo/shot", r.game->inventory().count("ammo/shot"));
    for (int i = 0; i < 12 && r.game->inventory().heldName() == "weapon/pump"; ++i) r.run(kTick, press(&GameInput::fire)), r.run(1);
    CHECK(r.game->inventory().heldName() == before && r.game->gun().clip() > 0);
}

TEST(a_gas_bottle_breaks_from_blows_too) {
    Rig r;
    stock(r);
    const std::string bottle = "health = 50; explodes = true; breakFromTrigger = true; clipModelInfo = { size = { x = 60; y = 60; z = 90; } } renderModelInfo = { model = \"test/crate\"; }";
    CHECK(r.start(entity("near", "idProp_Breakable", at(90, 0, 0) + bottle) + entity("far", "idProp_Breakable", at(-300, 0, 0) + bottle)));
    r.game->give("weapon/fists", 1);
    CHECK(r.game->selectWeapon("weapon/fists"));
    r.run(1);
    r.shoot({90, 0, 45});
    r.run(1);
    CHECK(r.game->world().find("near")->present());
    r.shoot({90, 0, 45});
    r.run(1);
    CHECK(!r.game->world().find("near")->present() && r.game->world().find("far")->present() && r.logged("Signal near by player1 break") == 1);
}

TEST(fists_need_somebody_in_reach) {
    Rig r;
    stock(r);
    CHECK(r.start(guy("guy", 300, 0, carries("weapon/pistol") + "health = 60;", 1)));
    CHECK(r.game->selectWeapon("weapon/fists"));
    r.run(1);
    CHECK(r.game->hud().fists);
    r.run(1, press(&GameInput::fire));
    CHECK(r.logged("hit guy") == 0);
    const Vec3 p = r.bandit("guy").feet();
    r.game->placePlayer(p - Vec3{70, 0, 0}, 0);
    r.run(3, press(&GameInput::fire));
    CHECK(r.logged("hit guy") == 2 && r.bandit("guy").dead());
}

// They hang down as in the game's own clip, which its lists do not name; without it they sink out of the picture.
TEST(fists_are_only_up_when_there_is_need) {
    for (const bool own : {true, false}) {
        Rig r;
        stock(r);
        const auto hands = std::make_shared<CharacterModel>();
        hands->def = hands->model.def.name = "player/fp_hands.md6";
        r.assets.models[hands->def] = hands;
        r.assets.anims = [own](const Md6Def&, const std::string& name, size_t) -> std::shared_ptr<const AnimClip> {
            if (name == "hands/idle") return makeClip("test/idle.md6anim", 30, {}, {});
            if (own && name == "test/rest.md6anim") return makeClip(name, 30, {}, {});
            return name == "hands/punch_left" || name == "hands/bringup" ? makeClip("test/" + name, 10, {}, {}) : nullptr;
        };
        CHECK(r.start(guy("guy", 1500, 0, carries("weapon/pistol") + "health = 60;", 1)));
        const auto down = [&] { return own ? r.game->handsRest() && r.game->handsLowered() > 0 && r.game->handsLowered() < 0.5f : !r.game->handsRest() && r.game->handsLowered() == 1; };
        const auto up = [&] { return !r.game->handsRest() && r.game->handsLowered() == 0; };
        r.run(6);
        CHECK(up());  // a gun stays where it is
        CHECK(r.game->selectWeapon("weapon/fists"));
        r.run(2);
        CHECK(r.game->hud().fists && up());
        r.run(3);
        CHECK(down());
        // The first blow is as fast as any other.
        r.game->placePlayer(r.bandit("guy").feet() - Vec3{70, 0, 0}, 0);
        r.run(0.3f, press(&GameInput::fire));
        CHECK(r.logged("hit guy") == 1 && up());
        r.run(3, press(&GameInput::fire));
        CHECK(r.bandit("guy").dead());
        r.run(5);
        CHECK(down());
    }
}

// Somebody who comes for the player brings them up.
TEST(fists_come_up_when_somebody_threatens) {
    Rig r;
    stock(r);
    CHECK(r.start(guy("guy", 900, 0, carries("weapon/pistol") + "health = 60;", 1)));
    CHECK(r.game->selectWeapon("weapon/fists"));
    r.run(5);
    CHECK(r.game->handsLowered() == 1 && !r.bandit("guy").threatens());
    r.game->placePlayer(r.bandit("guy").feet() + Vec3{300, 0, 0}, kPi);
    for (int i = 0; i < 600 && !r.bandit("guy").threatens(); ++i) r.run(kTick);
    r.run(0.3f);
    CHECK(r.bandit("guy").threatens() && r.game->handsLowered() == 0);
}

TEST(wingsticks_find_their_way_and_come_back) {
    Rig r;
    stock(r);
    CHECK(r.start(guy("guy", 600, 120, carries("weapon/club") + "health = 60;", 1)));
    r.game->give("throwable/wingstick", 3);
    r.run(kTick, press(&GameInput::throwItem));
    r.run(2);
    CHECK(r.logged("threw") == 1 && r.bandit("guy").dead());  // though it was not aimed at him
    // Into the open: it returns to the hand.
    r.game->placePlayer({0, 0, 0}, kPi);
    r.run(3);
    const int before = r.game->inventory().count("throwable/wingstick");
    r.run(kTick, press(&GameInput::throwItem));
    r.run(1);
    CHECK(r.game->flying().size() == 1 && r.game->inventory().count("throwable/wingstick") == before - 1);
    r.run(5);
    CHECK(r.game->flying().empty() && r.game->inventory().count("throwable/wingstick") == before);
    // Against a wall it breaks.
    r.game->placePlayer({1700, 0, 0}, 0);
    r.run(kTick, press(&GameInput::throwItem));
    r.run(4);
    CHECK(r.game->flying().empty() && r.game->inventory().count("throwable/wingstick") == before - 1);
}

TEST(shots_and_hits_are_counted) {
    Rig r;
    stock(r);
    CHECK(r.start(guy("guy", 400, 0, carries("weapon/club") + "health = 60;", 1)));
    r.game->give("throwable/wingstick", 3);
    r.run(kTick, press(&GameInput::throwItem));
    r.run(2);
    CHECK(r.bandit("guy").dead() && r.game->aim().shots == 1 && r.game->aim().hits == 1);
    // One into the open, and a blow at nothing.
    r.game->placePlayer({0, 0, 0}, kPi);
    r.run(3);
    r.run(kTick, press(&GameInput::throwItem));
    r.run(5);
    CHECK(r.game->aim().shots == 2 && r.game->aim().hits == 1);
    r.run(kTick, press(&GameInput::melee));
    r.run(1);
    CHECK(r.game->aim().shots == 2 && r.game->aim().hits == 1);
    // A gun: past everybody, and at somebody.
    CHECK(r.game->give("weapon/pistol") == 1 && r.game->selectWeapon("weapon/pistol"));
    r.run(1.5);
    r.run(kTick, press(&GameInput::fire));
    CHECK(r.game->aim().shots == 3 && r.game->aim().hits == 1);
}

TEST(a_wingstick_goes_as_far_as_its_range_after_somebody) {
    Rig r;
    stock(r);
    CHECK(r.start(guy("guy", 1330, 0, carries("weapon/club") + "health = 60;", 1)));
    r.game->give("throwable/wingstick", 3);
    r.run(kTick, press(&GameInput::throwItem));
    r.run(3);
    CHECK(r.logged("threw") == 1 && r.bandit("guy").dead());
}

TEST(a_wingstick_beside_somebody_hits_him_where_it_is) {
    // From wherever it comes near: it is a hit on some part of him and no blast on all of him.
    for (const float side : {0.0f, 0.1f, 0.2f, 0.3f}) {
        Rig r;
        stock(r);
        CHECK(r.start(guy("guy", 400, 0, carries("weapon/club") + "health = 60;", 1)));
        r.game->placePlayer({0, 0, 0}, side);
        r.game->give("throwable/wingstick", 3);
        r.run(kTick, press(&GameInput::throwItem));
        r.run(2);
        CHECK(r.bandit("guy").dead() && r.logged("hit guy") == 1);
        CHECK(!r.bandit("guy").headBox() || r.logged("hit guy body") == 0);
    }
}

TEST(a_wingstick_keeps_clear_of_what_stands_beside_the_way) {
    Rig r;
    stock(r);
    CHECK(r.start(guy("guy", 300, 0, carries("weapon/club") + "health = 60;", 1)));
    ProjectileDef def;
    CHECK(readProjectile(*r.assets.decls, "wing", def));
    const Vec3 from{0, 0, 60}, goal{300, 0, 60};
    // In the open it begins in a curve to the left; somebody close by far to the side is flown at straight.
    CHECK(wingstickWay(*r.game, def, from, {1, 0, 0}, goal).y > 0.1f);
    const Vec3 close = wingstickWay(*r.game, def, from, normalize(Vec3{1, 1, 0}), {90, 0, 60});
    CHECK(close.y < 0.3f);
}

TEST(a_wingstick_comes_back_from_somebody_at_a_wall) {
    // He stands with his back to it: there is no room for a wide curve behind him.
    int back = 0, n = 0;
    for (const float beside : {-60.0f, -40.0f, -20.0f, 0.0f, 20.0f, 40.0f, 60.0f, 80.0f, 100.0f, 120.0f}) {
        Rig r;
        stock(r);
        CHECK(r.start(guy("guy", 1960, 0, carries("weapon/club") + "health = 60;", -1)));
        r.game->placePlayer({1500, beside, 0}, 0);
        for (int i = 0; i < int(beside + 60) * 2; ++i) r.game->random(0, 1);  // other dice for each
        r.game->give("throwable/wingstick", 3);
        r.run(kTick, press(&GameInput::throwItem));
        r.run(4);
        if (!r.bandit("guy").dead()) continue;
        ++n;
        back += r.game->inventory().count("throwable/wingstick") == 3;
    }
    CHECK(n >= 8 && back >= n * 4 / 10 && back < n);  // some break on him
}

TEST(grenades_bounce_and_go_off) {
    const Vec3 v = lobVelocity({0, 0, 50}, {300, 40, 0}, 1000, 0.8f);
    const Vec3 end = Vec3{0, 0, 50} + v * 0.8f - Vec3{0, 0, 0.5f * 1000 * 0.64f};
    CHECK_NEAR(length(end - Vec3{300, 40, 0}), 0, 0.1);
    Rig r({{{1000, -300, 0}, {1010, 300, 200}}});
    stock(r);
    CHECK(r.start(guy("near", 900, 60, carries("weapon/club") + "health = 60;", 1) + guy("behind", 1100, 0, carries("weapon/club") + "health = 60;", 1)));
    ProjectileDef bomb;
    CHECK(readProjectile(*r.assets.decls, projectileOf(*r.assets.decls, "throwable/bomb"), bomb));
    CHECK(bomb.kind == ProjectileDef::Kind::Grenade && bomb.blast == 120 && bomb.fuse == 2);
    r.game->launch(bomb, r.game->world().player(), {700, 0, 60}, {500, 0, 100});
    r.run(1.9);
    CHECK(r.game->flying().size() == 1 && r.game->flying()[0].position().x < 1000 && r.game->flying()[0].position().z > -1);
    CHECK(!r.bandit("near").dead());
    r.run(0.3);
    CHECK(r.game->flying().empty() && r.logged("explosion") == 1);
    CHECK(r.bandit("near").dead() && !r.bandit("behind").dead());  // the wall is in between
}

// Thrown at whom one looks at it comes down before his feet, near by as well as further off, and does not fly through him.
TEST(a_grenade_comes_down_on_whom_one_looks_at) {
    for (const float away : {250.0f, 400.0f, 500.0f}) {
        Rig r;
        stock(r);
        CHECK(r.start(guy("him", away, 0, carries("weapon/club") + "health = 60;", 1)));
        ProjectileDef bomb;
        CHECK(readProjectile(*r.assets.decls, projectileOf(*r.assets.decls, "throwable/bomb"), bomb));
        CHECK(r.game->give("throwable/bomb") == 1 && r.game->selectThrowable("throwable/bomb"));
        const Vec3 d = r.bandit("him").chest() - r.game->playerEye();
        r.game->placePlayer(r.game->playerFeet(), std::atan2(d.y, d.x));
        r.run(kTick, press(&GameInput::throwItem));
        for (int i = 0; i < 60 && r.game->flying().empty(); ++i) r.run(kTick);
        CHECK(r.game->flying().size() == 1);
        r.run(bomb.fuse - 0.2);
        CHECK(r.game->flying().size() == 1);
        if (!r.game->flying().empty()) CHECK_NEAR(r.game->flying()[0].position().x, away, 130);
    }
}

// It launches its parts in the middle of its own step, which must not move it away from under itself.
TEST(a_grenade_may_fall_apart_into_others) {
    Rig r;
    stock(r);
    CHECK(r.start(""));
    ProjectileDef bomb;
    CHECK(readProjectile(*r.assets.decls, projectileOf(*r.assets.decls, "throwable/bomb"), bomb));
    bomb.child = bomb.name, bomb.children = 6, bomb.name = "a name that is too long to be kept in the string itself";
    for (int i = 0; i < 3; ++i) r.game->launch(bomb, r.game->world().player(), {700.f + 100 * float(i), 0, 60}, {0, 0, 0});
    r.run(2.1);
    CHECK(r.logged("explosion of a name") == 3 && r.game->flying().size() > 6);
    r.run(3);
    CHECK(r.logged("explosion") == 21 && r.game->flying().empty());
}

// 70 ms are not a whole number of steps: what one interval runs over by must not be lost, or he shoots a sixth more slowly.
TEST(automatic_fire_of_others_keeps_to_its_interval) {
    Rig r;
    stock(r);
    r.files["weapon/weapon/hose"] =
        "{ edit = { initialAmmoDecl = \"ammo/drop\"; initialBurstMode = \"BURSTMODE_FULLAUTO\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/drop\"; clipSize = 200; } } firingInterval = 70; maxRange = 3000;"
        " skillSettings = { skillSettings[1] = { minBurstDuration = 5000; maxBurstDuration = 5000; } } } }";
    r.files["ammo/ammo/drop"] = "{ edit = { projectileDecl = \"drop\"; } }";
    r.files["projectile/drop"] = "{ edit = { hitscan = false; maxRange = 3000; notHitscanInfo = { speed = 30; physicsProperties = { noGravity = true; } } } }";
    CHECK(r.start(guy("guy", 700, 0, carries("weapon/hose"))));
    for (int i = 0; i < 600 && r.game->flying().size() < 2; ++i) r.run(kTick);  // he waits a moment after his first
    const size_t before = r.game->flying().size();
    for (int i = 0; i < 120; ++i) r.run(kTick);
    CHECK(before == 2 && r.game->flying().size() >= 29 && r.game->flying().size() <= 31);
}

TEST(clubs_can_be_thrown) {
    Rig r;
    stock(r);
    r.files["aibehavior/thrower"] = "{ edit = { rolePreferenceOrder = { num = 2; item[0] = \"ROLE_THROW\"; item[1] = \"ROLE_CHARGE\"; } minThrowInterval = 1000; maxThrowInterval = 1500; } }";
    r.files["projectile/c"] =
        "{ edit = { damageDecl = \"c\"; hitscan = false; maxRange = 1500; notHitscanInfo = { speed = 800; physicsProperties = { noGravity = true; } } } }";
    // No paths: he stays where he is, a long way off.
    CHECK(r.start(guy("guy", 700, 0, carries("weapon/club") + "aiEditable = { behaviors = { decl = \"thrower\"; } }")));
    const BanditTraits& t = r.bandit("guy").traits();
    CHECK(t.throws && t.charges && t.throwMin == 1 && t.throwMax == 1.5f);
    r.run(6);
    CHECK(r.logged("throw guy") >= 1);
    CHECK(r.logged("Damaged player1 by guy") >= 1);
}

TEST(bandits_use_cover_and_look_out_of_it) {
    // A low wall in front of the place to hide.
    Rig r({{{550, -80, 0}, {570, 80, 62}}});
    stock(r);
    AasCover c;
    c.position = {600, 0, 0}, c.normal = {-1, 0, 0};
    AasCover wrong = c;  // nothing there
    wrong.position = {500, 700, 0};
    floorPaths(r, {c, wrong});
    r.files["aibehavior/hider"] =
        "{ edit = { forwardCoverCaps = { pistolCoverCaps = { crouchCaps = { fireLeanLeft = true; fireLeanRight = true; fireOver = true; } } }"
        " takeCoverBehaviors = { minWaitInCoverTime = { setting = { setting[1] = 800; } } maxWaitInCoverTime = { setting = { setting[1] = 1200; } } } } }";
    r.files["weapon/weapon/pistol"].insert(10, "animPrefix = \"pistol_\"; ");
    r.files["aibehaviorvo/hider"] = "{ edit = { individualActions = { takingCover = { shader = \"down\"; priority = \"AIVOICEPRIORITY_HIGH\"; dontPlayIfGroupDead = false; } } awareness = { enemySighted = { shader = \"there\"; } } } }";
    GameOptions o;
    o.damageToPlayer = 0;
    CHECK(r.start(guy("guy", 750, 200, carries("weapon/pistol") + "health = 60; aiEditable = { behaviors = { decl = \"hider\"; declBehaviorVo = \"hider\"; } }"), o));
    Bandit& b = r.bandit("guy");
    CHECK(b.traits().takesCover && b.traits().low.over && !b.traits().high.left);
    CHECK_NEAR(b.traits().hideMin, 0.8, 1e-4);
    CHECK_NEAR(b.traits().hideMax, 1.2, 1e-4);
    bool hid = false, said = false, called = false;
    for (int i = 0; i < 60 * 25; ++i) {
        r.run(kTick);
        hid |= b.hiding() && std::fabs(b.feet().x - 600) < 40 && std::fabs(b.feet().y) < 40;
        for (const SoundCue& s : r.game->takeSounds()) said |= s.sound == "down", called |= s.sound == "there";
    }
    CHECK(hid);
    CHECK(said);
    CHECK(called);
    CHECK(r.logged("cover guy") >= 1 && r.logged("hides guy low") >= 1);
    CHECK(r.logged("leans guy") + r.logged("blind guy") >= 1);
    CHECK(!r.game->solids().sees(Vec3{600, 0, 40}, r.game->playerEye()));
}

TEST(only_enemies_fight_the_player) {
    Rig r;
    r.files["faction/faction/town"] = "{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_LIKE\"; } } } } }";
    r.files["faction/faction/gang"] = "{ edit = { relationships = { relationships = { num = 1; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_HATE\"; } } } } }";
    CHECK(r.start(guy("friend", 300, 0, carries("weapon/pistol") + "faction = { myFaction = \"faction/town\"; }") +
                  guy("foe", 400, 0, carries("weapon/pistol") + "faction = { myFaction = \"faction/gang\"; }") +
                  guy("bandit", 500, 0, carries("weapon/pistol") + "factionType = \"FACTIONTYPE_BANDIT\"; faction = { myFaction = \"faction/town\"; }")));
    CHECK(r.game->bandits().size() == 3);
    CHECK(r.game->banditAt(r.game->world().find("friend")->id)->friendly() && r.game->banditAt(r.game->world().find("bandit")->id)->friendly());
    CHECK(!r.game->banditAt(r.game->world().find("foe")->id)->friendly() && r.game->banditAt(r.game->world().find("foe")->id));
}

TEST(combat_is_the_same_every_time) {
    std::vector<std::string> logs[2];
    for (int k = 0; k < 2; ++k) {
        Rig r;
        stock(r);
        GameOptions o;
        o.seed = 5;
        CHECK(r.start(guy("a", 500, 100, carries("weapon/pump")) + guy("b", 700, -100, carries("weapon/rifle")), o));
        r.game->give("weapon/pump"), r.game->give("throwable/bomb", 2);
        r.game->selectWeapon("weapon/pump");
        r.run(2);
        r.run(1, press(&GameInput::fire));
        r.run(3, press(&GameInput::throwItem));
        logs[k] = r.log;
    }
    CHECK(logs[0].size() > 5 && logs[0] == logs[1]);
}

TEST(who_dies_in_a_fight_that_locks_him_in_comes_back_inside) {
    for (const bool locked : {true, false}) {
        Rig r;
        r.files["damage/fire"] = "{ edit = { minDamage = 5; maxDamage = 5; } }";
        CHECK(r.start(entity("fire", "idTrigger_Hurt", at(400, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }" + "damageDecl = \"fire\"; triggerOnce = false; wait = 0.1; hide = true;") + entity("burn", "idTarget_Show", target("fire"))));
        floorPaths(r, {}, 45);
        r.game->placePlayer({0, 0, 0}, 0);
        r.run(8.3);  // just now it was a place to come back to
        r.run(3, forward());
        const float x = r.game->playerFeet().x;
        CHECK(x > 500 && x < 1100);
        if (locked) r.game->world().activateByName("burn", kNoEntity);
        r.run(0.2);
        r.game->world().damage(r.game->world().player(), 1e6f, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        CHECK(r.game->playerFeet().x < x - 20);
        CHECK(locked ? r.game->playerFeet().x > 450 : std::fabs(r.game->playerFeet().x) < 5);
        r.run(1);
        CHECK(r.logged("Damaged player1 by fire") == 0);
    }
}

TEST(who_dies_in_the_fire_does_not_wake_up_in_it) {
    for (const bool past : {true, false}) {
        Rig r;
        r.files["damage/fire"] = "{ edit = { minDamage = 1; maxDamage = 1; } }";
        CHECK(r.start(entity("fire", "idTrigger_Hurt", at(400, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }" + "damageDecl = \"fire\"; triggerOnce = false; wait = 0.1; hide = true;") + entity("burn", "idTarget_Show", target("fire"))));
        floorPaths(r, {}, 45);
        r.game->placePlayer({0, 0, 0}, 0);
        r.run(8.3);
        if (past) r.run(3, forward());
        r.game->world().activateByName("burn", kNoEntity);
        r.run(1.2);
        // Into the fire, and he stays there.
        r.game->placePlayer({400, 0, 0}, 0);
        r.run(2.5);
        CHECK(r.logged("Damaged player1 by fire") > 0);
        r.game->world().damage(r.game->world().player(), 1e6f, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        CHECK(past ? r.game->playerFeet().x > 450 : std::fabs(r.game->playerFeet().x) < 5);
        const auto burns = r.logged("Damaged player1 by fire");
        r.run(1);
        CHECK(r.logged("Damaged player1 by fire") == burns);
    }
}

TEST(who_was_sent_after_the_player_sets_out_again) {
    for (const bool sent : {true, false}) {
        Rig r({{{-800, -3000, 0}, {-780, 3000, 300}}});  // nobody sees anybody
        CHECK(r.start(entity("raider", "idAI2", at(-1500, 0, 0) + facing(-1, 0) + "health = 50; hide = true; " + carries("weapon/pistol") +
                                                    (sent ? "aiEditable = { spawnSettings = { initialState = \"AIOVERRIDE_FORCE_AWARENESS_OF_PLAYER\"; } }" : "")) +
                      entity("wave", "idTarget_Show", target("raider"))));
        r.game->world().activateByName("wave", kNoEntity);
        r.run(0.5);
        CHECK(r.bandit("raider").fighting() == sent);
        r.game->world().damage(r.game->world().player(), 1e6f, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        r.run(4);
        CHECK(!r.bandit("raider").fighting());  // time to look about
        r.run(3);
        CHECK(r.bandit("raider").fighting() == sent);
    }
}

TEST(who_comes_alarmed_only_with_his_group_does_not_rouse_it) {
    for (const int kind : {0, 1, 2}) {  // the group is at rest; one of it fights already; one of another group does
        Rig r({{{-800, -3000, 0}, {-780, 3000, 300}}});  // nobody sees anybody
        const std::string aware = "initialState = \"AIOVERRIDE_FORCE_AWARENESS_OF_PLAYER\"; ";
        const auto one = [&](const char* name, int y, const std::string& group, const std::string& how) {
            return entity(name, "idAI2", at(-1500, y, 0) + facing(-1, 0) + "health = 50; hide = true; " + carries("weapon/pistol") + "aiEditable = { groupName = \"" + group + "\"; spawnSettings = { " + how + "} }");
        };
        CHECK(r.start(one("first", 0, kind == 2 ? "h" : "g", aware) + one("next", 200, "g", aware + "onlyIfGroupAlerted = true; ") + entity("wave", "idTarget_Show", target("first")) + entity("wave2", "idTarget_Show", target("next"))));
        if (kind > 0) r.game->world().activateByName("wave", kNoEntity);
        r.run(0.5);
        CHECK(kind == 0 || r.bandit("first").fighting());
        r.game->world().activateByName("wave2", kNoEntity);
        r.run(0.5);
        CHECK(r.bandit("next").fighting() == (kind == 1));
    }
}

// A level lets an enemy in and shuts the gate behind it: once the player is back it must be on his side of it.
TEST(who_came_in_by_a_gate_that_shut_does_not_go_back_behind_it) {
    for (const bool shut : {false, true}) {
        Rig r;
        const auto was = r.assets.shapes;
        r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
            return name == "test/gate" ? makeShape(boxes({{{-10, -2100, 0}, {10, 2100, 200}, 0x1}})) : was(name);
        };
        CHECK(r.start(guy("raider", 1000, 0, "health = 50; " + carries("weapon/pistol")) + entity("gate", "idDynamicEntity", at(800, 0, 0) + "hide = true; clipModelInfo = { clipModelName = \"test/gate\"; }")));
        floorPaths(r, {});
        r.game->placePlayer({-600, 0, 0}, 0);
        const Vec3 in{500, 0, 0};
        r.bandit("raider").errand(*r.game, &in);
        for (int i = 0; i < 100 && r.bandit("raider").feet().x > 600; ++i) r.run(0.1f);
        CHECK(r.bandit("raider").feet().x <= 600);
        r.game->world().setHidden(r.game->world().find("gate")->id, !shut);
        r.run(0.1f);
        r.game->world().damage(r.game->world().player(), 1e6f, kNoEntity);
        r.run(0.1f);
        r.game->respawn();
        const float x = r.bandit("raider").feet().x;
        CHECK(shut ? x > 500 && x < 790 : std::fabs(x - 1000) < 5);
    }
}

// A gate falls shut behind the player for good. Dying in the fight behind it must not lead to the outside.
TEST(the_dead_do_not_stand_up_behind_a_shut_gate) {
    Rig r;
    floorPaths(r, {});
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        if (name == "test/rock") return makeShape(boxes({{{-60, -60, 0}, {60, 60, 220}, 0x1}}));
        return name == "test/gate" ? makeShape(boxes({{{-10, -2100, 0}, {10, 2100, 200}, 0x1}})) : was(name);
    };
    // The quiet place is far from the gate, or right in front of it. He may fall on something that the paths do not know.
    for (const bool up : {false, true}) for (const int place : {300, 32}) for (const bool shut : {false, true}) {
        CHECK(r.start(entity("gate", "idDynamicEntity", at(place, 0, 0) + "hide = true; clipModelInfo = { clipModelName = \"test/gate\"; }") + entity("rock", "idDynamicEntity", at(1000, 0, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/rock\"; }")));
        const int before = r.logged("the way back is shut");
        r.run(5);  // a quiet place
        for (int i = 1; i <= 5; ++i) r.game->placePlayer({150.f * float(i), 0, 1}, 0), r.run(1);
        if (up) r.game->placePlayer({1000, 0, 221}, 0), r.run(2);
        r.game->world().setHidden(r.game->world().find("gate")->id, !shut);
        r.run(0.1);
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        const float x = r.game->playerFeet().x;
        CHECK(shut ? x > float(place) + 20 && x < float(place) + 200 : x < 30);
        r.run(0.1);
        CHECK(r.logged("the way back is shut") - before == int(shut));
    }
}

// It stands askew, so that the box around it is wide: he falls beyond it, but in that box.
TEST(a_gate_that_stands_askew_counts_for_whoever_falls_close_behind_it) {
    Rig r;
    floorPaths(r, {});
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        return name == "test/gate" ? makeShape(boxes({{{-10, -2100, 0}, {10, 2100, 200}, 0x1}})) : was(name);
    };
    for (const bool shut : {false, true}) {
        CHECK(r.start(entity("gate", "idDynamicEntity", at(500, 0, 0) + "spawnOrientation = { mat = { mat[0] = { x = 0.9; y = -0.4358899; } mat[1] = { x = 0.4358899; y = 0.9; } } } hide = true; clipModelInfo = { clipModelName = \"test/gate\"; }")));
        r.game->placePlayer({-600, 0, 1}, 0), r.run(5);  // a quiet place, far from the box
        for (const float x : {-300.f, -150.f, 300.f, 440.f, 570.f, 580.f}) r.game->placePlayer({x, 0, 1}, 0), r.run(1);
        r.game->world().setHidden(r.game->world().find("gate")->id, !shut);
        r.run(0.1);
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        const float x = r.game->playerFeet().x;
        CHECK(shut ? x > 520 : x < -550);
    }
}

// The same if it is a door that shuts, or if the paths do not reach the last quiet place, however long the fight goes on.
TEST(a_door_shut_behind_a_place_without_paths_counts_too) {
    Rig r;
    floorPaths(r, {});
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        if (name == "test/hill") return makeShape(boxes({{{-400, -400, 0}, {400, 400, 220}, 0x1}}));
        return name == "test/gate" ? makeShape(boxes({{{-10, -2100, 0}, {10, 2100, 200}, 0x1}})) : was(name);
    };
    for (const bool door : {false, true}) for (const bool hill : {false, true}) for (const int fight : {5, 90}) for (const bool shut : {false, true}) {
        CHECK(r.start(entity("gate", door ? "idDoor_Parametric" : "idDynamicEntity", at(300, 0, 0) + "hide = true; locked = true; playerUsable = false; clipModelInfo = { clipModelName = \"test/gate\"; }") +
                      entity("hill", "idDynamicEntity", at(-600, 0, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/hill\"; }")));
        const int before = r.logged("the way back is shut");
        const Vec3 quiet = hill ? Vec3{-450, 0, 221} : Vec3{-100, 0, 1};
        r.game->placePlayer({-130, 0, 1}, 0), r.run(5);
        r.game->placePlayer(quiet, 0), r.run(5);
        // He falls a little each time, so that no moment of the fight is a quiet one.
        for (int i = 0; i < fight; ++i) r.game->placePlayer({450.f + 40.f * float(i % 5), 0, 40}, 0), r.run(1);
        r.game->world().setHidden(r.game->world().find("gate")->id, !shut);
        r.run(0.1);
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        const Vec3 f = r.game->playerFeet();
        CHECK(shut ? f.x > 320 : std::fabs(f.x - quiet.x) < 5);
        r.run(0.1);
        CHECK(r.logged("the way back is shut") - before == int(shut));
    }
}

// The paths reach to before the gate, but not to where he falls. Then his own steps tell whether he was through.
TEST(a_gate_shut_across_his_own_steps_counts_where_paths_end) {
    Rig r;
    floorPaths(r, {});
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        if (name == "test/hill") return makeShape(boxes({{{-300, -400, 0}, {300, 400, 220}, 0x1}}));
        return name == "test/gate" ? makeShape(boxes({{{-10, -2100, 0}, {10, 2100, 400}, 0x1}})) : was(name);
    };
    for (const float gate : {300.0f, 100.0f, 1200.0f}) for (const bool shut : {false, true}) {
        // At 300 he has been through it, and at 1200 never; the one at 100 the paths know of themselves.
        CHECK(r.start(entity("gate", "idDynamicEntity", at(gate, 0, 0) + "hide = true; clipModelInfo = { clipModelName = \"test/gate\"; }") +
                      entity("hill", "idDynamicEntity", at(700, 0, 0) + "solid = true; clipModelInfo = { clipModelName = \"test/hill\"; }")));
        r.game->placePlayer({-100, 0, 1}, 0), r.run(5);
        for (const float x : {200.0f, 210.0f}) r.game->placePlayer({x, 0, 40}, 0), r.run(1);
        for (const float x : {600.0f, 640.0f, 680.0f}) r.game->placePlayer({x, 0, 260}, 0), r.run(1);
        r.game->world().setHidden(r.game->world().find("gate")->id, !shut);
        r.run(0.1);
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        const float x = r.game->playerFeet().x;
        CHECK(!shut || gate > 1000 ? std::fabs(x + 100) < 5 : x > gate + 20);
    }
}

// Whoever stands half over the shaft when the lift comes up is on it afterwards, and not in it.
TEST(a_lift_takes_along_who_is_in_its_way) {
    for (const bool pushes : {true, false}) {
        Rig r;
        const auto was = r.assets.shapes;
        r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
            return name == "test/lift" ? makeShape(boxes({{{-60, -60, -60}, {60, 60, 0}, 0x1}})) : was(name);
        };
        CHECK(r.start(entity("lift", "idMover", at(600, 0, -10) + "clipModelInfo = { clipModelName = \"test/lift\"; }" + (pushes ? " noPush = false;" : ""))));
        r.game->placePlayer({535, 0, 1}, 0), r.run(0.5);
        for (int i = 1; i <= 60; ++i) {
            const Entity& lift = *r.game->world().find("lift");
            r.game->world().setTransform(lift.id, {600, 0, -10 + float(i)}, lift.axis);
            r.run(1 / 60.0);
        }
        r.run(0.5);
        CHECK(pushes ? r.game->playerFeet().z > 45 : r.game->playerFeet().z < 45);
    }
}

// Who falls on a lift that goes up is not left below it, for it may be the only way.
TEST(a_lift_takes_the_fallen_along) {
    Rig r;
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        return name == "test/lift" ? makeShape(boxes({{{-60, -60, -10}, {60, 60, 0}, 0x1}})) : was(name);
    };
    CHECK(r.start(entity("lift", "idMover", at(600, 0, 10) + "clipModelInfo = { clipModelName = \"test/lift\"; } noPush = false;")));
    r.game->placePlayer({600, 0, 11}, 0), r.run(15);  // long enough to come back to there
    r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
    for (int i = 1; i <= 90; ++i) {
        const Entity& lift = *r.game->world().find("lift");
        r.game->world().setTransform(lift.id, {600, 0, 10 + 3 * float(i)}, lift.axis);
        r.run(1 / 60.0);
        if (i == 60) CHECK(!r.game->playerAlive() && r.game->playerFeet().z > 160);
    }
    r.run(5);
    CHECK(r.game->playerAlive() && std::fabs(r.game->playerFeet().z - 280) < 4);
}

// The barrier that closes a lift may come up around whoever stands at its edge: he is on the lift then, not in the shaft.
TEST(a_barrier_leaves_one_on_the_lift) {
    Rig r;
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        if (name == "test/lift") return makeShape(boxes({{{-60, -60, -10}, {60, 60, 0}, 0x1}}));
        return name == "test/barrier" ? makeShape(boxes({{{50, -60, 0}, {52, 60, 200}, 0x1}})) : was(name);
    };
    CHECK(r.start(entity("lift", "idMover", at(600, 0, 400) + "clipModelInfo = { clipModelName = \"test/lift\"; }") +
                  entity("barrier", "idMover", at(600, 0, 400) + "clipModelInfo = { clipModelName = \"test/barrier\"; } flags = { hide = true; }")));
    r.game->placePlayer({655, 0, 401}, 0), r.run(0.5);
    CHECK(std::fabs(r.game->playerFeet().z - 400) < 3);
    r.game->world().setHidden(r.game->world().find("barrier")->id, false);
    r.run(1);
    CHECK(std::fabs(r.game->playerFeet().z - 400) < 3 && r.game->playerFeet().x < 640);
}

// A gate with a rim at its foot takes him along who stands on that with the edge of a boot, into the frame. He is still on his side then.
TEST(a_gate_leaves_one_on_his_side) {
    Rig r;
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        if (name == "test/gate") return makeShape(boxes({{{0, -100, 0}, {4, 100, 107}, 0x1}, {{-2, 34, 0}, {0, 100, 2.5f}, 0x1}, {{4, -100, 0}, {14, 100, 2}, 0x1}}));
        return name == "test/frame" ? makeShape(boxes({{{-30, 0, 0}, {-3, 20, 107}, 0x1}})) : was(name);
    };
    CHECK(r.start(entity("gate", "idMover", at(600, 0, 0) + "clipModelInfo = { clipModelName = \"test/gate\"; }") +
                  entity("frame", "idStaticEntity", at(600, 60, 0) + "clipModelInfo = { clipModelName = \"test/frame\"; }")));
    r.game->placePlayer({584, 30, 1}, 0), r.run(0.5);
    Entity* gate = r.game->world().find("gate");
    MoverLogic* m = moverOf(gate);
    m->setTimes(2, 0.5f, 0.5f), m->moveTo(r.game->world(), *gate, {600, 40, 0});
    r.run(2.5);
    CHECK(r.game->playerFeet().x < 600);
}

// Nor does he end in the wall of the shaft who stands over the edge of the lift as it goes down.
TEST(a_shaft_leaves_one_on_the_lift) {
    Rig r;
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        if (name == "test/lift") return makeShape(boxes({{{-60, -60, -10}, {60, 60, 0}, 0x1}}));
        return name == "test/shaft" ? makeShape(boxes({{{62, -100, -300}, {200, 100, 0}, 0x1}})) : was(name);
    };
    CHECK(r.start(entity("lift", "idMover", at(600, 0, 400) + "clipModelInfo = { clipModelName = \"test/lift\"; }") +
                  entity("shaft", "idStaticEntity", at(600, 0, 400) + "clipModelInfo = { clipModelName = \"test/shaft\"; }")));
    r.game->placePlayer({655, 0, 401}, 0), r.run(0.5);
    Entity* lift = r.game->world().find("lift");
    MoverLogic* m = moverOf(lift);
    m->setTimes(2, 0.5f, 0.5f), m->moveTo(r.game->world(), *lift, {600, 0, 200});
    r.run(2.5);
    CHECK(std::fabs(r.game->playerFeet().z - 200) < 5 && r.game->playerFeet().x < 652);
}

// Down over a rail to the bottom of the level: whoever walks about there for a while is put back up, unless a door leads on.
TEST(nobody_stays_at_the_bottom_of_a_shaft) {
    for (const bool door : {false, true}) {
        Rig r;
        r.assets.solids.build(boxes({{{-5000, -5000, -720}, {5000, 5000, -700}}, {{-300, -300, -20}, {0, 300, 0}}, {{-820, -820, -700}, {-800, 820, 300}}, {{800, -820, -700}, {820, 820, 300}}, {{-820, -820, -700}, {820, -800, 300}}, {{door ? -700.f : -820, 800, -700}, {820, 820, 300}}}));
        CHECK(r.start(entity("start", "idPlayerStart", at(-150, 0, 1))));
        r.game->placePlayer({-150, 0, 1}, 0);
        r.run(6);
        r.run(2.5, forward());
        CHECK(r.game->playerFeet().z < -600);
        for (int n = 0; n < 16; ++n) {
            GameInput in = forward();
            in.yaw = 2;
            r.run(1.2, in);
        }
        r.run(12);
        CHECK(r.logged("nothing leads out of that hall") == int(!door) && (r.game->playerFeet().z > -50) == !door);
    }
}

// Nor does a gap in the wall help over a roof that is a little higher than he jumps.
TEST(what_nobody_can_climb_to_leads_out_of_no_hall) {
    for (const float high : {72.f, 40.f}) {
        Rig r;
        r.assets.solids.build(boxes({{{-2000, -5000, -120}, {5000, 5000, -100}}, {{500, -300, 580}, {800, 300, 600}}, {{0, -820, -100}, {20, 820, 1000}}, {{1620, -600, -100}, {1640, 820, 1000}}, {{0, -820, -100}, {1640, -800, 1000}}, {{0, 800, -100}, {1640, 820, 1000}},
                                     {{1100, -800, -100}, {1620, 800, high - 100}}}));
        r.assets.nav = floorTo(-900, 300);  // of another hall, as low as this one
        CHECK(r.start(entity("start", "idPlayerStart", at(650, 0, 601))));
        r.game->placePlayer({650, 0, 601}, 0);
        r.run(6);
        r.run(2.5, forward());
        CHECK(r.game->playerFeet().z < 0);
        for (int n = 0; n < 16; ++n) {
            GameInput in = forward();
            in.yaw = 2;
            r.run(1.2, in);
        }
        r.run(90);  // it is looked at twice, a little at each step
        CHECK(r.logged("nothing leads out of that hall") == int(high > 64) && (r.game->playerFeet().z > 550) == (high > 64));
    }
}

// Nor does he go back to the start of the level from there who fell off something just too high to climb: he was on that before.
TEST(out_of_a_shaft_to_where_he_was_even_if_that_is_not_far_up) {
    Rig r;
    r.assets.solids.build(boxes({{{-1000, -1000, -140}, {3000, 1000, -120}}, {{-300, -300, -120}, {200, 300, 0}}, {{1600, -300, -120}, {2000, 300, 0}}, {{-820, -820, -120}, {-800, 820, 500}},
                                 {{2200, -820, -120}, {2220, 820, 500}}, {{-820, -820, -120}, {2220, -800, 500}}, {{-820, 800, -120}, {2220, 820, 500}}}));
    CHECK(r.start(""));
    r.game->placePlayer({1800, 0, 1}, 0);
    r.run(3);
    r.game->placePlayer({700, 0, -119}, 0);
    for (int n = 0; n < 80; ++n) {
        GameInput in = forward();
        in.yaw = 2;
        r.run(1, in);
    }
    r.run(12);
    CHECK(r.logged("nothing leads out of that hall") == 1);
    CHECK(r.game->playerFeet().z > -20 && r.game->playerFeet().x > 1500);
}

// The lift that brought him up has crashed since: whoever falls before he was safe up there does not wake up on it below.
TEST(who_falls_after_a_ride_does_not_go_down_with_the_lift) {
    for (const bool goes : {true, false}) {
        Rig r;
        const auto was = r.assets.shapes;
        r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/lift" ? makeShape(boxes({{{-60, -60, -10}, {60, 60, 0}, 0x1}})) : was(name); };
        r.assets.solids.build(boxes({{{-900, -900, -20}, {900, 900, 0}}, {{-600, -300, 580}, {-60, 300, 600}}}));
        CHECK(r.start(entity("start", "idPlayerStart", at(-300, 0, 1)) + entity("lift", "idMover", at(0, 0, 10) + "clipModelInfo = { clipModelName = \"test/lift\"; }")));
        r.game->placePlayer({0, 0, 11}, kPi), r.run(0.5);
        Entity* lift = r.game->world().find("lift");
        MoverLogic* m = moverOf(lift);
        m->setTimes(3, 0.5f, 0.5f), m->moveTo(r.game->world(), *lift, {0, 0, 600});
        r.run(3.2);
        CHECK(r.game->playerFeet().z > 595);
        r.run(0.8, forward());
        CHECK(r.game->playerFeet().x < -80 && r.game->playerFeet().z > 595);
        if (goes) m->setTimes(0.5f, 0.1f, 0.1f), m->moveTo(r.game->world(), *lift, {0, 0, 10});
        r.run(0.7);
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(0.2);
        CHECK(!r.game->playerAlive());
        r.game->respawn();
        r.run(0.5);
        CHECK(r.game->playerAlive() && r.game->playerFeet().z > 595 && r.logged("the lift has gone down since") == int(goes));
    }
}

// A place from which one only falls out of the level is not kept for ever.
TEST(nobody_falls_for_ever) {
    Rig r;
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/lift" ? makeShape(boxes({{{-60, -60, -60}, {60, 60, 0}, 0x1}})) : was(name); };
    CHECK(r.start(entity("raft", "idMover", at(200000, 0, 0) + "clipModelInfo = { clipModelName = \"test/lift\"; }")));
    r.run(1);
    r.game->placePlayer({200000, 0, 1}, 0), r.run(5);
    CHECK(std::fabs(r.game->playerFeet().z) < 5);
    r.game->world().setHidden(r.game->world().find("raft")->id, true);
    bool back = false;
    for (int i = 0; i < 1; ++i) {  // at once, as there is no floor any more
        for (int k = 0; k < 20 && r.game->phase() != Game::Phase::Dead; ++k) r.run(1);
        r.game->respawn();
        r.run(0.5);
        back = std::fabs(r.game->playerFeet().x) < 1000;
    }
    CHECK(back && r.logged("nowhere to stand") == 1);
}

// Who steps down himself, beside an abyss, is not sent far back for that at once.
TEST(a_careless_step_does_not_cost_the_way) {
    Rig r;
    r.files["damage/doom"] = "{ edit = { maxDamage = 500; } }";
    CHECK(r.start(entity("doom", "idTrigger_Hurt", at(1100, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } damageDecl = \"doom\"; triggerOnce = false; wait = 0.1;")));
    r.run(1);
    r.game->placePlayer({-600, 0, 1}, 0), r.run(8);
    r.game->placePlayer({800, 0, 1}, 0), r.run(8);
    int fell = 0;
    const auto step = [&] {
        GameInput in;
        in.forward = 1;
        for (int k = 0; k < 80 && r.game->phase() != Game::Phase::Dead; ++k) r.run(0.1, in);
        if (r.game->phase() == Game::Phase::Dead) ++fell;
        r.game->respawn();
        return r.game->playerFeet().x;
    };
    CHECK(step() > 700 && step() > 700 && fell == 2);
    CHECK(std::fabs(step() + 600) < 50);  // but not for ever: then to where he was before
}

// A ledge from which there is only the way down, with a floor far below: not for ever either.
TEST(a_ledge_above_a_deep_floor_is_left) {
    Rig r;
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/lift" ? makeShape(boxes({{{-60, -60, -60}, {60, 60, 0}, 0x1}})) : was(name); };
    CHECK(r.start(entity("ledge", "idMover", at(0, 0, 4000) + "clipModelInfo = { clipModelName = \"test/lift\"; }")));
    r.run(1);
    r.game->placePlayer({-600, 0, 1}, 0), r.run(8);
    r.game->placePlayer({0, 0, 4001}, 0), r.run(8);
    int fell = 0;
    const auto step = [&] {
        GameInput in;
        in.forward = 1;
        for (int k = 0; k < 80 && r.game->phase() != Game::Phase::Dead; ++k) r.run(0.1, in);
        if (r.game->phase() == Game::Phase::Dead) ++fell;
        r.game->respawn();
        return r.game->playerFeet();
    };
    CHECK(step().z > 3900 && step().z > 3900 && fell == 2);
    const Vec3 last = step();
    CHECK(fell == 3 && last.z < 50 && std::fabs(last.x + 600) < 50);
}

// Who begins beside a fire, as after loading, and goes into it time and again: back to a start of the level only if something leads on from there.
TEST(a_start_that_is_shut_off_is_no_way_back) {
    for (const bool shut : {false, true}) {
        Rig r;
        r.files["damage/doom"] = "{ edit = { maxDamage = 500; } }";
        r.assets.nav = floorTo(1000);
        const auto was = r.assets.shapes;
        r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/gate" ? makeShape(boxes({{{-20, -600, 0}, {20, 600, 200}, 0x1}})) : was(name); };
        CHECK(r.start(entity("here", "idPlayerStart", at(0, 0, 1)) + entity("begin", "idPlayerStart", at(-800, 0, 1)) + (shut ? entity("gate", "idMover", at(-400, 0, 0) + "clipModelInfo = { clipModelName = \"test/gate\"; }") : "") +
                      entity("doom", "idTrigger_Hurt", at(300, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } damageDecl = \"doom\"; triggerOnce = false; wait = 0.1;")));
        r.run(1);
        CHECK(std::fabs(r.game->playerFeet().x) < 5);
        for (int i = 0; i < 4 && r.game->playerFeet().x > -100; ++i) {
            GameInput in;
            in.forward = 1;
            for (int k = 0; k < 80 && r.game->phase() != Game::Phase::Dead; ++k) r.run(0.1, in);
            CHECK(r.game->phase() == Game::Phase::Dead);
            r.game->respawn();
        }
        CHECK(std::fabs(r.game->playerFeet().x + (shut ? 0 : 800)) < 50);
    }
}

// The same with the places where he has been: a door that has locked behind him keeps him from ever getting here again.
TEST(who_falls_again_and_again_does_not_wake_up_before_a_locked_door) {
    for (const bool locked : {false, true}) {
        Rig r;
        r.assets.nav = floorTo(100);  // beyond that no path says how he got to where he falls
        const auto was = r.assets.shapes;
        r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/gate" ? makeShape(boxes({{{-20, -3000, 0}, {20, 3000, 200}, 0x1}})) : was(name); };
        CHECK(r.start(entity("door", "idDoor_Parametric", at(-400, 0, 0) + (locked ? "locked = true; " : "") + "clipModelInfo = { clipModelName = \"test/gate\"; }") + entity("flame", "idInfo", at(300, 0, 0))));
        r.game->placePlayer({-800, 0, 1}, 0), r.run(8);
        r.game->placePlayer({0, 0, 1}, 0), r.run(8);
        const auto burn = [&] {
            r.game->world().damage(r.game->world().player(), 1e6f, r.game->world().find("flame")->id);
            r.run(0.1);
            CHECK(r.game->phase() == Game::Phase::Dead);
            r.game->respawn();
        };
        burn();
        for (int i = 0; i < 3 && r.game->playerFeet().x > -300; ++i) {
            CHECK(std::fabs(r.game->playerFeet().x) < 50);
            GameInput in;
            in.forward = 1;
            for (int k = 0; k < 30 && r.game->playerFeet().x < 250; ++k) r.run(0.1, in);
            r.run(7.5);
            burn();
        }
        CHECK(std::fabs(r.game->playerFeet().x + (locked ? 0 : 800)) < 50);
        CHECK((r.logged("all before it is locked") > 0) == locked);
    }
}

// Nor one in the middle of something that kills at once; but a fight that goes on there is no reason to leave it.
TEST(a_place_that_kills_is_left) {
    Rig r;
    r.files["damage/doom"] = "{ edit = { maxDamage = 500; } }";
    CHECK(r.start(entity("doom", "idTrigger_Hurt", at(800, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } damageDecl = \"doom\"; triggerOnce = false; wait = 0.1; hide = true;") + entity("rise", "idTarget_Show", target("doom"))));
    r.run(1);
    r.game->placePlayer({800, 0, 1}, 0), r.run(5);
    r.game->world().activateByName("rise", kNoEntity);
    for (int i = 0; i < 3; ++i) {
        for (int k = 0; k < 12 && r.game->phase() != Game::Phase::Dead; ++k) r.run(1);
        if (r.game->phase() != Game::Phase::Dead) break;
        r.game->respawn();
    }
    CHECK(r.game->phase() == Game::Phase::Playing && std::fabs(r.game->playerFeet().x - 800) > 100);
}

// Whoever falls once finds everybody well again. Who falls again soon after has not hurt them for nothing.
TEST(wounds_last_when_one_falls_again_in_the_same_fight) {
    Rig r;
    CHECK(r.start(entity("tough", "idAI2", at(1500, 0, 0) + facing(1, 0) + "health = 200;")));
    r.run(1);
    const auto health = [&] { return r.game->world().find("tough")->actor->health; };
    const auto fall = [&] {
        r.game->world().damage(r.game->world().find("tough")->id, 60, r.game->world().player());
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(1);
        r.game->respawn();
        r.run(1);
    };
    fall();
    CHECK(health() == 200);
    fall();
    CHECK(health() == 140);
    fall();
    CHECK(health() == 80);
    r.run(70);
    fall();
    CHECK(health() == 200);
}

// Who was last at peace on a lift that has sides wakes up on it, wherever he was before.
TEST(the_sides_of_a_lift_are_no_shut_gate) {
    Rig r;
    floorPaths(r, {});
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        return name == "test/lift" ? makeShape(boxes({{{-60, -60, -10}, {60, 60, 0}, 0x1}, {{-60, -60, 0}, {-55, 60, 90}, 0x1}, {{-60, -60, 0}, {60, -55, 90}, 0x1}})) : was(name);
    };
    CHECK(r.start(entity("lift", "idMover", at(600, 0, 1) + "clipModelInfo = { clipModelName = \"test/lift\"; }")));
    r.run(5);
    r.game->placePlayer({300, 0, 1}, 0), r.run(2);
    r.game->placePlayer({600, 0, 3}, 0), r.run(5);
    r.game->placePlayer({900, 0, 1}, 0), r.run(2);
    r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
    r.run(0.1);
    r.game->respawn();
    CHECK(std::fabs(r.game->playerFeet().x - 600) < 30);
    r.run(0.1);
    CHECK(!r.logged("the way back is shut"));
}

// Hours of play must not change how anything goes. The hours are whole rounds of what sways, see Game::waveSeconds().
TEST(a_fight_after_forty_hours_goes_like_one_at_the_start) {
    const auto fight = [](uint32_t clock) {
        Rig r;
        GameOptions o;
        o.clock = clock;
        CHECK(r.start(entity("guy", "idAI2", at(900, 100, 0) + facing(-1, 0) + carries("weapon/pistol")) + entity("other", "idAI2", at(1100, -200, 0) + facing(-1, 0) + carries("weapon/pistol")), o));
        GameInput in;
        in.forward = 0.4f, in.yaw = 0.002f, in.fire = true;
        std::vector<float> all;
        for (int i = 0; i < 12 * 60; ++i) {
            in.fire = i % 40 < 20, in.reload = i % 200 == 199;
            r.game->step(in);
            for (const Entity& e : r.game->world().entities())
                if (e.actor) all.insert(all.end(), {e.origin.x, e.origin.y, e.origin.z, e.actor->health});
        }
        CHECK(std::fabs(r.game->seconds() - double(clock) - 12) < 1e-6 && r.game->waveSeconds() < 13);
        const std::vector<std::string> log = r.game->takeLog();
        CHECK(std::any_of(log.begin(), log.end(), [](const std::string& l) { return l.find("Died player1") != l.npos; }));  // it was one
        return all;
    };
    const std::vector<float> fresh = fight(0);
    CHECK(fight(5 * 7100) == fresh);
    CHECK(fight(20 * 7100) == fresh);
}
