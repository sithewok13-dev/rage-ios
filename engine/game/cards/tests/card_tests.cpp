// The card game with made-up cards; the field names are those of the game's decls.
#include <algorithm>
#include <map>
#include <set>

#include "engine/game/cards/card_match.h"
#include "tests/check.h"

using namespace rage::game;
using Kind = CardMatch::Choice::Kind;
using Type = CardMatch::Event::Type;
using Result = CardMatch::Result;

namespace {

const std::string kPath = "inventory/collectorcard/";

std::string decl(const std::string& fields) { return "{ edit = { " + fields + " } }"; }
std::string card(int health, int points, int damage, const std::string& more = {}) {
    return decl("cardHealth = " + std::to_string(health) + "; cardPoints = " + std::to_string(points) + "; cardDamage = " + std::to_string(damage) + "; " + more);
}
std::string list(const std::string& key, const std::vector<std::string>& names) {
    std::string s = key + " = { num = " + std::to_string(names.size()) + "; ";
    for (size_t i = 0; i < names.size(); ++i) s += "item[" + std::to_string(i) + "] = \"" + names[i] + "\"; ";
    return s + "} ";
}
const char* kGun = "attackType = \"CARDATTACK_PISTOL\";";
const char* kClub = "attackType = \"CARDATTACK_BANDITCLUB\";";
std::string special(const char* what, int value) { return "special = \"CARDSPECIAL_" + std::string(what) + "\"; specialValue = " + std::to_string(value) + "; "; }

DeclLibrary library(std::map<std::string, std::string> decls) {
    return DeclLibrary([decls = std::move(decls)](const std::string& type, const std::string& name, std::string& text) {
        const auto it = decls.find(type + "/" + name);
        if (it == decls.end()) return false;
        text = it->second;
        return true;
    });
}

CardDef make(const std::string& text, const std::string& name = "a") {
    DeclLibrary lib = library({{"collectorcard/" + kPath + name, text}});
    CardDef c;
    CHECK(readCard(lib, kPath + name, c));
    return c;
}
CardDef gun(int health, int damage) { return make(card(health, 10, damage, kGun)); }
CardDef club(int health, int damage) { return make(card(health, 10, damage, kClub)); }
CardDef truck(int health) { return make(card(health, 10, 0, special("SHIELD", 0) + "mechanical = true;")); }
CardDef healer(int health, int by) { return make(card(health, 10, 0, "helpful = true; helpValue = " + std::to_string(by) + ";")); }

int count(const std::vector<CardMatch::Event>& events, Type t, int side = -1) {
    return int(std::count_if(events.begin(), events.end(), [&](const auto& e) { return e.type == t && (side < 0 || e.side == side); }));
}
bool can(const CardMatch& m, Kind kind, int target) {
    const auto all = m.choices();
    return std::find(all.begin(), all.end(), CardMatch::Choice{kind, target}) != all.end();
}
// Finds the place of the first card that is like this.
int where(const CardMatch& m, int side, const std::function<bool(const CardDef&)>& like) {
    for (int i = 0; i < kCardPlaces; ++i)
        if (m.at(side, i) && like(m.at(side, i)->def)) return i;
    return -1;
}

}  // namespace

