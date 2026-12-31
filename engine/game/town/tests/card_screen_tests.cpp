// The screen of the card game with made-up cards, and a table for it in a made-up level.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"
#include "engine/game/town/card_screen.h"
#include "engine/game/town/town_part.h"

using namespace rage;
using namespace rage::game;

namespace {

const std::string kCards = "inventory/collectorcard/";
const std::string kSet = "inventory/cardsets/basic";

std::string list(const std::string& name, const std::vector<std::string>& items) {
    std::string s = name + " = { num = " + std::to_string(items.size()) + "; ";
    for (size_t i = 0; i < items.size(); ++i) s += "item[" + std::to_string(i) + "] = \"" + items[i] + "\"; ";
    return s + "} ";
}
std::string cardDecl(int health, int points, int damage, const char* attack) {
    return "{ edit = { cardHealth = " + std::to_string(health) + "; cardPoints = " + std::to_string(points) + "; cardDamage = " + std::to_string(damage) + "; attackType = \"" + attack + "\"; cardName = \"#card\"; cardImage = \"art\"; singular = true; maxCount = 1; } }";
}

struct Parlour : rig::Rig {
    std::unique_ptr<Story> story;
    Parlour() {
        for (const char* c : {"one", "two", "three", "four", "five"}) files["collectorcard/" + kCards + c] = cardDecl(20, 10, 9, "CARDATTACK_PISTOL");
        files["collectorcard/" + kCards + "dear"] = cardDecl(30, 70, 9, "CARDATTACK_PISTOL");
        files["collectorcard/" + kCards + "weak"] = cardDecl(1, 5, 1, "CARDATTACK_PISTOL");
        files["inventoryitem/" + kSet] = "{ edit = { price = 50; maxCount = 1; " + list("giveItemsOnReceive", {kCards + "one", kCards + "two", kCards + "three", kCards + "four"}) + "} }";
        files["inventoryitem/inventory/cardsets/his"] = "{ edit = { maxCount = 1; } }";
        story = std::make_unique<Story>(*assets.decls);
        story->newGame("game/test", "start");
    }
    bool begin(const std::string& entities) {
        GameOptions o;
        o.story = story.get();
        return start(entities, o);
    }
    int money() { return game->inventory().count(kDollars); }
    // Pages are made first, as the app does.
    void press(const std::string& id) {
        CHECK(game->screen());
        if (!game->screen()) return;
        game->screen()->page({844, 390, 47, 0, 47, 21});
        game->screen()->press(id);
        run(1 / 60.0);
    }
    void key(PadKey k) {
        if (!game->screen()) return;
        game->screen()->page({844, 390, 47, 0, 47, 21});
        game->screen()->key(k);
        run(1 / 60.0);
    }
    Page page() { return game->screen() ? game->screen()->page({844, 390, 47, 0, 47, 21}) : Page(); }
    std::string text(const std::string& id) {
        const Page p = page();
        const Widget* w = p.find(id);
        return w ? w->text : "";
    }
};

DeckDef weakDeck() {
    DeckDef d;
    d.name = "his", d.cost = 25, d.cards = {kCards + "weak"};
    return d;
}

const std::string kSale = "specialCase = \"SHOWGUI_CARDS_PURCHASE\"; singlePurchaseItem = \"" + kSet + "\"; acceptTarget = \"yes\"; rejectTarget = \"no\";\n";
std::string sale() { return rig::entity("sale", "idTarget_ShowGui", kSale) + rig::entity("yes", "idTarget_Relay", "") + rig::entity("no", "idTarget_Relay", ""); }

}  // namespace

TEST(cards_are_offered_for_money) {
    Parlour r;
    CHECK(r.begin(sale()));
    r.run(0.1);
    World& w = r.game->world();
    w.activateByName("sale", w.player());
    r.run(0.1);
    CHECK(r.game->screen() && !r.page().find("yes")->enabled);  // no money
    r.press("yes");
    CHECK(r.game->screen());
    r.press("no");
    CHECK(!r.game->screen() && r.game->inventory().count(kSet) == 0);
    r.game->give(kDollars, 60, true);
    w.activateByName("sale", w.player());
    r.run(0.1);
    r.key(PadKey::A);
    CHECK(!r.game->screen() && r.money() == 10 && r.game->inventory().count(kSet) == 1 && r.game->inventory().count(kCards + "three") == 1 && r.game->inventory().count(kCards + "five") == 0);
    r.game->give(kDollars, 60, true);
    w.activateByName("sale", w.player());  // not a second time
    r.run(0.1);
    CHECK(!r.game->screen());
}

