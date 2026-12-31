#include "engine/game/town/card_screen.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

using Kind = Widget::Kind;
using Tone = Widget::Tone;
using Stage = CardTable::Stage;
using Event = CardMatch::Event;
using Choice = CardMatch::Choice;
using Result = CardMatch::Result;

constexpr float kShape = 164.0f / 247;  // of the pictures of cards
constexpr float kFoot = 52, kGap = 12;
constexpr int kRules = 9;               // chapters of the explanation
constexpr const char* kDeckPicture = "textures/guis/icons/unique/card_deck.tga";
constexpr const char* const kLevels[] = {"Easy", "Medium", "Hard"};
constexpr const char* kErrorSound = "gui/menu/shared/error";

std::string cardSound(const char* name) { return std::string("ui/minigames/cards/") + name; }

// The kinds of attack and what they sound like; which belongs to which is told by their names.
const char* attackSound(const std::string& kind) {
    static constexpr const char* const all[][2] = {
        {"CARDATTACK_BANDITCLUB", "action_attack_clubhit"},  {"CARDATTACK_MUTANTCLUB", "action_attack_clubhit"},     {"CARDATTACK_BONESTICK", "action_attack_boneclubhit"},
        {"CARDATTACK_DAGGER", "action_attack_wingstick"},    {"CARDATTACK_WINGSTICK", "action_attack_wingstick"},    {"CARDATTACK_REGIME", "action_attack_authority_guns"},
        {"CARDATTACK_ROCK", "action_attack_large_mutant_potato_launcher"}, {"CARDATTACK_SHOTGUN", "action_attack_shotgun"}, {"CARDATTACK_SMASH", "action_attack_giant_mutant"},
        {"CARDATTACK_TENTACLE", "action_attack_tentacle"}};
    for (const auto& [k, s] : all)
        if (kind == k) return s;
    return "action_attack_bullethole";
}

Widget surface(const std::string& id, Box at) {
    Widget w;
    w.kind = Kind::Card, w.id = id, w.at = at;
    return w;
}
Widget symbol(const std::string& id, Box at, const char* name, Tone tone) {
    Widget w;
    w.kind = Kind::Symbol, w.id = id, w.at = at, w.picture = name, w.tone = tone;
    return w;
}

std::string ofCards(int n) { return std::to_string(n) + (n == 1 ? " card" : " cards"); }

class CardScreen : public Screen {
public:
    CardScreen(DeclLibrary& decls, const Purse& purse, TextSource text, const std::vector<DeckDef>& decks, uint32_t seed, const CardTable::Decks& saved, CardTalk talk)
        : purse_(purse), text_(std::move(text)), talk_(std::move(talk)), table_(cardsOf(decls, purse), decks, theirs(decls, decks), money(purse), seed, saved) {
        rules_ = talk_.explain && !words("#str_swf_cardgame_tut_0").empty();
    }

    Page page(const ScreenSize& size) override {
        Box body;
        std::string title = text_("#str_swf_cardgame_heading_0");
        if (title.empty() || title[0] == '#') title = "Cards";
        Page p = beginPage(size, rules_ ? "Rules" : title, dollars(purse_.count(kDollars)), body);
        if (rules_) return rules(std::move(p), body);
        switch (table_.stage()) {
        case Stage::Opponent: return opponents(std::move(p), body);
        case Stage::Deck: return deck(std::move(p), body);
        case Stage::Match:
        case Stage::Over: return match(std::move(p), body);
        }
        return finish(std::move(p), "");
    }

    void step(float dt) override {
        const Stage before = table_.stage();
        table_.step(dt);
        for (const Event& e : table_.takeEvents()) tell(e);
        if (before == Stage::Match && table_.stage() == Stage::Over) ended();
    }
    bool moving() const override { return !rules_ && table_.stage() == Stage::Match; }
    bool closable() const override { return table_.stage() != Stage::Match; }
    int64_t onTable() const override { return closable() ? 0 : table_.opponent().cost; }

protected:
    bool shortcut(PadKey k) override {
        const Stage s = table_.stage();
        if (rules_) return k == PadKey::B && (rules_ = false, focus_.clear(), true);
        if (s == Stage::Match) {
            if (leaving_) {
                if (k == PadKey::B) return leaving_ = false, true;
                return false;
            }
            if (k == PadKey::X) return press("cover"), true;
            if (k == PadKey::B) return leaving_ = true, focus_.clear(), true;
            if (k == PadKey::A && table_.acting() < 0) return table_.hurry(), true;
            return false;
        }
        if (k == PadKey::B && s != Stage::Opponent) return goBack(), true;
        if (k == PadKey::X) return press(s == Stage::Opponent ? "rules" : s == Stage::Deck ? "fill" : ""), true;
        if (k == PadKey::Y && s == Stage::Deck) return press("deal"), true;
        return false;
    }