TEST(cards_and_decks_are_read) {
    DeclLibrary lib = library({
        {"collectorcard/" + kPath + "boss", card(6, 15, 4, "cardName = \"#str_b\"; faction = \"CARD_FACTION_X\"; attackType = \"CARDATTACK_SHOTGUN\"; cardImage = \"p\"; " + special("BOOST_HEALTH_DAMAGE_X", 1))},
        {"collectorcard/" + kPath + "odd", card(-5, 5, 9999999, "special = \"CARDSPECIAL_NEW\"; attackType = \"CARDATTACK_NEW\";")},
        {"collectorcard/" + kPath + "club", card(4, 5, 3, "attackType = \"CARDATTACK_BONESTICK\";")},
        {"carddeck/hard", decl("difficulty = 2; playCost = 125; " + list("cardList", {kPath + "boss", kPath + "gone"}))},
        {"carddeck/easy", decl("playCost = 25; " + list("cardList", {kPath + "club"}))},
        {"carddeck/empty", decl("playCost = 25;")},
        {"inventoryitem/inventory/spdatacollection/collectorcards", decl(list("giveItemsOnReceive", {kPath + "BOSS", kPath + "club"}))},
    });
    CardDef c;
    CHECK(readCard(lib, "Inventory/CollectorCard/Boss", c));
    CHECK(c.name == kPath + "boss" && c.title == "#str_b" && c.picture == "p" && c.health == 6 && c.points == 15 && c.damage == 4);
    CHECK(c.special == CardDef::Special::BoostBoth && c.boosted == "CARD_FACTION_X" && c.faction == c.boosted && c.value == 1);
    CHECK(c.attack == CardDef::Attack::Choose);
    CHECK(readCard(lib, kPath + "odd", c) && c.health == 1 && c.damage == 999 && c.special == CardDef::Special::None);
    CHECK(readCard(lib, kPath + "club", c) && c.attack == CardDef::Attack::Across);
    CHECK(!readCard(lib, kPath + "gone", c) && !readCard(lib, "inventory/bandage", c) && c.name == kPath + "club");
    CHECK((allCards(lib) == std::vector<std::string>{kPath + "boss", kPath + "club"}));

    const DeclLibrary empty;
    const Field owner = [] {
        Field list, f;
        list.key = "startingInventory", list.block = true;
        const char* names[] = {"inventory/cardsets/x", "hard", "easy", "empty", "nothing"};
        for (int i = 0; i < 5; ++i) {
            Field item, decl;
            item.key = "item[" + std::to_string(i) + "]", item.block = true;
            decl.key = "inventoryDecl", decl.value = names[i], decl.quoted = true;
            item.children = {decl};
            list.children.push_back(item);
        }
        f.block = true, f.children = {list};
        return f;
    }();
    const auto decks = decksOf(lib, owner);
    CHECK(decks.size() == 2);
    if (decks.size() != 2) return;
    CHECK(decks[0].name == "easy" && decks[0].difficulty == 0 && decks[0].cost == 25 && decks[1].name == "hard" && decks[1].cost == 125);
    std::vector<std::string> missing;
    CHECK(readCards(lib, decks[1].cards, &missing).size() == 1 && missing == std::vector<std::string>{kPath + "gone"});
    CHECK(deckPoints(0) == 75 && deckPoints(1) == 125 && deckPoints(2) == 250 && deckPoints(-3) == 75 && deckPoints(9) == 250);
}

TEST(a_deck_keeps_to_its_points_and_size) {
    DeckPlan plan(40);
    const CardDef a = make(card(1, 25, 1), "a"), b = make(card(1, 20, 1), "b"), c = make(card(1, 15, 1), "c");
    CHECK(plan.add(a) && plan.check(a) == DeckPlan::Refusal::Twice && plan.check(b) == DeckPlan::Refusal::TooDear);
    CHECK(plan.add(c) && plan.left() == 0 && !plan.remove("none") && plan.remove(a.name) && plan.left() == 25 && plan.names() == std::vector<std::string>{c.name});
    plan.clear();
    plan.fill({a, b, c});
    CHECK(plan.spent() == 40 && plan.has(a.name) && plan.has(c.name));

    DeckPlan wide(250);
    std::vector<CardDef> many;
    for (int i = 0; i < 20; ++i) many.push_back(make(card(1, 5 + 5 * (i % 5), 1), "n" + std::to_string(i)));
    CHECK(wide.add(many[0]));
    wide.fill(many);
    CHECK(int(wide.cards().size()) == kDeckCards && wide.spent() <= 250 && wide.has(many[0].name) && wide.check(many[5]) != DeckPlan::Refusal::None);
    DeckPlan none(0);
    none.fill({a, b});
    CHECK(none.cards().empty());
}

TEST(an_easy_opponent_goes_easy_on_a_beginner) {
    std::vector<CardDef> theirs, few, many;
    for (int i = 0; i < 8; ++i) theirs.push_back(make(card(5, 10, 3), "t" + std::to_string(i)));
    for (int i = 0; i < 4; ++i) few.push_back(make(card(5, 10, 3), "m" + std::to_string(i)));
    for (int i = 0; i < 8; ++i) many.push_back(make(card(5, 10, 3), "m" + std::to_string(i)));
    std::set<std::string> seen;
    for (uint32_t seed = 0; seed < 50; ++seed) {
        const std::vector<CardDef> some = easedDeck(theirs, 0, few, 4, seed);
        CHECK(some.size() == size_t(40 + kEasePoints) / 10);
        for (const CardDef& c : some) seen.insert(c.name);
        CHECK(easedDeck(theirs, 0, few, 7, seed).size() == 7);  // never fewer than the player lays out
    }
    CHECK(seen.size() == theirs.size());
    // Whoever only leaves his good cards at home, and whoever plays for more, gets all of them.
    CHECK(easedDeck(theirs, 0, many, 1, 1).size() == 8 && easedDeck(theirs, 1, few, 4, 1).size() == 8);
    CHECK(easedDeck({}, 0, few, 4, 1).empty() && easedDeck(theirs, 0, {}, 0, 1).size() == 1);
}

