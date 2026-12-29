// Armour that wears down and falls off, and shields.
#include "engine/game/play/armour.h"
#include "tests/check.h"

using namespace rage;
using namespace rage::game;

namespace {

Field fields(const std::string& text) {
    Decl d;
    std::string error;
    CHECK(d.parse(text, error));
    return fieldsFrom(&d.root());
}

const char* kArmoured =
    "actorEditable = { damageGroups = { num = 4; item[0] = { groupName = \"Head\"; damageScale = 2; locationArmor = 35; armoredDamageScale = 0.15; spawnEntity = \"prop/helmet\";"
    " tagName = \"fx_head\"; hideMeshes = { num = 2; item[0] = \"Armor_Head\"; item[1] = \"armor_head_light\"; } }"
    " item[1] = { groupName = \"torso\"; locationArmor = 50; armoredDamageScale = 0.1; hideMeshes = { num = 1; item[0] = \"armor_chest\"; } }"
    " item[2] = { groupName = \"left_leg\"; damageScale = 0.5; }"
    " item[3] = { groupName = \"rock\"; damageScale = 0; locationArmor = 10000; armoredDamageScale = 0; } } }";

}  // namespace

TEST(armour_wears_down) {
    Armour a;
    a.read(fields(kArmoured));
    CHECK(a.pieces() == 3 && !a.bare("armor_head") && a.zones().size() == 4);
    Armour::Blow b = a.hit("head", 20);
    CHECK_NEAR(b.damage, 3, 1e-4);
    CHECK(b.stopped && !b.broke && !a.bare("armor_head"));
    const uint32_t version = a.version();
    b = a.hit("head", 20);
    CHECK_NEAR(b.damage, 3, 1e-4);
    CHECK(b.broke && b.broke->piece == "prop/helmet" && b.broke->tag == "fx_head" && a.version() != version);
    CHECK(a.bare("ARMOR_HEAD") && a.bare("armor_head_light") && !a.bare("armor_chest") && !a.bare("skin"));
    b = a.hit("head", 20);
    CHECK_NEAR(b.damage, 40, 1e-4);
    CHECK(!b.stopped && !b.broke);
    CHECK_NEAR(a.hit("left_leg", 20).damage, 10, 1e-4);
    CHECK_NEAR(a.hit("", 20).damage, 20, 1e-4);
    CHECK(a.pieces() == 2 && a.hit("rock", 500).damage == 0);
    CHECK(a.hit("torso", -5).damage == 0 && a.hit("torso", NAN).damage == 0);
}

TEST(rounds_made_for_armour_are_twice_as_good_at_it) {
    Armour a, b;
    a.read(fields(kArmoured)), b.read(fields(kArmoured));
    CHECK_NEAR(a.hit("head", 10, 2).damage, 3, 1e-4);  // twice as much gets through
    CHECK(b.hit("head", 20).broke == nullptr && a.hit("head", 10, 2).broke != nullptr);  // and it takes twice as much off
    CHECK_NEAR(a.hit("head", 10, 2).damage, 20, 1e-4);  // no better than others at skin
    CHECK_NEAR(a.hit("left_leg", 20, 2).damage, 10, 1e-4);
    CHECK(a.hit("rock", 500, 2).damage == 0);
    std::vector<const Armour::Zone*> broken;
    CHECK_NEAR(b.blast(10, broken, 2).damage, 7.5, 1e-4);
}

TEST(armour_blast) {
    Armour a;
    a.read(fields(kArmoured));
    std::vector<const Armour::Zone*> broken;
    CHECK_NEAR(a.blast(80, broken).damage, 40, 1e-4);
    CHECK(broken.size() == 1 && broken[0]->group == "head");
    broken.clear();
    CHECK_NEAR(a.blast(80, broken).damage, 60, 1e-4);
    CHECK(broken.size() == 1 && broken[0]->group == "torso");
    broken.clear();
    CHECK_NEAR(a.blast(80, broken).damage, 80, 1e-4);
    CHECK(broken.empty() && a.pieces() == 1);  // the rock stays
    Armour none;
    none.read(fields("health = 5;"));
    CHECK_NEAR(none.blast(80, broken).damage, 80, 1e-4);
}

TEST(armour_missing_from_the_start) {
    Armour a;
    a.read(fields(std::string(kArmoured) + " aiEditable = { spawnSettings = { missingArmor = { num = 2; item[0] = \"HEAD\"; item[1] = \"tail\"; } } }"));
    CHECK(a.bare("armor_head") && a.pieces() == 2);
    CHECK_NEAR(a.hit("head", 10).damage, 20, 1e-4);
}

TEST(armour_shields) {
    const char* text = "shieldPoints = 100; maxShieldPoints = 200; shieldBleedThrough = 0.5;";
    Armour around;
    around.read(fields(text));
    CHECK_NEAR(around.hit("", 40).damage, 20, 1e-4);
    CHECK_NEAR(around.shield(), 80, 1e-4);
    Armour::Blow b = around.hit("", 400);
    CHECK_NEAR(b.damage, 320, 1e-4);
    CHECK(b.shieldBroke && around.shield() == 0);
    Armour held;
    held.read(fields(std::string(text) + " aiEditable = { attachment = { damageScale = 0.25; } }"));
    held.carried = true;
    CHECK_NEAR(held.hit("", 40).damage, 40, 1e-4);  // past it
    b = held.block(160);
    CHECK(b.damage == 0 && b.stopped && !b.shieldBroke);
    CHECK_NEAR(held.shield(), 60, 1e-4);
    b = held.block(260);
    CHECK_NEAR(b.damage, 10, 1e-4);
    CHECK(b.shieldBroke);
    CHECK_NEAR(held.block(30).damage, 30, 1e-4);
    CHECK(!held.showsShield());
    held.setShield(500);
    CHECK(held.shield() == 200 && held.showsShield());
}

TEST(lights_of_a_suit_without_a_shield) {
    Armour a, never;
    a.read(fields("")), never.read(fields("renderModelInfo = { color = { a = 0; } }"));
    CHECK(a.showsShield() && !never.showsShield());  // as the game's data has it
}

TEST(armour_state) {
    Armour a, b;
    a.read(fields(kArmoured)), b.read(fields(kArmoured));
    a.hit("head", 100), a.hit("torso", 10);
    StateIo out;
    a.state(out);
    StateIo in(out.bytes());
    b.state(in);
    CHECK(!in.failed() && b.bare("armor_head") && b.pieces() == 2);
    CHECK_NEAR(b.zones()[1].points, 40, 1e-4);
    Armour other;
    other.read(fields("health = 1;"));
    StateIo wrong(out.bytes());
    other.state(wrong);
    CHECK(wrong.failed() && other.zones().empty());
}
