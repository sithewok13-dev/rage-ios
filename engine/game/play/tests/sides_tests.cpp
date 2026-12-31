// Tests of fights in the game: sides that fight each other, armour, shields and arrivals. Everything here is made up.
#include <set>

#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

std::string guy(const std::string& name, int x, int y, const std::string& more, int fx = -1, int fy = 0) {
    return entity(name, "idAI2", at(x, y, 0) + facing(fx, fy) + more);
}

// Town likes the player and hates the gang, and the other way round.
void factions(Rig& r) {
    const auto two = [](const char* player, const char* other, const char* what) {
        return std::string("{ edit = { relationships = { relationships = { num = 2; item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_") + player +
               "\"; } item[1] = { otherFaction = \"" + other + "\"; attitude = \"ATTITUDE_" + what + "\"; } } } } }";
    };
    r.files["faction/faction/town"] = two("LIKE", "faction/gang", "HATE");
    r.files["faction/faction/gang"] = two("HATE", "faction/town", "HATE");
}

const std::string kTown = "faction = { myFaction = \"faction/town\"; }", kGang = "faction = { myFaction = \"faction/gang\"; }";

std::string aims(const std::vector<std::string>& names) {
    std::string s = "targets = { num = " + std::to_string(names.size()) + ";";
    for (size_t i = 0; i < names.size(); ++i) s += " item[" + std::to_string(i) + "] = \"" + names[i] + "\";";
    return s + " }";
}

GameOptions unhurt() {
    GameOptions o;
    o.damageToPlayer = 0.01f;
    return o;
}

}  // namespace

TEST(sides_fight_each_other_without_the_player) {
    Rig r({{{-600, -900, 0}, {-560, 900, 300}}});
    factions(r);
    // The player is behind a wall and has no part in it.
    CHECK(r.start(guy("ann", -1500, 0, carries("weapon/pistol") + kTown + "health = 400; maxHealth = 400;", 1) +
                  guy("bob", -1100, 0, carries("weapon/pistol") + kGang + "health = 50;", -1) +
                  guy("cid", -1100, 500, carries("weapon/pistol") + kGang + "health = 50;", 1)));
    CHECK(r.game->mixed());
    CHECK(r.game->hostile(r.game->world().find("ann")->id, r.game->world().find("bob")->id));
    r.run(2.5);
    CHECK(r.bandit("ann").fighting() && r.bandit("bob").fighting());
    // One looks away; the other tells.
    CHECK(r.bandit("cid").fighting());
    CHECK(r.game->world().find("ann")->actor->enemy != kNoEntity && r.game->world().find("ann")->actor->enemy != r.game->world().player());
    r.run(40);
    CHECK(r.bandit("bob").dead() && r.bandit("cid").dead() && !r.bandit("ann").dead());
    CHECK(r.logged("Damaged player1") == 0);
    r.run(20);
    CHECK(!r.bandit("ann").fighting());
}

TEST(nothing_of_the_players_hurts_a_friend) {
    Rig r;
    factions(r);
    CHECK(r.start(guy("ann", 300, 0, carries("weapon/pistol") + kTown + "health = 40;")));
    r.game->give("weapon/pistol"), r.game->give("ammo/a", 50);
    for (int i = 0; i < 6; ++i) r.shoot(r.bandit("ann").chest());
    CHECK(!r.bandit("ann").dead() && r.logged("Damaged ann") == 0);
    CHECK(!r.bandit("ann").fighting());
}

TEST(who_changes_sides_is_an_enemy_and_may_be_a_friend_again) {
    Rig r;
    factions(r);
    CHECK(r.start(guy("ann", 300, 0, carries("weapon/pistol") + kTown + "health = 400; maxHealth = 400;"), unhurt()));
    r.game->give("weapon/pistol"), r.game->give("ammo/a", 50);
    r.run(2);
    CHECK(r.bandit("ann").friendly() && !r.bandit("ann").fighting());
    Side side;
    side.faction = "faction/gang";
    r.game->sides().swap(r.game->world().find("ann")->id, side);
    r.run(3);
    CHECK(!r.bandit("ann").friendly() && r.bandit("ann").fighting());
    for (int i = 0; i < 3; ++i) r.shoot(r.bandit("ann").chest());
    CHECK(r.logged("Damaged ann by player1") > 0);
    side.faction = "faction/town";
    r.game->sides().swap(r.game->world().find("ann")->id, side);
    r.run(20);
    CHECK(r.bandit("ann").friendly() && !r.bandit("ann").fighting());
}

