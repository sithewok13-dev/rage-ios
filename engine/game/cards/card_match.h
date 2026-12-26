// One game of cards. No drawing and no input: a screen asks whose turn it is and what the card can do, and shows
// what happened from the events.
//
//   CardMatch match(mine, theirs, seed);
//   while (match.result() == CardMatch::Result::Running) {
//       show(match.takeEvents());
//       match.play(match.side() == kMe ? ask(match.choices()) : match.advise(difficulty));
//   }
//
// What the game itself says about the rules, in the words of its explanation:
//  - whoever has no cards left has lost; if both run out together it is a tie;
//  - clubs only hit the card opposite; what shoots or throws hits any card, but vehicles before all others;
//  - healers mend another card of their side that is hurt, but no other healer;
//  - vehicles do nothing but take cover; other cards do so when there is nothing else they can do; half of the damage
//    goes past a card in cover;
//  - explosives go off when they come to the table, hit the whole other side, and are gone;
//  - the special abilities, as far as CardDef::Special tells.
// The names in its screen say that four cards of each side lie on the table.
//
// What nobody says, so it is a guess, all of it here:
//  - decks are shuffled, both sides are dealt four cards, without explosives, and a toss decides who begins
//    (that is worth a lot: two of three even games; the cards of the other side start in cover, which makes it even);
//  - in his turn each of a player's cards acts once, from left to right;
//  - free places are filled at the start of one's own turn;
//  - cover lasts until the card's next turn; halves are rounded up;
//  - a card does not boost itself; health from a boost goes when the booster does;
//  - the chances to stun and to dodge, below; who is stunned misses his next turn;
//  - when nothing has been hurt for kIdleRounds rounds, or after kMostRounds, it is a tie: healers and vehicles
//    could otherwise go on forever.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#include "engine/game/cards/card_data.h"

namespace rage::game {

constexpr int kMe = 0, kThem = 1;  // the sides
constexpr int kCardPlaces = 4;

class CardMatch {
public:
    static constexpr int kStunPercent = 33, kDodgePercent = 25;
    static constexpr int kIdleRounds = 5, kMostRounds = 60;

    enum class Result : uint8_t { Running, Won, Lost, Tied };  // for kMe

    struct Card {
        CardDef def;
        int health = 1, most = 1;
        bool covered = false, stunned = false;
    };

    struct Choice {
        enum class Kind : uint8_t { Attack, Heal, Cover };
        Kind kind = Kind::Cover;
        int target = -1;  // the place: of the other side to attack, of one's own to heal; -1: all or none
        bool operator==(const Choice& o) const { return kind == o.kind && target == o.target; }
    };

    struct Event {
        enum class Type : uint8_t {
            Turn,     // of `side`; value: the round, from 1
            Laid,     // the card came to the table
            Exploded,
            Attacked, // target: a place of the other side, or -1 for all
            Hurt,     // value: by how much
            Dodged, Stunned, Missed,  // Missed: a stunned card let its turn pass
            Healed,   // value: by how much
            Covered,
            Died,
            Over,
        };
        Type type;
        int side = 0, place = 0;  // of the card that this is about
        int target = -1, value = 0;
        std::string card = {};    // Laid: its name
    };

    // `first`: the side that begins; anything else: a toss.
    CardMatch(std::vector<CardDef> mine, std::vector<CardDef> theirs, uint32_t seed, int first = -1);

    Result result() const { return result_; }
    int round() const { return round_; }
    int side() const { return side_; }    // whose card is to act
    int place() const { return place_; }  // which one it is
    // All that it can do; never empty while the game is running.
    std::vector<Choice> choices() const;
    bool play(const Choice& choice);  // false, and nothing happens, if that is not among them
    // What the game would do in this place: better at a higher difficulty, 0 to 2.
    Choice advise(int difficulty);
    void giveUp();

    const std::optional<Card>& at(int side, int place) const { return table_[size_t(side)][size_t(place)]; }
    int waiting(int side) const { return int(decks_[size_t(side)].size()); }  // in the deck
    int damageOf(int side, int place) const;  // with all boosts
    std::vector<Event> takeEvents() { return std::exchange(events_, {}); }

private:
    using Side = std::array<std::optional<Card>, kCardPlaces>;
    void tell(Event::Type type, int side, int place, int target = -1, int value = 0) { events_.push_back({type, side, place, target, value, {}}); }
    bool chance(int percent) { return int(rng_() % 100) < percent; }
    int boost(int side, int place, bool health) const;
    void begin(int side);
    void next();
    void put(int side, int place, CardDef def);
    void lay(int side);
    void hurt(int side, int place, int damage, bool mayDodge);
    void heal(int side, int place, int by);
    void bury();
    void settle();
    bool finished();

    std::array<Side, 2> table_;
    std::array<std::vector<CardDef>, 2> decks_;  // the next card is the last one
    std::mt19937 rng_;
    std::vector<Event> events_;
    Result result_ = Result::Running;
    int side_ = 0, place_ = -1, first_ = 0, round_ = 0, quiet_ = 0;
};

}  // namespace rage::game