TEST(clubs_hit_what_lies_opposite) {
    CardMatch m({club(5, 2), club(5, 2)}, {gun(5, 1)}, 1, kMe);
    CHECK(m.side() == kMe && m.place() == 0 && m.round() == 1);
    CHECK((m.choices() == std::vector<CardMatch::Choice>{{Kind::Attack, 0}}) && !m.play({Kind::Attack, 1}) && !m.play({Kind::Cover, -1}));
    CHECK(m.play({Kind::Attack, 0}) && m.at(kThem, 0)->health == 4);  // who waits begins in cover
    CHECK(m.choices().size() == 1 && can(m, Kind::Cover, -1) && m.play({Kind::Cover, -1}));  // nobody is opposite
    CHECK(m.side() == kThem && m.at(kMe, 1)->covered && can(m, Kind::Attack, 0) && can(m, Kind::Attack, 1) && !can(m, Kind::Cover, -1));
    CHECK(m.play({Kind::Attack, 1}));
    CHECK(m.at(kMe, 1)->health == 4);  // half of 1, rounded up
    CHECK(m.side() == kMe && m.round() == 2 && !m.at(kMe, 0)->covered && m.at(kMe, 1)->covered);
    CHECK((m.choices() == std::vector<CardMatch::Choice>{{Kind::Attack, 0}}) && m.play({Kind::Attack, 0}) && m.at(kThem, 0)->health == 2);
    CHECK(m.place() == 1 && can(m, Kind::Cover, -1) && m.choices().size() == 1);
}

TEST(vehicles_draw_the_shots_and_cover_halves_them) {
    CardMatch m({truck(9), gun(9, 1), healer(9, 2)}, {gun(9, 5), club(9, 3)}, 3, kMe);
    while (m.side() == kMe) m.play(m.choices().back());
    const int at = where(m, kMe, [](const CardDef& c) { return c.vehicle(); });
    CHECK(at >= 0 && m.at(kMe, at)->covered);
    while (m.side() == kThem) {
        const auto& me = m.at(kThem, m.place())->def;
        if (me.attack == CardDef::Attack::Choose) CHECK((m.choices() == std::vector<CardMatch::Choice>{{Kind::Attack, at}}));
        else CHECK((m.choices() == std::vector<CardMatch::Choice>{{Kind::Attack, m.place()}}));
        const int before = m.at(kMe, at)->health;
        const bool gun = me.attack == CardDef::Attack::Choose;
        CHECK(m.play(m.choices()[0]));
        if (gun) CHECK(before - m.at(kMe, at)->health == 3);
    }
}

TEST(healers_mend_others_but_no_healers) {
    CardMatch m({healer(5, 2), healer(5, 2), gun(9, 1)}, {gun(9, 4)}, 5, kMe);
    CHECK(!can(m, Kind::Heal, 0));
    while (m.side() == kMe) m.play(m.choices().back());
    const int gunAt = where(m, kMe, [](const CardDef& c) { return c.heal == 0; });
    CHECK(m.play({Kind::Attack, gunAt}));
    const int before = m.at(kMe, gunAt)->health;
    CHECK(before < 9);
    while (m.side() == kMe && m.at(kMe, m.place())->def.heal == 0) m.play(m.choices()[0]);
    CHECK(m.choices().size() == 2 && can(m, Kind::Heal, gunAt) && can(m, Kind::Cover, -1));
    m.takeEvents();
    CHECK(m.play({Kind::Heal, gunAt}) && m.at(kMe, gunAt)->health == std::min(9, before + 2) && count(m.takeEvents(), Type::Healed, kMe) == 1);
}