TEST(a_change_of_sides_is_kept) {
    Rig r;
    factions(r);
    CHECK(r.start(guy("ann", 300, 0, carries("weapon/pistol") + kTown) + guy("bob", 500, 0, carries("weapon/pistol") + kTown)));
    CHECK(!r.game->mixed());
    Side gang;
    gang.faction = "faction/gang";
    Allegiance& sides = r.game->sides();
    const EntityId ann = r.game->world().find("ann")->id, bob = r.game->world().find("bob")->id;
    sides.swap(ann, gang);
    CHECK(r.game->hostile(ann, bob));
    StateIo io;
    sides.state(io);
    Allegiance other(*r.assets.decls);
    StateIo back(io.bytes());
    other.state(back);
    CHECK(!back.failed() && back.left() == 0);
    CHECK(other.hostile(r.game->world(), ann, bob));
}

TEST(an_order_holds_a_group_at_its_place) {
    // The level says where they are to defend, and later that they are to fall back.
    Rig r;
    factions(r);
    const auto hint = [](const char* name, int x, int y) {
        return entity(name, "idAICombatHint", at(x, y, 0) + "combatHintType = \"COMBAT_HINT_DEFENSE_POINT\"; primitive = { radius = 100; }");
    };
    const std::string group = "aiEditable = { groupName = \"gate\"; } health = 900; ";
    CHECK(r.start(guy("bob", 600, 0, carries("weapon/pistol") + kGang + group) + guy("cid", 600, 100, carries("weapon/pistol") + kGang + group) +
                      entity("orders", "idEncounterGroupMgr",
                             "groups = { num = 1; item[0] = { groupName = \"gate\"; maxSimultaneousFirers = 1; combatStages = { num = 2;"
                             " item[0] = { name = \"front\"; hintGroup = \"front_hints\"; rolePriorityList = { num = 1; item[0] = \"ROLE_DEFEND\"; } }"
                             " item[1] = { name = \"back\"; stageType = \"COMBAT_STAGE_FALLBACK\"; hintGroup = \"back_hints\"; rolePriorityList = { num = 1; item[0] = \"ROLE_DEFEND\"; } } } } }") +
                      entity("front_hints", "idAIHintGroup", aims({"h1", "h2"})) + entity("back_hints", "idAIHintGroup", aims({"h3", "h4"})) + hint("h1", 500, -350) +
                      hint("h2", 500, 350) + hint("h3", 1000, -350) + hint("h4", 1000, 350) +
                      entity("fall_back", "idTarget_SetGroupCombatStage", "groupName = \"gate\"; combatStage = \"back\";"),
                  unhurt()));
    CHECK(r.game->orders("gate") && r.game->orders("gate")->hints.size() == 2);
    r.run(12);
    const auto off = [&](const char* who, Vec3 where) { return length(r.bandit(who).feet() - where); };
    CHECK(r.bandit("bob").fighting() && r.bandit("cid").fighting());
    // Each has one for itself.
    CHECK(std::min(off("bob", {500, -350, 0}), off("bob", {500, 350, 0})) < 250 && std::min(off("cid", {500, -350, 0}), off("cid", {500, 350, 0})) < 250);
    CHECK(length(r.bandit("bob").feet() - r.bandit("cid").feet()) > 350);
    CHECK(r.logged("Damaged player1") > 0);
    r.game->world().activate(r.game->world().find("fall_back")->id, r.game->world().player());
    r.run(4);
    CHECK(r.bandit("bob").feet().x > 850 && r.bandit("cid").feet().x > 850);
}