TEST(a_table_without_cards_can_be_left) {
    Parlour r;
    CHECK(r.begin(rig::entity("table", "idMiniGameVolume_RCG", rig::at(60, 0, 0) + "playerUsable = false;\n")));
    r.run(0.1);
    r.game->world().activateByName("table", r.game->world().player());
    r.run(0.1);
    CHECK(r.game->screen() && r.page().find("nobody"));
    r.press("close");
    CHECK(!r.game->screen());
}

TEST(the_first_game_begins_with_the_rules) {
    for (const bool known : {true, false}) {
        CardTalk talk;
        talk.explain = true;
        Parlour r;
        CHECK(r.begin(""));
        Purse purse;
        purse.count = [](const std::string&) { return 0; };
        purse.items = [] { return std::vector<std::string>{}; };
        const auto s = makeCardScreen(*r.assets.decls, purse, [known](const std::string& k) { return known ? "x" + k : std::string(); }, {weakDeck()}, 3, {}, talk);
        const ScreenSize size{568, 320, 0, 0, 0, 0};
        CHECK((s->page(size).find("chapter") != nullptr) == known);
        if (known) s->press("back");
        CHECK(!s->page(size).find("chapter") && s->page(size).find("who"));
    }
    // Told by the level, and only once.
    Parlour r;
    CHECK(r.begin(rig::entity("table", "idMiniGameVolume_RCG", rig::at(60, 0, 0) + "playerUsable = false;\n") + rig::entity("explains", "idTarget_ShowGui", "targets = { num = 1; item[0] = \"table\"; }\n")));
    r.assets.strings.load("{\n\"#str_swf_cardgame_tut_0\" \"How it goes\"\n}\n");
    r.run(0.1);
    for (const char* by : {"explains", "table"}) {
        r.game->world().activateByName(by, r.game->world().player());
        r.run(0.1);
        CHECK(r.game->screen() && (r.page().find("chapter") != nullptr) == (std::string(by) == "explains"));
        if (r.page().find("chapter")) r.press("back");
        r.press("close");
        CHECK(!r.game->screen());
    }
}

