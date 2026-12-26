// The cards and decks of the card game, as the game's decls describe them, and the building of a deck.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "engine/game/world/decl_library.h"

namespace rage::game {

constexpr int kDeckCards = 12;  // the most in a deck of the player's; the game's own explanation says so

struct CardDef {
    enum class Attack : uint8_t {
        None,
        Across,  // a club or the like: only what lies opposite
        Choose,  // anything that shoots or throws: whatever one likes, but vehicles first
        All,     // everything the other side has on the table
    };
    enum class Special : uint8_t {
        None,
        Vehicle,           // draws all the shots
        ExplodeAll, ExplodeVehicles, ExplodeMachines,  // `value` to those of the other side when it is laid out; then it is gone
        BoostDamage, BoostHealth, BoostBoth,           // `value` more for the others of `boosted` on its side
        HealAll,           // `value` to its whole side when it attacks
        Splash,            // `value` to the neighbours of what it hits
        Stun, Dodge,       // now and then
        Armor,             // takes `value` less from every hit
    };
    std::string name;     // of the decl, lower case; it is also the item that the player owns
    std::string title, note, picture;  // two string keys and a material; the note may be empty
    std::string faction;  // CARD_FACTION_...
    std::string kind;     // CARDATTACK_..., for the sound and the look of it
    int health = 1, points = 0, damage = 0;
    Attack attack = Attack::None;
    Special special = Special::None;
    int value = 0;
    std::string boosted;  // a faction
    int heal = 0;         // what it gives back to another card, instead of attacking
    bool machine = false;
    bool careless = false;  // picks its target at random when the game plays it

    bool explosive() const { return special == Special::ExplodeAll || special == Special::ExplodeVehicles || special == Special::ExplodeMachines; }
    bool vehicle() const { return special == Special::Vehicle; }
};
bool isCard(const std::string& item);  // by its name
bool readCard(DeclLibrary& decls, const std::string& name, CardDef& out);  // false if there is no such card
// Those that can be read. The names of the others go to `missing`, if given.
std::vector<CardDef> readCards(DeclLibrary& decls, const std::vector<std::string>& names, std::vector<std::string>* missing = nullptr);
// The names of all there are to collect.
std::vector<std::string> allCards(DeclLibrary& decls);

// A deck that somebody plays with.
struct DeckDef {
    std::string name;
    int difficulty = 0;  // 0..2
    int cost = 0;        // what a game against it costs
    std::vector<std::string> cards;
};
bool readDeck(DeclLibrary& decls, const std::string& name, DeckDef& out);
// The decks among what somebody carries, given the fields of his entity. Easy ones first.
std::vector<DeckDef> decksOf(DeclLibrary& decls, const Field& owner);

// What the player may spend on a deck. The game says so in words only, so the numbers are written down here.
int deckPoints(int difficulty);

// An easy opponent goes easy on a beginner: whoever cannot fill a deck yet, because all the cards he owns come to fewer
// points than one may hold, meets only a part of the other's, drawn anew for each game. It is worth up to kEasePoints
// more than his cards and has no fewer of them than his deck. The data knows nothing of this: with all of the cards of
// even the weakest deck against him, the set that one starts with would never win.
constexpr int kEasePoints = 15;
std::vector<CardDef> easedDeck(std::vector<CardDef> theirs, int difficulty, const std::vector<CardDef>& owned, size_t mine, uint32_t seed);

// The player's deck while it is built. There is one of each card.
class DeckPlan {
public:
    explicit DeckPlan(int points = 0) : limit_(points) {}
    enum class Refusal : uint8_t { None, Full, TooDear, Twice };
    Refusal check(const CardDef& card) const;
    bool add(const CardDef& card);  // false if check() has something against it
    bool remove(const std::string& name);
    void clear() { cards_.clear(); }
    bool has(const std::string& name) const;
    const std::vector<CardDef>& cards() const { return cards_; }
    std::vector<std::string> names() const;
    int spent() const;
    int left() const { return limit_ - spent(); }
    int limit() const { return limit_; }
    // Fills up what is left with a sensible choice, for those who would rather play.
    void fill(const std::vector<CardDef>& owned);

private:
    int limit_;
    std::vector<CardDef> cards_;
};

}  // namespace rage::game