TEST(a_place_for_one_class_is_taken_by_those_who_wear_it) {
    // Bob starts beside a place of his class, which is no reason to stay when the next stage has another for him.
    Rig r;
    factions(r);
    const auto hint = [](const char* name, int x, int y, const char* of) {
        return entity(name, "idAICombatHint", at(x, y, 0) + "combatHintType = \"COMBAT_HINT_DEFENSE_POINT\"; primitive = { radius = 100; } hintClass = \"" + of + "\";");
    };
    const auto man = [](const char* name, int y, const char* of) {
        return guy(name, 600, y, carries("weapon/pistol") + kGang + "aiEditable = { groupName = \"gate\"; behaviors = { combatHintClass = \"" + of + "\"; } } health = 900; ");
    };
    CHECK(r.start(man("bob", 300, "CLASS_B") + man("cid", -300, "CLASS_A") +
                      entity("orders", "idEncounterGroupMgr",
                             "groups = { num = 1; item[0] = { groupName = \"gate\"; combatStages = { num = 2;"
                             " item[0] = { name = \"front\"; hintGroup = \"front_hints\"; rolePriorityList = { num = 1; item[0] = \"ROLE_DEFEND\"; } }"
                             " item[1] = { name = \"back\"; stageType = \"COMBAT_STAGE_FALLBACK\"; hintGroup = \"back_hints\"; rolePriorityList = { num = 1; item[0] = \"ROLE_DEFEND\"; } } } } }") +
                      entity("front_hints", "idAIHintGroup", aims({"h1", "h2"})) + entity("back_hints", "idAIHintGroup", aims({"h3", "h4"})) + hint("h1", 600, 350, "CLASS_B") +
                      hint("h2", 600, -350, "CLASS_A") + hint("h3", 1000, 350, "CLASS_A") + hint("h4", 1000, -350, "CLASS_B") +
                      entity("fall_back", "idTarget_SetGroupCombatStage", "groupName = \"gate\"; combatStage = \"back\";"),
                  unhurt()));
    r.run(8);
    const auto off = [&](const char* who, Vec3 where) { return length(r.bandit(who).feet() - where); };
    CHECK(r.bandit("bob").fighting() && off("bob", {600, 350, 0}) < 250 && off("cid", {600, -350, 0}) < 250);
    r.game->world().activate(r.game->world().find("fall_back")->id, r.game->world().player());
    r.run(7);
    CHECK(off("bob", {1000, -350, 0}) < 250 && off("cid", {1000, 350, 0}) < 250);
}

TEST(no_more_than_three_fire_at_the_player_unless_the_level_wants_it) {
    for (const bool all : {false, true}) {
        Rig r;
        factions(r);
        std::string crowd;
        for (int i = 0; i < 8; ++i) crowd += guy("g" + std::to_string(i), 500, 90 * i - 315, carries("weapon/rifle") + kGang + "aiEditable = { groupName = \"gate\"; } health = 900; ");
        if (all) crowd += entity("orders", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"gate\"; combatStages = { num = 1; item[0] = { name = \"front\"; stageType = \"COMBAT_STAGE_NO_GOODWILL\"; } } } }");
        CHECK(r.start(crowd, unhurt()));
        int most = 0;
        std::set<EntityId> who;
        for (int i = 0; i < 1200; ++i) {
            r.run(1 / 60.0);
            int n = 0;
            for (const auto& b : r.game->bandits())
                if (b->firing()) ++n, who.insert(b->entity());
            most = std::max(most, n);
        }
        CHECK(all ? most > 3 : most == 3);
        CHECK(who.size() > 5);  // they take turns
    }
}

TEST(a_spot_to_fire_at) {
    Rig r({{{-600, -900, 0}, {-560, 900, 300}}});  // the player is behind a wall
    factions(r);
    const auto crew = [](int stages) {
        return entity("orders", "idEncounterGroupMgr",
                      "groups = { num = 1; item[0] = { groupName = \"gate\"; combatStages = { num = " + std::to_string(stages) +
                          "; item[0] = { name = \"front\"; fakeEnemy = \"dummy\"; } item[1] = { name = \"back\"; } } } }");
    };
    CHECK(r.start(guy("bob", -1500, 0, carries("weapon/pistol") + kGang + "aiEditable = { groupName = \"gate\"; }", 1) + crew(2) +
                  entity("dummy", "idTarget_FakeEnemy", at(-1100, 0, 60)) + entity("enough", "idTarget_SetGroupCombatStage", "groupName = \"gate\"; combatStage = \"back\";")));
    r.run(6);
    Bandit& bob = r.bandit("bob");
    CHECK(bob.fighting());
    int bangs = 0;
    for (const SoundCue& s : r.game->takeSounds()) bangs += s.sound == "bang";
    CHECK(bangs >= 3);
    CHECK(r.game->world().find("bob")->actor->enemy == kNoEntity && r.logged("Damaged") == 0);
    r.game->world().activate(r.game->world().find("enough")->id, r.game->world().player());
    r.run(25);
    CHECK(!bob.fighting());
    r.game->takeSounds();
    r.run(5);
    for (const SoundCue& s : r.game->takeSounds()) CHECK(s.sound != "bang");
}