    void focused(const std::string& id) override {
        if (const int i = number(id, "deck "); i >= 0) chosen_ = i;
        if (const int i = number(id, "own "); i >= 0) looked_ = i;
        if (const int i = number(id, "rule "); i >= 0) rule_ = i;
    }

    void pressed(const std::string& id) override {
        focused(number(id, "deck ") < 0 ? id : "");
        if (const int i = number(id, "deck "); i >= 0) {
            // The first touch tells about it, the second takes it. A controller has already told.
            return i == chosen_ ? choose() : (chosen_ = i, sound(cardSound("menu_item_selection")));
        }
        if (id == "choose") return choose();
        if (id == "rules") return rules_ = true, focus_.clear(), sound(cardSound("info_window_up"));
        if (id == "back") return rules_ ? (rules_ = false, focus_.clear()) : goBack();
        if (const int i = number(id, "own "); i >= 0) {
            const bool had = table_.deck().has(table_.owned()[size_t(i)].name);
            refused_ = table_.toggle(size_t(i));
            sound(refused_ != DeckPlan::Refusal::None ? kErrorSound : cardSound(had ? "button_remove_card" : "button_add_card"));
            return keep();
        }
        if (id == "fill") return table_.fill(), sort(), refused_ = DeckPlan::Refusal::None, sound(cardSound("button_edit_deck")), keep();
        if (id == "clear") return table_.clear(), refused_ = DeckPlan::Refusal::None, sound(cardSound("button_edit_deck")), keep();
        if (id == "deal") {
            if (!table_.deal()) return sound(kErrorSound);
            leaving_ = false, focus_.clear();
            return sound(talk_.bet);
        }
        if (id == "again") return table_.again(), sort(), focus_.clear();
        if (id == "quit") return leaving_ = true, focus_.clear();
        if (id == "stay") return leaving_ = false, focus_.clear();
        if (id == "leave") {
            table_.giveUp();
            return ended();
        }
        if (id == "hurry") return table_.hurry();
        if (id == "cover") {
            for (const Choice& c : table_.choices())
                if (c.kind == Choice::Kind::Cover) table_.act(c);
            return focus_.clear();
        }
        for (const int side : {kMe, kThem})
            if (const int i = number(id, side == kMe ? "mine " : "theirs "); i >= 0 && table_.point(side, i)) focus_.clear();
    }

private:
    static std::vector<CardDef> cardsOf(DeclLibrary& decls, const Purse& purse) {
        std::vector<std::string> names;
        for (const std::string& i : purse.items())
            if (isCard(i)) names.push_back(i);
        return readCards(decls, names);
    }
    static std::vector<std::vector<CardDef>> theirs(DeclLibrary& decls, const std::vector<DeckDef>& decks) {
        std::vector<std::vector<CardDef>> all;
        for (const DeckDef& d : decks) all.push_back(readCards(decls, d.cards));
        return all;
    }
    static CardTable::Purse money(const Purse& p) {
        return {[p] { return p.count(kDollars); }, [p](int n) { n < 0 ? void(p.take(kDollars, -n)) : void(p.give(kDollars, n)); }};
    }
    static int number(const std::string& id, const char* with) {
        const size_t n = std::char_traits<char>::length(with);
        return id.compare(0, n, with) == 0 && id.size() > n && id.size() < n + 4 ? std::atoi(id.c_str() + n) : -1;
    }
    std::string words(const std::string& key) const {
        const std::string s = text_(key);
        return s.empty() || s[0] == '#' ? std::string() : s;
    }
    void keep() const {
        if (talk_.keep) talk_.keep(table_.saved());
    }