TEST(a_game_of_cards_by_touch_and_by_controller) {
    Parlour r;
    CHECK(r.begin(""));
    for (const bool pad : {false, true}) {
        int won = 0, lost = 0, kept = 0;
        CardTalk talk;
        talk.over = [&](bool w) { ++(w ? won : lost); };
        talk.keep = [&](const CardTable::Decks&) { ++kept; };
        std::map<std::string, int> bag{{kDollars, 100}};
        for (const char* c : {"one", "two", "three", "dear"}) bag[kCards + c] = 1;
        Purse purse;
        purse.count = [&](const std::string& i) { return bag.count(i) ? bag[i] : 0; };
        purse.give = [&](const std::string& i, int n) { return bag[i] += n, n; };
        purse.take = [&](const std::string& i, int n) { return bag[i] >= n && (bag[i] -= n, true); };
        purse.items = [&] {
            std::vector<std::string> v;
            for (const auto& [i, n] : bag) v.push_back(i);
            return v;
        };
        const auto s = makeCardScreen(*r.assets.decls, purse, [](const std::string& k) { return k; }, {weakDeck(), weakDeck()}, 3, {}, talk);
        const ScreenSize size{568, 320, 0, 0, 0, 0};
        const auto find = [&](const std::string& id) { const Page p = s->page(size); const Widget* w = p.find(id); return w ? *w : Widget(); };
        const auto press = [&](const std::string& id) { s->page(size), s->press(id); };
        const auto key = [&](PadKey k) { s->page(size), s->key(k); };
        CHECK(outOfReach(*makeCardScreen(*r.assets.decls, purse, [](const std::string& k) { return k; }, {weakDeck(), weakDeck()}, 3, {}, talk), size).empty());
        CHECK(find("who").text.find("Easy 1") != std::string::npos);
        if (pad) key(PadKey::Down);
        else press("deck 1");
        CHECK(find("who").text.find("Easy 2") != std::string::npos && find("odds").text.find("100 of 100") != std::string::npos);
        // The rules, and back.
        if (pad) key(PadKey::X), key(PadKey::Down);
        else press("rules"), press("rule 1");
        CHECK(find("rule 1").chosen);
        pad ? key(PadKey::B) : press("back");
        pad ? key(PadKey::A) : press("deck 1");
        // The dear one does not go with the others.
        CHECK(find("deal").enabled && find("own 0").kind == Widget::Kind::Tile);
        CHECK(find("own 0 health").edged && find("own 0 damage").edged && !find("own 0 name").edged);  // to be read on the picture
        press("clear");
        CHECK(!find("deal").enabled && kept == 1);
        press("own 1"), press("own 2"), press("own 0");
        CHECK(find("own 1").chosen && !find("own 0").chosen && !find("refused").text.empty() && kept == 4);
        press("own 1");
        CHECK(!find("own 1").chosen && find("refused").text.empty());
        CHECK(find("own 1").side.empty() && find("own 2").side == "in your deck");
        pad ? key(PadKey::X) : press("fill");
        const int before = bag[kDollars];
        pad ? key(PadKey::Y) : press("deal");
        CHECK(bag[kDollars] == before - 25 && !s->closable());
        press("close");
        CHECK(!s->closed());
        // Asked before it is given up.
        pad ? key(PadKey::B) : press("quit");
        CHECK(find("stay").text == "Continue");
        pad ? key(PadKey::B) : press("stay");
        for (int i = 0; i < 6000 && !s->closable(); ++i) {
            s->step(1 / 60.0f);
            const Page p = s->page(size);
            if (!p.find("cover")) continue;
            if (pad) s->key(PadKey::A);
            else
                for (const Widget& w : p.widgets)
                    if (w.kind == Widget::Kind::Tile && w.enabled) {
                        s->press(w.id);
                        break;
                    }
        }
        CHECK(s->closable() && won == 1 && lost == 0 && bag[kDollars] == before + 25);
        CHECK(find("head").text == "You win");
        pad ? key(PadKey::A) : press("again");
        press("deal"), press("quit"), press("leave");
        CHECK(lost == 1 && bag[kDollars] == before && find("head").text == "You lose");
        press("back");
        CHECK(!find("choose").text.empty());
        pad ? key(PadKey::B) : press("close");
        CHECK(s->closed());
    }
}

TEST(a_bet_on_cards_comes_back_when_the_game_is_gone) {
    Parlour r;
    CHECK(r.begin(""));
    CardTalk talk;
    std::map<std::string, int> bag{{kDollars, 100}};
    for (const char* c : {"one", "two", "three"}) bag[kCards + c] = 1;
    Purse purse;
    purse.count = [&](const std::string& i) { return bag.count(i) ? bag[i] : 0; };
    purse.give = [&](const std::string& i, int n) { return bag[i] += n, n; };
    purse.take = [&](const std::string& i, int n) { return bag[i] >= n && (bag[i] -= n, true); };
    purse.items = [&] {
        std::vector<std::string> v;
        for (const auto& [i, n] : bag) v.push_back(i);
        return v;
    };
    const auto s = makeCardScreen(*r.assets.decls, purse, [](const std::string& k) { return k; }, {weakDeck()}, 3, {}, talk);
    const auto press = [&](const std::string& id) { s->page({844, 390, 47, 0, 47, 21}), s->press(id); };
    keepBet(*r.story, "cards bet", s.get());
    CHECK(s->onTable() == 0 && !r.story->extras().count("cards bet"));
    press("deck 0"), press("fill"), press("deal");
    CHECK(s->onTable() == 25 && bag[kDollars] == 75);
    keepBet(*r.story, "cards bet", s.get());
    // As when he comes back to another level, or the same.
    const int had = r.money();
    CHECK(r.begin("") && r.money() == had + 25 && !r.story->extras().count("cards bet"));
    r.game->store();
    CHECK(r.begin("") && r.money() == had + 25);
    press("quit"), press("leave");
    CHECK(s->onTable() == 0);
    // Anything else there is no bet.
    for (const std::vector<uint8_t>& bad : {std::vector<uint8_t>{}, {1, 2}, std::vector<uint8_t>(8, 0xff)}) {
        r.game->store();
        r.story->extras()["cards bet"] = bad;
        CHECK(r.begin("") && r.money() == had + 25);
    }
}