TEST(explosives_go_off_on_arrival_and_make_room) {
    const CardDef all = make(card(1, 5, 0, special("WAIT_DESTRUCT", 2))), machines = make(card(1, 5, 0, special("WAIT_DESTRUCT_MECH", 5))),
                  vehicles = make(card(1, 5, 0, special("WAIT_DESTRUCT_VEHICLE", 6)));
    const CardDef robot = make(card(9, 5, 1, std::string(kGun) + "mechanical = true;"));
    const auto run = [&](const CardDef& bomb) {
        CardMatch m({bomb, gun(9, 1)}, {robot, truck(9), gun(9, 1)}, 7, kThem);
        CHECK(m.waiting(kMe) == 1 && m.at(kMe, 0) && !m.at(kMe, 1));
        while (m.side() == kThem) m.play(m.choices()[0]);
        const auto events = m.takeEvents();
        CHECK(count(events, Type::Exploded, kMe) == 1 && count(events, Type::Died, kMe) == 1 && m.waiting(kMe) == 0);
        std::array<int, 3> lost{};
        for (int i = 0; i < 3; ++i) {
            const auto& c = m.at(kThem, i);
            lost[c->def.vehicle() ? 1 : c->def.machine ? 0 : 2] = 9 - c->health;
        }
        return lost;
    };
    // The truck is in cover by then.
    CHECK((run(all) == std::array<int, 3>{2, 1, 2}));
    CHECK((run(machines) == std::array<int, 3>{5, 3, 0}));
    CHECK((run(vehicles) == std::array<int, 3>{0, 3, 0}));
    // The last of both at once: a tie. Nothing but bombs against somebody: lost.
    CardMatch saved({all}, {gun(2, 0)}, 1, kThem);
    CHECK(saved.result() == Result::Running && saved.play({Kind::Cover, -1}) && saved.result() == Result::Lost);  // by its cover
    CardMatch tie({all}, {gun(1, 0)}, 1, kThem);
    CHECK(tie.play({Kind::Cover, -1}) && tie.result() == Result::Tied);
    CardMatch lost({all, all}, {gun(9, 1)}, 1, kMe);
    CHECK(lost.result() == Result::Lost && lost.choices().empty() && !lost.play({Kind::Cover, -1}));
    CardMatch won({all, gun(5, 1)}, {all, all}, 1, kThem);
    CHECK(won.result() == Result::Won && won.at(kMe, 0)->health == 3);
}

// The data has no words, or those of another card, for some who help their side.
TEST(who_helps_his_side_says_so) {
    const auto note = [](const char* what, int value, const char* said) { return make(card(7, 15, 2, std::string(kGun) + "specialDesc = \"" + said + "\"; " + special(what, value))).note; };
    CHECK(note("BOOST_DAMAGE_MUTANT", 2, "#str_swf_cardgame_stun_chance") == "#str_swf_cardgame_stiles_boost");
    CHECK(note("BOOST_DAMAGE_SETTLER", 1, "") == "#str_swf_cardgame_settler_boost" && note("BOOST_HEALTH_SETTLER", 1, "") == "#str_swf_cardgame_mayor_boost");
    CHECK(note("BOOST_DAMAGE_SETTLER", 3, "#str_a") == "#str_a" && note("STUN", 0, "#str_a") == "#str_a");  // those words name a number
}

TEST(boosts_last_as_long_as_the_booster) {
    const CardDef boss = make(card(3, 5, 1, std::string(kGun) + "faction = \"CARD_FACTION_X\"; " + special("BOOST_HEALTH_DAMAGE_X", 2)), "boss");
    CardDef man = make(card(4, 5, 3, std::string(kGun) + "faction = \"CARD_FACTION_X\";")), other = make(card(4, 5, 3, kGun)), idle = make(card(4, 5, 0, "faction = \"CARD_FACTION_X\";"));
    CardMatch m({boss, man, other, idle}, {gun(20, 6)}, 11, kMe);
    const int b = where(m, kMe, [](const CardDef& c) { return !c.boosted.empty(); });
    const int x = where(m, kMe, [](const CardDef& c) { return c.boosted.empty() && c.damage == 3 && c.faction == "CARD_FACTION_X"; });
    const int o = where(m, kMe, [](const CardDef& c) { return c.faction == "CARD_FACTION_NEUTRAL"; });
    const int i = where(m, kMe, [](const CardDef& c) { return c.damage == 0; });
    CHECK(m.damageOf(kMe, b) == 1 && m.at(kMe, b)->health == 3);
    CHECK(m.damageOf(kMe, x) == 5 && m.at(kMe, x)->health == 6 && m.at(kMe, x)->most == 6);
    CHECK(m.damageOf(kMe, o) == 3 && m.at(kMe, o)->most == 4 && m.damageOf(kMe, i) == 0 && m.at(kMe, i)->most == 6);
    while (m.side() == kMe) m.play(m.choices()[0]);
    CHECK(m.play({Kind::Attack, b}));
    CHECK(!m.at(kMe, b) && m.damageOf(kMe, x) == 3 && m.at(kMe, x)->health == 4 && m.at(kMe, x)->most == 4);
}