    void choose() {
        if (!table_.choose(size_t(chosen_))) return;
        refused_ = DeckPlan::Refusal::None, focus_.clear();
        sort();
        looked_ = order_.empty() ? 0 : int(order_[0]);
        sound(cardSound("menu_item_selection"));
    }
    // The cards of the deck come first. Only when the page opens, so that nothing moves under the finger.
    void sort() {
        order_.resize(table_.owned().size());
        for (size_t i = 0; i < order_.size(); ++i) order_[i] = i;
        std::stable_partition(order_.begin(), order_.end(), [&](size_t i) { return table_.deck().has(table_.owned()[i].name); });
    }
    void goBack() {
        table_.back();
        focus_.clear();
        sound(cardSound("menu_window_down"));
    }
    void ended() {
        leaving_ = false, focus_.clear();
        const Result r = table_.result();
        if (r == Result::Tied) return;
        sound(r == Result::Won ? talk_.win : talk_.lose);
        if (r == Result::Won) {
            deed("table/cards");
            // Teague's deck of the hardest kind; the name is all that tells whose it is.
            if (const DeckDef& his = table_.opponent(); his.difficulty >= 2 && his.name.find("teague") != std::string::npos) deed("RAGE_STAT_MINIGAME_BEAT_TEAGUES_HARDEST_DECK");
        }
        if (talk_.over) talk_.over(r == Result::Won);
    }
    void tell(const Event& e) {
        using Type = Event::Type;
        switch (e.type) {
        case Type::Laid: return sound(cardSound("card_fromdeck_to_table"));
        case Type::Exploded: return sound(cardSound("action_attack_grenade"));
        case Type::Attacked: return sound(cardSound(attackSound(table_.attackKind(e.side, e.place))));
        case Type::Healed: return sound(cardSound("action_heal"));
        case Type::Stunned: return sound(cardSound("action_stunned"));
        case Type::Covered: return sound(cardSound("action_take_cover"));
        case Type::Died: return sound(cardSound("card_death"));
        case Type::Turn:
        case Type::Hurt:
        case Type::Dodged:
        case Type::Missed:
        case Type::Over: return;
        }
    }

    // ---- Pictures of cards. The art has a strip for the name at the top, and at the bottom places for the damage, the
    // points and the health.
    void card(Page& p, const std::string& id, Box at, const CardDef& c, int damage, int health, Tone tone, bool enabled, bool chosen, bool scrolls, bool points, std::string state) const {
        Widget w;
        w.kind = Kind::Tile, w.id = id, w.at = at, w.picture = c.picture, w.tone = tone, w.enabled = enabled, w.chosen = chosen, w.scrolls = scrolls, w.side = std::move(state);
        w.text = words(c.title) + ", " + std::to_string(health) + " health, " + (c.heal > 0 ? "heals " + std::to_string(c.heal) : std::to_string(damage) + " damage") + (points ? ", " + std::to_string(c.points) + " points" : "");
        p.widgets.push_back(w);
        const auto put = [&](const char* what, float x, float y, float wide, float high, const std::string& s, float size, Tone t) {
            Widget l = textAt(id + what, {at.x + x * at.w, at.y + y * at.h, wide * at.w, high * at.h}, s, size * at.h, 2, tone == Tone::Dim ? Tone::Dim : t, 0);
            l.scrolls = scrolls, l.edged = std::string_view(what) != " name";  // that one has a dark strip
            p.widgets.push_back(std::move(l));
        };
        put(" name", 0.06f, 0.05f, 0.88f, 0.1f, words(c.title), 0.075f, Tone::Plain);
        const std::string does = c.explosive() ? std::to_string(c.value) : c.heal > 0 ? "+" + std::to_string(c.heal) : damage > 0 ? std::to_string(damage) : "-";
        put(" damage", 0.03f, 0.8f, 0.32f, 0.16f, does, 0.12f, damage > c.damage ? Tone::Good : Tone::Plain);
        if (points) put(" points", 0.35f, 0.88f, 0.3f, 0.11f, std::to_string(c.points), 0.085f, Tone::Plain);
        put(" health", 0.65f, 0.8f, 0.32f, 0.16f, std::to_string(health), 0.12f, health < c.health ? Tone::Bad : health > c.health ? Tone::Good : Tone::Plain);
    }

