#include "engine/game/cards/card_data.h"

#include <algorithm>
#include <numeric>
#include <random>

namespace rage::game {
namespace {

bool startsWith(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }

const Field* editOf(DeclLibrary& decls, const char* type, const std::string& name) {
    const Field* d = decls.find(type, name);
    return d ? d->find("edit") : nullptr;
}

int whole(const Field& f, const char* key, int fallback, int least, int most) {
    return int(std::clamp(f.number(key, fallback), double(least), double(most)));
}

CardDef::Attack attackOf(const std::string& kind) {
    if (kind.empty() || kind == "CARDATTACK_NONE") return CardDef::Attack::None;
    if (kind == "CARDATTACK_SMASH") return CardDef::Attack::All;
    for (const char* near : {"CARDATTACK_BANDITCLUB", "CARDATTACK_MUTANTCLUB", "CARDATTACK_BONESTICK"})
        if (kind == near) return CardDef::Attack::Across;
    return CardDef::Attack::Choose;
}

void readSpecial(const std::string& text, CardDef& c) {
    using S = CardDef::Special;
    static constexpr struct {
        const char* name;
        S special;
    } kNames[] = {
        {"CARDSPECIAL_SHIELD", S::Vehicle},
        {"CARDSPECIAL_WAIT_DESTRUCT", S::ExplodeAll},
        {"CARDSPECIAL_WAIT_DESTRUCT_VEHICLE", S::ExplodeVehicles},
        {"CARDSPECIAL_WAIT_DESTRUCT_MECH", S::ExplodeMachines},
        {"CARDSPECIAL_HEAL_AND_ATTACK", S::HealAll},
        {"CARDSPECIAL_DAMAGE_SPLASH", S::Splash},
        {"CARDSPECIAL_STUN", S::Stun},
        {"CARDSPECIAL_DODGE", S::Dodge},
        {"CARDSPECIAL_BLOCK_DAMAGE", S::Armor},
    };
    for (const auto& n : kNames)
        if (text == n.name) c.special = n.special;
    static constexpr struct {
        const char* prefix;
        S special;
    } kBoosts[] = {
        {"CARDSPECIAL_BOOST_HEALTH_DAMAGE_", S::BoostBoth},  // before the shorter one
        {"CARDSPECIAL_BOOST_HEALTH_", S::BoostHealth},
        {"CARDSPECIAL_BOOST_DAMAGE_", S::BoostDamage},
    };
    for (const auto& b : kBoosts)
        if (startsWith(text, b.prefix)) {
            c.special = b.special;
            c.boosted = "CARD_FACTION_" + text.substr(std::string(b.prefix).size());
            break;
        }
}

}  // namespace

// Some who make their side stronger do not say so in the data, and one says something else. The game has the words for it.
static std::string noteOf(const CardDef& c, const std::string& said) {
    using S = CardDef::Special;
    static constexpr struct {
        S special;
        const char* boosted;
        int value;
        const char* words;
    } kWords[] = {
        {S::BoostDamage, "CARD_FACTION_SETTLER", 1, "#str_swf_cardgame_settler_boost"},
        {S::BoostHealth, "CARD_FACTION_SETTLER", 1, "#str_swf_cardgame_mayor_boost"},
        {S::BoostDamage, "CARD_FACTION_MUTANT", 2, "#str_swf_cardgame_stiles_boost"},
    };
    for (const auto& w : kWords)
        if (c.special == w.special && c.boosted == w.boosted && c.value == w.value) return w.words;
    return said;
}

bool isCard(const std::string& item) { return startsWith(lowerName(item), "inventory/collectorcard/"); }

bool readCard(DeclLibrary& decls, const std::string& name, CardDef& out) {
    const std::string n = lowerName(name);
    const Field* e = isCard(n) ? editOf(decls, "collectorcard", n) : nullptr;
    if (!e) return false;
    CardDef c;
    c.name = n;
    c.title = e->text("cardName", e->text("displayName"));
    c.note = e->text("specialDesc");
    c.picture = e->text("cardImage");
    c.faction = e->text("faction", "CARD_FACTION_NEUTRAL");
    c.kind = e->text("attackType");
    c.health = whole(*e, "cardHealth", 1, 1, 999);
    c.points = whole(*e, "cardPoints", 0, 0, 9999);
    c.damage = whole(*e, "cardDamage", 0, 0, 999);
    c.attack = c.damage > 0 ? attackOf(c.kind) : CardDef::Attack::None;
    c.value = whole(*e, "specialValue", 0, 0, 999);
    readSpecial(e->text("special"), c);
    c.note = noteOf(c, c.note);
    if (e->boolean("helpful")) c.heal = whole(*e, "helpValue", 0, 0, 999);
    c.machine = e->boolean("mechanical");
    c.careless = e->boolean("targetRandom");
    out = std::move(c);
    return true;
}

std::vector<CardDef> readCards(DeclLibrary& decls, const std::vector<std::string>& names, std::vector<std::string>* missing) {
    std::vector<CardDef> out;
    for (const std::string& n : names) {
        CardDef c;
        if (readCard(decls, n, c)) out.push_back(std::move(c));
        else if (missing) missing->push_back(n);
    }
    return out;
}

std::vector<std::string> allCards(DeclLibrary& decls) {
    const Field* e = editOf(decls, "inventoryitem", "inventory/spdatacollection/collectorcards");
    std::vector<std::string> out;
    if (e)
        for (const std::string& n : e->names("giveItemsOnReceive"))
            if (isCard(n)) out.push_back(lowerName(n));
    return out;
}

bool readDeck(DeclLibrary& decls, const std::string& name, DeckDef& out) {
    const std::string n = lowerName(name);
    const Field* e = editOf(decls, "carddeck", n);
    if (!e) return false;
    out = {n, whole(*e, "difficulty", 0, 0, 2), whole(*e, "playCost", 0, 0, 1000000), {}};
    for (const std::string& c : e->names("cardList")) out.cards.push_back(lowerName(c));
    return !out.cards.empty();
}

std::vector<DeckDef> decksOf(DeclLibrary& decls, const Field& owner) {
    std::vector<DeckDef> out;
    for (const Field* item : owner.list("startingInventory")) {
        const std::string name = item->text("inventoryDecl");
        DeckDef d;
        // Everything else he has is named by its path.
        if (!name.empty() && name.find('/') == std::string::npos && readDeck(decls, name, d)) out.push_back(std::move(d));
    }
    std::stable_sort(out.begin(), out.end(), [](const DeckDef& a, const DeckDef& b) { return a.difficulty < b.difficulty; });
    return out;
}

int deckPoints(int difficulty) { return difficulty <= 0 ? 75 : difficulty == 1 ? 125 : 250; }

std::vector<CardDef> easedDeck(std::vector<CardDef> theirs, int difficulty, const std::vector<CardDef>& owned, size_t mine, uint32_t seed) {
    const auto worth = [](const std::vector<CardDef>& cards) {
        return std::accumulate(cards.begin(), cards.end(), 0, [](int sum, const CardDef& c) { return sum + c.points; });
    };
    const int most = worth(owned) + kEasePoints;
    if (difficulty > 0 || worth(owned) >= deckPoints(0)) return theirs;
    std::mt19937 rng(seed);
    for (int points = worth(theirs); points > most && theirs.size() > std::max<size_t>(1, mine);) {
        const auto out = theirs.begin() + std::ptrdiff_t(rng() % theirs.size());
        points -= out->points;
        theirs.erase(out);
    }
    return theirs;
}

DeckPlan::Refusal DeckPlan::check(const CardDef& card) const {
    if (has(card.name)) return Refusal::Twice;
    if (int(cards_.size()) >= kDeckCards) return Refusal::Full;
    return card.points > left() ? Refusal::TooDear : Refusal::None;
}

bool DeckPlan::add(const CardDef& card) {
    if (check(card) != Refusal::None) return false;
    cards_.push_back(card);
    return true;
}

bool DeckPlan::remove(const std::string& name) {
    const auto it = std::find_if(cards_.begin(), cards_.end(), [&](const CardDef& c) { return c.name == name; });
    if (it == cards_.end()) return false;
    cards_.erase(it);
    return true;
}

bool DeckPlan::has(const std::string& name) const {
    return std::any_of(cards_.begin(), cards_.end(), [&](const CardDef& c) { return c.name == name; });
}

std::vector<std::string> DeckPlan::names() const {
    std::vector<std::string> out;
    for (const CardDef& c : cards_) out.push_back(c.name);
    return out;
}

int DeckPlan::spent() const {
    int n = 0;
    for (const CardDef& c : cards_) n += c.points;
    return n;
}

void DeckPlan::fill(const std::vector<CardDef>& owned) {
    // Points are what a card is worth, so the task is to spend them all, on cards that fight. Those are chosen
    // by the best sum for every number of cards and points: worth[k][p], exact and quick for so few.
    struct Pick {
        int worth = -1;
        std::vector<size_t> cards;
    };
    const int room = kDeckCards - int(cards_.size()), points = std::clamp(left(), 0, 1000);
    if (room <= 0) return;
    std::vector<std::vector<Pick>> best(size_t(room) + 1, std::vector<Pick>(size_t(points) + 1));
    best[0][0].worth = 0;
    for (size_t i = 0; i < owned.size(); ++i) {
        const CardDef& c = owned[i];
        if (has(c.name) || c.points > points) continue;
        // Among equal sums, cards that hit hard come first, then sturdy ones.
        const int worth = c.points * 10 + (c.attack != CardDef::Attack::None ? c.damage * 6 : c.explosive() ? c.value * 4 : 0) + c.health * 2;
        for (int k = room; k-- > 0;)
            for (int p = points - c.points; p >= 0; --p) {
                const Pick& from = best[size_t(k)][size_t(p)];
                Pick& to = best[size_t(k) + 1][size_t(p + c.points)];
                if (from.worth < 0 || from.worth + worth <= to.worth) continue;
                to = from;
                to.worth += worth;
                to.cards.push_back(i);
            }
    }
    const Pick* top = nullptr;
    for (const auto& row : best)
        for (const Pick& p : row)
            if (p.worth >= 0 && (!top || p.worth > top->worth)) top = &p;
    if (!top) return;
    const std::vector<size_t> cards = top->cards;
    for (const size_t i : cards) add(owned[i]);
}

}  // namespace rage::game