TEST(special_blows) {
    const CardDef splash = make(card(9, 5, 4, "attackType = \"CARDATTACK_ROCK\"; " + special("DAMAGE_SPLASH", 1))), smash = make(card(9, 5, 3, "attackType = \"CARDATTACK_SMASH\"; " + special("SMASH", 0))),
                  armor = make(card(9, 5, 1, kGun + special("BLOCK_DAMAGE", 1))), lady = make(card(9, 5, 2, kGun + special("HEAL_AND_ATTACK", 1)));
    CardMatch m({splash}, {gun(9, 1), gun(9, 1), gun(9, 1)}, 1, kMe);
    CHECK(m.play({Kind::Attack, 1}) && m.at(kThem, 0)->health == 8 && m.at(kThem, 1)->health == 7 && m.at(kThem, 2)->health == 8);

    CardMatch s({smash}, {armor, armor}, 1, kMe);
    CHECK((s.choices() == std::vector<CardMatch::Choice>{{Kind::Attack, -1}}) && s.play({Kind::Attack, -1}) && s.at(kThem, 0)->health == 8 && s.at(kThem, 1)->health == 8);

    CardMatch h({lady}, {gun(9, 5)}, 1, kThem);
    CHECK(h.play({Kind::Attack, 0}) && h.at(kMe, 0)->health == 6 && h.play({Kind::Attack, 0}) && h.at(kMe, 0)->health == 7);
}

TEST(stunned_cards_wait_and_nimble_ones_dodge) {
    const CardDef stun = make(card(500, 5, 1, kGun + special("STUN", 0))), nimble = make(card(500, 5, 1, kGun + special("DODGE", 0)));
    CardMatch m({stun}, {nimble}, 9, kMe);
    int stunned = 0, missed = 0, dodged = 0, blows = 0;
    while (m.result() == Result::Running) {
        m.play(m.choices()[0]);
        const auto e = m.takeEvents();
        stunned += count(e, Type::Stunned, kThem), missed += count(e, Type::Missed, kThem), dodged += count(e, Type::Dodged, kThem);
        for (const auto& x : e) blows += x.type == Type::Attacked && x.side == kMe;
    }
    CHECK(m.result() == Result::Tied && m.round() == CardMatch::kMostRounds + 1 && blows > 50);
    CHECK(stunned > 5 && missed == stunned && dodged > 5 && dodged < blows / 2);
}

TEST(a_game_that_leads_nowhere_is_a_tie) {
    CardMatch m({truck(5)}, {healer(5, 1)}, 1, kMe);
    int n = 0;
    while (m.result() == Result::Running && ++n < 1000) CHECK(m.play(m.advise(2)));
    CHECK(m.result() == Result::Tied && m.round() == CardMatch::kIdleRounds + 1);
    CHECK(CardMatch({}, {}, 1).result() == Result::Tied && CardMatch({}, {gun(1, 1)}, 1).result() == Result::Lost);
    CardMatch g({gun(1, 1)}, {gun(1, 1)}, 1, kMe);
    g.giveUp();
    CHECK(g.result() == Result::Lost && count(g.takeEvents(), Type::Over) == 1);
    g.giveUp();
    CHECK(g.takeEvents().empty());
}

TEST(every_game_ends_and_advice_is_always_allowed) {
    const std::vector<CardDef> kinds = {gun(5, 3), club(6, 4), truck(8), healer(5, 2), make(card(1, 5, 0, special("WAIT_DESTRUCT", 2))), make(card(9, 5, 3, "attackType = \"CARDATTACK_SMASH\";")),
                                        make(card(5, 5, 3, kGun + special("STUN", 0) + "targetRandom = true;")), make(card(5, 5, 3, kGun + special("DODGE", 0)))};
    std::mt19937 rng(4);
    int wins = 0, losses = 0, began = 0;
    for (int game = 0; game < 300; ++game) {
        std::vector<CardDef> a, b;
        for (int i = 0; i < 12; ++i) a.push_back(kinds[rng() % kinds.size()]), b.push_back(kinds[rng() % kinds.size()]);
        CardMatch m(a, b, uint32_t(game));
        began += m.side() == kMe;
        int moves = 0;
        while (m.result() == Result::Running && ++moves < 5000) {
            const auto c = m.advise(m.side() == kMe ? 2 : 0);
            if (!m.play(c)) {
                CHECK(false);
                break;
            }
            for (int s = 0; s < 2; ++s)
                for (int i = 0; i < kCardPlaces; ++i)
                    if (m.at(s, i)) CHECK(m.at(s, i)->health > 0 && m.at(s, i)->health <= m.at(s, i)->most);
        }
        CHECK(m.result() != Result::Running);
        wins += m.result() == Result::Won, losses += m.result() == Result::Lost;
    }
    if (wins <= losses) std::printf("%d won, %d lost\n", wins, losses);
    CHECK(wins > losses);  // thinking helps
    CHECK(began > 100 && began < 200);
}

int main() { return check::runAll(); }