    // What the card does, in a few words.
    std::string about(const CardDef& c) const {
        std::string s;
        if (c.explosive()) s = "Explodes when you play it.";
        else if (c.vehicle()) s = "The other side shoots at it first. Does not attack.";
        else if (c.heal > 0) s = "Heals another card. Does not attack.";
        else if (c.attack == CardDef::Attack::Across) s = "Hits the card opposite.";
        else if (c.attack == CardDef::Attack::Choose) s = "Hits any card, but vehicles first.";
        else if (c.attack == CardDef::Attack::All) s = "Hits all cards of the other side.";
        if (c.special == CardDef::Special::Dodge) s += "\nSometimes dodges.";
        if (const std::string note = words(c.note); !note.empty()) s += (s.empty() ? "" : "\n") + note;
        return s;
    }

    // ---- Pages.

    Page opponents(Page p, const Box& body) {
        const int count = int(table_.opponents().size());
        chosen_ = std::clamp(chosen_, 0, std::max(0, count - 1));
        const float left = body.w * 0.46f, row = 60;
        p.list = {body.x, body.y, left, body.h};
        p.listHeight = float(count) * (row + 8);
        for (int i = 0; i < count; ++i) {
            const DeckDef& d = table_.opponents()[size_t(i)];
            Widget w;
            w.kind = Kind::Row, w.id = "deck " + std::to_string(i), w.at = {0, float(i) * (row + 8), left, row}, w.scrolls = true, w.picture = kDeckPicture, w.size = 17, w.weight = 1;
            w.text = called(size_t(i)), w.detail = std::to_string(deckPoints(d.difficulty)) + " points for your deck", w.side = dollars(d.cost);
            if (!table_.affordable(size_t(i))) w.detail = "Not enough money";
            w.chosen = i == chosen_, w.tone = table_.affordable(size_t(i)) ? Tone::Accent : Tone::Bad;
            p.widgets.push_back(std::move(w));
        }
        const Box side{body.x + left + 14, body.y, body.w - left - 14, body.h - kFoot - kGap}, in{side.x + 16, side.y + 12, side.w - 32, side.h - 24};
        p.widgets.push_back(surface("about", side));
        if (count == 0) {
            p.widgets.push_back(textAt("nobody", in, "Nobody here has any cards.", 17, 1, Tone::Plain, 0, 2));
        } else {
            const DeckDef& d = table_.opponents()[size_t(chosen_)];
            const std::string who = talk_.opponent.empty() ? "Your opponent" : talk_.opponent;
            p.widgets.push_back(textAt("who", {in.x, in.y, in.w, 28}, who + ", " + called(size_t(chosen_)), 20, 2));
            p.widgets.push_back(textAt("stakes", {in.x, in.y + 32, in.w, 58}, "You pay " + dollars(d.cost) + ". Win and you get " + dollars(2 * int64_t(d.cost)) + ". After a tie you get your money back.", 15, 0, Tone::Dim, -1, 3));
            odds(p, {in.x, in.y + 94, in.w, 40}, size_t(chosen_));
        }
        const float half = (side.w - kGap) / 2, y = body.bottom() - kFoot;
        p.widgets.push_back(buttonAt("rules", {side.x, y, half, kFoot}, "Rules", "X", true, Tone::Dim));
        p.widgets.push_back(buttonAt("choose", {side.x + half + kGap, y, half, kFoot}, "Choose cards", "A", count > 0));
        return finish(std::move(p), "deck " + std::to_string(chosen_));
    }

    // The difficulty, and which one if there are several of it.
    std::string called(size_t which) const {
        const auto level = [&](size_t i) { return std::clamp(table_.opponents()[i].difficulty, 0, 2); };
        int same = 0, before = 0;
        for (size_t i = 0; i < table_.opponents().size(); ++i)
            if (level(i) == level(which)) ++same, before += i < which;
        return kLevels[level(which)] + (same > 1 ? " " + std::to_string(before + 1) : std::string());
    }

    void odds(Page& p, Box at, size_t which) {
        const int n = table_.chance(which);
        // So that nobody loses money without knowing.
        p.widgets.push_back(n < 0 ? textAt("odds", at, "There are no cards in your deck.", 15, 1, Tone::Bad, -1, 2)
                                  : textAt("odds", at, "Your deck wins about " + std::to_string(n) + " of 100 games.", 15, 1, n >= 50 ? Tone::Good : n >= 25 ? Tone::Accent : Tone::Bad, -1, 2));
    }

