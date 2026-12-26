// What a screen for the card game shows and does, without drawing anything: whom to play against and for how much, the
// building of the deck, and the game itself, told so slowly that one can follow it.
//
//   CardTable table(owned, decks, purse, seed);
//   each frame:  table.step(seconds);  draw what stage() asks for;  play table.takeEvents() as sounds
//
// The player's cards are put down at a table where he pays before the first one is dealt: deal() takes the money, and
// it comes back doubled when he wins and as it was after a tie (the game's words speak of a bet; that winning doubles it
// is a guess). Leaving in the middle loses it.
#pragma once
#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <optional>

#include "engine/game/cards/card_match.h"

namespace rage::game {

class CardTable {
public:
    struct Purse {
        std::function<int()> money;
        std::function<void(int)> give;  // negative: takes
    };
    using Decks = std::array<std::vector<std::string>, 3>;  // the player's, by difficulty; names of cards

    // `owned`: the player's cards. `decks`: what the opponent can play with.
    CardTable(std::vector<CardDef> owned, std::vector<DeckDef> decks, std::vector<std::vector<CardDef>> theirCards, Purse purse, uint32_t seed, const Decks& saved = {});

    enum class Stage : uint8_t {
        Opponent,  // choose()
        Deck,      // toggle(), fill(), clear(), deal(), back()
        Match,     // act(), hurry(), giveUp()
        Over,      // again(), back()
    };
    Stage stage() const { return stage_; }

    // ---- Opponent.
    const std::vector<DeckDef>& opponents() const { return opponents_; }
    const DeckDef& opponent() const { return opponents_[chosen_]; }  // there has to be one
    size_t chosen() const { return chosen_; }
    bool affordable(size_t which) const;
    bool choose(size_t which);  // goes on to the deck
    // How many of 100 games the player's deck for this opponent would win if both sides played with sense, so that he
    // knows before he pays. -1 while his deck is empty. Worked out when first asked for.
    int chance(size_t which);

    // ---- Deck. One for each difficulty is kept.
    const std::vector<CardDef>& owned() const { return owned_; }  // sorted, dear ones first
    const DeckPlan& deck() const { return plans_[size_t(difficulty())]; }
    DeckPlan::Refusal toggle(size_t card);  // of owned(): in or out
    void fill();
    void clear();
    enum class Trouble : uint8_t { None, NoCards, NoMoney };
    Trouble trouble() const;  // what keeps deal() from working
    bool deal();
    bool back();  // false: there is nothing behind the opponents; the screen is to close
    Decks saved() const;

    // ---- Match. The table as it is shown, which lags behind the rules.
    struct Shown {
        const CardDef* card = nullptr;  // null: an empty place
        int health = 0, most = 0, damage = 0;
        bool covered = false, stunned = false;
    };
    const Shown& at(int side, int place) const { return shown_[size_t(side)][size_t(place)]; }
    int waiting(int side) const { return waiting_[size_t(side)]; }
    int round() const { return round_; }
    // The event being shown and how far, 0 to 1; null when it waits for the player.
    const CardMatch::Event* showing() const { return now_ ? &*now_ : nullptr; }
    float progress() const { return now_ ? 1 - left_ / length_ : 0; }
    // The player's card whose turn it is; -1 while others act or something is being shown.
    int acting() const;
    std::vector<CardMatch::Choice> choices() const;  // empty when acting() is -1
    bool act(const CardMatch::Choice& choice);
    // The same by pointing at a card. One's own covers, or is healed; false if that card is no choice.
    bool point(int side, int place);
    void hurry() { left_ = 0; }  // for the impatient: on to the next event
    void giveUp();

    // ---- Over.
    CardMatch::Result result() const { return match_ ? match_->result() : CardMatch::Result::Running; }
    int won() const { return won_; }  // money that came back
    bool again();  // to the deck, against the same opponent

    void step(float seconds);
    // What began to be shown since the last call, for sounds.
    std::vector<CardMatch::Event> takeEvents() { return std::exchange(begun_, {}); }
    // For the sound of an attack: CARDATTACK_... of the card there. Empty if there is none.
    std::string attackKind(int side, int place) const;

private:
    int difficulty() const { return opponents_.empty() ? 0 : levelOf(chosen_); }
    int levelOf(size_t which) const { return std::min(2, std::max(0, opponents_[which].difficulty)); }
    void changed();  // the deck
    void collect();  // events of the match, to be shown
    void show(const CardMatch::Event& e);
    void agree();    // the table is as the rules have it
    void finish();

    std::vector<CardDef> owned_;
    std::vector<DeckDef> opponents_;
    std::vector<std::vector<CardDef>> theirs_;  // the cards of each opponent
    Purse purse_;
    std::mt19937 rng_;
    Stage stage_ = Stage::Opponent;
    size_t chosen_ = 0;
    std::array<DeckPlan, 3> plans_;
    std::vector<int> chances_;  // -2: not known
    std::map<std::string, CardDef> known_;  // those of this match
    std::optional<CardMatch> match_;
    std::array<std::array<Shown, kCardPlaces>, 2> shown_;
    std::array<int, 2> waiting_{};
    std::deque<CardMatch::Event> coming_;
    std::vector<CardMatch::Event> begun_;
    std::optional<CardMatch::Event> now_;
    float left_ = 0, length_ = 1;
    int round_ = 0, stake_ = 0, won_ = 0;
};

}  // namespace rage::game
