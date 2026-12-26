// The card table as a screen sees it, with made-up cards.
#include "engine/game/cards/card_table.h"
#include "tests/check.h"

using namespace rage::game;
using Kind = CardMatch::Choice::Kind;
using Type = CardMatch::Event::Type;
using Result = CardMatch::Result;
using Stage = CardTable::Stage;

namespace {

CardDef gun(const std::string& name, int points, int health, int damage) {
    CardDef c;
    c.name = name, c.points = points, c.health = health, c.damage = damage, c.attack = CardDef::Attack::Choose, c.kind = "CARDATTACK_PISTOL";
    return c;
}
std::vector<CardDef> many(const std::string& name, int n, int points, int health, int damage) {
    std::vector<CardDef> out;
    for (int i = 0; i < n; ++i) out.push_back(gun(name + std::to_string(i), points, health, damage));
    return out;
}

struct Rig {
    int money = 100;
    std::vector<CardDef> strong = many("strong", 6, 10, 9, 5), weak = many("weak", 6, 2, 2, 1);
    std::vector<DeckDef> decks{{"easy", 0, 25, {}}, {"hard", 1, 90, {}}};
    std::unique_ptr<CardTable> table;
    explicit Rig(const std::vector<CardDef>& mine, const std::vector<CardDef>& theirs, const CardTable::Decks& saved = {}) {
        table = std::make_unique<CardTable>(mine, decks, std::vector<std::vector<CardDef>>{theirs, theirs}, CardTable::Purse{[this] { return money; }, [this](int by) { money += by; }}, 5, saved);
    }
    // Plays on until the end, choosing the first thing there is; the events that were shown.
    std::vector<CardMatch::Event> finish() {
        std::vector<CardMatch::Event> all;
        for (int i = 0; i < 100000 && table->stage() == Stage::Match; ++i) {
            table->step(0.1f);
            for (const auto& e : table->takeEvents()) all.push_back(e);
            if (table->acting() >= 0) CHECK(table->act(table->choices().front()));
        }
        return all;
    }
};

}  // namespace

TEST(from_the_choice_of_an_opponent_to_the_winnings) {
    Rig r(many("strong", 6, 10, 9, 5), many("weak", 6, 2, 2, 1));
    CardTable& t = *r.table;
    CHECK(t.stage() == Stage::Opponent && !t.deal() && !t.choose(2) && t.affordable(0) && t.affordable(1) && !t.affordable(2));
    CHECK(t.chance(0) > 95 && t.chance(9) == -1);
    CHECK(t.choose(0) && t.stage() == Stage::Deck);
    // 75 points are enough for all six.
    CHECK(t.deck().cards().size() == 6 && t.deck().spent() == 60 && t.trouble() == CardTable::Trouble::None);
    CHECK(t.deal() && r.money == 75 && t.stage() == Stage::Match);
    CHECK(t.waiting(kMe) == 6 && !t.at(kMe, 0).card && t.acting() == -1 && t.choices().empty());
    const auto seen = r.finish();
    CHECK(t.stage() == Stage::Over && t.result() == Result::Won && r.money == 125 && t.won() == 50);
    int laid = 0, died = 0;
    for (const auto& e : seen) laid += e.type == Type::Laid && e.side == kThem, died += e.type == Type::Died && e.side == kThem;
    CHECK(laid == 6 && died == 6 && seen.back().type == Type::Over);
    CHECK(t.again() && t.stage() == Stage::Deck && t.back() && t.stage() == Stage::Opponent && !t.back());
}

TEST(what_is_shown_follows_the_rules) {
    Rig r(many("a", 6, 10, 12, 3), many("b", 6, 10, 12, 3));
    CardTable& t = *r.table;
    CHECK(t.choose(0) && t.deal());
    for (int i = 0; i < 20000 && t.stage() == Stage::Match; ++i) {
        t.step(0.07f);
        CHECK(t.progress() >= 0 && t.progress() <= 1);
        for (int side = 0; side < 2; ++side)
            for (int p = 0; p < kCardPlaces; ++p) CHECK(!t.at(side, p).card || (t.at(side, p).health >= 0 && t.at(side, p).health <= t.at(side, p).most));
        if (t.acting() < 0) continue;
        CHECK(t.at(kMe, t.acting()).card && !t.showing() && t.at(kMe, t.acting()).damage == 3 && t.attackKind(kMe, t.acting()) == "CARDATTACK_PISTOL");
        CHECK(!t.point(kMe, t.acting()) && !t.point(kThem, 7) && !t.act({Kind::Heal, 0}));  // it can shoot, so it does not hide
        int target = 0;
        while (target < 3 && !t.at(kThem, target).card) ++target;
        const int health = t.at(kThem, target).health;
        const bool covered = t.at(kThem, target).covered;
        CHECK(t.point(kThem, target) && t.acting() == -1);
        for (int k = 0; k < 100 && !(t.showing() && t.showing()->type == Type::Hurt); ++k) t.step(0.02f);
        CHECK(t.at(kThem, target).health == std::max(0, health - (covered ? 2 : 3)));
    }
    CHECK(t.stage() == Stage::Over);
}

TEST(building_a_deck) {
    Rig r(many("dear", 9, 20, 9, 5), many("weak", 4, 2, 2, 1), {{{"dear3", "gone"}, {}, {}}});
    CardTable& t = *r.table;
    CHECK(t.toggle(0) != DeckPlan::Refusal::None);  // not yet
    CHECK(t.choose(0) && t.deck().names() == std::vector<std::string>{"dear3"});
    const int before = t.chance(0);
    CHECK(t.toggle(0) == DeckPlan::Refusal::None && t.toggle(1) == DeckPlan::Refusal::None && t.deck().left() == 15);
    CHECK(t.toggle(2) == DeckPlan::Refusal::TooDear && t.chance(0) >= before);
    CHECK(t.saved()[0].size() == 3 && t.saved()[1].size() == 6);  // the next one up has 125 points
    t.clear();
    CHECK(t.trouble() == CardTable::Trouble::NoCards && !t.deal() && t.chance(0) == -1 && r.money == 100);
    t.fill();
    CHECK(t.deck().spent() == 60);
    r.money = 20;
    CHECK(t.trouble() == CardTable::Trouble::NoMoney && !t.deal() && r.money == 20);
}

TEST(leaving_loses_the_stake) {
    Rig r(many("a", 6, 10, 12, 3), many("b", 6, 10, 12, 3));
    CardTable& t = *r.table;
    CHECK(t.choose(1) && t.deal() && r.money == 10);
    t.step(0.1f);
    CHECK(t.back() && t.stage() == Stage::Over && t.result() == Result::Lost && t.won() == 0 && r.money == 10);
    t.step(1);
    CHECK(t.back() && t.stage() == Stage::Opponent && !t.affordable(1));
}

TEST(nobody_to_play_against) {
    CardTable t({}, {}, {}, {}, 1);
    CHECK(!t.choose(0) && !t.deal() && !t.back() && t.chance(0) == -1 && t.acting() == -1 && t.trouble() == CardTable::Trouble::NoCards);
    t.step(1);
}