    Page rules(Page p, const Box& body) {
        const float left = body.w * 0.4f, row = 48;
        p.list = {body.x, body.y, left, body.h};
        p.listHeight = float(kRules) * (row + 6);
        for (int i = 0; i < kRules; ++i) {
            Widget w;
            w.kind = Kind::Row, w.id = "rule " + std::to_string(i), w.at = {0, float(i) * (row + 6), left, row}, w.scrolls = true, w.picture = kDeckPicture, w.size = 15, w.weight = 1, w.chosen = i == rule_;
            w.text = words("#str_swf_cardgame_heading_" + std::to_string(i));
            if (w.text.empty()) w.text = std::to_string(i + 1);
            p.widgets.push_back(std::move(w));
        }
        const Box side{body.x + left + 14, body.y, body.w - left - 14, body.h - kFoot - kGap};
        p.widgets.push_back(surface("about", side));
        // The first is the longest, and does not fit in larger letters on the smallest phones.
        p.widgets.push_back(textAt("chapter", {side.x + 16, side.y + 12, side.w - 32, side.h - 24}, words("#str_swf_cardgame_tut_" + std::to_string(rule_)), side.h < 200 ? 13 : 16, 0, Tone::Plain, -1, 14));
        p.widgets.push_back(buttonAt("back", {side.x, body.bottom() - kFoot, side.w, kFoot}, "Back", "B", true, Tone::Dim));
        return finish(std::move(p), "rule 0");
    }

    Page deck(Page p, const Box& body) {
        const std::vector<CardDef>& own = table_.owned();
        const DeckPlan& plan = table_.deck();
        const float right = std::clamp(body.w * 0.34f, 210.0f, 300.0f);
        p.list = {body.x, body.y, body.w - right - 14, body.h};
        const float tall = std::clamp(body.h * 0.52f, 110.0f, 190.0f), wide = tall * kShape;
        const int across = std::max(1, int((p.list.w + 10) / (wide + 10)));
        const float step = p.list.w / float(across);
        for (size_t k = 0; k < own.size(); ++k) {
            const size_t i = order_[k];
            const bool in = plan.has(own[i].name), fits = in || plan.check(own[i]) == DeckPlan::Refusal::None;
            const Box at{step * float(int(k) % across) + (step - wide) / 2, 4 + (tall + 10) * float(int(k) / across), wide, tall};
            const std::string id = "own " + std::to_string(i);
            card(p, id, at, own[i], own[i].damage, own[i].health, fits ? Tone::Plain : Tone::Dim, true, in, true, true, in ? "in your deck" : fits ? "" : "not enough points left");
            if (!in) continue;
            Widget mark = symbol(id + " in", {at.right() - 24, at.y - 4, 26, 26}, "checkmark.circle.fill", Tone::Good);
            mark.scrolls = true;
            p.widgets.push_back(std::move(mark));
        }
        p.listHeight = 8 + (tall + 10) * float((int(own.size()) + across - 1) / across);
        if (own.empty()) p.widgets.push_back(textAt("none", {p.list.x, p.list.y, p.list.w, 60}, "You have no cards. Shops sell a set of them, and you can find more out in the world.", 16, 0, Tone::Dim, -1, 3));

        const float x = body.right() - right, y = body.bottom() - kFoot, small = (right - kGap) / 2;
        const Box side{x, body.y, right, body.h - 2 * kFoot - 2 * kGap};
        p.widgets.push_back(surface("about", side));
        const float in = side.x + 14, room = side.w - 28;
        const int cards = int(plan.cards().size());
        p.widgets.push_back(textAt("spent", {in, side.y + 8, room, 24}, std::to_string(plan.spent()) + " of " + std::to_string(plan.limit()) + " points", 16, 2));
        p.widgets.push_back(textAt("cards", {in, side.y + 8, room, 24}, ofCards(cards), 14, 1, Tone::Dim, 1));
        odds(p, {in, side.y + 34, room, 40}, table_.chosen());
        const float below = side.y + 80;
        if (refused_ != DeckPlan::Refusal::None) {
            p.widgets.push_back(textAt("refused", {in, below, room, side.bottom() - below - 8}, refused_ == DeckPlan::Refusal::Full ? "A deck can have " + std::to_string(kDeckCards) + " cards. Take one out first." : "Not enough points left. Take one out first.", 14, 1, Tone::Bad, -1, 4));
        } else if (size_t(looked_) < own.size()) {
            const CardDef& c = own[size_t(looked_)];
            p.widgets.push_back(textAt("card name", {in, below, room, 22}, words(c.title), 16, 1));
            p.widgets.push_back(textAt("card about", {in, below + 24, room, side.bottom() - below - 30}, about(c), 13, 0, Tone::Dim, -1, 6));
        }
        p.widgets.push_back(buttonAt("fill", {x, y - kGap - kFoot, small, kFoot}, "Best cards", "X", !own.empty(), Tone::Dim));
        p.widgets.push_back(buttonAt("clear", {x + small + kGap, y - kGap - kFoot, small, kFoot}, "Clear", "", cards > 0, Tone::Dim));
        const CardTable::Trouble no = table_.trouble();
        p.widgets.push_back(buttonAt("deal", {x + 60 + kGap, y, right - 60 - kGap, kFoot}, no == CardTable::Trouble::NoMoney ? "Not enough money" : "Play for " + dollars(table_.opponent().cost), "Y", no == CardTable::Trouble::None));
        Widget back = buttonAt("back", {x, y, 60, kFoot}, "Back", "", true, Tone::Dim);
        back.picture = "chevron.left";
        p.widgets.push_back(std::move(back));
        return finish(std::move(p), own.empty() ? "back" : "own " + std::to_string(order_[0]));
    }

    Page match(Page p, const Box& body) {
        const bool over = table_.stage() == Stage::Over;
        // One cannot just walk away from the table.
        if (!over) p.widgets.erase(std::remove_if(p.widgets.begin(), p.widgets.end(), [](const Widget& w) { return w.id == "close"; }), p.widgets.end());
        const float right = std::clamp(body.w * 0.3f, 190.0f, 270.0f), left = body.w - right - 14;
        const float gap = 10, tall = std::min((body.h - gap) / 2, (left / kCardPlaces - gap) / kShape), wide = tall * kShape, step = left / kCardPlaces;
        const std::vector<Choice> choices = table_.choices();
        const int acting = table_.acting();
        const Event* now = table_.showing();
        const bool waits = acting >= 0 && !leaving_;
        const auto can = [&](int side, int place) {
            return waits && std::any_of(choices.begin(), choices.end(), [&](const Choice& c) {
                       return c.kind == Choice::Kind::Attack ? side == kThem && (c.target < 0 ? table_.at(kThem, place).card != nullptr : c.target == place) : c.kind == Choice::Kind::Heal && side == kMe && c.target == place;
                   });
        };
        std::string first;
        for (const int side : {kThem, kMe})
            for (int i = 0; i < kCardPlaces; ++i) {
                const CardTable::Shown& s = table_.at(side, i);
                const std::string id = (side == kMe ? "mine " : "theirs ") + std::to_string(i);
                Box at{body.x + step * float(i) + (step - wide) / 2, side == kThem ? body.y : body.y + tall + gap, wide, tall};
                if (!s.card) {
                    p.widgets.push_back(surface(id + " place", at));
                    continue;
                }
                const bool about = now && now->side == side && now->place == i, hit = about && (now->type == Event::Type::Hurt || now->type == Event::Type::Died), target = can(side, i);
                // Whoever acts leans towards the other side, whoever is hit shakes.
                if (about && now->type == Event::Type::Attacked) at.y += (side == kThem ? 1.0f : -1.0f) * 0.12f * tall * std::sin(table_.progress() * kPi);
                if (hit) at.x += 0.04f * wide * std::sin(table_.progress() * 25) * (1 - table_.progress());
                Tone tone = target ? Tone::Accent : Tone::Plain;
                if (hit) tone = Tone::Bad;
                else if (about && now->type == Event::Type::Healed) tone = Tone::Good;
                else if (about && now->type == Event::Type::Died) tone = Tone::Dim;
                card(p, id, at, *s.card, s.damage, s.health, tone, target, side == kMe && i == acting, false, false,
                     std::string(side == kMe ? "yours" : "theirs") + (side == kMe && i == acting ? ", its turn" : "") + (target ? ", can be chosen" : "") + (s.covered ? ", in cover" : "") + (s.stunned ? ", stunned" : ""));
                // Not by the color of the edge alone.
                if (target) p.widgets.push_back(symbol(id + " target", {at.x + wide * 0.36f, at.y + tall * 0.56f, wide * 0.28f, wide * 0.28f}, side == kThem ? "scope" : "cross.fill", Tone::Accent));
                if (target && (first.empty() || side == kThem)) first = first.empty() ? id : first;
                if (s.covered) p.widgets.push_back(symbol(id + " cover", {at.x + wide * 0.3f, at.y + tall * 0.32f, wide * 0.4f, wide * 0.4f}, "shield.lefthalf.filled", Tone::Plain));
                if (s.stunned) p.widgets.push_back(symbol(id + " stun", {at.x + wide * 0.62f, at.y + tall * 0.16f, wide * 0.3f, wide * 0.3f}, "zzz", Tone::Accent));
                if (!about) continue;
                using Type = Event::Type;
                std::string say;
                if (now->type == Type::Hurt) say = "-" + std::to_string(now->value);
                else if (now->type == Type::Healed) say = "+" + std::to_string(now->value);
                else if (now->type == Type::Dodged) say = "Dodged";
                else if (now->type == Type::Stunned || now->type == Type::Missed) say = "Stunned";
                else if (now->type == Type::Exploded) say = "Boom";
                if (say.empty()) continue;
                const bool number = now->type == Type::Hurt || now->type == Type::Healed;
                p.widgets.push_back(textAt(id + " floats", {at.x, at.y + tall * (0.5f - 0.2f * table_.progress()), wide, tall * 0.25f}, say, number ? tall * 0.22f : tall * 0.13f, 2, now->type == Type::Hurt ? Tone::Bad : now->type == Type::Healed ? Tone::Good : Tone::Accent, 0));
                p.widgets.back().edged = true;
            }

        const float x = body.right() - right, y = body.bottom() - kFoot;
        const Box side{x, body.y, right, body.h - (over || leaving_ ? 1 : 2) * (kFoot + kGap) + (over || leaving_ ? 0 : kGap - 8)};
        p.widgets.push_back(surface("about", side));
        const float in = side.x + 14, room = side.w - 28;
        const std::string who = talk_.opponent.empty() ? "Opponent" : talk_.opponent;
        p.widgets.push_back(textAt("left theirs", {in, side.y + 8, room, 20}, who + ": " + ofCards(table_.waiting(kThem)) + " left", 13, 0, Tone::Dim));
        p.widgets.push_back(textAt("left mine", {in, side.y + 28, room, 20}, "You: " + ofCards(table_.waiting(kMe)) + " left", 13, 0, Tone::Dim));
        std::string head, more;
        Tone tone = Tone::Plain;
        if (over) {
            const Result r = table_.result();
            head = r == Result::Won ? "You win" : r == Result::Lost ? "You lose" : "A tie", tone = r == Result::Won ? Tone::Good : r == Result::Lost ? Tone::Bad : Tone::Plain;
            more = r == Result::Lost ? "You lost your " + dollars(table_.opponent().cost) + "." : "You get " + dollars(table_.won()) + ".";
        } else if (leaving_) {
            head = "Give up?", more = "You will lose your " + dollars(table_.opponent().cost) + ".";
        } else if (acting >= 0) {
            const CardDef& c = *table_.at(kMe, acting).card;
            const bool heals = c.heal > 0, aims = !first.empty();
            head = words(c.title);
            more = !aims ? "It cannot reach anyone. Take cover." : heals ? "Choose the card it heals." : c.attack == CardDef::Attack::Choose ? "Choose the card it hits." : "Choose the card it hits.";
            if (const std::string note = words(c.note); !note.empty()) more += "\n" + note;
        } else {
            const int whose = now ? now->side : kThem;
            head = "Round " + std::to_string(std::max(1, table_.round()));
            more = whose == kMe ? "Your side acts." : who + " acts.";
        }
        p.widgets.push_back(textAt("head", {in, side.y + 54, room, 26}, head, 19, 2, tone, -1));
        p.widgets.push_back(textAt("more", {in, side.y + 82, room, side.h - 90}, more, 14, 0, Tone::Plain, -1, 6));
        const float small = (right - kGap) / 2;
        if (over) {
            p.widgets.push_back(buttonAt("back", {x, y, small, kFoot}, "Back", "B", true, Tone::Dim));
            p.widgets.push_back(buttonAt("again", {x + small + kGap, y, small, kFoot}, "Play again", "A"));
            first = "again";
        } else if (leaving_) {
            p.widgets.push_back(buttonAt("leave", {x, y, small, kFoot}, "Give up", "", true, Tone::Dim));
            p.widgets.push_back(buttonAt("stay", {x + small + kGap, y, small, kFoot}, "Continue", "B"));
            first = "stay";
        } else {
            const bool cover = waits && std::any_of(choices.begin(), choices.end(), [](const Choice& c) { return c.kind == Choice::Kind::Cover; });
            // Cover is a choice only where there is nothing better to do.
            if (waits) p.widgets.push_back(buttonAt("cover", {x, y - kFoot - 8, right, kFoot}, "Take cover", "X", cover));
            else p.widgets.push_back(buttonAt("hurry", {x, y - kFoot - 8, right, kFoot}, "Continue", "A", true, Tone::Dim));
            p.widgets.push_back(buttonAt("quit", {x, y, right, kFoot}, "Give up", "B", true, Tone::Dim));
            if (first.empty()) first = waits ? "cover" : "hurry";
        }
        return finish(std::move(p), first);
    }

    Purse purse_;
    TextSource text_;
    CardTalk talk_;
    CardTable table_;
    std::vector<size_t> order_;  // of the cards on the page
    int chosen_ = 0, looked_ = 0, rule_ = 0;
    bool rules_ = false, leaving_ = false;
    DeckPlan::Refusal refused_ = DeckPlan::Refusal::None;
};

class SaleScreen : public Screen {
public:
    SaleScreen(const Purse& purse, SaleOffer offer, std::function<void()> bought) : purse_(purse), offer_(std::move(offer)), bought_(std::move(bought)) {}
    Page page(const ScreenSize& size) override {
        Box body;
        Page p = beginPage(size, offer_.title, dollars(purse_.count(kDollars)), body);
        const Box side{body.x, body.y, body.w, body.h - kFoot - kGap};
        p.widgets.push_back(surface("about", side));
        const float mark = std::min(96.0f, side.h * 0.4f);
        Widget w;
        w.kind = Kind::Picture, w.id = "picture", w.at = {side.x + (side.w - mark) / 2, side.y + side.h * 0.12f, mark, mark}, w.picture = offer_.picture;
        if (!w.picture.empty()) p.widgets.push_back(std::move(w));
        p.widgets.push_back(textAt("text", {side.x + 20, side.y + side.h * 0.12f + mark + 10, side.w - 40, side.h * 0.88f - mark - 20}, offer_.text, 17, 1, Tone::Plain, 0, 3));
        const float half = (body.w - kGap) / 2, y = body.bottom() - kFoot;
        const bool can = purse_.count(kDollars) >= offer_.price;
        p.widgets.push_back(buttonAt("no", {body.x, y, half, kFoot}, "No", "B", true, Tone::Dim));
        p.widgets.push_back(buttonAt("yes", {body.x + half + kGap, y, half, kFoot}, can ? "Buy for " + dollars(offer_.price) : "Not enough money", "A", can));
        return finish(std::move(p), "yes");
    }

protected:
    void pressed(const std::string& id) override {
        if (id == "yes" && purse_.count(kDollars) < offer_.price) return;
        close();
        if (id == "yes") bought_();
    }
    bool shortcut(PadKey k) override { return k == PadKey::B && (press("no"), true); }

private:
    Purse purse_;
    SaleOffer offer_;
    std::function<void()> bought_;
};

}  // namespace

std::unique_ptr<Screen> makeCardScreen(DeclLibrary& decls, const Purse& purse, TextSource text, const std::vector<DeckDef>& decks, uint32_t seed, const CardTable::Decks& saved, CardTalk talk) {
    return std::make_unique<CardScreen>(decls, purse, std::move(text), decks, seed, saved, std::move(talk));
}
std::unique_ptr<Screen> makeSaleScreen(const Purse& purse, SaleOffer offer, std::function<void()> bought) { return std::make_unique<SaleScreen>(purse, std::move(offer), std::move(bought)); }

}  // namespace rage::game
